#pragma once

// 数学の補助関数(GLM)。座標系は右手系・Y 軸が上。深度は reversed-Z(近くが 1、遠くが 0)。

#include "ne/core/types.h"

#include <glm/glm.hpp>

#include <array>
#include <cmath>

namespace ne::math
{
    inline constexpr float pi = 3.14159265358979323846f;

    // 時定数 time_constant(秒)で目標へ指数的に近づけるとき、delta_time 秒で縮める差の割合(フレームの速さによらず同じ動き)。
    // time_constant <= 0 ならすぐ(1)、delta_time <= 0 なら進まない(0)
    inline float damp_factor( float delta_time, float time_constant ) noexcept
    {
        if( time_constant <= 0.0f )
        {
            return 1.0f;
        }
        return delta_time > 0.0f ? 1.0f - std::exp( -delta_time / time_constant ) : 0.0f;
    }

    // value を target へ近づける(差を damp_factor の割合だけ縮める)
    template <class T>
    T damp( const T& value, const T& target, float delta_time, float time_constant ) noexcept
    {
        return value + ( target - value ) * damp_factor( delta_time, time_constant );
    }

    // 正の値を対数で近づける(拡大率や距離: 大きくするのも小さくするのも同じ速さに見える)
    inline float damp_log( float value, float target, float delta_time, float time_constant ) noexcept
    {
        return std::exp( damp( std::log( value ), std::log( target ), delta_time, time_constant ) );
    }

    // 右手系・reversed-Z・遠方無限の透視投影。
    // ビュー空間の z = -near_z で深度 1、無限遠で深度 0 になる(深度テストは GREATER_EQUAL)。
    inline glm::mat4 perspective_reversed_z( float fovy_radians, float aspect, float near_z )
    {
        const float f = 1.0f / std::tan( fovy_radians * 0.5f );
        glm::mat4 m( 0.0f );   // GLM は列優先: m[ 列 ][ 行 ]
        m[ 0 ][ 0 ] = f / aspect;
        m[ 1 ][ 1 ] = f;
        m[ 2 ][ 3 ] = -1.0f;   // w = -z
        m[ 3 ][ 2 ] = near_z;  // z = near
        return m;
    }

    // 右手系・reversed-Z の、遠い面のある透視投影(点光源・スポットライトのシャドウマップ)。
    // ビュー空間の z = -near_z で深度 1、z = -far_z で深度 0
    inline glm::mat4 perspective_reversed_z( float fovy_radians, float aspect, float near_z, float far_z )
    {
        glm::mat4 m = perspective_reversed_z( fovy_radians, aspect, near_z );
        const float scale = near_z / ( far_z - near_z );
        m[ 2 ][ 2 ] = scale;           // 深度 = ( far ÷ 距離 − 1 ) × scale
        m[ 3 ][ 2 ] = far_z * scale;
        return m;
    }

    // 画面の長方形(ピクセル。左上が原点、y は下向き)だけを [-1, 1] に移す行列。射影の前に掛けると、その長方形を
    // 描く先いっぱいに描ける(gluPickMatrix の長方形版。1 ピクセルなら picking の行列)
    inline glm::mat4 crop_matrix( glm::vec2 origin, glm::vec2 size, glm::vec2 viewport )
    {
        // 長方形の中心の NDC(D3D は上が +y)を原点に移し、長方形の幅を [-1, 1] に広げる
        const glm::vec2 center( 2.0f * ( origin.x + size.x * 0.5f ) / viewport.x - 1.0f, 1.0f - 2.0f * ( origin.y + size.y * 0.5f ) / viewport.y );
        const glm::vec2 scale = viewport / size;
        glm::mat4 m( 1.0f );
        m[ 0 ][ 0 ] = scale.x;
        m[ 1 ][ 1 ] = scale.y;
        m[ 3 ][ 0 ] = -center.x * scale.x;
        m[ 3 ][ 1 ] = -center.y * scale.y;
        return m;
    }

    // HLSL の row_major float3x4 に渡すアフィン変換(4x4 の上3行、行ごとに並べた12個の float)
    struct affine_rows
    {
        float rows[ 3 ][ 4 ];
    };

