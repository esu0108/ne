#include "bench_fonts.h"

#include "support/read_file.h"

#include "ne/ui/font.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <utility>

namespace ne::bench
{
    const ui::font_library& bench_fonts()
    {
        static const std::optional<ui::font> noto = [] {
            auto loaded = ui::font::from_font_file( test::read_file( std::filesystem::path( NE_TEST_ASSETS ) / "fonts/NotoSansJP.ttf" ) );
            if( !loaded )
            {
                std::fprintf( stderr, "フォントを読めません: %s\n", loaded.error().message.c_str() );
                std::exit( 2 );
            }
            return std::optional<ui::font>( std::move( loaded ).value() );
        }();
        static ui::font_library fonts;   // non_copyable なので、作ってから足す
        static const bool added = [] {
            fonts.add( "body", *noto );
            fonts.set_language( "ja" );
            return true;
        }();
        (void)added;
        return fonts;
    }
}
