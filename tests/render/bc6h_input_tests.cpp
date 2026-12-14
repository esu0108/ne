// BC6H に圧縮する色の範囲(ne/interop/bc6h.h。シェーダーの bc6h_encode_block() が圧縮の前に通す)

#include "ne/interop/bc6h.h"

#include <doctest/doctest.h>

#include <cmath>
#include <limits>

using namespace ne;

TEST_CASE( "bc6h_input: 範囲内の値はそのまま、負と NaN は 0、65504 を超える値と +∞ は 65504 にする" )
{
    using shader::bc6h_input_channel;
    constexpr float inf = std::numeric_limits<float>::infinity();
    constexpr float nan = std::numeric_limits<float>::quiet_NaN();

    CHECK( bc6h_input_channel( 0.0f ) == 0.0f );
    CHECK( bc6h_input_channel( 1.5f ) == 1.5f );
    CHECK( bc6h_input_channel( 65504.0f ) == 65504.0f );
    CHECK( bc6h_input_channel( 65505.0f ) == 65504.0f );
    CHECK( bc6h_input_channel( 1.0e30f ) == 65504.0f );
    CHECK( bc6h_input_channel( inf ) == 65504.0f );
    CHECK( bc6h_input_channel( -0.25f ) == 0.0f );
    CHECK( bc6h_input_channel( -inf ) == 0.0f );
    CHECK( bc6h_input_channel( nan ) == 0.0f );
    CHECK( bc6h_input_channel( -nan ) == 0.0f );

    const shader::float3 c = shader::bc6h_input( shader::float3( nan, 2.0f, 1.0e6f ) );
    CHECK( c.x == 0.0f );
    CHECK( c.y == 2.0f );
    CHECK( c.z == shader::bc6h_max_value );
}
