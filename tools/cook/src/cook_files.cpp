// 1 つの元ファイルから1つのアセットを作るもの: 音、フォント、スタイルシート、UI のファイル、シーン、DDGI、ライトマップ

#include "asset_cookers.h"
#include "sound_builder.h"
#include "texture_builder.h"

#include "ne/asset/chunk_file.h"
#include "ne/asset/extensions.h"
#include "ne/asset/font_format.h"
#include "ne/asset/ddgi_file.h"
#include "ne/asset/irradiance_volume_file.h"
#include "ne/asset/lightmap_file.h"
#include "ne/asset/material_file.h"
#include "ne/asset/runtime_settings_file.h"
#include "ne/asset/texture_format.h"
#include "ne/asset/sound_format.h"
#include "ne/asset/source_types.h"
#include "ne/core/file.h"
#include "ne/core/log.h"
#include "ne/core/utf8.h"
#include "ne/nav/nav_mesh.h"
#include "ne/platform/input_map.h"
#include "ne/render/render_pipeline.h"
#include "ne/scene/scene_file.h"
#include "ne/ui/markup.h"
#include "ne/ui/string_table.h"
#include "ne/ui/style_sheet.h"

#include <cmath>
#include <cstring>
#include <format>
#include <optional>

namespace ne::cook::detail
{
    namespace
    {
        // TrueType / OpenType のファイルの先頭のマーク(sfnt のバージョン、'OTTO'、'true'、'ttcf')
        bool looks_like_font( std::span<const std::byte> bytes )
        {
            if( bytes.size() < 12 )
            {
                return false;
            }
            const auto tag = [ & ]( const char* t ) { return std::memcmp( bytes.data(), t, 4 ) == 0; };
            return tag( "\x00\x01\x00\x00" ) || tag( "OTTO" ) || tag( "true" ) || tag( "ttcf" );
        }

        // 文字のアセット(.nss / .nui / .nscene / .nrp / .ninput / .nmat)は文字のままコピーする。check が書き間違いを調べ、ログに書く中身の説明を返す。中身が変わったときだけ書く
        template <class Check>
        result<cooked_asset> cook_text_asset( const std::filesystem::path& source, const cook_options& options, std::string_view extension, Check check )
        {
            auto cook_job = begin_asset( source, options, extension );
            if( !cook_job )
            {
                return cook_job.error();
            }
            auto text = read_text_file( source );
            if( !text )
            {
                return text.error();
            }
            cooked_asset& out = cook_job->out;
            const result<std::string> summary = check( text.value(), out.source );
            if( !summary )
            {
                return summary.error();
            }
            if( auto previous = read_text_file( cook_job->output_path ); !options.force && previous && previous.value() == text.value() )
            {
                out.skipped = true;
                return std::move( out );
            }
            if( auto r = write_file_atomically( cook_job->output_path, text.value() ); !r )
            {
                return r.error();
            }
            log_info( "変換: {} → {}({})", out.source, out.output_file, summary.value() );
            return std::move( out );
        }
    }

    // 音: WAV / FLAC / MP3 / OGG → .nsound。メタファイルの stream=true なら Ogg Vorbis で入れる(quality は品質)。
    // loop_start / loop_end でループの範囲(フレーム。無ければ OGG の LOOPSTART / LOOPLENGTH、それも無ければ全体)
    result<cooked_asset> cook_sound( const std::filesystem::path& source, const cook_options& options )
    {
        constexpr std::pair<std::string_view, std::string_view> defaults[] = { { "stream", "false" }, { "quality", "0.4" } };
        return cook_single_file( source, options, asset::extensions::sound, asset::sound_format::version, defaults,
                                 [ & ]( const asset_job& cook_job, std::span<const std::byte> bytes ) -> result<built_file> {
                                     auto sound = decode_sound( bytes, asset::lower_extension( source ) );   // 長い MP3 の展開は時間がかかる
                                     if( !sound )
                                     {
                                         return sound.error();
                                     }
                                     const auto settings = read_sound_settings( cook_job.meta );
                                     if( !settings )
                                     {
                                         return settings.error();
                                     }
                                     std::string summary = std::format( "{} Hz、{} ch、{:.2f} 秒", sound->sample_rate, sound->channels,
                                                                        static_cast<double>( sound->frame_count() ) / sound->sample_rate );
                                     auto file = build_sound_file( sound.value(), cook_job.out.id, settings.value(), summary );
                                     if( !file )
                                     {
                                         return file.error();
                                     }
                                     return built_file{ .bytes = std::move( file ).value(), .summary = std::move( summary ) };
                                 } );
    }

