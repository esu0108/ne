// 文字: フォントの読み込み、並べ方(シェーピング、フォールバック、折り返し、禁則、揃え)、字の輪郭のデータ、draw_list の字。

#include "ne/asset/font_format.h"
#include "support/read_file.h"
#include "ne/ui/draw_list.h"
#include "ne/ui/font.h"
#include "ne/ui/text.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <string>
#include <vector>

using namespace ne;
using namespace ne::ui;

namespace
{
    using ne::test::read_file;

    // テストで共有するフォント(読み込みが重いので1回だけ)
    const font& japanese()
    {
        static const font f = [] {
            auto r = font::from_font_file( read_file( std::filesystem::path( NE_TEST_ASSETS ) / "fonts/NotoSansJP.ttf" ), { .weight = 400.0f } );
            REQUIRE_MESSAGE( r.has_value(), "tests/assets のフォントを読めません" );
            return std::move( r ).value();
        }();
        return f;
    }

    // a, b, c の字だけを持つ小さなフォント(フォールバックのテスト)
    const font& abc()
    {
        static const font f = [] {
            auto r = font::from_font_file( read_file( std::filesystem::path( NE_TEST_HARFBUZZ_FONTS ) / "Inconsolata-Regular.abc.ttf" ) );
            REQUIRE_MESSAGE( r.has_value(), "テスト用のフォントを読めません" );
            return std::move( r ).value();
        }();
        return f;
    }

    std::vector<u32> glyphs_per_line( const text_layout& layout )
    {
        std::vector<u32> counts;
        for( const text_line& line : layout.lines() )
        {
            counts.push_back( line.glyph_count );
        }
        return counts;
    }
}

TEST_CASE( "フォント: 元のファイルと .nfont の両方から読め、高さの情報と字の有無を返す" )
{
    const font& f = japanese();
    CHECK( f.metrics().units_per_em == 1000 );
    CHECK( f.metrics().ascender > 0.0f );
    CHECK( f.metrics().descender < 0.0f );
    CHECK( f.glyph_count() > 10000 );
    CHECK( f.has_glyph( U'あ' ) );
    CHECK( f.has_glyph( U'A' ) );
    CHECK( f.id().valid() );

    CHECK( abc().has_glyph( U'a' ) );
    CHECK_FALSE( abc().has_glyph( U'z' ) );
    CHECK_FALSE( abc().has_glyph( U'あ' ) );

    // .nfont(ne_cook と同じ並び)
    const std::vector<std::byte> source = read_file( std::filesystem::path( NE_TEST_HARFBUZZ_FONTS ) / "Inconsolata-Regular.abc.ttf" );
    const guid id = guid::generate();
    const asset::font_format::font_info info{ .face_index = 0, .weight = 0.0f, .reserved = {} };
    asset::chunk_file::writer writer;   // add() に渡すデータは finish() まで生きている必要がある
    writer.add_value( asset::font_format::chunk_info, info );
    writer.add( asset::font_format::chunk_data, source );
    auto loaded = font::load( writer.finish( asset::font_format::magic, asset::font_format::version, id ), id );
    REQUIRE( loaded.has_value() );
    CHECK( loaded->id() == id );
    CHECK( loaded->has_glyph( U'b' ) );

    CHECK_FALSE( font::from_font_file( std::vector<std::byte>( 64 ) ).has_value() );   // フォントではない
}

TEST_CASE( "並べ方: 1行の字の位置と大きさ。同じ字の輪郭のデータは1回だけ作る" )
{
    text_system text;
    const font* fonts[] = { &japanese() };
    const text_layout layout = text.layout( "Hello", fonts, { .size = 20.0f } );

    REQUIRE( layout.lines().size() == 1 );
    REQUIRE( layout.glyphs().size() == 5 );
    CHECK( layout.atlas() == &text.atlas() );
    CHECK( layout.size().y == doctest::Approx( 26.0f ) );   // 20 × 1.3
    CHECK( layout.size().x > 40.0f );
    CHECK( layout.size().x < 80.0f );
    for( std::size_t i = 1; i < layout.glyphs().size(); ++i )
    {
        CHECK( layout.glyphs()[ i ].bounds.min.x > layout.glyphs()[ i - 1 ].bounds.min.x );
        CHECK( layout.glyphs()[ i ].cluster == i );
    }
    // 'H' の上端はベースラインより上、下端はベースライン付近
    const text_glyph& h = layout.glyphs()[ 0 ];
    CHECK( h.bounds.min.y < layout.lines()[ 0 ].baseline );
    CHECK( h.bounds.max.y == doctest::Approx( layout.lines()[ 0 ].baseline ).epsilon( 0.05 ) );
    CHECK( h.em.y > h.em.w );   // y は上が正
    CHECK( static_cast<u64>( h.data ) * glyph_atlas::texel_size < text.atlas().size() );

    // 'l' は2回出るが、輪郭のデータは4字分(H, e, l, o)
    CHECK( text.statistics().cached_glyphs == 4 );
    const u64 size = text.atlas().size();
    const text_layout again = text.layout( "Hello Hello", fonts, { .size = 40.0f } );
    CHECK( again.glyphs().size() == 10 );   // 空白は字の形が無いので数えない
    CHECK( text.atlas().size() == size );    // 大きさが変わっても輪郭のデータは同じ
    CHECK( again.glyphs()[ 0 ].data == layout.glyphs()[ 0 ].data );
}

