// 線・折れ線・グラフ(ui::draw_list の add_line / add_polyline / add_plot)、ui::waveform_summary、document の canvas。

#include "ne/ui/document.h"
#include "ne/ui/draw_list.h"
#include "ne/ui/plot.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <bit>
#include <random>
#include <vector>

using namespace ne;
using namespace ne::ui;

namespace
{
    rect box_at( float x, float y, float w, float h )
    {
        return rect::from_size( glm::vec2( x, y ), glm::vec2( w, h ) );
    }

    std::vector<float> random_samples( std::size_t n, u32 seed )
    {
        std::mt19937 rng( seed );
        std::uniform_real_distribution<float> dist( -1.0f, 1.0f );
        std::vector<float> v( n );
        for( float& x : v )
        {
            x = dist( rng );
        }
        return v;
    }

    // 総当たり: 列 [x0, x1] の中の折れ線の最小・最大(サンプル i の x = left + i * step)
    value_range brute_column( const std::vector<float>& s, float left, double step, double x0, double x1 )
    {
        const auto value = [ & ]( double t ) {
            t = std::clamp( t, 0.0, static_cast<double>( s.size() - 1 ) );
            const std::size_t i = static_cast<std::size_t>( t );
            const std::size_t j = std::min( i + 1, s.size() - 1 );
            return s[ i ] + ( s[ j ] - s[ i ] ) * static_cast<float>( t - static_cast<double>( i ) );
        };
        const double a = ( x0 - left ) / step;
        const double b = ( x1 - left ) / step;
        value_range r{ std::min( value( a ), value( b ) ), std::max( value( a ), value( b ) ) };
        for( std::size_t i = 0; i < s.size(); ++i )
        {
            if( static_cast<double>( i ) > a && static_cast<double>( i ) < b )
            {
                r.min = std::min( r.min, s[ i ] );
                r.max = std::max( r.max, s[ i ] );
            }
        }
        return r;
    }
}

TEST_CASE( "add_line は線分を図形1つに詰める(太さの半分、端の形、細い線は薄くする)" )
{
    draw_list list;
    list.add_line( glm::vec2( 10, 20 ), glm::vec2( 50, 5 ), { .stroke = color::rgb( 0xFF0000 ), .width = 4.0f, .cap = line_cap::round } );
    list.add_line( glm::vec2( 0, 0 ), glm::vec2( 10, 0 ), { .stroke = color::white(), .width = 0.5f } );
    list.add_line( glm::vec2( 0, 0 ), glm::vec2( 10, 0 ), { .stroke = color::white(), .width = 0.0f } );        // 描かない
    list.add_line( glm::vec2( 0, 0 ), glm::vec2( 10, 0 ), { .stroke = color::transparent(), .width = 2.0f } );   // 描かない
    REQUIRE( list.primitives().size() == 2 );
    CHECK( list.culled_count() == 2 );

    const shader::ui_primitive& p = list.primitives()[ 0 ];
    CHECK( p.kind == shader::ui_kind_line );
    CHECK( p.rect == glm::vec4( 8, 3, 52, 22 ) );
    CHECK( p.extra == glm::vec4( 10, 20, 50, 5 ) );
    CHECK( p.border_width == 2.0f );
    CHECK( p.radii.x == static_cast<float>( shader::ui_cap_round ) );
    CHECK( p.radii.y == static_cast<float>( shader::ui_cap_round ) );
    CHECK( p.color == color::rgb( 0xFF0000 ).packed() );

    // 1 ピクセルより細い線: 太さ 1 で不透明度を半分に
    CHECK( list.primitives()[ 1 ].border_width == 0.5f );
    CHECK( list.primitives()[ 1 ].color == color::white().with_alpha( 0.5f ).packed() );
}

TEST_CASE( "add_line は切り抜きの外なら省く" )
{
    draw_list list;
    list.push_clip( box_at( 0, 0, 100, 100 ) );
    list.add_line( glm::vec2( 200, 200 ), glm::vec2( 300, 300 ), {} );
    list.add_line( glm::vec2( 50, 50 ), glm::vec2( 60, 60 ), {} );
    list.pop_clip();
    CHECK( list.primitives().size() == 1 );
    CHECK( list.culled_count() == 1 );
    CHECK( list.primitives()[ 0 ].clip == 0 );   // 角の丸みの無い切り抜きの内側に収まる
}