    // フォント: TTF / OTF / TTC → .nfont(元のファイルをそのまま入れる。字の並べ方と輪郭は実行時に HarfBuzz が読む)
    // メタファイルの face_index で TTC のうち使うものを、weight で可変フォントの太さ(0 ならフォントの既定)を選ぶ
    result<cooked_asset> cook_font( const std::filesystem::path& source, const cook_options& options )
    {
        constexpr std::pair<std::string_view, std::string_view> defaults[] = { { "face_index", "0" }, { "weight", "0" } };
        return cook_single_file( source, options, asset::extensions::font, asset::font_format::version, defaults,
                                 []( const asset_job& cook_job, std::span<const std::byte> bytes ) -> result<built_file> {
                                     if( !looks_like_font( bytes ) )
                                     {
                                         return make_error( "TrueType / OpenType のフォントではありません" );
                                     }
                                     const float face_index = cook_job.meta.get_float( "face_index", 0.0f );
                                     if( face_index < 0.0f || face_index != std::floor( face_index ) )
                                     {
                                         return make_error( "face_index は 0 以上の整数にしてください" );
                                     }
                                     const float weight = cook_job.meta.get_float( "weight", 0.0f );
                                     if( weight != 0.0f && ( weight < 1.0f || weight > 1000.0f ) )
                                     {
                                         return make_error( "weight は 0(既定。400)か 1〜1000 にしてください" );
                                     }
                                     namespace ff = asset::font_format;
                                     const ff::font_info info{ .face_index = static_cast<u32>( face_index ), .weight = weight, .reserved = {} };
                                     asset::chunk_file::writer writer;
                                     writer.add_value( ff::chunk_info, info );
                                     writer.add( ff::chunk_data, bytes );
                                     return built_file{ .bytes = writer.finish( ff::magic, ff::version, cook_job.out.id ), .summary = "フォント" };
                                 } );
    }

    // スタイルシート: .nss → <GUID>.nss(文字のまま。実行時に ui::parse_style_sheet() で読む)。書き間違いがあれば変換を失敗にする
    result<cooked_asset> cook_style_sheet( const std::filesystem::path& source, const cook_options& options )
    {
        return cook_text_asset( source, options, asset::extensions::style, []( std::string_view text, const std::string& name ) -> result<std::string> {
            ui::style_sheet sheet;
            const ui::style_parse_result parsed = ui::parse_style_sheet( text, sheet, name );
            if( parsed.errors > 0 )
            {
                return make_error( std::format( "{}: スタイルシートに間違いが {} 個あります(最初: {})", name, parsed.errors, parsed.messages.front() ) );
            }
            return std::format( "規則 {} 個", parsed.rules );
        } );
    }

    // 要素の木のファイル: .nui → <GUID>.nui(文字のまま。実行時に ui::parse_markup() で読む)。書き間違いがあれば変換を失敗にする
    result<cooked_asset> cook_markup( const std::filesystem::path& source, const cook_options& options )
    {
        return cook_text_asset( source, options, asset::extensions::ui, [ &source ]( std::string_view text, const std::string& name ) -> result<std::string> {
            const ui::markup_parse_result parsed = ui::parse_markup( text, name );
            if( parsed.errors > 0 )
            {
                return make_error( std::format( "{}: UI のファイルに間違いが {} 個あります(最初: {})", name, parsed.errors, parsed.messages.front() ) );
            }
            // <stylesheet src> は .nui からの相対。実行時はアセットの一覧から元のファイルの名前で引くので、元のファイルがあること
            for( const std::string& src : parsed.markup.stylesheets() )
            {
                std::error_code ec;
                const std::filesystem::path sheet = ( source.parent_path() / utf8_to_path( src ) ).lexically_normal();
                if( !std::filesystem::is_regular_file( sheet, ec ) )
                {
                    return make_error( std::format( "{}: <stylesheet src=\"{}\"> のファイルがありません({})", name, src, ui::resolve_stylesheet( name, src ) ) );
                }
            }
            return std::format( "要素 {} 個", parsed.elements );
        } );
    }