TEST_CASE( "折り返し: 日本語は字の間で、英語は空白で折り返す。'\\n' で改行する" )
{
    text_system text;
    const font* fonts[] = { &japanese() };

    // 全角の字は 1 em。幅 3.5 em なら 3 字ずつ
    const text_layout ja = text.layout( "あいうえおかきくけこ", fonts, { .size = 10.0f, .max_width = 35.0f } );
    CHECK( glyphs_per_line( ja ) == std::vector<u32>{ 3, 3, 3, 1 } );
    CHECK( ja.size().y == doctest::Approx( 4 * 13.0f ) );
    CHECK( ja.lines()[ 1 ].baseline - ja.lines()[ 0 ].baseline == doctest::Approx( 13.0f ) );
    CHECK( ja.glyphs()[ 3 ].bounds.min.x < 5.0f );   // 2 行目の先頭は左端

    // 英語は単語の途中で切らない
    const text_layout en = text.layout( "hello world again", fonts, { .size = 10.0f, .max_width = 40.0f } );
    REQUIRE( en.lines().size() == 3 );
    CHECK( en.lines()[ 1 ].first_byte == 6 );    // "world"
    CHECK( en.lines()[ 2 ].first_byte == 12 );   // "again"
    CHECK( en.lines()[ 0 ].width < 40.0f );      // 行末の空白は幅に数えない

    // 1単語が幅より長ければ、字の途中で切る
    const text_layout long_word = text.layout( "abcdefghijklmnop", fonts, { .size = 10.0f, .max_width = 30.0f } );
    CHECK( long_word.lines().size() > 2 );

    // 改行。末尾の改行は空の行になる
    const text_layout lines = text.layout( "一\n\n二\n", fonts, { .size = 10.0f } );
    CHECK( glyphs_per_line( lines ) == std::vector<u32>{ 1, 0, 1, 0 } );
    CHECK( lines.lines()[ 2 ].first_byte == 5 );   // "一"(3 バイト)+ '\n' × 2
}

namespace
{
    // 2 つの並べた結果が同じ(字・行・キャレットの位置)
    void check_same_layout( const text_layout& a, const text_layout& b )
    {
        REQUIRE( a.glyphs().size() == b.glyphs().size() );
        for( std::size_t i = 0; i < a.glyphs().size(); ++i )
        {
            CHECK( a.glyphs()[ i ].bounds == b.glyphs()[ i ].bounds );
            CHECK( a.glyphs()[ i ].data == b.glyphs()[ i ].data );
            CHECK( a.glyphs()[ i ].style == b.glyphs()[ i ].style );
        }
        CHECK( glyphs_per_line( a ) == glyphs_per_line( b ) );
        CHECK( a.stops().size() == b.stops().size() );
        CHECK( a.size() == b.size() );
        CHECK( a.min_content_width() == b.min_content_width() );
    }
}

