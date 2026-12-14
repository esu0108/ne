#include "ne/asset/extensions.h"
#include "ne/core/file.h"
#include "ne/project/project.h"

#include "ne/core/ascii.h"
#include "ne/core/guid.h"
#include "ne/core/key_value.h"
#include "ne/core/language_catalog.h"
#include "ne/core/utf8.h"
#include "ne/project/icon.h"

#include <algorithm>
#include <cctype>
#include <format>
#include <fstream>
#include <optional>

namespace ne::project
{
    namespace
    {
        // 雛形の {{text:<キー>}} に入れる言葉(言語ごと。messages::languages の順: 英語、日本語)
        struct template_word
        {
            std::string_view key;
            messages::localized texts;
        };
        constexpr template_word template_words[] = {
            { "box", { "Box", "箱" } },          // シーンの回る箱(ゲームのコードも名前で探す)
            { "floor", { "Floor", "床" } },
            { "sun", { "Sun", "太陽" } },
            { "camera", { "Camera", "カメラ" } },   // シーンのカメラ(ゲームのコードも名前で探す)
        };

        // FetchContent_Declare の 1 行
        std::string engine_declaration( const engine_source& engine )
        {
            if( const engine_git* git = std::get_if<engine_git>( &engine ) )
            {
                return std::format( "FetchContent_Declare( ne GIT_REPOSITORY {} GIT_TAG {} GIT_SHALLOW TRUE )", git->repository, git->tag );
            }
            return std::format( "FetchContent_Declare( ne SOURCE_DIR \"{}\" )", path_to_generic_utf8( std::get<engine_folder>( engine ).folder ) );
        }

        // 雛形の UI の文字の表(assets/strings/<言語>.ntxt)なら、その言語
        constexpr std::string_view strings_folder = "assets/strings/";
        std::optional<std::string> strings_language( std::string_view path )
        {
            if( !path.starts_with( strings_folder ) || !path.ends_with( asset::extensions::strings ) )
            {
                return std::nullopt;
            }
            return std::string( path.substr( strings_folder.size(), path.size() - strings_folder.size() - 5 ) );
        }

        // コピーするフォントとライセンス(languages の字を出すのに要るもの)。足りなければエラー
        result<std::vector<std::filesystem::path>> font_files( std::span<const std::string> languages, const std::filesystem::path& fonts,
                                                               const messages& texts )
        {
            std::vector<std::filesystem::path> files;
            for( const catalog_font* font : fonts_for_languages( languages ) )
            {
                for( const std::filesystem::path& file : { fonts / utf8_to_path( font->file ), fonts / utf8_to_path( license_file_name( *font ) ) } )
                {
                    std::error_code ec;
                    if( !std::filesystem::is_regular_file( file, ec ) )
                    {
                        return make_error( texts.format( message_id::font_missing, path_to_utf8( file ) ) );
                    }
                    files.push_back( file );
                }
            }
            return files;
        }

        // ", " でつなぐ(quoted なら "ja", "en" のように引用符を付ける)
        std::string join( std::span<const std::string> items, bool quoted )
        {
            std::string out;
            for( const std::string& item : items )
            {
                out += out.empty() ? "" : ", ";
                out += quoted ? std::format( "\"{}\"", item ) : item;
            }
            return out;
        }

        void replace_all( std::string& text, std::string_view from, std::string_view to )
        {
            for( std::size_t at = text.find( from ); at != std::string::npos; at = text.find( from, at + to.size() ) )
            {
                text.replace( at, from.size(), to );
            }
        }


        // "a, b, c" → { a, b, c }(空の項目は飛ばす)
        std::vector<std::string> split_list( std::string_view value )
        {
            std::vector<std::string> out;
            for( std::size_t begin = 0; begin <= value.size(); )
            {
                const std::size_t comma = std::min( value.find( ',', begin ), value.size() );
                if( const std::string_view item = ascii::trim( value.substr( begin, comma - begin ) ); !item.empty() )
                {
                    out.emplace_back( item );
                }
                begin = comma + 1;
            }
            return out;
        }

