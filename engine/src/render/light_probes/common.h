#pragma once

// ライトプローブ(ne/render/light_probes.h)の内部で共有する小さな関数。planner の部品(このフォルダ)と
// render/light_probes.cpp の公開の関数が使う

#include "ne/render/light_probe_planner.h"

#include "ne/interop/light_probes.h"

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/packing.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <optional>
#include <span>
#include <tuple>
#include <vector>

namespace ne::render::light_probe_detail
{
    namespace lpf = asset::light_probe_format;

    inline constexpr u32 brick_size = lpf::brick_size;
    inline constexpr u32 brick_probes = lpf::brick_probes;
    inline constexpr u32 no_slot = shader::light_probe_no_slot;
    inline constexpr float match_tolerance = 1e-3f;   // ファイルのボリュームと同じとみなす差(メートル・行列の要素)

    // ---- 静的な物のマーカー(小さい順に並べて、集合として比べる)

    inline auto signature_tie( const lpf::static_signature& s ) noexcept
    {
        return std::tie( s.center[ 0 ], s.center[ 1 ], s.center[ 2 ], s.radius, s.hash );
    }

    inline bool signature_less( const lpf::static_signature& a, const lpf::static_signature& b ) noexcept
    {
        return signature_tie( a ) < signature_tie( b );
    }

    struct signature_order
    {
        bool operator()( const lpf::static_signature& a, const lpf::static_signature& b ) const noexcept { return signature_less( a, b ); }
    };

    inline glm::vec3 center_of( const lpf::static_signature& s ) noexcept
    {
        return glm::vec3( static_cast<float>( s.center[ 0 ] ), static_cast<float>( s.center[ 1 ] ), static_cast<float>( s.center[ 2 ] ) ) * 0.001f;
    }

    inline float radius_of( const lpf::static_signature& s ) noexcept { return static_cast<float>( s.radius ) * 0.001f; }

    // 小さい順に並んだ a から b にあるものを除いた残り(同じものが複数あれば数ごとに)
    inline std::vector<lpf::static_signature> difference( std::span<const lpf::static_signature> a, std::span<const lpf::static_signature> b )
    {
        std::vector<lpf::static_signature> out;
        std::ranges::set_difference( a, b, std::back_inserter( out ), signature_less );
        return out;
    }

    // ---- ボリュームの形

    inline bool nearly_equal( const glm::mat4& a, const glm::mat4& b ) noexcept
    {
        for( int c = 0; c < 4; ++c )
        {
            if( glm::any( glm::greaterThan( glm::abs( a[ c ] - b[ c ] ), glm::vec4( match_tolerance ) ) ) )
            {
                return false;
            }
        }
        return true;
    }

    inline bool nearly_equal( glm::vec3 a, glm::vec3 b ) noexcept
    {
        return glm::all( glm::lessThanEqual( glm::abs( a - b ), glm::vec3( match_tolerance ) ) );
    }

    inline u64 product( glm::uvec3 v ) noexcept { return u64{ v.x } * v.y * v.z; }

    inline float axis_length( const glm::mat4& world, glm::vec3 box, int axis ) noexcept { return glm::length( glm::vec3( world[ axis ] ) ) * box[ axis ]; }

    // 長さ length に間隔 spacing で並べるプローブの数(四捨五入。1 〜 max_axis_probes)
    inline u32 axis_count( float length, float spacing ) noexcept
    {
        const float n = std::round( length / spacing );
        return std::isfinite( n ) ? static_cast<u32>( std::clamp( n, 1.0f, static_cast<float>( lpf::max_axis_probes ) ) ) : 1u;
    }

    // 単位のボリューム([0, 1]³)→ ワールド
    inline glm::mat4 unit_to_world( const glm::mat4& world, glm::vec3 size ) noexcept
    {
        return world * glm::scale( glm::mat4( 1.0f ), size ) * glm::translate( glm::mat4( 1.0f ), glm::vec3( -0.5f ) );
    }

    // ---- ワールドの軸に沿ったボックス

    // ボリュームのローカルの [lo, hi] をワールドの軸に沿って囲む
    inline light_probe_bounds world_bounds( const glm::mat4& world, glm::vec3 lo, glm::vec3 hi ) noexcept
    {
        light_probe_bounds box{ glm::vec3( INFINITY ), glm::vec3( -INFINITY ) };
        for( u32 i = 0; i < 8; ++i )
        {
            const glm::vec3 corner( ( i & 1u ) ? hi.x : lo.x, ( i & 2u ) ? hi.y : lo.y, ( i & 4u ) ? hi.z : lo.z );
            const glm::vec3 p = glm::vec3( world * glm::vec4( corner, 1.0f ) );
            box.min = glm::min( box.min, p );
            box.max = glm::max( box.max, p );
        }
        return box;
    }

    inline bool touches( const light_probe_bounds& box, glm::vec3 center, float radius ) noexcept
    {
        return glm::all( glm::greaterThanEqual( center + radius, box.min ) ) && glm::all( glm::lessThanEqual( center - radius, box.max ) );
    }

    inline void merge( std::optional<light_probe_bounds>& into, const light_probe_bounds& box ) noexcept
    {
        into = into ? light_probe_bounds{ glm::min( into->min, box.min ), glm::max( into->max, box.max ) } : box;
    }

    // ---- 粗い代わり

    inline std::array<u16, 4> pack_half4( glm::vec3 v ) noexcept
    {
        return { glm::packHalf1x16( v.x ), glm::packHalf1x16( v.y ), glm::packHalf1x16( v.z ), 0 };
    }

    // 6 軸の照度 ÷ π を GPU の並び(half4 × 6)にする
    inline shader::light_probe_ambient pack_ambient( const std::array<glm::vec3, 6>& axes ) noexcept
    {
        shader::light_probe_ambient packed = {};
        for( std::size_t axis = 0; axis < 6; ++axis )
        {
            const std::array<u16, 4> h = pack_half4( axes[ axis ] );
            packed.axes[ axis ] = glm::uvec2( u32{ h[ 0 ] } | ( u32{ h[ 1 ] } << 16 ), u32{ h[ 2 ] } | ( u32{ h[ 3 ] } << 16 ) );
        }
        return packed;
    }
}
