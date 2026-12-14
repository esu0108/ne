#include "new_asset.h"

#include "ne/app/standard_pipeline.h"
#include "ne/asset/extensions.h"
#include "ne/asset/material_file.h"
#include "ne/core/file.h"
#include "ne/core/utf8.h"

#include "asset_files.h"   // asset_file_error, write_new_meta

#include <array>
#include <format>
#include <utility>

namespace ne::editor
{
    namespace
    {
        constexpr std::array<new_asset_kind, 5> kinds = { {
            { "ui", "assets.new_ui" },
            { "style", "assets.new_style" },
            { "input", "assets.new_input" },
            { "pipeline", "assets.new_pipeline" },
            { "material", "assets.new_material" },
        } };

        // 作るファイル(種類は拡張子から: ne/asset/source_types.h)
        struct planned_file
        {
            std::string extension;
            std::string text;
        };

        std::vector<planned_file> plan( std::string_view kind, std::string_view name )
        {
            if( kind == "ui" )
            {
                return { { std::string( asset::extensions::ui ),
                           std::format( "<!-- {0} の要素の木(見た目は {0}.nss)。C++ は app::ui_screen で読む -->\n\n"
                                        "<stylesheet src=\"{0}.nss\"/>\n\n"
                                        "<panel id=\"root\" class=\"root\">\n"
                                        "  <text id=\"title\" class=\"title\">{0}</text>\n"
                                        "</panel>\n",
                                        name ) },
                         { std::string( asset::extensions::style ),
                           std::format( "/* {} の見た目 */\n\n"
                                        ".root {{ position: absolute; left: 24px; top: 24px; flex-direction: column; padding: 12px 16px; gap: 6px; "
                                        "background: #141824e6; border-radius: 10px; }}\n"
                                        ".title {{ font-size: 18px; color: #ffffffee; white-space: nowrap; }}\n",
                                        name ) } };
            }
            if( kind == "style" )
            {
                return { { std::string( asset::extensions::style ), std::format( "/* {} の見た目。.nui から <stylesheet src=\"…\"/> で使う */\n\n.example {{ }}\n", name ) } };
            }
            if( kind == "input" )
            {
                return { { std::string( asset::extensions::input ),
                           std::format( "# {} の入力の割り当て。1 行に 1 つ: <アクション> <入力> [<修飾> ...](ne/platform/input_map.h)\n\n"
                                        "confirm   key.enter\n"
                                        "confirm   pad.a\n",
                                        name ) } };
            }
            if( kind == "pipeline" )
            {
                return { { std::string( asset::extensions::render_pipeline ), std::string( app::standard_pipeline ) } };
            }
            if( kind == "material" )
            {
                return { { std::string( asset::extensions::material ), asset::serialize_material( asset::default_material() ) } };
            }
            return {};
        }

        bool file_exists( const std::filesystem::path& path )
        {
            std::error_code ec;
            return std::filesystem::exists( path, ec );
        }
    }

    std::span<const new_asset_kind> new_asset_kinds() noexcept { return kinds; }

    result<std::vector<asset::asset_entry>> create_new_asset( const std::filesystem::path& source_root, std::string_view folder,
                                                              const new_asset_kind& kind )
    {
        if( source_root.empty() )
        {
            return make_error( std::string( folder ), static_cast<i32>( asset_file_error::no_source_root ) );
        }
        const std::filesystem::path dir = folder.empty() ? source_root : source_root / utf8_to_path( folder );
        // 空いている名前(作るファイルが全部無いもの)
        std::string name;
        for( u32 n = 1; name.empty() && n < 1000; ++n )
        {
            const std::string candidate = n == 1 ? std::format( "new_{}", kind.id ) : std::format( "new_{}_{}", kind.id, n );
            bool available = true;
            for( const planned_file& f : plan( kind.id, candidate ) )
            {
                available = available && !file_exists( dir / utf8_to_path( candidate + f.extension ) );
            }
            if( available )
            {
                name = candidate;
            }
        }
        const std::vector<planned_file> files = plan( kind.id, name );
        if( name.empty() || files.empty() )
        {
            return make_error( folder.empty() ? std::format( "new_{}", kind.id ) : std::format( "{}/new_{}", folder, kind.id ), static_cast<i32>( asset_file_error::exists ) );
        }
        std::vector<asset::asset_entry> out;
        for( const planned_file& f : files )
        {
            const std::filesystem::path path = dir / utf8_to_path( name + f.extension );
            const std::string source = folder.empty() ? name + f.extension : std::string( folder ) + "/" + name + f.extension;
            if( auto written = write_file_atomically( path, f.text ); !written )
            {
                return make_error( source, static_cast<i32>( asset_file_error::io ) );   // テキストはエディタが作る
            }
            auto entry = write_new_meta( path, source );   // 作る拡張子は全部表にある(テストが確認する)
            if( !entry )
            {
                return entry.error();
            }
            out.push_back( std::move( entry ).value() );
        }
        return out;
    }
}