        // token のある行を、items の 1 つごとに 1 行(行の頭の字下げと改行はその行のもの)に置き換える。items が空なら行ごと消す
        template <class T, class F>
        void replace_lines( std::string& text, std::string_view token, std::span<const T* const> items, F make )
        {
            for( std::size_t at = text.find( token ); at != std::string::npos; at = text.find( token, at ) )
            {
                const std::size_t begin = text.rfind( '\n', at ) == std::string::npos ? 0 : text.rfind( '\n', at ) + 1;
                const std::size_t newline = text.find( '\n', at );
                const std::size_t end = newline == std::string::npos ? text.size() : newline + 1;
                const std::string indent = text.substr( begin, at - begin );
                const bool crlf = newline != std::string::npos && newline > 0 && text[ newline - 1 ] == '\r';
                const std::string_view eol = newline == std::string::npos ? "" : crlf ? "\r\n" : "\n";
                std::string lines;
                for( const T* item : items )
                {
                    lines += indent + make( *item );
                    lines += eol;
                }
                text.replace( begin, end - begin, lines );
                at = begin + lines.size();
            }
        }
    }

    bool valid_name( std::string_view name ) noexcept
    {
        if( name.empty() || name.size() > 64 || !std::isalpha( static_cast<unsigned char>( name.front() ) ) )
        {
            return false;
        }
        return std::ranges::all_of( name, []( char c ) {
            const unsigned char u = static_cast<unsigned char>( c );
            return u < 0x80 && ( std::isalnum( u ) || c == '_' || c == '-' );
        } );
    }

    std::span<const module_option> module_options() noexcept
    {
        static constexpr module_option options[] = {
            { .id = "animation",
              .header = "ne/app/animation_module.h",
              .type = "ne::app::animation_module",
              .library = "ne::anim",
              .comment = "アニメーション(スキン・ブレンドシェイプの変形、animator)",
              .requires_module = {} },
            { .id = "physics",
              .header = "ne/app/physics_module.h",
              .type = "ne::app::physics_module",
              .library = "ne::physics",
              .comment = "物理(collider・rigid_body。エディタではプレイしている間だけ進む)",
              .requires_module = {} },
            { .id = "nav",
              .header = "ne/app/nav_module.h",
              .type = "ne::app::nav_module",
              .library = "ne::nav",
              .comment = "NavMesh(エディタで焼く。nav::baked_nav_mesh() で使う)",
              .requires_module = "physics" },   // 焼く入力は静的なコライダー
            { .id = "audio",
              .header = "ne/app/audio_module.h",
              .type = "ne::app::audio_module",
              .library = "ne::audio",
              .comment = "音(audio_source・audio_listener・music_source。出力のデバイスが無ければ鳴らさずに動く)",
              .requires_module = {} },
        };
        return options;
    }

    const module_option* find_module_option( std::string_view id ) noexcept
    {
        const auto found = std::ranges::find( module_options(), id, &module_option::id );
        return found != module_options().end() ? &*found : nullptr;
    }

    result<std::vector<std::string>> normalize_modules( std::span<const std::string> modules, const messages& texts )
    {
        std::vector<bool> chosen( module_options().size(), false );
        for( const std::string& id : modules )
        {
            const module_option* option = find_module_option( id );
            if( option == nullptr )
            {
                std::string known;
                for( const module_option& o : module_options() )
                {
                    known += known.empty() ? std::string_view() : texts.text( message_id::list_separator );
                    known += o.id;
                }
                return make_error( texts.format( message_id::unknown_module, id, known ) );
            }
            for( const module_option* m = option; m != nullptr; m = m->requires_module.empty() ? nullptr : find_module_option( m->requires_module ) )
            {
                chosen[ static_cast<std::size_t>( m - module_options().data() ) ] = true;
            }
        }
        std::vector<std::string> out;
        for( std::size_t i = 0; i < chosen.size(); ++i )
        {
            if( chosen[ i ] )
            {
                out.emplace_back( module_options()[ i ].id );
            }
        }
        return out;
    }

    std::string_view template_guids::get( std::string_view key )
    {
        auto found = m_values.find( key );
        if( found == m_values.end() )
        {
            found = m_values.emplace( std::string( key ), guid::generate().to_string() ).first;
        }
        return found->second;
    }