TEST_CASE( "シェーピングの使い回し: 幅と揃えだけ変えればシェーピングせず、文字・フォント・大きさ・太さ・範囲が変われば並べ直す" )
{
    text_system text;
    const font* fonts[] = { &japanese() };
    const font* fallback[] = { &abc(), &japanese() };
    const std::string s = "レンダーグラフは依存を求める。The quick brown fox\n二段落目";
    shaped_text shaping;
    text_layout out;
    const auto shapings = [ & ] { return text.statistics().shapings; };

    text.layout( out, shaping, s, fonts, { .size = 14.0f, .max_width = 120.0f } );
    CHECK( shapings() == 1 );
    // 幅・揃え・行の高さ・距離の表は使い回す。結果は使い回さないときと同じ
    for( const text_options options : { text_options{ .size = 14.0f, .max_width = 60.0f },
                                        text_options{ .size = 14.0f, .max_width = 200.0f, .align = text_align::center },
                                        text_options{ .size = 14.0f, .line_height = 2.0f, .max_width = 90.0f, .distance_field = true } } )
    {
        const u64 before = shapings();
        text.layout( out, shaping, s, fonts, options );
        CHECK( shapings() == before );
        check_same_layout( out, text.layout( s, fonts, options ) );   // 同じ text_system(字のデータの位置が同じ)
    }

    // シェーピングに効く条件が変われば、それぞれ並べ直す(結果も使い回さないときと同じ)
    const text_span bold[] = { { .first = 0, .end = 9, .weight = 700.0f, .style = 1 } };
    const text_span bold_longer[] = { { .first = 0, .end = 12, .weight = 700.0f, .style = 1 } };
    const text_span abc_span_fonts[] = { { .first = 0, .end = 9, .style = 1, .fonts = fallback } };
    struct change
    {
        std::string text;
        std::span<const font* const> fonts;
        text_options options;
    };
    const change changes[] = {
        { s + "!", fonts, { .size = 14.0f, .max_width = 60.0f } },                       // 文字
        { s + "!", fallback, { .size = 14.0f, .max_width = 60.0f } },                    // フォント
        { s + "!", fallback, { .size = 18.0f, .max_width = 60.0f } },                    // 大きさ
        { s + "!", fallback, { .size = 18.0f, .max_width = 60.0f, .weight = 700.0f } },  // 太さ
        { s + "!", fallback, { .size = 18.0f, .max_width = 60.0f, .weight = 700.0f, .spans = bold } },          // 範囲
        { s + "!", fallback, { .size = 18.0f, .max_width = 60.0f, .weight = 700.0f, .spans = bold_longer } },   // 範囲の位置
        { s + "!", fallback, { .size = 18.0f, .max_width = 60.0f, .weight = 700.0f, .spans = abc_span_fonts } },   // 範囲のフォント
    };
    for( const change& c : changes )
    {
        const u64 before = shapings();
        text.layout( out, shaping, c.text, c.fonts, c.options );
        CHECK( shapings() == before + 1 );
        check_same_layout( out, text.layout( c.text, c.fonts, c.options ) );
    }

    // clear() の後はシェーピングし直す
    const u64 before = shapings();
    shaping.clear();
    text.layout( out, shaping, changes[ 6 ].text, changes[ 6 ].fonts, changes[ 6 ].options );
    CHECK( shapings() == before + 1 );
}

TEST_CASE( "禁則: 句読点・閉じ括弧・小さい仮名は行頭に来ず、開き括弧は行末に来ない" )
{
    text_system text;
    const font* fonts[] = { &japanese() };
    const text_options narrow{ .size = 10.0f, .max_width = 30.0f };   // 3 字

    // 「。」が4字目に来るので、「う」ごと次の行へ送る
    CHECK( glyphs_per_line( text.layout( "あいう。えお", fonts, narrow ) ) == std::vector<u32>{ 2, 3, 1 } );
    // 「っ」も行頭に来ない
    CHECK( glyphs_per_line( text.layout( "あいうっえお", fonts, narrow ) ) == std::vector<u32>{ 2, 3, 1 } );
    // 「「」は行末に来ない(「あい「」→「あい」+「「う」)。「」」も行頭に来ないので「え」ごと送る
    CHECK( glyphs_per_line( text.layout( "あい「うえ」", fonts, narrow ) ) == std::vector<u32>{ 2, 2, 2 } );
}

TEST_CASE( "フォールバック: 字を持つ最初のフォントで並べ、どれにも無ければ先頭のフォントで描く" )
{
    text_system text;
    const font* fonts[] = { &abc(), &japanese() };
    const text_layout layout = text.layout( "abcあz", fonts, { .size = 16.0f } );
    REQUIRE( layout.glyphs().size() == 5 );
    CHECK( layout.glyphs()[ 0 ].font == 0 );
    CHECK( layout.glyphs()[ 2 ].font == 0 );
    CHECK( layout.glyphs()[ 3 ].font == 1 );   // あ
    CHECK( layout.glyphs()[ 4 ].font == 1 );   // z は Noto Sans JP にある

    const font* only_abc[] = { &abc() };
    const text_layout missing = text.layout( "aあ", only_abc, { .size = 16.0f } );
    CHECK( missing.lines().size() == 1 );
    CHECK( missing.glyphs().size() >= 1 );   // 「あ」は字なしの字(形があれば四角で描かれる)

    // フォントが無ければ空
    CHECK( text.layout( "abc", std::span<const font* const>{}, {} ).glyphs().empty() );
}