TEST_CASE( "add_polyline は線分ごとに図形1つ。つなぎ目は後の線分の始点を半円にし、両端は style.cap" )
{
    draw_list list;
    const glm::vec2 points[] = { { 0, 0 }, { 10, 0 }, { 10, 10 }, { 20, 10 } };
    list.add_polyline( points, { .width = 2.0f, .cap = line_cap::square } );
    REQUIRE( list.primitives().size() == 3 );
    const auto caps = [ & ]( std::size_t i ) { return glm::vec2( list.primitives()[ i ].radii.x, list.primitives()[ i ].radii.y ); };
    CHECK( caps( 0 ) == glm::vec2( shader::ui_cap_square, shader::ui_cap_butt ) );
    CHECK( caps( 1 ) == glm::vec2( shader::ui_cap_round, shader::ui_cap_butt ) );
    CHECK( caps( 2 ) == glm::vec2( shader::ui_cap_round, shader::ui_cap_square ) );
    CHECK( list.primitives()[ 1 ].extra == glm::vec4( 10, 0, 10, 10 ) );

    list.clear();
    list.add_polyline( std::span( points, 1 ), {} );   // 点1つでは描かない
    CHECK( list.primitives().empty() );
}

TEST_CASE( "点線: 線の長さと隙間と模様の位置を詰める。折れ線では模様がつなぎ目で続く" )
{
    draw_list list;
    list.add_line( glm::vec2( 0, 0 ), glm::vec2( 30, 0 ), { .width = 2.0f, .cap = line_cap::round, .dash = 0.0f, .gap = 4.0f, .dash_offset = 1.5f } );
    REQUIRE( list.primitives().size() == 1 );
    CHECK( list.primitives()[ 0 ].radii == glm::vec4( shader::ui_cap_round, shader::ui_cap_round, 0, 4 ) );
    CHECK( std::bit_cast<float>( list.primitives()[ 0 ].color2 ) == 1.5f );

    list.clear();
    list.add_line( glm::vec2( 0, 0 ), glm::vec2( 30, 0 ), { .dash = 5.0f } );   // 隙間が 0 なら実線
    CHECK( list.primitives()[ 0 ].radii.z == 0.0f );
    CHECK( list.primitives()[ 0 ].radii.w == 0.0f );

    list.clear();
    const glm::vec2 points[] = { { 0, 0 }, { 10, 0 }, { 10, 6 } };
    list.add_polyline( points, { .cap = line_cap::butt, .dash = 3.0f, .gap = 2.0f, .dash_offset = 1.0f } );
    REQUIRE( list.primitives().size() == 2 );
    CHECK( std::bit_cast<float>( list.primitives()[ 1 ].color2 ) == 11.0f );   // 1 + 10
    CHECK( list.primitives()[ 1 ].radii.x == static_cast<float>( shader::ui_cap_butt ) );   // 点線のつなぎ目は半円にしない
}

TEST_CASE( "add_plot(columns): 列ごとに、その列の中の折れ線の最小・最大と両端の値を表にして図形1つで描く" )
{
    // 幅 4 に 2 点(0 → 1): 左下から右上への直線。列 c は値 c/4 〜 (c+1)/4
    draw_list list;
    const float samples[] = { 0.0f, 1.0f };
    list.add_plot( box_at( 0, 0, 4, 100 ), samples,
                   { .line = color::rgb( 0x00FF00 ), .line_width = 2.0f, .fill = color::rgba( 0x00FF0040 ), .min_value = 0.0f, .max_value = 1.0f,
                     .mode = plot_mode::columns } );
    REQUIRE( list.primitives().size() == 1 );
    const shader::ui_primitive& p = list.primitives()[ 0 ];
    CHECK( p.kind == shader::ui_kind_plot );
    CHECK( p.color2 == 4 );            // 列の数
    CHECK( p.texture == 0 );           // 表の先頭
    CHECK( p.extra.x == 0.0f );        // 0 番の列の左端
    CHECK( p.extra.y == 100.0f );      // 基準線(値 0)の y
    CHECK( p.border_width == 1.0f );
    CHECK( p.radii.x == 1.0f );        // 見る隣の列の数
    CHECK( p.color == color::rgb( 0x00FF00 ).packed() );
    CHECK( p.border_color == color::rgba( 0x00FF0040 ).packed() );

    REQUIRE( list.plot_columns().size() == 4 );
    for( int c = 0; c < 4; ++c )
    {
        CAPTURE( c );
        CHECK( list.plot_columns()[ c ].x == doctest::Approx( 100.0f - 25.0f * static_cast<float>( c + 1 ) ) );   // 上端
        CHECK( list.plot_columns()[ c ].y == doctest::Approx( 100.0f - 25.0f * static_cast<float>( c ) ) );       // 下端
        CHECK( list.plot_columns()[ c ].z == doctest::Approx( 100.0f - 25.0f * static_cast<float>( c ) ) );       // 左端
        CHECK( list.plot_columns()[ c ].w == doctest::Approx( 100.0f - 25.0f * static_cast<float>( c + 1 ) ) );   // 右端
    }

    list.clear();
    CHECK( list.plot_columns().empty() );
}

