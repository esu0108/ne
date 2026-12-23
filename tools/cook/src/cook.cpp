// アセットの変換のエントリポイント(種類の振り分けとマニフェスト)と、種類によらない手順

#include "ne/cook/cook.h"

#include "asset_cookers.h"
#include "model_importer.h"

#include "ne/asset/meta_file.h"
#include "ne/asset/source_types.h"
#include "ne/core/file.h"
#include "ne/core/hash.h"
#include "ne/core/log.h"
#include "ne/core/utf8.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <optional>
#include <utility>
#include <unordered_map>

namespace ne::cook
{
    namespace
    {
        error unknown_type( const std::filesystem::path& source )
        {
            return make_error( std::format( "変換できない種類のファイルです: {}", path_to_generic_utf8( source ) ) );
        }

        std::string relative_source( const std::filesystem::path& source, const cook_options& options )
        {
            std::error_code ec;
            const std::filesystem::path relative = std::filesystem::relative( source, options.source_root, ec );
            return path_to_generic_utf8( ec || relative.empty() ? source : relative );
        }

        // 見たことのある GUID に足す。重なっていれば(メタファイルをコピーした場合など)知らせて false
        bool record_guids( std::unordered_map<guid, std::string>& seen, const cooked_asset& cooked )
        {
            bool unique = true;
            const auto record = [ & ]( const cooked_asset& a ) {
                if( const auto it = seen.find( a.id ); it != seen.end() )
                {
                    log_error( "GUID が重複しています: {} と {} ({})。片方のメタファイルを削除してください", it->second, a.source,
                               a.id.to_string() );
                    unique = false;
                    return;
                }
                seen.emplace( a.id, a.source );
            };
            record( cooked );
            for( const cooked_asset& sub : cooked.sub_assets )
            {
                record( sub );
            }
            return unique;
        }

        // マニフェスト: GUID、種類、変換後のファイル、元ファイル(タブ区切り)。失敗があれば消す(次回のビルドで再実行させる)
        void write_manifest( cook_summary& summary, const cook_options& options )
        {
            const std::filesystem::path manifest_path = options.output_dir / asset::manifest_file_name;
            if( summary.failed > 0 )
            {
                std::error_code ec;
                std::filesystem::remove( manifest_path, ec );
                return;
            }
            std::vector<asset::asset_entry> entries;
            for( const cooked_asset& a : summary.assets )
            {
                entries.push_back( manifest_entry( a, options.output_dir ) );
            }
            std::vector<const asset::asset_entry*> pointers;
            for( const asset::asset_entry& entry : entries )
            {
                pointers.push_back( &entry );
            }
            if( auto r = write_file_atomically( manifest_path, asset::manifest_text( options.output_dir, pointers ) ); !r )
            {
                log_error( "{}", r.error().message );
                ++summary.failed;
            }
        }
    }

    // --- 種類によらない手順 ---

    result<detail::asset_job> detail::begin_asset( const std::filesystem::path& source, const cook_options& options, std::string_view extension,
                                                   meta_defaults defaults )
    {
        const std::optional<std::string_view> type = asset::source_type_of( source );
        if( !type )
        {
            return unknown_type( source );
        }
        auto meta = load_or_create_meta( source, *type, defaults );
        if( !meta )
        {
            return meta.error();
        }
        asset_job cook_job{ .meta = std::move( meta ).value() };
        cook_job.out.id = cook_job.meta.id();
        cook_job.out.type = *type;
        cook_job.out.output_file = cook_job.out.id.to_string() + std::string( extension );
        cook_job.out.source = relative_source( source, options );
        cook_job.output_path = options.output_dir / cook_job.out.output_file;
        cook_job.key_path = options.output_dir / ".cache" / ( cook_job.out.id.to_string() + ".key" );
        return cook_job;
    }

    std::string detail::content_key( u64 format_version, const asset::meta_file& meta, std::initializer_list<std::span<const std::byte>> files )
    {
        fnv1a64 key;
        key.update( cook_version ).update( format_version ).update( meta.without_editor_keys().serialize() );   // エディタだけが使うキーは見ない
        for( const std::span<const std::byte> bytes : files )
        {
            key.update( u64{ bytes.size() } ).update( bytes );   // 大きさも入れる(ファイルの境目が動けば別のキー)
        }
        return to_hex( key.value() );
    }

