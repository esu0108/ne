#include "asset_files.h"

#include "asset_path.h"
#include "stylesheet_index.h"

#include "ne/asset/extensions.h"
#include "ne/asset/meta_file.h"
#include "ne/asset/source_types.h"
#include "ne/core/file.h"
#include "ne/core/utf8.h"
#include "ne/platform/platform.h"
#include "ne/ui/markup.h"

#include <algorithm>
#include <initializer_list>
#include <format>

namespace ne::editor
{
    namespace
    {
        ne::error failure( asset_file_error kind, std::string_view subject )
        {
            return make_error( std::string( subject ), static_cast<i32>( kind ) );
        }

        ne::error io_failure( std::string_view subject, const std::error_code& ec )
        {
            return make_error( ec ? std::format( "{}({})", subject, ec.message() ) : std::string( subject ), static_cast<i32>( asset_file_error::io ) );
        }


        bool taken( const std::filesystem::path& path )
        {
            std::error_code ec;
            return std::filesystem::exists( path, ec ) || std::filesystem::exists( asset::meta_path_for( path ), ec );
        }

        // 属性の値として書く(引用符の中。quote が 0 なら引用符で囲む)
        std::string attribute_text( std::string_view value, char quote )
        {
            std::string out;
            for( const char c : value )
            {
                switch( c )
                {
                case '&': out += "&amp;"; break;
                case '<': out += "&lt;"; break;
                case '>': out += "&gt;"; break;
                case '"': out += quote == '\'' ? "\"" : "&quot;"; break;
                case '\'': out += quote == '\'' ? "&apos;" : "'"; break;
                default: out += c; break;
                }
            }
            return quote == 0 ? "\"" + out + "\"" : out;
        }

        // 元ファイルとメタファイルを動かす(メタファイルが動かせなければ元ファイルを戻す)
        result<void> move_pair( const std::filesystem::path& from, const std::filesystem::path& to, std::string_view source )
        {
            std::error_code ec;
            std::filesystem::rename( from, to, ec );
            if( ec )
            {
                return io_failure( source, ec );
            }
            if( std::filesystem::exists( asset::meta_path_for( from ), ec ) )
            {
                std::filesystem::rename( asset::meta_path_for( from ), asset::meta_path_for( to ), ec );
                if( ec )
                {
                    std::error_code back;
                    std::filesystem::rename( to, from, back );   // GUID が離れないように戻す
                    return io_failure( path_to_utf8( asset::meta_path_for( from ).filename() ), ec );
                }
            }
            return {};
        }

    }

    asset_file_error asset_file_error_of( const ne::error& failure ) noexcept
    {
        return failure.code > 0 && failure.code <= static_cast<i32>( asset_file_error::io ) ? static_cast<asset_file_error>( failure.code ) : asset_file_error::unknown;
    }

    std::optional<std::string> free_file_name( const std::filesystem::path& dir, const std::filesystem::path& name )
    {
        const std::string stem = path_to_utf8( name.stem() );
        const std::string extension = path_to_utf8( name.extension() );
        for( u32 n = 1; n < 1000; ++n )
        {
            std::string candidate = n == 1 ? stem + extension : std::format( "{} ({}){}", stem, n, extension );
            if( !taken( dir / utf8_to_path( candidate ) ) )
            {
                return candidate;
            }
        }
        return std::nullopt;
    }