TEST_CASE( "揃え: 中央・右揃えは max_width の中で行ごとに寄せる" )
{
    text_system text;
    const font* fonts[] = { &japanese() };
    const text_layout start = text.layout( "あ", fonts, { .size = 10.0f, .max_width = 100.0f } );
    const text_layout center = text.layout( "あ", fonts, { .size = 10.0f, .max_width = 100.0f, .align = text_align::center } );
    const text_layout end = text.layout( "あ", fonts, { .size = 10.0f, .max_width = 100.0f, .align = text_align::end } );
    const float x = start.glyphs()[ 0 ].bounds.min.x;
    CHECK( center.glyphs()[ 0 ].bounds.min.x - x == doctest::Approx( 45.0f ).epsilon( 0.02 ) );
    CHECK( end.glyphs()[ 0 ].bounds.min.x - x == doctest::Approx( 90.0f ).epsilon( 0.02 ) );
    CHECK( center.size().x == 100.0f );
}

TEST_CASE( "draw_list::add_text: 字1つが図形1つ。影は字の前に描き、切り抜きの外の字は省く" )
{
    text_system text;
    const font* fonts[] = { &japanese() };
    const text_layout layout = text.layout( "abc", fonts, { .size = 20.0f } );

    draw_list list;
    CHECK( list.atlas() == nullptr );
    list.add_text( glm::vec2( 100.0f, 50.0f ), layout, { .fill = color::rgb( 0xFFFFFF ), .shadow = color::rgba( 0x00000080 ),
                                                         .shadow_offset = glm::vec2( 0.0f, 2.0f ) } );
    REQUIRE( list.primitives().size() == 6 );
    CHECK( list.atlas() == &text.atlas() );
    const shader::ui_primitive& shadow = list.primitives()[ 0 ];
    const shader::ui_primitive& glyph = list.primitives()[ 3 ];
    CHECK( shadow.kind == shader::ui_kind_glyph );
    CHECK( shadow.color == color::rgba( 0x00000080 ).packed() );
    CHECK( glyph.color == 0xFFFFFFFFu );
    CHECK( glyph.rect.x == doctest::Approx( layout.glyphs()[ 0 ].bounds.min.x + 100.0f ) );
    CHECK( shadow.rect.y == doctest::Approx( glyph.rect.y + 2.0f ) );
    CHECK( glyph.extra == layout.glyphs()[ 0 ].em );
    CHECK( glyph.texture == layout.glyphs()[ 0 ].data );

    list.clear();
    CHECK( list.atlas() == nullptr );
    list.push_clip( rect::from_size( glm::vec2( 0.0f ), glm::vec2( 10.0f ) ) );
    list.add_text( glm::vec2( 100.0f, 100.0f ), layout, ui::text_style{} );
    CHECK( list.primitives().empty() );
    CHECK( list.culled_count() == 3 );
}

TEST_CASE( "距離の表: 内側は負・外側は正で、点から輪郭までの距離を持ち、遠い所は端で止まる" )
{
    // 10 × 10 の正方形(y は上が正)。表の左上は (-12, 22)、1 点 = 1
    const glm::vec4 square[] = { { 0, 0, 10, 0 }, { 10, 0, 10, 10 }, { 10, 10, 0, 10 }, { 0, 10, 0, 0 } };
    const u32 size = 34;
    const std::vector<u8> field = build_distance_field( square, glm::vec2( -12.0f, 22.0f ), 1.0f, size, size );
    REQUIRE( field.size() == size * size );
    const auto at = [ & ]( u32 i, u32 j ) { return static_cast<int>( field[ j * size + i ] ); };
    const auto expected = [ & ]( float d ) { return static_cast<int>( std::lround( 128.0f + std::clamp( d / 12.0f, -1.0f, 1.0f ) * 127.0f ) ); };
    CHECK( at( 17, 17 ) == expected( -4.5f ) );    // (5.5, 4.5): 内側、下の辺まで 4.5
    CHECK( at( 30, 17 ) == expected( 8.5f ) );     // (18.5, 4.5): 外側、右の辺まで 8.5
    CHECK( at( 0, 17 ) == 250 );                   // (-11.5, 4.5): 外側 11.5
    CHECK( at( 0, 0 ) == 255 );                    // 角から遠い: 端で止まる
    CHECK( at( 12, 17 ) == expected( -0.5f ) );    // (0.5, 4.5): 内側、左の辺まで 0.5
}