    // UI の文字の表: .ntxt → <GUID>.ntxt(文字のまま。実行時に ui::string_table が読む)。書き間違いの行はログに出して飛ばす
    result<cooked_asset> cook_strings( const std::filesystem::path& source, const cook_options& options )
    {
        return cook_text_asset( source, options, asset::extensions::strings, []( std::string_view text, const std::string& name ) -> result<std::string> {
            std::vector<std::string> messages;
            const auto entries = ui::parse_strings( text, name, messages );
            for( const auto& [ key, value ] : entries )   // プレースホルダーの書き間違い(言語をまたいだ比べはエディタ)
            {
                for( const ui::placeholder_error& e : ui::placeholders_of( value ).errors )
                {
                    messages.push_back( std::format( "{}: {}: {}", name, key, ui::describe( e ) ) );
                }
            }
            for( const std::string& m : messages )
            {
                log_warning( "{}", m );
            }
            return std::format( "文字 {} 個", entries.size() );
        } );
    }

    // シーン・プレハブ: .nscene → <GUID>.nscene(文字のまま。実行時に scene::scene_document::parse() で読む)。
    // JSON の形・id・親を確認する(コンポーネントの中身は、登録されているものが実行時にしか分からないので、読むときに確認する)
    result<cooked_asset> cook_scene( const std::filesystem::path& source, const cook_options& options )
    {
        return cook_text_asset( source, options, asset::extensions::scene,
                                []( std::string_view text, const std::string& name ) -> result<std::string> {
                                    const auto document = scene::scene_document::parse( text );
                                    if( !document )
                                    {
                                        return make_error( std::format( "{}: {}", name, document.error().message ) );
                                    }
                                    return std::format( "エンティティ {} 個", document->entity_count() );
                                } );
    }

    // レンダーパイプライン: .nrp → <GUID>.nrp(文字のまま。render_pipeline_desc の定義。実行時に app::load_runtime_pipeline() がランタイム設定の GUID で読む)。
    // 書き方を確認する(機能の種類は、登録されているものが実行時にしか分からないので、作るときに確認する)
    result<cooked_asset> cook_pipeline( const std::filesystem::path& source, const cook_options& options )
    {
        return cook_text_asset( source, options, asset::extensions::render_pipeline, []( std::string_view text, const std::string& name ) -> result<std::string> {
            const auto desc = render::render_pipeline_desc::parse( text );
            if( !desc )
            {
                return make_error( std::format( "{}: {}", name, desc.error().message ) );
            }
            return std::format( "機能 {} 個", desc->entries.size() );
        } );
    }

    // ランタイム設定: .nrs → <GUID>.nrs(文字のまま。実行時に app::load_runtime_settings() で読む)。書き間違いがあれば変換を失敗にする
    result<cooked_asset> cook_runtime_settings( const std::filesystem::path& source, const cook_options& options )
    {
        return cook_text_asset( source, options, asset::extensions::runtime_settings, []( std::string_view text, const std::string& name ) -> result<std::string> {
            const auto settings = asset::parse_runtime_settings( text );
            if( !settings )
            {
                return make_error( std::format( "{}: {}", name, settings.error().message ) );
            }
            return settings->pipeline.valid() ? std::format( "パイプライン {}", settings->pipeline.to_string() ) : std::string( "パイプラインは標準" );
        } );
    }

    // 入力の割り当て: .ninput → <GUID>.ninput(文字のまま。実行時に platform::parse_input_map() で読む)。書き間違いがあれば変換を失敗にする
    result<cooked_asset> cook_input_map( const std::filesystem::path& source, const cook_options& options )
    {
        return cook_text_asset( source, options, asset::extensions::input, []( std::string_view text, const std::string& name ) -> result<std::string> {
            const platform::input_map_parse_result parsed = platform::parse_input_map( text, name );
            if( parsed.errors > 0 )
            {
                return make_error( std::format( "{}: 入力の割り当てに間違いが {} 個あります(最初: {})", name, parsed.errors, parsed.messages.front() ) );
            }
            return std::format( "割り当て {} 個", parsed.bindings.size() );
        } );
    }

