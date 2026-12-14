// 空と大気の式(ne/interop/atmosphere.h。シェーダーと同じ関数を C++ で動かす)と、大気の値の変換・太陽の色

#include "ne/render/atmosphere.h"
#include "ne/render/environment_bake.h"
#include "ne/render/render_feature.h"

#include <doctest/doctest.h>

#include <cmath>

using namespace ne;
using namespace ne::shader::atmosphere;
using ne::shader::float2;
using ne::shader::float3;

namespace
{
    // 表の代わりに直接積む(多重散乱は 0)
    struct direct_lookups
    {
        float3 transmittance( parameters a, float r, float mu ) const { return march_transmittance( a, r, mu ); }
        float3 multiple_scattering( parameters, float, float ) const { return float3( 0.0f ); }
    };

    parameters earth()
    {
        return render::to_gpu( render::atmosphere_settings{} );
    }

    float relative_error( float value, float expected )
    {
        return std::abs( value - expected ) / std::abs( expected );
    }
}

TEST_CASE( "atmosphere: 地面から真上の透過率は、密度の式を解析的に積んだ値と合う(Rayleigh・Mie・オゾン)" )
{
    const parameters a = earth();
    const render::atmosphere_settings s;
    const float thickness = a.top_radius - a.bottom_radius;
    const glm::vec3 optical_depth = s.rayleigh_scattering * s.rayleigh_scale_height * ( 1.0f - std::exp( -thickness / s.rayleigh_scale_height ) ) +
                                    ( s.mie_scattering + s.mie_absorption ) * s.mie_scale_height * ( 1.0f - std::exp( -thickness / s.mie_scale_height ) ) +
                                    s.ozone_absorption * ( s.ozone_width * 0.5f );   // 三角の面積
    const float3 t = march_transmittance( a, a.bottom_radius, 1.0f );
    for( int c = 0; c < 3; ++c )
    {
        CAPTURE( c );
        CHECK( relative_error( t[ c ], std::exp( -optical_depth[ c ] ) ) < 0.01f );
    }
    CHECK( t.b < t.g );   // 青がいちばん散る
    CHECK( t.g < t.r );
}

TEST_CASE( "atmosphere: 透過率の表の割り付けは (r, μ) と uv を行き来できる(地平線より上)" )
{
    const parameters a = earth();
    for( const float height : { 0.01f, 1.0f, 10.0f, 50.0f, 99.0f } )
    {
        const float r = a.bottom_radius + height;
        const float horizon = -std::sqrt( 1.0f - ( a.bottom_radius / r ) * ( a.bottom_radius / r ) );
        for( const float t : { 0.0f, 0.1f, 0.5f, 0.9f, 1.0f } )
        {
            const float mu = horizon + ( 1.0f - horizon ) * t;
            const float2 back = transmittance_r_mu( a, transmittance_uv( a, r, mu ) );
            CAPTURE( height );
            CAPTURE( mu );
            CHECK( back.x == doctest::Approx( r ).epsilon( 1e-4 ) );
            CHECK( back.y == doctest::Approx( mu ).epsilon( 2e-3 ) );
        }
    }
}

TEST_CASE( "atmosphere: 空の見え方の表の割り付けは角度と uv を行き来でき、上半分が空・下半分が地面(地平線の隣の行も)" )
{
    const parameters a = earth();
    const float view_height = a.bottom_radius + 0.2f;
    for( u32 y = 0; y < sky_view_height; ++y )
    {
        for( u32 x = 0; x < sky_view_width; x += 11 )
        {
            const float2 uv( ( float( x ) + 0.5f ) / float( sky_view_width ), ( float( y ) + 0.5f ) / float( sky_view_height ) );
            const sky_angles angles = sky_view_angles( a, view_height, uv );
            const bool ground = hits_ground( a, view_height, angles.view_zenith_cos );
            CAPTURE( x );
            CAPTURE( y );
            CHECK( ground == ( y >= sky_view_height / 2 ) );
            const float2 back = sky_view_uv( a, ground, angles.view_zenith_cos, angles.light_view_cos, view_height );
            CHECK( back.x == doctest::Approx( uv.x ).epsilon( 1e-3 ) );
            CHECK( back.y == doctest::Approx( uv.y ).epsilon( 2e-3 ) );
        }
    }
}