TEST_CASE( "距離の表: distance_field で並べた字だけ作り、同じ字は1回だけ。範囲は字の四角より 0.25em 広い" )
{
    text_system text;
    const font* fonts[] = { &japanese() };
    const text_layout plain = text.layout( "あい", fonts, { .size = 48.0f } );
    REQUIRE( plain.glyphs().size() == 2 );
    CHECK( plain.glyphs()[ 0 ].field == shader::invalid_index );
    CHECK( text.statistics().distance_fields == 0 );

    const text_layout effect = text.layout( "あいあ", fonts, { .size = 48.0f, .distance_field = true } );
    REQUIRE( effect.glyphs().size() == 3 );
    CHECK( text.statistics().distance_fields == 2 );   // 「あ」は1回
    CHECK( text.statistics().distance_field_bytes > 0 );
    for( const text_glyph& g : effect.glyphs() )
    {
        REQUIRE( g.field != shader::invalid_index );
        const u32 w = g.field_size & 0xFFFF;
        const u32 h = g.field_size >> 16;
        CHECK( w > 2 * distance_field_spread );
        CHECK( h > 2 * distance_field_spread );
        // 48px の字なら、外へ 12 点 = 0.25em = 12px
        CHECK( g.field_bounds.min.x == doctest::Approx( g.bounds.min.x - 12.0f ).epsilon( 0.01 ) );
        CHECK( g.field_bounds.min.y == doctest::Approx( g.bounds.min.y - 12.0f ).epsilon( 0.01 ) );
        CHECK( g.field_bounds.width() / static_cast<float>( w ) == doctest::Approx( 1.0f ) );   // 1 点 = 1px(48 点 / em)
    }
    CHECK( effect.glyphs()[ 0 ].field == effect.glyphs()[ 2 ].field );

    // 「あ」の真ん中あたりの線の上は内側(128 より小さい)、表の角は外側の端(255)
    std::vector<std::byte> bytes( effect.glyphs()[ 0 ].field_size & 0xFFFF );
    text.atlas().copy( u64( effect.glyphs()[ 0 ].field ) * glyph_atlas::texel_size, bytes );
    CHECK( static_cast<u8>( bytes[ 0 ] ) == 255 );
}

TEST_CASE( "draw_list::add_text: 縁取り・光彩は文字列すべてを字の本体より先に描き、太さは表の持つ距離まで" )
{
    text_system text;
    const font* fonts[] = { &japanese() };
    const text_layout layout = text.layout( "あい", fonts, { .size = 32.0f, .distance_field = true } );
    draw_list list;
    list.add_text( glm::vec2( 10.0f ), layout,
                   { .fill = color::white(), .outline = color::rgb( 0x000000 ), .outline_width = 3.0f, .glow = color::rgb( 0x7F5AF0 ), .glow_radius = 20.0f } );
    REQUIRE( list.primitives().size() == 4 );
    CHECK( list.primitives()[ 0 ].kind == shader::ui_kind_glyph_effect );
    CHECK( list.primitives()[ 1 ].kind == shader::ui_kind_glyph_effect );
    CHECK( list.primitives()[ 2 ].kind == shader::ui_kind_glyph );
    const shader::ui_primitive& e = list.primitives()[ 0 ];
    CHECK( e.border_width == 3.0f );
    // 32px の字: 1 点 = 32/48 px、外へ 12 点 = 8px。光彩は 8 - 3 = 5 まで
    CHECK( e.radii.y == doctest::Approx( 32.0f / 48.0f ).epsilon( 0.01 ) );
    CHECK( e.radii.x == doctest::Approx( 5.0f ).epsilon( 0.02 ) );
    CHECK( e.color == color::rgb( 0x000000 ).packed() );
    CHECK( e.border_color == color::rgb( 0x7F5AF0 ).packed() );
    CHECK( e.texture == layout.glyphs()[ 0 ].field );
    CHECK( e.color2 == layout.glyphs()[ 0 ].field_size );

    // distance_field で並べていなければ縁取りは描かない(本体だけ)
    list.clear();
    const text_layout plain = text.layout( "あい", fonts, { .size = 32.0f } );
    list.add_text( glm::vec2( 10.0f ), plain, { .outline = color::rgb( 0 ), .outline_width = 2.0f } );
    CHECK( list.primitives().size() == 2 );
}

