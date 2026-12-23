// 遮蔽カリングの判定(ne/interop/occlusion.h。シェーダーの ne_occluded() と同じコード)
#include <doctest/doctest.h>

#include "ne/core/math.h"

#include "ne/interop/occlusion.h"
#include "ne/interop/screen_trace.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

using namespace ne;

namespace
{
    // 深度の画像と、一番奥の深度のピラミッド(depth_pyramid.hlsl と同じ形: 端の外は端の値)
    struct depth_image
    {
        glm::mat4 view_projection{ 1.0f };
        glm::uvec2 size{ 0u };
        std::vector<std::vector<float>> levels;   // 0 が画像、m + 1 が mip m

        glm::uvec2 level_size( u32 level ) const
        {
            return { shader::screen_trace::level_size( size.x, level ), shader::screen_trace::level_size( size.y, level ) };
        }
        void build()
        {
            const u32 count = shader::screen_trace::pyramid_levels( size.x, size.y );
            for( u32 level = 1; level <= count; ++level )
            {
                const glm::uvec2 from = level_size( level - 1 );
                const glm::uvec2 to = level_size( level );
                std::vector<float> cells( std::size_t( to.x ) * to.y );
                for( u32 y = 0; y < to.y; ++y )
                {
                    for( u32 x = 0; x < to.x; ++x )
                    {
                        const auto at = [ & ]( u32 i, u32 j ) {
                            return levels[ level - 1 ][ std::size_t( std::min( j, from.y - 1 ) ) * from.x + std::min( i, from.x - 1 ) ];
                        };
                        cells[ std::size_t( y ) * to.x + x ] = std::min( { at( 2 * x, 2 * y ), at( 2 * x + 1, 2 * y ), at( 2 * x, 2 * y + 1 ), at( 2 * x + 1, 2 * y + 1 ) } );
                    }
                }
                levels.push_back( std::move( cells ) );
            }
        }
    };

    struct pyramid
    {
        const depth_image* image;
        glm::vec4 clip( glm::vec3 world ) const { return image->view_projection * glm::vec4( world, 1.0f ); }
        glm::vec2 viewport() const { return glm::vec2( image->size ); }
        glm::uvec3 size( u32 mip ) const { return { image->level_size( mip + 1 ), static_cast<u32>( image->levels.size() - 1 ) }; }
        float farthest( glm::uvec2 cell, u32 mip ) const
        {
            return image->levels[ mip + 1 ][ std::size_t( cell.y ) * image->level_size( mip + 1 ).x + cell.x ];
        }
    };
}

TEST_CASE( "shader::occlusion: 隠れているとした球は、どのピクセルでも先に描いた深度より奥にある" )
{
    depth_image image;
    image.size = { 333, 187 };   // 2 の倍数でない
    image.view_projection = math::perspective_reversed_z( glm::radians( 50.0f ), 333.0f / 187.0f, 0.5f );   // 原点から −z を見る
    std::mt19937 random( 7 );
    std::uniform_real_distribution<float> unit( 0.0f, 1.0f );

    // 先に描いた物: 距離のちがう長方形(残りは空 = 0)
    std::vector<float> depth( std::size_t( image.size.x ) * image.size.y, 0.0f );
    for( int n = 0; n < 40; ++n )
    {
        const u32 x0 = static_cast<u32>( random() ) % image.size.x;
        const u32 y0 = static_cast<u32>( random() ) % image.size.y;
        const u32 x1 = std::min( x0 + 20u + static_cast<u32>( random() ) % 120u, image.size.x );
        const u32 y1 = std::min( y0 + 20u + static_cast<u32>( random() ) % 80u, image.size.y );
        const float z = 0.5f / ( 20.0f + 80.0f * unit( random ) );
        for( u32 y = y0; y < y1; ++y )
        {
            for( u32 x = x0; x < x1; ++x )
            {
                depth[ std::size_t( y ) * image.size.x + x ] = std::max( depth[ std::size_t( y ) * image.size.x + x ], z );
            }
        }
    }
    image.levels.push_back( depth );
    image.build();

    int hidden = 0;
    int missed = 0;   // 全部隠れているのに、隠れていないとした数
    bool wrong = false;
    for( int n = 0; n < 4000; ++n )
    {
        const float distance = 10.0f + 190.0f * unit( random );
        const glm::vec3 center( ( unit( random ) * 2.0f - 1.0f ) * distance * 0.8f, ( unit( random ) * 2.0f - 1.0f ) * distance * 0.45f, -distance );
        const float radius = 0.2f + 6.0f * unit( random );
        const bool occluded = shader::occlusion::occluded( pyramid{ &image }, glm::vec4( center, radius ) );
        // 球の表面の点を画面へ写し、見えるものがあるか
        bool seen = false;
        bool on_screen = false;
        for( int k = 0; k < 400; ++k )
        {
            const float y = 1.0f - 2.0f * ( static_cast<float>( k ) + 0.5f ) / 400.0f;
            const float around = 2.3999632f * static_cast<float>( k );
            const float r = std::sqrt( 1.0f - y * y );
            const glm::vec4 clip = image.view_projection * glm::vec4( center + radius * glm::vec3( r * std::cos( around ), y, r * std::sin( around ) ), 1.0f );
            if( clip.w <= 0.5f )
            {
                continue;
            }
            const glm::vec2 pixel( ( clip.x / clip.w * 0.5f + 0.5f ) * 333.0f, ( 0.5f - clip.y / clip.w * 0.5f ) * 187.0f );
            if( pixel.x < 0.0f || pixel.y < 0.0f || pixel.x >= 333.0f || pixel.y >= 187.0f )
            {
                continue;
            }
            on_screen = true;
            seen = seen || clip.z / clip.w >= depth[ std::size_t( pixel.y ) * image.size.x + static_cast<u32>( pixel.x ) ];
        }
        wrong = wrong || ( occluded && seen );
        hidden += occluded && on_screen ? 1 : 0;
        missed += !occluded && on_screen && !seen ? 1 : 0;
    }
    CHECK_FALSE( wrong );
    CHECK( hidden > 200 );
    CHECK( missed < hidden * 3 );   // 控えめだが、役に立つだけは捨てる
    // カメラの後ろへ回る球と、画面のほとんどを覆う球は調べない(隠れていない)
    CHECK_FALSE( shader::occlusion::occluded( pyramid{ &image }, glm::vec4( 0.0f, 0.0f, 0.0f, 2.0f ) ) );
}
