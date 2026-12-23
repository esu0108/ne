// 水面の波の表(engine/src/terrain/water_waves.h)と、水底の光の網の作り方(water_caustics.h)
#include "terrain/water_caustics.h"
#include "terrain/water_waves.h"

#include "interop/wave_range.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>
#include <span>

using namespace ne;

namespace
{
    constexpr float two_pi = 2.0f * std::numbers::pi_v<float>;
}

TEST_CASE( "water_waves: 向きは単位、波長は一番長い波長の近くから短いほうへ、速さは深い水の波、傾きの大きさは険しさで決まる" )
{
    const terrain::water_look look{};
    const terrain::wave_list waves = terrain::water_waves( look );
    CHECK( waves.count == 48u );
    float longest = 0.0f;
    float shortest = 1e9f;
    for( const shader::terrain_wave& wave : waves.view() )
    {
        CHECK( glm::length( wave.direction ) == doctest::Approx( 1.0f ) );
        CHECK( wave.steep > 0.0f );
        CHECK( wave.omega == doctest::Approx( std::sqrt( 9.81f * wave.k ) * look.wave_speed ) );
        longest = std::max( longest, two_pi / wave.k );
        shortest = std::min( shortest, two_pi / wave.k );
    }
    CHECK( longest <= look.wave_length / std::sqrt( 0.72f ) + 1e-3f );   // 帯の中に散らす幅
    CHECK( longest > look.wave_length * 0.72f );
    CHECK( shortest < 0.5f );
    // 帯を分けても傾きの大きさの合計は同じ: 12 の帯、帯 1 つの傾きの振幅は 険しさ × 0.28 × 2π
    const float band = look.wave_height / look.wave_length * 0.28f * two_pi;
    CHECK( terrain::slope_deviation( waves.view() ) == doctest::Approx( band * std::sqrt( 12.0f / 2.0f ) ) );

    // 波の高さに比例、速さの倍率に比例
    terrain::water_look higher = look;
    higher.wave_height *= 2.0f;
    higher.wave_speed = 0.5f;
    const terrain::wave_list changed = terrain::water_waves( higher );
    CHECK( changed.waves[ 7 ].steep == doctest::Approx( waves.waves[ 7 ].steep * 2.0f ) );
    CHECK( changed.waves[ 7 ].omega == doctest::Approx( waves.waves[ 7 ].omega * 0.5f ) );
    CHECK( changed.waves[ 7 ].k == waves.waves[ 7 ].k );
}

TEST_CASE( "water_waves: 計算の要る範囲だけを足しても、表の全部を足したのと同じ(波の強さ・粗さに回す分・形に出る波)" )
{
    namespace water = shader::terrain_water;
    const terrain::wave_list list = terrain::water_waves( {} );
    const std::span<const shader::terrain_wave> waves = list.view();
    for( std::size_t i = 1; i < waves.size(); ++i )
    {
        CHECK( waves[ i ].wave_length <= waves[ i - 1 ].wave_length );
        CHECK( waves[ i ].wave_length * waves[ i ].k == doctest::Approx( two_pi ) );
    }
    struct table
    {
        std::span<const shader::terrain_wave> waves;
        float wave_length( u32 i ) const { return waves[ i ].wave_length; }
    };

    std::mt19937 random( 5 );
    std::uniform_real_distribution<float> unit( 0.0f, 1.0f );
    std::size_t computed = 0;
    std::size_t skipped = 0;
    bool same = true;
    for( int n = 0; n < 20000; ++n )
    {
        // 池〜海、細い流れ〜瀬、足元〜地平線
        const float wind = n % 10 == 0 ? 0.0f : 9.0f * std::pow( unit( random ), 3.0f );
        const float ripple = n % 3 == 0 ? unit( random ) : 0.0f;
        const float ripple_length = 0.3f + 1.7f * unit( random );
        const float footprint = 0.005f * std::pow( 4000.0f, unit( random ) );
        const shader::wave_range::range range = shader::wave_range::find( table{ waves }, list.count, wind, ripple, ripple_length, footprint );
        REQUIRE( range.first <= range.tail );
        REQUIRE( range.tail <= list.count );

        float power = 0.0f, lost = 0.0f;   // 全部
        float part_power = range.tail < list.count ? waves[ range.tail ].power_after : 0.0f;
        float part_lost = 0.5f * part_power;
        for( u32 i = 0; i < list.count; ++i )
        {
            const float grown = water::wave_grown( waves[ i ].wave_length, wind, ripple, ripple_length );
            const float fade = water::wave_fade( waves[ i ].wave_length, footprint );
            const float p = waves[ i ].steep * waves[ i ].steep * grown * grown;
            power += p;
            lost += 0.5f * p * ( 1.0f - fade * fade );
            if( i >= range.first && i < range.tail )
            {
                part_power += p;
                part_lost += 0.5f * p * ( 1.0f - fade * fade );
                ++computed;
            }
            else
            {
                same = same && grown * fade == 0.0f;   // 省いた波は形に出ない
                ++skipped;
            }
        }
        same = same && std::abs( part_power - power ) <= 1e-5f * waves[ 0 ].power_after && std::abs( part_lost - lost ) <= 1e-5f * waves[ 0 ].power_after;
    }
    CHECK( same );
    CHECK( skipped > computed );
    // 波が無い表でもよい
    const shader::wave_range::range none = shader::wave_range::find( table{ {} }, 0u, 1.0f, 0.0f, 0.3f, 0.1f );
    CHECK( none.first == 0u );
    CHECK( none.tail == 0u );
}