TEST_CASE( "太さ: 可変フォントは wght 軸の範囲、軸の無いフォントは読み込んだ太さだけ" )
{
    const font_weight_range& jp = japanese().weight_range();
    CHECK( jp.variable );
    CHECK( jp.min == doctest::Approx( 100.0f ) );
    CHECK( jp.max == doctest::Approx( 900.0f ) );
    CHECK( jp.base == doctest::Approx( 400.0f ) );   // 読み込むときに 400 を指定した

    // 太さを決めないと 400(Noto Sans JP の軸の既定は 100 の Thin だが、それに頼らない)
    auto unspecified = font::from_font_file( read_file( std::filesystem::path( NE_TEST_ASSETS ) / "fonts/NotoSansJP.ttf" ) );
    REQUIRE( unspecified );
    CHECK( unspecified.value().weight_range().base == doctest::Approx( 400.0f ) );

    const font_weight_range& fixed = abc().weight_range();
    CHECK_FALSE( fixed.variable );
    CHECK( fixed.min == fixed.base );
    CHECK( fixed.max == fixed.base );
}

TEST_CASE( "太さ: 太さごとに字のデータを作り、太いほど送り幅が広い。範囲に収め、整数に丸め、元の太さなら作らない" )
{
    text_system text;
    const font* fonts[] = { &japanese() };
    const text_layout regular = text.layout( "Hello", fonts, { .size = 32.0f } );
    const u32 base_glyphs = text.statistics().cached_glyphs;
    CHECK( base_glyphs == 4 );   // H e l o

    (void)text.layout( "Hello", fonts, { .size = 32.0f, .weight = 400.0f } );   // 元の太さ
    CHECK( text.statistics().cached_glyphs == base_glyphs );

    const text_layout bold = text.layout( "Hello", fonts, { .size = 32.0f, .weight = 700.0f } );
    CHECK( text.statistics().cached_glyphs == base_glyphs * 2 );
    CHECK( bold.size().x > regular.size().x );
    REQUIRE( bold.glyphs().size() == regular.glyphs().size() );
    CHECK( bold.glyphs()[ 0 ].data != regular.glyphs()[ 0 ].data );
    CHECK( bold.glyphs()[ 0 ].bounds.width() > regular.glyphs()[ 0 ].bounds.width() );   // 縦線が太い

    (void)text.layout( "Hello", fonts, { .size = 32.0f, .weight = 700.3f } );   // 丸めると同じ
    CHECK( text.statistics().cached_glyphs == base_glyphs * 2 );

    const text_layout thin = text.layout( "Hello", fonts, { .size = 32.0f, .weight = 100.0f } );
    CHECK( thin.size().x < regular.size().x );
    const text_layout heavy = text.layout( "Hello", fonts, { .size = 32.0f, .weight = 900.0f } );
    const u32 with_heavy = text.statistics().cached_glyphs;
    const text_layout beyond = text.layout( "Hello", fonts, { .size = 32.0f, .weight = 2000.0f } );   // 900 に収める
    CHECK( text.statistics().cached_glyphs == with_heavy );
    CHECK( beyond.size().x == heavy.size().x );
    CHECK( beyond.glyphs()[ 0 ].data == heavy.glyphs()[ 0 ].data );
}

TEST_CASE( "太さ: 軸の無いフォントは太くするときだけ合成の太字(送り幅も広がる)。細くはしない" )
{
    text_system text;
    const font* fonts[] = { &abc() };
    const text_layout regular = text.layout( "abc", fonts, { .size = 32.0f } );
    const u32 base_glyphs = text.statistics().cached_glyphs;

    const text_layout bold = text.layout( "abc", fonts, { .size = 32.0f, .weight = 700.0f } );
    CHECK( text.statistics().cached_glyphs == base_glyphs * 2 );
    CHECK( bold.size().x > regular.size().x );
    REQUIRE( bold.glyphs().size() == 3 );
    CHECK( bold.glyphs()[ 1 ].bounds.width() > regular.glyphs()[ 1 ].bounds.width() );

    const text_layout light = text.layout( "abc", fonts, { .size = 32.0f, .weight = 200.0f } );
    CHECK( text.statistics().cached_glyphs == base_glyphs * 2 );   // 作らない
    CHECK( light.size().x == regular.size().x );
}

TEST_CASE( "太さ: フォールバックのフォントにも同じ太さを使い、距離の表も太さごと" )
{
    text_system text;
    const font* fonts[] = { &abc(), &japanese() };
    const text_layout regular = text.layout( "aあ", fonts, { .size = 32.0f, .distance_field = true } );
    const text_layout bold = text.layout( "aあ", fonts, { .size = 32.0f, .weight = 700.0f, .distance_field = true } );
    REQUIRE( bold.glyphs().size() == 2 );
    CHECK( bold.glyphs()[ 1 ].font == 1 );
    CHECK( bold.glyphs()[ 1 ].data != regular.glyphs()[ 1 ].data );
    CHECK( bold.glyphs()[ 1 ].field != regular.glyphs()[ 1 ].field );
    CHECK( text.statistics().distance_fields == 4 );
}