    std::string detail::to_hex( u64 value )
    {
        return std::format( "{:016x}", value );
    }

    bool detail::is_up_to_date( const asset_job& cook_job, std::string_view key, const cook_options& options )
    {
        std::error_code ec;
        if( options.force || !std::filesystem::exists( cook_job.output_path, ec ) )
        {
            return false;
        }
        const auto previous = read_text_file( cook_job.key_path );
        if( !previous )
        {
            return false;
        }
        const std::string_view stored = previous.value();
        if( key.find( '\n' ) == std::string_view::npos )
        {
            return stored.substr( 0, stored.find( '\n' ) ) == key;   // ツールのバージョンは見ない
        }
        return stored == key;
    }

    result<void> detail::write_cooked( const asset_job& cook_job, std::span<const std::byte> file, std::string_view key )
    {
        if( auto r = write_file_atomically( cook_job.output_path, file ); !r )
        {
            return r;
        }
        return write_file_atomically( cook_job.key_path, key );
    }

    result<cooked_asset> detail::cook_single_file( const std::filesystem::path& source, const cook_options& options, std::string_view extension,
                                                   u64 format_version, meta_defaults defaults, build_function build,
                                                   std::optional<u64> tool_version )
    {
        auto cook_job = begin_asset( source, options, extension, defaults );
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
        std::string key = content_key( format_version, cook_job->meta, { bytes.value() } );
        if( tool_version )
        {
            key += "\n" + to_hex( *tool_version );
        }
        if( is_up_to_date( cook_job.value(), key, options ) )
        {
            out.skipped = true;
            return std::move( out );
        }
        const auto start = std::chrono::steady_clock::now();
        report( options, cook_stage::build, 0.3f );
        auto built = build( cook_job.value(), bytes.value() );
        if( !built )
        {
            return make_error( std::format( "{}: {}", out.source, built.error().message ) );
        }
        report( options, cook_stage::write, 0.9f );
        if( auto r = write_cooked( cook_job.value(), built->bytes, key ); !r )
        {
            return r.error();
        }
        log_info( "変換: {} → {}({}、{} バイト、{} ms)", out.source, out.output_file, built->summary, built->bytes.size(),
                  std::chrono::duration_cast<std::chrono::milliseconds>( std::chrono::steady_clock::now() - start ).count() );
        return std::move( out );
    }

    std::filesystem::path detail::sub_assets_path_of( const asset_job& cook_job, const cook_options& options )
    {
        return options.output_dir / ".cache" / ( cook_job.out.id.to_string() + ".sub" );
    }

    std::string detail::serialize_sub_assets( const std::vector<cooked_asset>& subs )
    {
        std::string text;
        for( const cooked_asset& a : subs )
        {
            text += std::format( "{}\t{}\t{}\t{}\n", a.id.to_string(), a.type, a.output_file, a.source );
        }
        return text;
    }

    std::vector<cooked_asset> detail::parse_sub_assets( std::string_view text )
    {
        std::vector<cooked_asset> subs;
        while( !text.empty() )
        {
            const std::size_t end = text.find( '\n' );
            std::string_view line = text.substr( 0, end );
            text = end == std::string_view::npos ? std::string_view{} : text.substr( end + 1 );
            std::array<std::string_view, 4> fields;
            std::size_t count = 0;
            while( count < 4 )
            {
                const std::size_t tab = line.find( '\t' );
                fields[ count++ ] = line.substr( 0, tab );
                if( tab == std::string_view::npos )
                {
                    break;
                }
                line = line.substr( tab + 1 );
            }
            if( count != 4 )
            {
                continue;
            }
            cooked_asset a;
            if( auto id = guid::parse( fields[ 0 ] ) )
            {
                a.id = *id;
                a.type = fields[ 1 ];
                a.output_file = fields[ 2 ];
                a.source = fields[ 3 ];
                a.skipped = true;
                subs.push_back( std::move( a ) );
            }
        }
        return subs;
    }