TEST_CASE( "water_waves: 水底の光の網の波は、繰り返しの大きさの中に整数個。短い波と、繰り返しより長い波は表に入れない" )
{
    terrain::water_look look{};
    const float size = 12.0f;
    const terrain::wave_list waves = terrain::caustics_waves( look, size );
    CHECK( waves.count > 0u );
    CHECK( waves.count < 48u );   // 短い波が抜ける
    for( const shader::terrain_wave& wave : waves.view() )
    {
        const glm::vec2 cycles = wave.direction * ( wave.k * size / two_pi );
        CHECK( cycles.x == doctest::Approx( std::round( cycles.x ) ).epsilon( 1e-3 ) );
        CHECK( cycles.y == doctest::Approx( std::round( cycles.y ) ).epsilon( 1e-3 ) );
        CHECK( wave.steep > 0.0f );
        CHECK( two_pi / wave.k > 0.5f * look.caustics_shortest_wave );
    }
    CHECK( terrain::slope_deviation( waves.view() ) < terrain::slope_deviation( terrain::water_waves( look ).view() ) );

    // 弱めない設定なら、どの波も残る(既定の波長はどれも 12 m より短い)
    look.caustics_shortest_wave = 0.0f;
    CHECK( terrain::caustics_waves( look, size ).count == 48u );
    // 繰り返しより長い波は入れない
    look.wave_length = 40.0f;
    CHECK( terrain::caustics_waves( look, size ).count < 48u );
}

TEST_CASE( "water_waves: 波の表は、波の設定か繰り返しの大きさが変わったときだけ作り直す" )
{
    terrain::water_look look{};
    terrain::wave_tables tables;
    tables.update( look, 12.0f );
    CHECK( tables.surface().count == 48u );
    const float steep = tables.surface().waves[ 0 ].steep;
    const u32 caustics_count = tables.caustics().count;

    look.roughness = 0.5f;   // 波に関係ない設定
    tables.update( look, 12.0f );
    CHECK( tables.surface().waves[ 0 ].steep == steep );

    look.wave_height *= 2.0f;
    tables.update( look, 12.0f );
    CHECK( tables.surface().waves[ 0 ].steep == doctest::Approx( steep * 2.0f ) );

    look.caustics_shortest_wave = 0.0f;
    tables.update( look, 12.0f );
    CHECK( tables.caustics().count > caustics_count );
    CHECK( tables.caustics().count == 48u );
}

TEST_CASE( "water_caustics: 作らない条件と、水面の格子の余白(太陽が低いほど・波が大きいほど広い。繰り返しの半分まで)" )
{
    terrain::water_look look{};
    const terrain::caustics_layout layout = terrain::caustics_layout_of( look );
    CHECK( layout.size == 12.0f );
    CHECK( layout.resolution == 768u );
    const terrain::wave_list waves = terrain::caustics_waves( look, layout.size );
    const glm::vec3 high = glm::normalize( glm::vec3( 0.1f, 1.0f, 0.1f ) );
    const glm::vec3 low = glm::normalize( glm::vec3( 1.0f, 0.3f, 0.2f ) );

    const auto frame = terrain::make_caustics_frame( look, waves, high, 3.0f );
    REQUIRE( frame.has_value() );
    CHECK( frame->time == 3.0f );
    CHECK( frame->wave_count == waves.count );
    CHECK( frame->step == doctest::Approx( 12.0f / 768.0f * 2.0f ) );
    CHECK( frame->margin >= 1u );
    CHECK( frame->grid == 384u + 2u * frame->margin );
    const auto low_frame = terrain::make_caustics_frame( look, waves, low, 0.0f );
    REQUIRE( low_frame.has_value() );
    CHECK( low_frame->margin > frame->margin );
    CHECK( low_frame->margin <= 192u );

    // 作らない: 太陽が地平線の下、強さ 0、波が無い
    CHECK_FALSE( terrain::make_caustics_frame( look, waves, glm::vec3( 1.0f, 0.0f, 0.0f ), 0.0f ).has_value() );
    CHECK_FALSE( terrain::make_caustics_frame( look, terrain::wave_list{}, high, 0.0f ).has_value() );
    look.caustics = 0.0f;
    CHECK_FALSE( terrain::make_caustics_frame( look, waves, high, 0.0f ).has_value() );

    // 一辺は 32 の倍数に丸める
    look.caustics_resolution = 500;
    CHECK( terrain::caustics_layout_of( look ).resolution == 512u );
}