    asset::texture_format::usage guess_texture_usage( const std::filesystem::path& file )
    {
        // 名前を英数字の語に分ける(box_Normal-2 → box、normal、2)
        std::string name = path_to_utf8( file.stem() );
        std::vector<std::string> words( 1 );
        for( const char c : name )
        {
            const bool alnum = ( c >= '0' && c <= '9' ) || ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' );
            if( alnum )
            {
                words.back() += c >= 'A' && c <= 'Z' ? static_cast<char>( c - 'A' + 'a' ) : c;
            }
            else if( !words.back().empty() )
            {
                words.emplace_back();
            }
        }
        const auto has = [ & ]( std::initializer_list<std::string_view> names ) {
            return std::ranges::any_of( words, [ & ]( const std::string& w ) { return std::ranges::find( names, w ) != names.end(); } );
        };
        using usage = asset::texture_format::usage;
        if( has( { "normal", "normals", "nrm", "n" } ) )
        {
            return usage::normal;
        }
        if( has( { "orm", "roughness", "metallic", "metalness", "metal" } ) )
        {
            return usage::orm;
        }
        if( has( { "emissive", "emission", "emit" } ) )
        {
            return usage::emissive;
        }
        return asset::texture_format::default_usage;
    }

    result<guid> write_baked_source( const std::filesystem::path& file, std::string_view source, std::span<const std::byte> bytes )
    {
        if( auto written = write_file_atomically( file, bytes ); !written )
        {
            return written.error();
        }
        const std::filesystem::path meta_path = asset::meta_path_for( file );
        std::error_code ec;
        if( std::filesystem::exists( meta_path, ec ) )
        {
            auto meta = asset::meta_file::load( meta_path );
            if( !meta )
            {
                return meta.error();
            }
            return meta->id();
        }
        auto entry = write_new_meta( file, source );
        if( !entry )
        {
            return make_error( std::format( "メタファイルを書けません: {}", source ) );
        }
        return entry->id;
    }

    result<asset::asset_entry> write_new_meta( const std::filesystem::path& file, std::string_view source, meta_settings settings )
    {
        const std::optional<std::string_view> type = asset::source_type_of( file );
        if( !type )
        {
            return failure( asset_file_error::unsupported, source );
        }
        asset::meta_file meta;
        meta.set_id( guid::generate() );
        meta.set_type( std::string( *type ) );
        for( const auto& [ key, value ] : settings )
        {
            (void)meta.set_default( key, value );
        }
        if( auto written = write_file_atomically( asset::meta_path_for( file ), meta.serialize() ); !written )
        {
            return failure( asset_file_error::io, source );
        }
        return asset::asset_entry{ .id = meta.id(), .type = meta.type(), .source = std::string( source ) };   // path は変換するまで空
    }

    std::string rewrite_stylesheet_sources( std::string_view text, std::string_view old_markup_name, std::string_view markup_name, const asset_moves& moves )
    {
        if( text.find( "<stylesheet" ) == std::string_view::npos )
        {
            return std::string( text );
        }
        const ui::markup_parse_result parsed = ui::parse_markup( text, markup_name );
        const std::filesystem::path base = utf8_to_path( asset_path::parent( markup_name ) );
        std::string out( text );
        // 後ろから(前の位置がずれない)
        for( auto link = parsed.stylesheet_links.rbegin(); link != parsed.stylesheet_links.rend(); ++link )
        {
            const std::string old_target = ui::resolve_stylesheet( old_markup_name, link->src );
            const std::string new_target = asset_path::after( moves, old_target );
            if( old_markup_name == markup_name && new_target == old_target )
            {
                continue;   // どちらも動いていない
            }
            const std::filesystem::path target = utf8_to_path( new_target );
            const std::string next = path_to_generic_utf8( base.empty() ? target : target.lexically_relative( base ) );
            if( next.empty() || next == link->src )
            {
                continue;
            }
            const bool quoted = link->offset > 0 && ( text[ link->offset - 1 ] == '"' || text[ link->offset - 1 ] == '\'' );
            out.replace( link->offset, link->length, attribute_text( next, quoted ? text[ link->offset - 1 ] : 0 ) );
        }
        return out;
    }