    // テクスチャ: 画像(PNG / JPEG / TGA / BMP)→ <GUID>.ntex。用途はメタファイルの usage(既定は base_color。orm は 1 枚の画像の R・G・B)
    result<cooked_asset> cook_texture( const std::filesystem::path& source, const cook_options& options )
    {
        namespace tf = asset::texture_format;
        constexpr std::pair<std::string_view, std::string_view> defaults[] = { { "usage", tf::usage_name( tf::default_usage ) } };
        return cook_single_file( source, options, asset::extensions::texture, tf::version, defaults,
                                 []( const asset_job& cook_job, std::span<const std::byte> image_bytes ) -> result<built_file> {
                                     const std::optional<tf::usage> usage = tf::parse_usage( cook_job.meta.get( "usage" ) );
                                     if( !usage )
                                     {
                                         return make_error( std::format( "usage が不正です({})。base_color・normal・orm・emissive のどれかです",
                                                                         cook_job.meta.get( "usage" ) ) );
                                     }
                                     texture_build_info info;
                                     auto built = build_texture_file( *usage, image_bytes, *usage == tf::usage::orm ? image_bytes : std::span<const std::byte>(),
                                                                      cook_job.out.id, &info );
                                     if( !built )
                                     {
                                         return built.error();
                                     }
                                     return built_file{ .bytes = std::move( built ).value(),
                                                        .summary = std::format( "{}、{}×{}、mip {}", tf::usage_name( *usage ), info.width, info.height,
                                                                                info.mip_count ) };
                                 } );
    }

    // マテリアル: .nmat → <GUID>.nmat(文字のまま。実行時に asset::parse_material() で読む)。書き間違いがあれば変換を失敗にする
    result<cooked_asset> cook_material( const std::filesystem::path& source, const cook_options& options )
    {
        return cook_text_asset( source, options, asset::extensions::material, []( std::string_view text, const std::string& name ) -> result<std::string> {
            const auto parsed = asset::parse_material( text );
            if( !parsed )
            {
                return make_error( std::format( "{}: {}", name, parsed.error().message ) );
            }
            int textures = 0;
            for( const guid& id : { parsed->base_color_texture, parsed->normal_texture, parsed->orm_texture, parsed->emissive_texture } )
            {
                textures += id.valid() ? 1 : 0;
            }
            return std::format( "テクスチャ {} 枚", textures );
        } );
    }

    // DDGI: 元ファイル(.nddgi。ブリックの中身を持つ)→ <GUID>.nddgi(インデックス。ブリックの GUID だけ)と、
    // ブリックごとの子アセット <GUID>.nddgibrick(GUID はインデックスの GUID とブリックの番号から)
    result<cooked_asset> cook_ddgi( const std::filesystem::path& source, const cook_options& options )
    {
        namespace dgf = asset::ddgi_format;
        auto cook_job = begin_asset( source, options, asset::extensions::ddgi );
        if( !cook_job )
        {
            return cook_job.error();
        }
        auto bytes = read_binary_file( source );
        if( !bytes )
        {
            return bytes.error();
        }
        cooked_asset& out = cook_job->out;
        const std::string key = content_key( dgf::version, cook_job->meta, { bytes.value() } );
        const std::filesystem::path sub_assets_path = sub_assets_path_of( cook_job.value(), options );
        if( reuse_cooked( cook_job.value(), sub_assets_path, key, options ) )
        {
            return std::move( out );
        }
        auto view = asset::ddgi_file_view::open( bytes.value() );
        if( !view )
        {
            return make_error( std::format( "{}: {}", out.source, view.error().message ) );
        }
        if( !view->is_inline() )
        {
            return make_error( std::format( "{}: ブリックの中身がありません(変換した後のインデックスは元ファイルにできません)", out.source ) );
        }
        std::vector<dgf::brick_entry> entries( view->bricks().begin(), view->bricks().end() );
        for( std::size_t i = 0; i < entries.size(); ++i )
        {
            cooked_asset brick;
            brick.id = derived_guid( out.id, u64{ entries[ i ].index } + 1 );
            brick.type = "ddgi_brick";
            brick.output_file = brick.id.to_string() + std::string( asset::extensions::ddgi_brick );
            brick.source = std::format( "{}#brick{}", out.source, entries[ i ].index );
            const std::vector<std::byte> file = asset::write_ddgi_brick( asset::brick_contents_of( view.value(), i ), brick.id );
            if( auto r = write_file_atomically( options.output_dir / brick.output_file, file ); !r )
            {
                return r.error();
            }
            entries[ i ].brick = brick.id;
            out.sub_assets.push_back( std::move( brick ) );
        }
        const std::vector<std::byte> file =
            asset::write_ddgi_file( { .info = view->info(), .bricks = entries, .inline_bricks = false }, out.id );
        if( auto r = write_file_atomically( sub_assets_path, serialize_sub_assets( out.sub_assets ) ); !r )
        {
            return r.error();
        }
        if( auto r = write_cooked( cook_job.value(), file, key ); !r )
        {
            return r.error();
        }
        const auto& info = view->info();
        log_info( "変換: {} → {} ({}×{}×{}、ブリック {} 個)", out.source, out.output_file, info.counts[ 0 ], info.counts[ 1 ], info.counts[ 2 ],
                  entries.size() );
        return std::move( out );
    }