    std::string render_template( std::string_view text, const project_desc& desc, std::string_view engine_version, template_guids& guids,
                                 const messages& texts )
    {
        std::string out( text );
        constexpr std::string_view guid_open = "{{guid:";
        for( std::size_t at = out.find( guid_open ); at != std::string::npos; at = out.find( guid_open, at + 1 ) )
        {
            const std::size_t close = out.find( "}}", at + guid_open.size() );
            const std::string_view key = close == std::string::npos ? std::string_view{}
                                                                    : std::string_view( out ).substr( at + guid_open.size(), close - at - guid_open.size() );
            if( !key.empty() && key.find_first_of( "{}\r\n" ) == std::string_view::npos )
            {
                const std::string value( guids.get( key ) );
                out.replace( at, close + 2 - at, value );
            }
        }
        replace_all( out, "{{name}}", desc.name );
        // 雛形の言葉(作るときの言語。同じキーはどのファイルでも同じ値: シーンのエンティティの名前とゲームのコードが探す名前)
        for( const template_word& word : template_words )
        {
            replace_all( out, std::format( "{{{{text:{}}}}}", word.key ), texts.choose( word.texts ) );
        }
        replace_all( out, "{{engine_version}}", engine_version );
        replace_all( out, "{{engine}}", engine_declaration( desc.engine ) );
        replace_all( out, "{{languages}}", join( desc.languages, false ) );
        replace_all( out, "{{language_strings}}", join( desc.languages, true ) );
        // 追加モジュール: {{modules}} は id の並び。ほかは選んだものの分だけ行にする(無ければ行ごと消す)
        std::vector<const module_option*> chosen;
        for( const std::string& id : desc.modules )
        {
            if( const module_option* option = find_module_option( id ) )
            {
                chosen.push_back( option );
            }
        }
        replace_all( out, "{{modules}}", join( desc.modules, false ) );
        const std::span<const module_option* const> rows( chosen );
        replace_lines( out, "{{module_includes}}", rows, []( const module_option& m ) { return std::format( "#include \"{}\"", m.header ); } );
        replace_lines( out, "{{module_list}}", rows,
                       []( const module_option& m ) { return std::format( "desc.modules.push_back( &{}::type );   // {}", m.type, m.comment ); } );
        std::string libraries;
        for( const module_option* m : chosen )
        {
            libraries += std::format( " {}", m->library );
        }
        replace_all( out, "{{module_libraries}}", libraries );
        return out;
    }

    result<std::vector<std::string>> normalize_languages( std::span<const std::string> languages, const messages& texts )
    {
        std::vector<std::string> out;
        for( const std::string& tag : languages )
        {
            const catalog_language* language = find_catalog_language( tag );
            if( !language )
            {
                std::string known;
                for( const catalog_language& l : catalog_languages() )
                {
                    known += known.empty() ? std::string_view() : texts.text( message_id::list_separator );
                    known += l.tag;
                }
                return make_error( texts.format( message_id::unknown_language, tag, known ) );
            }
            if( std::ranges::find( out, language->tag ) == out.end() )
            {
                out.emplace_back( language->tag );
            }
        }
        if( out.empty() )
        {
            return make_error( texts.format( message_id::no_language ) );
        }
        return out;
    }