    std::vector<std::string> rewrite_stylesheet_references( const std::filesystem::path& source_root, const asset_moves& moves, stylesheet_index* index )
    {
        // 直すかもしれない .nui(今の名前)
        std::vector<std::string> markups;
        if( index != nullptr )
        {
            index->moved( moves );
            markups = index->referencing( moves );
        }
        else
        {
            std::error_code ec;
            for( const auto& item : std::filesystem::recursive_directory_iterator( source_root, ec ) )
            {
                if( item.is_regular_file() && item.path().extension() == asset::extensions::ui )
                {
                    markups.push_back( path_to_generic_utf8( item.path().lexically_relative( source_root ) ) );
                }
            }
        }
        std::vector<std::string> out;
        for( const std::string& markup : markups )
        {
            const std::filesystem::path path = source_root / utf8_to_path( markup );
            const std::string text = read_text_file( path ).value_or( std::string() );
            const std::string next = rewrite_stylesheet_sources( text, asset_path::before( moves, markup ), markup, moves );
            if( next != text && write_file_atomically( path, next ) )
            {
                out.push_back( markup );
            }
            if( index != nullptr )
            {
                index->update( markup );   // 指す先を新しい名前で覚え直す
            }
        }
        return out;
    }

    result<moved_assets> relocate_asset_file( const std::filesystem::path& source_root, std::string_view source, std::string_view to_source,
                                              stylesheet_index* index )
    {
        if( source_root.empty() )
        {
            return failure( asset_file_error::no_source_root, source );
        }
        if( to_source == source )
        {
            return failure( asset_file_error::same_place, source );
        }
        const std::filesystem::path from = source_root / utf8_to_path( source );
        const std::filesystem::path to = source_root / utf8_to_path( to_source );
        std::error_code ec;
        if( !std::filesystem::exists( from, ec ) )
        {
            return failure( asset_file_error::missing, source );
        }
        if( taken( to ) )
        {
            return failure( asset_file_error::exists, to_source );
        }
        std::filesystem::create_directories( to.parent_path(), ec );
        if( auto moved = move_pair( from, to, source ); !moved )
        {
            return moved.error();
        }
        moved_assets out;
        out.moves.emplace_back( std::string( source ), std::string( to_source ) );
        out.rewritten = rewrite_stylesheet_references( source_root, out.moves, index );
        return out;
    }

    result<moved_assets> relocate_asset_folder( const std::filesystem::path& source_root, std::string_view folder, std::string_view to_folder,
                                                stylesheet_index* index )
    {
        if( source_root.empty() )
        {
            return failure( asset_file_error::no_source_root, folder );
        }
        if( folder.empty() || to_folder.empty() )
        {
            return failure( asset_file_error::root_folder, folder );
        }
        if( to_folder == folder || asset_path::is_inside( to_folder, folder ) )
        {
            return failure( asset_file_error::same_place, folder );   // 自分の中へは動かせない
        }
        const std::filesystem::path from = source_root / utf8_to_path( folder );
        const std::filesystem::path to = source_root / utf8_to_path( to_folder );
        std::error_code ec;
        if( !std::filesystem::is_directory( from, ec ) )
        {
            return failure( asset_file_error::missing, folder );
        }
        if( std::filesystem::exists( to, ec ) )
        {
            return failure( asset_file_error::exists, to_folder );
        }
        // 中の元ファイル(メタファイルを除く)
        moved_assets out;
        for( const auto& item : std::filesystem::recursive_directory_iterator( from, ec ) )
        {
            if( item.is_regular_file() && item.path().extension() != asset::extensions::meta )
            {
                const std::string rest = path_to_generic_utf8( item.path().lexically_relative( from ) );
                out.moves.emplace_back( asset_path::join( folder, rest ), asset_path::join( to_folder, rest ) );
            }
        }
        std::filesystem::create_directories( to.parent_path(), ec );
        std::filesystem::rename( from, to, ec );
        if( ec )
        {
            return io_failure( folder, ec );
        }
        out.rewritten = rewrite_stylesheet_references( source_root, out.moves, index );
        return out;
    }