// --- 範囲ごとの形式 ---

TEST_CASE( "範囲ごとの形式: 下線・取り消し線の位置はフォントの値(下線はベースラインの下、取り消し線は上)" )
{
    const font_metrics& m = japanese().metrics();
    CHECK( m.underline_offset < 0.0f );
    CHECK( m.underline_thickness > 0.0f );
    CHECK( m.strikeout_offset > 0.0f );
    CHECK( m.strikeout_thickness > 0.0f );
}

TEST_CASE( "範囲ごとのスタイル: 太さの範囲だけ太い字のデータで並べ、ほかの字と位置は範囲の無いときと同じ" )
{
    text_system text;
    const font* fonts[] = { &japanese() };
    const std::string s = "炎の剣を手に入れた";
    const text_layout plain = text.layout( s, fonts, { .size = 20.0f } );
    const text_span bold[] = { { .first = 0, .end = 9, .weight = 700.0f, .style = 1 } };   // 「炎の剣」
    const text_layout styled = text.layout( s, fonts, { .size = 20.0f, .spans = bold } );

    REQUIRE( styled.glyphs().size() == plain.glyphs().size() );
    for( std::size_t i = 0; i < styled.glyphs().size(); ++i )
    {
        const bool in_span = styled.glyphs()[ i ].cluster < 9;
        CHECK( styled.glyphs()[ i ].style == ( in_span ? 1u : 0u ) );
        CHECK( ( styled.glyphs()[ i ].data != plain.glyphs()[ i ].data ) == in_span );
    }
    CHECK( styled.lines()[ 0 ].height == doctest::Approx( plain.lines()[ 0 ].height ) );
    CHECK( styled.lines()[ 0 ].baseline == doctest::Approx( plain.lines()[ 0 ].baseline ) );
    // 形式の番号だけの範囲は、並べ方を変えない
    const text_span colored[] = { { .first = 3, .end = 6, .style = 2 } };
    const text_layout recolored = text.layout( s, fonts, { .size = 20.0f, .spans = colored } );
    for( std::size_t i = 0; i < recolored.glyphs().size(); ++i )
    {
        CHECK( recolored.glyphs()[ i ].bounds.min == plain.glyphs()[ i ].bounds.min );
        CHECK( recolored.glyphs()[ i ].data == plain.glyphs()[ i ].data );
        CHECK( recolored.glyphs()[ i ].style == ( recolored.glyphs()[ i ].cluster == 3 ? 2u : 0u ) );
    }
    // 下線の続き: 形式が変わる所で分ける
    REQUIRE( recolored.runs().size() == 3 );
    CHECK( recolored.runs()[ 0 ].style == 0 );
    CHECK( recolored.runs()[ 1 ].style == 2 );
    CHECK( recolored.runs()[ 1 ].x0 == doctest::Approx( recolored.runs()[ 0 ].x1 ) );
    CHECK( recolored.runs()[ 2 ].x1 == doctest::Approx( recolored.lines()[ 0 ].width ) );
    CHECK( recolored.runs()[ 0 ].underline > recolored.lines()[ 0 ].baseline );
    CHECK( recolored.runs()[ 0 ].strikeout < recolored.lines()[ 0 ].baseline );
}

TEST_CASE( "範囲ごとのスタイル: 大きい字のある行だけ高くなり、行のベースラインは揃う" )
{
    text_system text;
    const font* fonts[] = { &japanese() };
    const std::string s = "ab\ncDe";   // 2 行目の D を 2 倍
    const text_span big[] = { { .first = 4, .end = 5, .scale = 2.0f } };
    const text_layout layout = text.layout( s, fonts, { .size = 20.0f, .spans = big } );
    REQUIRE( layout.lines().size() == 2 );
    const text_line& first = layout.lines()[ 0 ];
    const text_line& second = layout.lines()[ 1 ];
    CHECK( first.height == doctest::Approx( 26.0f ) );
    CHECK( second.top == doctest::Approx( 26.0f ) );
    CHECK( second.height == doctest::Approx( 52.0f ) );   // 40 × 1.3
    CHECK( layout.size().y == doctest::Approx( 78.0f ) );
    // c, D, e は同じベースラインで、D は c の約 2 倍の高さ
    REQUIRE( second.glyph_count == 3 );
    const text_glyph& c = layout.glyphs()[ second.first_glyph ];
    const text_glyph& d = layout.glyphs()[ second.first_glyph + 1 ];
    const text_glyph& e = layout.glyphs()[ second.first_glyph + 2 ];
    CHECK( d.bounds.max.y == doctest::Approx( second.baseline ).epsilon( 0.05 ) );
    CHECK( d.bounds.height() > c.bounds.height() * 1.5f );
    const text_layout plain_d = text.layout( "D", fonts, { .size = 20.0f } );   // 大きさが違っても字のデータは共有する
    CHECK( plain_d.glyphs()[ 0 ].data == d.data );
    CHECK( e.bounds.min.x > d.bounds.max.x );
    // 大きさの違う字は下線の続きを分ける
    CHECK( layout.runs().size() == 4 );   // ab / c / D / e
    // キャレット: 2 行目の高さで位置を探す
    CHECK( layout.position_at( glm::vec2( 0.0f, 70.0f ) ) == 3 );
}