    bool detail::reuse_cooked( asset_job& cook_job, const std::filesystem::path& sub_assets_path, std::string_view key, const cook_options& options )
    {
        if( !is_up_to_date( cook_job, key, options ) )
        {
            return false;
        }
        const auto subs = read_text_file( sub_assets_path );
        if( !subs )
        {
            return false;
        }
        std::vector<cooked_asset> sub_assets = parse_sub_assets( subs.value() );
        const bool all_exist = std::all_of( sub_assets.begin(), sub_assets.end(), [ & ]( const cooked_asset& a ) {
            std::error_code e;
            return std::filesystem::exists( options.output_dir / a.output_file, e );
        } );
        if( !all_exist )
        {
            return false;
        }
        cook_job.out.sub_assets = std::move( sub_assets );
        cook_job.out.skipped = true;
        return true;
    }

    guid detail::derived_guid( const guid& base, u64 salt )
    {
        fnv1a64 high;
        high.update( base.high ).update( base.low ).update( salt ).update( u64{ 0x6e652e7465787475 } );
        fnv1a64 low;
        low.update( salt ).update( base.low ).update( base.high ).update( u64{ 0x74657874757265 } );
        return { high.value(), low.value() };
    }

    // --- エントリポイント ---


    result<cooked_asset> cook_asset( const std::filesystem::path& source, const cook_options& options )
    {
        std::error_code ec;
        if( !std::filesystem::is_regular_file( source, ec ) )
        {
            return make_error( std::format( "元ファイルがありません: {}", path_to_generic_utf8( source ) ) );
        }
        // 種類は拡張子から(ne/asset/source_types.h)
        const std::optional<std::string_view> type = asset::source_type_of( source );
        using cooker = result<cooked_asset> ( * )( const std::filesystem::path&, const cook_options& );
        static constexpr std::pair<std::string_view, cooker> cookers[] = {
            { "model", &detail::cook_model },
            { "sound", &detail::cook_sound },
            { "font", &detail::cook_font },
            { "environment", &detail::cook_environment },
            { "ui", &detail::cook_markup },
            { "strings", &detail::cook_strings },
            { "style", &detail::cook_style_sheet },
            { "scene", &detail::cook_scene },
            { "ddgi", &detail::cook_ddgi },
            { "lightmaps", &detail::cook_lightmaps },
            { "irradiance_volume", &detail::cook_irradiance_volume },
            { "navmesh", &detail::cook_nav_mesh },
            { "render_pipeline", &detail::cook_pipeline },
            { "input", &detail::cook_input_map },
            { "runtime_settings", &detail::cook_runtime_settings },
            { "material", &detail::cook_material },
            { "texture", &detail::cook_texture },
        };
        for( const auto& [ name, cook_fn ] : cookers )
        {
            if( type == name )
            {
                detail::report( options, cook_stage::read, 0.0f );
                auto cooked = cook_fn( source, options );
                if( cooked )
                {
                    detail::report( options, cook_stage::write, 1.0f );
                }
                return cooked;
            }
        }
        return unknown_type( source );
    }

    asset::asset_entry manifest_entry( const cooked_asset& cooked, const std::filesystem::path& output_dir )
    {
        return { .id = cooked.id, .type = cooked.type, .path = output_dir / utf8_to_path( cooked.output_file ), .source = cooked.source };
    }

    std::vector<std::filesystem::path> source_dependencies( const std::filesystem::path& source )
    {
        std::vector<std::filesystem::path> out{ source, asset::meta_path_for( source ) };
        if( asset::source_type_of( source ) == "model" )
        {
            if( auto more = model_dependencies( source ) )
            {
                out.insert( out.end(), more->begin(), more->end() );
            }
        }
        return out;
    }

    cook_summary cook_assets( std::span<const std::filesystem::path> sources, const cook_options& options )
    {
        cook_summary summary;
        std::unordered_map<guid, std::string> seen;
        for( const std::filesystem::path& source : sources )
        {
            auto cooked = cook_asset( source, options );
            if( !cooked )
            {
                log_error( "{}", cooked.error().message );
                ++summary.failed;
                continue;
            }
            if( !record_guids( seen, cooked.value() ) )
            {
                ++summary.failed;
                continue;
            }
            cooked->skipped ? ++summary.skipped : ++summary.cooked;
            std::vector<cooked_asset> subs = std::move( cooked->sub_assets );
            summary.assets.push_back( std::move( cooked ).value() );
            for( cooked_asset& sub : subs )
            {
                summary.assets.push_back( std::move( sub ) );
            }
        }
        write_manifest( summary, options );
        return summary;
    }
}