    result<void> move_asset_paths( const std::filesystem::path& from_root, const std::filesystem::path& to_root, const std::vector<std::string>& paths )
    {
        if( from_root.empty() || to_root.empty() )
        {
            return failure( asset_file_error::no_source_root, paths.empty() ? std::string_view() : std::string_view( paths.front() ) );
        }
        std::error_code ec;
        for( const std::string& path : paths )
        {
            if( !std::filesystem::exists( from_root / utf8_to_path( path ), ec ) )
            {
                return failure( asset_file_error::missing, path );
            }
            if( taken( to_root / utf8_to_path( path ) ) )
            {
                return failure( asset_file_error::exists, path );
            }
        }
        std::vector<std::string> done;
        for( const std::string& path : paths )
        {
            const std::filesystem::path from = from_root / utf8_to_path( path );
            const std::filesystem::path to = to_root / utf8_to_path( path );
            std::filesystem::create_directories( to.parent_path(), ec );
            const bool folder = std::filesystem::is_directory( from, ec );
            result<void> moved = folder ? result<void>() : move_pair( from, to, path );
            if( folder )
            {
                std::filesystem::rename( from, to, ec );
                moved = ec ? result<void>( io_failure( path, ec ) ) : result<void>();
            }
            if( !moved )
            {
                for( const std::string& back : done )   // 動かした分を戻す
                {
                    std::error_code ignored;
                    const std::filesystem::path there = to_root / utf8_to_path( back );
                    const std::filesystem::path here = from_root / utf8_to_path( back );
                    std::filesystem::rename( there, here, ignored );
                    std::filesystem::rename( asset::meta_path_for( there ), asset::meta_path_for( here ), ignored );
                }
                return moved.error();
            }
            done.push_back( path );
        }
        return {};
    }

    result<moved_assets> rename_asset_file( const std::filesystem::path& source_root, std::string_view source, std::string_view new_name )
    {
        if( !asset_path::valid_name( new_name ) )
        {
            return failure( asset_file_error::invalid_name, new_name );
        }
        std::filesystem::path name = utf8_to_path( new_name );
        if( !name.has_extension() )
        {
            name += utf8_to_path( source ).extension();
        }
        return relocate_asset_file( source_root, source, asset_path::join( asset_path::parent( source ), path_to_generic_utf8( name ) ) );
    }

    result<moved_assets> move_asset_file( const std::filesystem::path& source_root, std::string_view source, std::string_view folder )
    {
        return relocate_asset_file( source_root, source, asset_path::join( folder, asset_path::name( source ) ) );
    }

    result<std::string> create_asset_folder( const std::filesystem::path& source_root, std::string_view parent )
    {
        if( source_root.empty() )
        {
            return failure( asset_file_error::no_source_root, parent );
        }
        for( u32 n = 1; n < 1000; ++n )
        {
            const std::string folder = asset_path::join( parent, n == 1 ? std::string( "new_folder" ) : std::format( "new_folder_{}", n ) );
            const std::filesystem::path path = source_root / utf8_to_path( folder );
            std::error_code ec;
            if( std::filesystem::exists( path, ec ) )
            {
                continue;
            }
            if( !std::filesystem::create_directories( path, ec ) || ec )
            {
                return io_failure( folder, ec );
            }
            return folder;
        }
        return failure( asset_file_error::exists, asset_path::join( parent, "new_folder" ) );
    }

    result<moved_assets> rename_asset_folder( const std::filesystem::path& source_root, std::string_view folder, std::string_view new_name )
    {
        if( folder.empty() )
        {
            return failure( asset_file_error::root_folder, folder );
        }
        if( !asset_path::valid_name( new_name ) )
        {
            return failure( asset_file_error::invalid_name, new_name );
        }
        return relocate_asset_folder( source_root, folder, asset_path::join( asset_path::parent( folder ), new_name ) );
    }
}