TEST_CASE( "atmosphere: 空気遠近の格子のテクセルの角度はテクセルの中心に戻り、距離の板は 2 乗で並ぶ" )
{
    for( u32 i = 0; i < aerial_azimuths; ++i )
    {
        for( u32 j = 0; j < aerial_zeniths; j += 5 )
        {
            const sky_angles angles = aerial_angles( i, j );
            const float2 uv = aerial_uv( angles.view_zenith_cos, angles.light_view_cos );
            CHECK( uv.x == doctest::Approx( ( float( i ) + 0.5f ) / float( aerial_azimuths ) ).epsilon( 1e-3 ) );
            CHECK( uv.y == doctest::Approx( ( float( j ) + 0.5f ) / float( aerial_zeniths ) ).epsilon( 1e-3 ) );
        }
    }
    CHECK( aerial_slice_distance( aerial_slices - 1, 32.0f ) == doctest::Approx( 32.0f ) );
    CHECK( aerial_slice_distance( 0, 32.0f ) == doctest::Approx( 32.0f / 1024.0f ) );
    for( u32 s = 0; s < aerial_slices; ++s )
    {
        CHECK( aerial_slice( aerial_slice_distance( s, 32.0f ), 32.0f ) == doctest::Approx( float( s ) ).epsilon( 1e-4 ) );
    }
    CHECK( aerial_slice( 0.0f, 32.0f ) == doctest::Approx( -1.0f ) );
}

TEST_CASE( "atmosphere: 昼の天頂は青く、夕方に太陽の方を見ると赤みが増す。真上・真下を見ても角度が壊れない" )
{
    const parameters a = earth();
    const float view_height = a.bottom_radius + 0.1f;
    const direct_lookups lookups;
    sky_angles zenith;
    zenith.view_zenith_cos = 1.0f;
    zenith.light_view_cos = 1.0f;
    const float3 noon = sky_luminance( a, lookups, view_height, 0.9f, zenith );
    CHECK( noon.b > noon.g );
    CHECK( noon.g > noon.r );
    CHECK( noon.b > 0.0f );

    sky_angles toward_sun;
    toward_sun.view_zenith_cos = 0.05f;
    toward_sun.light_view_cos = 1.0f;
    const float3 sunset = sky_luminance( a, lookups, view_height, 0.02f, toward_sun );
    CHECK( sunset.r / sunset.b > noon.r / noon.b );

    const float3 up( 0.0f, 1.0f, 0.0f );
    const sky_angles straight_up = view_angles( up, normalize( float3( 1.0f, 1.0f, 0.0f ) ), up );
    CHECK( straight_up.view_zenith_cos == doctest::Approx( 1.0f ) );
    CHECK( std::isfinite( straight_up.light_view_cos ) );
    const sky_angles side = view_angles( up, normalize( float3( 1.0f, 1.0f, 0.0f ) ), float3( -1.0f, 0.0f, 0.0f ) );
    CHECK( side.view_zenith_cos == doctest::Approx( 0.0f ) );
    CHECK( side.light_view_cos == doctest::Approx( -1.0f ) );   // 太陽と反対
}

TEST_CASE( "atmosphere: 空気遠近は遠いほど散乱が増え透過率が下がる。太陽が地平線の下なら届く光は 0" )
{
    const parameters a = earth();
    const direct_lookups lookups;
    const float3 origin( 0.0f, 0.0f, a.bottom_radius + 0.01f );
    const float3 direction( 1.0f, 0.0f, 0.0f );
    const float3 sun = normalize( float3( 0.3f, 0.0f, 1.0f ) );
    const march near_march = integrate( a, lookups, origin, direction, sun, 1.0f, 8.0f, 8.0f, true, false );
    const march far_march = integrate( a, lookups, origin, direction, sun, 10.0f, 8.0f, 8.0f, true, false );
    CHECK( far_march.luminance.b > near_march.luminance.b );
    CHECK( far_march.throughput.b < near_march.throughput.b );
    CHECK( near_march.throughput.r > near_march.throughput.b );

    CHECK( planet_shadow( a, origin, normalize( float3( 1.0f, 0.0f, -0.2f ) ) ) == 0.0f );
    CHECK( planet_shadow( a, origin, sun ) == 1.0f );
    // 地面のすぐ上(2 m)でも、地平線のわずかに上の太陽は陰にならない(光線と球の交差では桁落ちで陰になる)
    const float3 low( 0.0f, 0.0f, a.bottom_radius + 0.002f );
    CHECK( planet_shadow( a, low, normalize( float3( 1.0f, 0.0f, 0.01f ) ) ) == 1.0f );
    CHECK( planet_shadow( a, low, normalize( float3( 1.0f, 0.0f, -0.01f ) ) ) == 0.0f );
    CHECK( horizon_cos( a, a.bottom_radius ) == 0.0f );
    CHECK( horizon_cos( a, a.bottom_radius + 10.0f ) < 0.0f );
}