TEST_CASE( "add_plot(columns): 点の多い波形の列は総当たりと一致し、waveform_summary を使っても同じ" )
{
    const std::vector<float> samples = random_samples( 10007, 7 );
    const waveform_summary summary( samples );
    const rect bounds = box_at( 10.5f, 0, 37.0f, 200 );   // 端が半端な位置
    const plot_style style{ .min_value = -1.0f, .max_value = 1.0f, .mode = plot_mode::columns };

    draw_list raw;
    raw.add_plot( bounds, samples, style );
    draw_list cached;
    cached.add_plot( bounds, summary, style );
    REQUIRE( raw.plot_columns().size() == 38 );   // 10〜48
    REQUIRE( cached.plot_columns().size() == raw.plot_columns().size() );

    const double step = static_cast<double>( bounds.width() ) / static_cast<double>( samples.size() - 1 );
    for( std::size_t c = 0; c < raw.plot_columns().size(); ++c )
    {
        CAPTURE( c );
        const double x0 = std::max( 10.0 + static_cast<double>( c ), 10.5 );
        const double x1 = std::min( 11.0 + static_cast<double>( c ), 47.5 );
        const value_range r = brute_column( samples, 10.5f, step, x0, x1 );
        CHECK( raw.plot_columns()[ c ].x == doctest::Approx( 100.0f - r.max * 100.0f ) );
        CHECK( raw.plot_columns()[ c ].y == doctest::Approx( 100.0f - r.min * 100.0f ) );
        CHECK( cached.plot_columns()[ c ] == raw.plot_columns()[ c ] );
    }
}

TEST_CASE( "add_plot: first と count で拡大して一部だけ描く。データの外の列は空" )
{
    std::vector<float> samples( 100 );
    for( std::size_t i = 0; i < samples.size(); ++i )
    {
        samples[ i ] = static_cast<float>( i ) / 100.0f;
    }
    draw_list list;
    // サンプル 95〜104(後ろ半分はデータの外)を幅 9 に: 1 列 = 1 サンプル
    list.add_plot( box_at( 0, 0, 9, 100 ), samples, { .min_value = 0.0f, .max_value = 1.0f, .first = 95.0, .count = 10.0, .mode = plot_mode::columns } );
    REQUIRE( list.plot_columns().size() == 9 );
    CHECK( list.plot_columns()[ 0 ].x == doctest::Approx( 4.0f ) );   // 値 0.96
    CHECK( list.plot_columns()[ 0 ].y == doctest::Approx( 5.0f ) );   // 値 0.95
    CHECK( list.plot_columns()[ 3 ].x == doctest::Approx( 1.0f ) );   // 値 0.98 〜 0.99
    CHECK( list.plot_columns()[ 4 ].x == doctest::Approx( 1.0f ) );   // 列 4 は 99 の点だけ
    CHECK( list.plot_columns()[ 4 ].y == doctest::Approx( 1.0f ) );
    CHECK( list.plot_columns()[ 5 ].x > list.plot_columns()[ 5 ].y );   // データの外 → 空
}

TEST_CASE( "add_plot: 切り抜きの外の列は作らない(線の太さの分だけ外も含める)" )
{
    const std::vector<float> samples = random_samples( 5000, 3 );
    draw_list list;
    list.push_clip( box_at( 100, 0, 10, 100 ) );
    list.add_plot( box_at( 0, 0, 1000, 100 ), samples, { .line_width = 2.0f, .mode = plot_mode::columns } );
    list.pop_clip();
    REQUIRE( list.primitives().size() == 1 );
    // 線の太さの半分 1 → 隣の 2 列(切り上げ + 1)ずつ広げる: 98〜112
    CHECK( list.primitives()[ 0 ].extra.x == 98.0f );
    CHECK( list.plot_columns().size() == 14 );

    list.clear();
    list.push_clip( box_at( 2000, 0, 10, 100 ) );
    list.add_plot( box_at( 0, 0, 1000, 100 ), samples, {} );
    list.pop_clip();
    CHECK( list.primitives().empty() );
    CHECK( list.culled_count() == 1 );
}