    result<void> create( const std::filesystem::path& folder, const project_desc& desc, std::string_view engine_version,
                         const std::filesystem::path& fonts, const messages& texts )
    {
        if( !valid_name( desc.name ) )
        {
            return make_error( texts.format( message_id::invalid_name, desc.name ) );
        }
        auto languages = normalize_languages( desc.languages, texts );
        if( !languages )
        {
            return languages.error();
        }
        auto modules = normalize_modules( desc.modules, texts );
        if( !modules )
        {
            return modules.error();
        }
        project_desc normalized = desc;
        normalized.languages = std::move( languages ).value();
        normalized.modules = std::move( modules ).value();
        auto font_copies = font_files( normalized.languages, fonts, texts );   // 書く前に、足りないフォントが無いか確認する
        if( !font_copies )
        {
            return font_copies.error();
        }
        // アイコン: 選んだ画像から作るか、既定のもの(書く前に、読めるか確認する)
        std::vector<std::byte> icon( default_icon().begin(), default_icon().end() );
        if( !desc.icon.empty() )
        {
            auto pixels = load_image( desc.icon, 0, texts );
            if( !pixels )
            {
                return pixels.error();
            }
            auto encoded = encode_icon( pixels.value(), texts );
            if( !encoded )
            {
                return encoded.error();
            }
            icon = std::move( encoded ).value();
        }
        std::error_code ec;
        if( std::filesystem::exists( folder, ec ) )
        {
            if( !std::filesystem::is_directory( folder, ec ) )
            {
                return make_error( texts.format( message_id::not_folder, path_to_utf8( folder ) ) );
            }
            if( !std::filesystem::is_empty( folder, ec ) )
            {
                return make_error( texts.format( message_id::folder_not_empty, path_to_utf8( folder ) ) );
            }
        }
        template_guids guids;
        for( const template_file& file : templates() )
        {
            // UI の文字の表(assets/strings/<言語>.ntxt)は対応する言語のものだけ(無い言語は後で英語から作る)
            if( const std::optional<std::string> language = strings_language( file.path );
                language && std::ranges::find( normalized.languages, *language ) == normalized.languages.end() )
            {
                continue;
            }
            const std::filesystem::path path = folder / utf8_to_path( file.path );
            std::filesystem::create_directories( path.parent_path(), ec );
            if( ec )
            {
                return make_error( texts.format( message_id::folder_create_failed, path_to_utf8( path.parent_path() ), ec.message() ) );
            }
            const std::string text = render_template( file.data, normalized, engine_version, guids, texts );
            std::ofstream out( path, std::ios::binary );
            out.write( text.data(), static_cast<std::streamsize>( text.size() ) );
            if( !out )
            {
                return make_error( texts.format( message_id::file_write_failed, path_to_utf8( path ) ) );
            }
        }
        // 雛形に表の無い言語: 英語の表をコピーする(訳すまでは英語で出る)
        const auto english = std::ranges::find_if( templates(), []( const template_file& f ) { return strings_language( f.path ) == "en"; } );
        for( const std::string& language : normalized.languages )
        {
            const bool has = std::ranges::any_of( templates(), [ & ]( const template_file& f ) { return strings_language( f.path ) == language; } );
            if( has || english == templates().end() )
            {
                continue;
            }
            const std::filesystem::path path = folder / utf8_to_path( std::format( "{}{}.ntxt", strings_folder, language ) );
            std::filesystem::create_directories( path.parent_path(), ec );
            std::string text = std::format( "# {}: 英語の表をコピーしたもの。右側を訳す\n", language );
            text += render_template( english->data, normalized, engine_version, guids, texts );
            std::ofstream out( path, std::ios::binary );
            out.write( text.data(), static_cast<std::streamsize>( text.size() ) );
            if( !out )
            {
                return make_error( texts.format( message_id::file_write_failed, path_to_utf8( path ) ) );
            }
        }
        const std::filesystem::path icon_path = folder / utf8_to_path( icon_file );
        std::filesystem::create_directories( icon_path.parent_path(), ec );
        {
            std::ofstream out( icon_path, std::ios::binary );
            out.write( reinterpret_cast<const char*>( icon.data() ), static_cast<std::streamsize>( icon.size() ) );
            if( !out )
            {
                return make_error( texts.format( message_id::file_write_failed, path_to_utf8( icon_path ) ) );
            }
        }
        const std::filesystem::path font_folder = folder / "assets" / "fonts";
        std::filesystem::create_directories( font_folder, ec );
        for( const std::filesystem::path& source : font_copies.value() )
        {
            if( !std::filesystem::copy_file( source, font_folder / source.filename(), ec ) )
            {
                return make_error( texts.format( message_id::font_copy_failed, path_to_utf8( source ), ec.message() ) );
            }
        }
        return {};
    }

    result<project_info> open( const std::filesystem::path& folder, const messages& texts )
    {
        const std::filesystem::path path = folder / project_file_name;
        const result<std::string> text = read_text_file( path );
        if( !text )
        {
            return make_error( texts.format( message_id::not_project, project_file_name, path_to_utf8( folder ) ) );
        }
        project_info info{ .folder = folder };
        for( const key_value::line& l : key_value::lines( *text ) )
        {
            const std::string_view key = l.key;
            const std::string_view value = l.value;
            if( key == "name" )
            {
                info.name = std::string( value );
            }
            else if( key == "engine_version" )
            {
                info.engine_version = std::string( value );
            }
            else if( key == "languages" )
            {
                info.languages = split_list( value );
            }
            else if( key == "modules" )
            {
                info.modules = split_list( value );
            }
        }
        std::error_code ec;
        if( const std::filesystem::path icon = folder / utf8_to_path( icon_file ); std::filesystem::is_regular_file( icon, ec ) )
        {
            info.icon = icon;
        }
        if( !valid_name( info.name ) )
        {
            return make_error( texts.format( message_id::invalid_project_name, path_to_utf8( path ), info.name ) );
        }
        return info;
    }
}