TEST_CASE( "apply_atmosphere: 太陽の光をカメラの所の透過率で減らし(夕方ほど赤く暗い)、tint_sun でなければそのまま" )
{
    const auto tinted = []( glm::vec3 to_sun, bool tint ) {
        render::render_view view;
        view.camera.position = glm::vec3( 0.0f, 2.0f, 0.0f );
        view.light.direction = -glm::normalize( to_sun );
        view.light.illuminance = glm::vec3( 10.0f );
        render::apply_atmosphere( { .tint_sun = tint }, view );
        const render::atmosphere_lighting* set = view.parameters.find<render::atmosphere_lighting>();
        REQUIRE( set );
        CHECK( set->sun_illuminance == glm::vec3( 10.0f ) );   // 空は大気の外の照度で描く
        CHECK( glm::length( set->sun_direction - glm::normalize( to_sun ) ) < 1e-5f );
        return view.light.illuminance;
    };
    const glm::vec3 noon = tinted( glm::vec3( 0.2f, 1.0f, 0.0f ), true );
    const glm::vec3 evening = tinted( glm::vec3( 1.0f, 0.05f, 0.0f ), true );
    const glm::vec3 night = tinted( glm::vec3( 1.0f, -0.2f, 0.0f ), true );
    CHECK( noon.r > 8.0f );
    CHECK( noon.b < noon.r );
    CHECK( evening.r < noon.r );
    CHECK( evening.b / evening.r < noon.b / noon.r );
    CHECK( night == glm::vec3( 0.0f ) );
    CHECK( tinted( glm::vec3( 1.0f, 0.05f, 0.0f ), false ) == glm::vec3( 10.0f ) );
}

TEST_CASE( "atmosphere: 大気の値をシェーダーの形にする" )
{
    render::atmosphere_settings s;
    s.planet_radius = 3000.0f;
    s.atmosphere_height = 50.0f;
    s.ozone_width = 20.0f;
    const parameters a = render::to_gpu( s );
    CHECK( a.bottom_radius == 3000.0f );
    CHECK( a.top_radius == 3050.0f );
    CHECK( a.absorption_half_width == 10.0f );
    CHECK( a.rayleigh_density_scale == doctest::Approx( -1.0f / 8.0f ) );
    CHECK( a.mie_extinction == s.mie_scattering + s.mie_absorption );
    const render::atmosphere_lighting lighting{ .parameters = a, .ground_height = 10.0f };
    const glm::vec3 p = render::atmosphere_position( lighting, glm::vec3( 1000.0f, 10.0f, 0.0f ) );
    CHECK( p.x == doctest::Approx( 1.0f ) );
    CHECK( p.y == doctest::Approx( 3000.0f ) );
}

TEST_CASE( "atmosphere_tables: CPU の透過率の表は直接積んだ値と合い、多重散乱は地面の近くで正" )
{
    const parameters a = earth();
    const render::atmosphere_tables tables( a );
    for( const float height : { 0.01f, 2.0f, 30.0f } )
    {
        for( const float mu : { 1.0f, 0.5f, 0.1f } )
        {
            CAPTURE( height );
            CAPTURE( mu );
            const float3 direct = march_transmittance( a, a.bottom_radius + height, mu );
            const glm::vec3 table = tables.transmittance( a.bottom_radius + height, mu );
            for( int c = 0; c < 3; ++c )
            {
                CHECK( table[ c ] == doctest::Approx( direct[ c ] ).epsilon( 0.02 ) );
            }
        }
    }
    const glm::vec3 multiple = tables.multiple_scattering( a.bottom_radius + 0.1f, 0.8f );
    CHECK( multiple.b > 0.0f );
    CHECK( multiple.b > multiple.r );
    CHECK( tables.multiple_scattering( a.bottom_radius + 0.1f, -0.5f ).b < multiple.b );   // 太陽が沈むと減る
}

TEST_CASE( "atmosphere_sky_panorama: 昼は天頂が青く、地平線より下は地面の反射。太陽の照度に比例し、夜は暗い" )
{
    const parameters a = earth();
    const render::atmosphere_tables tables( a );
    const auto panorama_at = [ & ]( const glm::vec3& to_sun, float illuminance ) {
        const render::atmosphere_lighting lighting{ .parameters = a, .sun_direction = glm::normalize( to_sun ), .sun_illuminance = glm::vec3( illuminance ) };
        return render::atmosphere_sky_panorama( tables, lighting, 32, 16 );
    };
    const auto at = []( const render::environment_panorama& p, u32 x, u32 y ) { return p.radiance[ std::size_t{ y } * p.width + x ]; };
    const render::environment_panorama noon = panorama_at( glm::vec3( 0.2f, 1.0f, 0.1f ), 1.0f );
    REQUIRE( noon.width == 32 );
    REQUIRE( noon.radiance.size() == 32u * 16u );
    const glm::vec3 zenith = at( noon, 0, 0 );
    CHECK( zenith.b > zenith.g );
    CHECK( zenith.g > zenith.r );
    const glm::vec3 ground = at( noon, 0, 15 );
    CHECK( ground.r > 0.0f );   // 地面の反射(灰色の地面に照らされた光)
    CHECK( ground.r / ground.b > zenith.r / zenith.b );

    const render::environment_panorama brighter = panorama_at( glm::vec3( 0.2f, 1.0f, 0.1f ), 4.0f );
    CHECK( at( brighter, 0, 0 ).b == doctest::Approx( zenith.b * 4.0f ).epsilon( 1e-4 ) );
    const render::environment_panorama night = panorama_at( glm::vec3( 0.2f, -1.0f, 0.1f ), 1.0f );
    CHECK( at( night, 0, 0 ).b < zenith.b * 1e-3f );
}