TEST_CASE( "add_plot(automatic): 点が少なく塗りが無ければ線分、それ以外は列の表" )
{
    const float samples[] = { 0.0f, 0.5f, -0.5f, 1.0f, 0.0f };
    draw_list list;
    list.add_plot( box_at( 0, 0, 200, 100 ), samples, {} );   // 5 点 / 200 列
    CHECK( list.primitives().size() == 4 );
    CHECK( list.primitives()[ 0 ].kind == shader::ui_kind_line );
    CHECK( list.primitives()[ 0 ].extra == glm::vec4( 0, 50, 50, 25 ) );
    CHECK( list.plot_columns().empty() );

    list.clear();
    list.add_plot( box_at( 0, 0, 200, 100 ), samples, { .fill = color::white() } );   // 塗りがある
    CHECK( list.primitives().size() == 1 );
    CHECK( list.primitives()[ 0 ].kind == shader::ui_kind_plot );

    list.clear();
    const std::vector<float> dense = random_samples( 1000, 1 );
    list.add_plot( box_at( 0, 0, 200, 100 ), dense, {} );   // 点が多い
    CHECK( list.primitives().size() == 1 );
    CHECK( list.primitives()[ 0 ].kind == shader::ui_kind_plot );

    list.clear();
    list.add_plot( box_at( 0, 0, 200, 100 ), samples, { .line_width = 0.0f } );   // 線も塗りも無い
    CHECK( list.primitives().empty() );
}

TEST_CASE( "waveform_summary: 範囲の最小・最大は総当たりと一致し、append しても assign と同じ" )
{
    const std::vector<float> samples = random_samples( 4099, 11 );
    const waveform_summary all( samples );
    waveform_summary parts;
    parts.append( std::span( samples ).first( 1000 ) );
    parts.append( std::span( samples ).subspan( 1000, 1 ) );
    parts.append( std::span( samples ).subspan( 1001 ) );
    CHECK( all.size() == samples.size() );
    CHECK( all.level_count() == 12 );   // 2^12 = 4096 <= 4099
    CHECK( parts.level_count() == all.level_count() );

    std::mt19937 rng( 5 );
    for( int i = 0; i < 500; ++i )
    {
        std::size_t a = rng() % samples.size();
        std::size_t b = rng() % samples.size();
        if( a > b )
        {
            std::swap( a, b );
        }
        ++b;
        const auto [ lo, hi ] = std::minmax_element( samples.begin() + static_cast<std::ptrdiff_t>( a ), samples.begin() + static_cast<std::ptrdiff_t>( b ) );
        CAPTURE( a );
        CAPTURE( b );
        CHECK( all.range( a, b ).min == *lo );
        CHECK( all.range( a, b ).max == *hi );
        CHECK( parts.range( a, b ).min == *lo );
        CHECK( parts.range( a, b ).max == *hi );
    }
}

TEST_CASE( "canvas: 背景の後・子の前に、内側の四角と倍率と不透明度を渡して描く。切り抜きの中" )
{
    text_system text;
    document doc( text );
    doc.edit_layout( doc.root() ).align_items = align::start;

    layout_style l;
    l.width = length::px( 100.0f );
    l.height = length::px( 50.0f );
    l.padding = edges::all( 5.0f );
    l.overflow = overflow::hidden;
    visual_style v;
    v.background.fill = color::rgb( 0x202020 );
    v.opacity = 0.5f;
    int calls = 0;
    canvas_context seen;
    const node canvas = doc.create_canvas(
        doc.root(),
        [ & ]( draw_list& list, const canvas_context& c ) {
            ++calls;
            seen = c;
            CHECK( list.clip_depth() == 1 );
            list.add_line( c.content.min, c.content.max, { .stroke = color::white().with_alpha( c.opacity ) } );
        },
        l, v );
    layout_style child_layout;
    child_layout.width = length::px( 10.0f );
    child_layout.height = length::px( 10.0f );
    visual_style child_look;
    child_look.background.fill = color::white();
    doc.create( canvas, child_layout, child_look );
    doc.update( glm::vec2( 500.0f ), 2.0f );

    draw_list list;
    doc.paint( list );
    CHECK( calls == 1 );
    CHECK( seen.content == rect{ glm::vec2( 10.0f ), glm::vec2( 190.0f, 90.0f ) } );
    CHECK( seen.scale == 2.0f );
    CHECK( seen.opacity == 0.5f );
    REQUIRE( list.primitives().size() == 3 );
    CHECK( list.primitives()[ 0 ].kind == shader::ui_kind_box );    // 背景
    CHECK( list.primitives()[ 1 ].kind == shader::ui_kind_line );   // canvas
    CHECK( list.primitives()[ 2 ].kind == shader::ui_kind_box );    // 子

    // 描く関数を替えても並べ直さない
    doc.set_canvas( canvas, []( draw_list&, const canvas_context& ) {} );
    doc.update( glm::vec2( 500.0f ), 2.0f );
    CHECK( doc.statistics().laid_out == 0 );
    list.clear();
    doc.paint( list );
    CHECK( calls == 1 );
    CHECK( list.primitives().size() == 2 );

    doc.destroy( canvas );
    list.clear();
    doc.paint( list );
    CHECK( list.primitives().empty() );
}