    inline affine_rows to_affine_rows( const glm::mat4& m )
    {
        affine_rows out;
        for( int r = 0; r < 3; ++r )
        {
            for( int c = 0; c < 4; ++c )
            {
                out.rows[ r ][ c ] = m[ c ][ r ];
            }
        }
        return out;
    }

    // 軸に沿った箱(最小の角と最大の角)
    struct box
    {
        glm::vec3 min = glm::vec3( 0.0f );
        glm::vec3 max = glm::vec3( 0.0f );

        glm::vec3 center() const noexcept { return ( min + max ) * 0.5f; }
        float radius() const noexcept { return glm::length( max - min ) * 0.5f; }   // 外接球の半径

        // 8 つの角の index 番目(index の 1・2・4 のビットが立っていれば、x・y・z は max の側)
        glm::vec3 corner( u32 index ) const noexcept
        {
            return { ( index & 1u ) ? max.x : min.x, ( index & 2u ) ? max.y : min.y, ( index & 4u ) ? max.z : min.z };
        }

        // 内側が重なる(面が接するだけなら重ならない)
        bool overlaps( const box& other ) const noexcept
        {
            return glm::all( glm::lessThan( min, other.max ) ) && glm::all( glm::lessThan( other.min, max ) );
        }

        // 両方を囲む箱
        box merged( const box& other ) const noexcept { return { glm::min( min, other.min ), glm::max( max, other.max ) }; }
    };

    // 箱 b を行列 m で移し、それを囲む軸に沿った箱にする(8 つの角を移して囲む)
    inline box transform_box( const glm::mat4& m, const box& b ) noexcept
    {
        const glm::vec3 first( m * glm::vec4( b.corner( 0 ), 1.0f ) );
        box moved{ first, first };
        for( u32 index = 1; index < 8; ++index )
        {
            const glm::vec3 p( m * glm::vec4( b.corner( index ), 1.0f ) );
            moved.min = glm::min( moved.min, p );
            moved.max = glm::max( moved.max, p );
        }
        return moved;
    }

    // 視錐台。平面は (法線, d) で、内側が dot( 法線, p ) + d >= 0。法線は正規化済み
    struct frustum
    {
        std::array<glm::vec4, 6> planes;   // 視錐台の 6 つの面(左・右・下・上・近・遠の順)
    };

    // Halton 列の index 番目(1 から)。base は素数。0〜1 に一様に散らばる(TAA のジッターなど)
    inline float halton( u32 index, u32 base )
    {
        float out = 0.0f;
        float fraction = 1.0f;
        while( index > 0 )
        {
            fraction /= static_cast<float>( base );
            out += fraction * static_cast<float>( index % base );
            index /= base;
        }
        return out;
    }

    // ビュー射影行列(clip = M * world)から視錐台の平面を取り出す(Gribb-Hartmann)。
    // reversed-Z(近くが 1、遠くが 0)の深度範囲を前提にする。遠方無限の射影では遠平面が
    // 退化するので、常に内側になる平面 (0, 0, 0, 1) にする
    inline frustum extract_frustum( const glm::mat4& view_projection )
    {
        const auto row = [ & ]( int i ) {
            return glm::vec4( view_projection[ 0 ][ i ], view_projection[ 1 ][ i ], view_projection[ 2 ][ i ],
                              view_projection[ 3 ][ i ] );
        };
        const glm::vec4 r0 = row( 0 );
        const glm::vec4 r1 = row( 1 );
        const glm::vec4 r2 = row( 2 );
        const glm::vec4 r3 = row( 3 );

        frustum out;
        out.planes = { r3 + r0,    // 左:   x >= -w
                          r3 - r0,    // 右:   x <=  w
                          r3 + r1,    // 下:   y >= -w
                          r3 - r1,    // 上:   y <=  w
                          r3 - r2,    // 近:   z <=  w(reversed-Z で深度 1)
                          r2 };       // 遠:   z >=  0
        for( glm::vec4& plane : out.planes )
        {
            const float length = glm::length( glm::vec3( plane ) );
            plane = length > 1e-6f ? plane / length : glm::vec4( 0.0f, 0.0f, 0.0f, 1.0f );
        }
        return out;
    }
}