TEST_CASE( "範囲ごとのスタイル: 物は字の代わりに場所を空け、縦は字の真ん中。高い物は行を高くし、両側で折り返せる" )
{
    text_system text;
    const font* fonts[] = { &japanese() };
    const std::string s = "ab\xEF\xBF\xBC" "cd";   // a b U+FFFC c d
    const text_span icon[] = { { .first = 2, .end = 5, .style = 3, .object = glm::vec2( 20.0f, 40.0f ) } };
    const text_layout layout = text.layout( s, fonts, { .size = 20.0f, .spans = icon } );
    REQUIRE( layout.objects().size() == 1 );
    REQUIRE( layout.glyphs().size() == 4 );
    const text_object& o = layout.objects()[ 0 ];
    CHECK( o.span == 0 );
    CHECK( o.cluster == 2 );
    CHECK( o.bounds.width() == doctest::Approx( 20.0f ) );
    CHECK( o.bounds.height() == doctest::Approx( 40.0f ) );
    CHECK( o.bounds.min.x == doctest::Approx( layout.stops()[ 2 ].x ) );
    CHECK( layout.glyphs()[ 2 ].bounds.min.x >= o.bounds.max.x - 1.0f );
    const text_line& line = layout.lines()[ 0 ];
    CHECK( line.height >= 40.0f - 0.01f );
    CHECK( o.bounds.min.y >= line.top - 0.01f );
    CHECK( o.bounds.max.y <= line.top + line.height + 0.01f );
    const float center = ( o.bounds.min.y + o.bounds.max.y ) * 0.5f;
    CHECK( center < line.baseline );
    // 物は下線の続きに入れない
    CHECK( layout.runs().size() == 2 );
    // キャレットは物の前と後ろに置ける
    CHECK( layout.stops()[ 3 ].byte == 5 );

    // 折り返し: 英字の続きでも物の前後で折り返せる
    const text_layout wrapped = text.layout( s, fonts, { .size = 20.0f, .max_width = 30.0f, .spans = icon } );
    REQUIRE( wrapped.lines().size() >= 2 );
    CHECK( wrapped.lines()[ 1 ].first_byte == 2 );
}

TEST_CASE( "draw_list::add_text: 範囲ごとの形式で塗り、下線と取り消し線を四角で描く" )
{
    text_system text;
    const font* fonts[] = { &japanese() };
    const text_span spans[] = { { .first = 1, .end = 2, .style = 1 }, { .first = 2, .end = 3, .style = 7 } };
    const text_layout layout = text.layout( "abc", fonts, { .size = 20.0f, .spans = spans } );
    const text_style styles[] = { { .fill = color::rgb( 0xFFFFFF ) },
                                  { .fill = color::rgb( 0xFF8800 ), .underline = true, .strikeout = true, .decoration = color::rgb( 0x00FF00 ) } };
    draw_list list;
    list.add_text( glm::vec2( 10.0f ), layout, styles );
    REQUIRE( list.primitives().size() == 5 );   // 下線、取り消し線、a, b, c
    const auto& p = list.primitives();
    CHECK( p[ 0 ].kind == shader::ui_kind_box );
    CHECK( p[ 0 ].color == color::rgb( 0x00FF00 ).packed() );
    CHECK( p[ 0 ].rect.y > p[ 1 ].rect.y );   // 下線は取り消し線より下
    CHECK( p[ 0 ].rect.x == doctest::Approx( layout.runs()[ 1 ].x0 + 10.0f ) );
    CHECK( p[ 0 ].rect.w - p[ 0 ].rect.y >= 1.0f );
    CHECK( p[ 2 ].color == 0xFFFFFFFFu );
    CHECK( p[ 3 ].color == color::rgb( 0xFF8800 ).packed() );
    CHECK( p[ 4 ].color == 0xFFFFFFFFu );   // 範囲の外の番号は 0 番の形式
}