    // NavMesh: .nnav → <GUID>.nnav(そのまま。エディタが焼いたもの)。読めるか確認する
    result<cooked_asset> cook_nav_mesh( const std::filesystem::path& source, const cook_options& options )
    {
        return cook_single_file( source, options, asset::extensions::navmesh, nav::nav_format::version, {},
                                 []( const asset_job&, std::span<const std::byte> bytes ) -> result<built_file> {
                                     const auto mesh = nav::nav_mesh::read( bytes );
                                     if( !mesh )
                                     {
                                         return mesh.error();
                                     }
                                     return built_file{ .bytes = { bytes.begin(), bytes.end() },
                                                        .summary = std::format( "タイル {} 枚、多角形 {} 個", mesh->tiles().size(), mesh->polygon_count() ) };
                                 } );
    }

    // ライトマップ: 元ファイル(.nlmap。向きは RGBA8)→ <GUID>.nlmap(向きを BC7 に。色の BC6H はそのまま)。
    // 変換した後のファイル(向きが BC7)もそのままコピーできる
    result<cooked_asset> cook_lightmaps( const std::filesystem::path& source, const cook_options& options )
    {
        namespace lmf = asset::lightmap_format;
        return cook_single_file( source, options, asset::extensions::lightmaps, lmf::version, {},
                                 []( const asset_job& cook_job, std::span<const std::byte> bytes ) -> result<built_file> {
                                     auto view = asset::lightmap_file_view::open( bytes );
                                     if( !view )
                                     {
                                         return view.error();
                                     }
                                     lmf::lightmap_info info = view->info();
                                     const u32 resolution = info.resolution;
                                     std::vector<std::byte> color;
                                     std::vector<std::byte> direction;
                                     for( u32 page = 0; page < info.page_count; ++page )
                                     {
                                         const std::span<const std::byte> c = view->color( page );
                                         color.insert( color.end(), c.begin(), c.end() );
                                         const std::span<const std::byte> d = view->direction( page );
                                         if( info.direction == lmf::direction_encoding::bc7 )
                                         {
                                             direction.insert( direction.end(), d.begin(), d.end() );
                                             continue;
                                         }
                                         const std::vector<std::byte> blocks =
                                             encode_blocks( std::span( reinterpret_cast<const u8*>( d.data() ), d.size() ), resolution, resolution,
                                                            asset::texture_format::pixel_format::bc7 );
                                         direction.insert( direction.end(), blocks.begin(), blocks.end() );
                                     }
                                     info.direction = lmf::direction_encoding::bc7;
                                     return built_file{ .bytes = asset::write_lightmap_file( info, color, direction, cook_job.out.id ),
                                                        .summary = std::format( "{}×{}、ページ {}", resolution, resolution, info.page_count ) };
                                 } );
    }

    // 照度のボリューム: 元ファイル(.nirvol)→ <GUID>.nirvol(中身はそのまま。読めるか確かめ、GUID を書き直す)
    result<cooked_asset> cook_irradiance_volume( const std::filesystem::path& source, const cook_options& options )
    {
        namespace ivf = asset::irradiance_volume_format;
        return cook_single_file( source, options, asset::extensions::irradiance_volume, ivf::version, {},
                                 []( const asset_job& cook_job, std::span<const std::byte> bytes ) -> result<built_file> {
                                     auto view = asset::irradiance_volume_file_view::open( bytes );
                                     if( !view )
                                     {
                                         return view.error();
                                     }
                                     const asset::irradiance_volume_file_contents& contents = view->contents();
                                     return built_file{ .bytes = asset::write_irradiance_volume_file( contents, cook_job.out.id ),
                                                        .summary = std::format( "ブリック {} 個、{} レベル", contents.info.brick_count, contents.info.levels ) };
                                 } );
    }
}
