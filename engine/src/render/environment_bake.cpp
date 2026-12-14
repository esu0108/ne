#include "ne/render/environment_bake.h"

#include "ne/interop/sampling.h"

#include <glm/gtc/packing.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <numbers>

namespace ne::render
{
    namespace
    {
        namespace sampling = shader::sampling;

        constexpr float pi = std::numbers::pi_v<float>;
        constexpr u32 face_count = 6;
        constexpr float sample_lod_bias = 1.0f;   // 見本の受け持つ立体角より 1 段粗い mip を読む(ne_cook と同じ)

        // パノラマの mip(2 × 2 の平均で 1 × 1 まで)
        struct panorama_level
        {
            u32 width = 0;
            u32 height = 0;
            std::vector<glm::vec3> radiance;

            const glm::vec3& at( u32 x, u32 y ) const noexcept { return radiance[ std::size_t{ y } * width + x ]; }
        };

        std::vector<panorama_level> panorama_mips( const environment_panorama& panorama )
        {
            std::vector<panorama_level> levels;
            levels.push_back( { panorama.width, panorama.height, panorama.radiance } );
            while( levels.back().width > 1 || levels.back().height > 1 )
            {
                const panorama_level& source = levels.back();
                panorama_level next{ std::max( source.width / 2, 1u ), std::max( source.height / 2, 1u ), {} };
                next.radiance.resize( std::size_t{ next.width } * next.height );
                for( u32 y = 0; y < next.height; ++y )
                {
                    for( u32 x = 0; x < next.width; ++x )
                    {
                        const u32 x0 = std::min( x * 2, source.width - 1 );
                        const u32 x1 = std::min( x * 2 + 1, source.width - 1 );
                        const u32 y0 = std::min( y * 2, source.height - 1 );
                        const u32 y1 = std::min( y * 2 + 1, source.height - 1 );
                        next.radiance[ std::size_t{ y } * next.width + x ] =
                            ( source.at( x0, y0 ) + source.at( x1, y0 ) + source.at( x0, y1 ) + source.at( x1, y1 ) ) * 0.25f;
                    }
                }
                levels.push_back( std::move( next ) );
            }
            return levels;
        }

        // 1 つの mip の双線形(u は繰り返し、v は端の画素で止める)
        glm::vec3 sample_level( const panorama_level& level, const glm::vec2& uv ) noexcept
        {
            const glm::vec2 p = uv * glm::vec2( static_cast<float>( level.width ), static_cast<float>( level.height ) ) - 0.5f;
            const glm::vec2 base = glm::floor( p );
            const glm::vec2 f = p - base;
            const int w = static_cast<int>( level.width );
            const int h = static_cast<int>( level.height );
            const int x0 = ( ( static_cast<int>( base.x ) % w ) + w ) % w;
            const int x1 = ( x0 + 1 ) % w;
            const int y0 = std::clamp( static_cast<int>( base.y ), 0, h - 1 );
            const int y1 = std::clamp( static_cast<int>( base.y ) + 1, 0, h - 1 );
            const auto at = [ & ]( int x, int y ) { return level.at( static_cast<u32>( x ), static_cast<u32>( y ) ); };
            return glm::mix( glm::mix( at( x0, y0 ), at( x1, y0 ), f.x ), glm::mix( at( x0, y1 ), at( x1, y1 ), f.x ), f.y );
        }

        // 向き d の、立体角 solid_angle の広さで平均した放射輝度(広さの一辺を縦の画素で測って mip を選ぶ。ne_cook と同じ)
        glm::vec3 panorama_radiance( const std::vector<panorama_level>& levels, const glm::vec3& d, float solid_angle, float lod_bias ) noexcept
        {
            const float lod = std::log2( std::sqrt( solid_angle ) * static_cast<float>( levels.front().height ) / pi ) + lod_bias;
            const float clamped = std::clamp( lod, 0.0f, static_cast<float>( levels.size() - 1 ) );
            const std::size_t mip = static_cast<std::size_t>( clamped );
            const std::size_t next = std::min( mip + 1, levels.size() - 1 );
            const glm::vec2 uv = sampling::panorama_uv( d );
            const glm::vec3 a = sample_level( levels[ mip ], uv );
            return mip == next ? a : glm::mix( a, sample_level( levels[ next ], uv ), clamped - static_cast<float>( mip ) );
        }

        // GGX で重要度サンプリングした放射輝度(N = V = R)
        glm::vec3 prefiltered_radiance( const std::vector<panorama_level>& levels, const glm::vec3& n, float roughness, u32 sample_count ) noexcept
        {
            const float alpha = roughness * roughness;
            const sampling::tangent_basis basis = sampling::tangent_frame( n );
            glm::vec3 sum( 0.0f );
            float weight = 0.0f;
            for( u32 i = 0; i < sample_count; ++i )
            {
                const glm::vec3 h_local = sampling::sample_ggx( sampling::hammersley( i, sample_count ), alpha );
                const glm::vec3 h = sampling::from_tangent( basis, n, h_local );
                const glm::vec3 l = 2.0f * glm::dot( n, h ) * h - n;
                const float n_dot_l = glm::dot( n, l );
                if( n_dot_l <= 0.0f )
                {
                    continue;
                }
                // pdf( l ) = D( h ) ÷ 4(v = n)。1 つの見本が受け持つ立体角は 1 ÷ ( 数 × pdf )
                const float pdf = sampling::ggx_distribution( h_local.z, alpha ) * 0.25f;
                const float solid_angle = 1.0f / ( static_cast<float>( sample_count ) * pdf + 1e-6f );
                sum += panorama_radiance( levels, glm::normalize( l ), solid_angle, sample_lod_bias ) * n_dot_l;
                weight += n_dot_l;
            }
            return weight > 0.0f ? sum / weight : glm::vec3( 0.0f );
        }

        // 照度 ÷ π の SH(パノラマの画素の立体角で積み、余弦で畳み込む)
        std::array<glm::vec3, shader::sh9_count> irradiance_sh( const environment_panorama& panorama )
        {
            std::array<glm::vec3, shader::sh9_count> radiance_sh = {};
            const float cell = ( 2.0f * pi / static_cast<float>( panorama.width ) ) * ( pi / static_cast<float>( panorama.height ) );
            for( u32 y = 0; y < panorama.height; ++y )
            {
                const float v = ( static_cast<float>( y ) + 0.5f ) / static_cast<float>( panorama.height );
                const float solid_angle = cell * std::sin( v * pi );
                for( u32 x = 0; x < panorama.width; ++x )
                {
                    const glm::vec3 d = sampling::panorama_direction( { ( static_cast<float>( x ) + 0.5f ) / static_cast<float>( panorama.width ), v } );
                    const shader::sh9_basis basis = shader::sh9_basis_at( d );
                    const glm::vec3 weighted = panorama.radiance[ std::size_t{ y } * panorama.width + x ] * solid_angle;
                    for( u32 k = 0; k < shader::sh9_count; ++k )
                    {
                        radiance_sh[ k ] += weighted * basis.value[ k ];
                    }
                }
            }
            // 余弦の畳み込み ÷ π(バンドごとに 1、2/3、1/4)
            constexpr std::array<float, shader::sh9_count> band = { 1.0f, 2.0f / 3.0f, 2.0f / 3.0f, 2.0f / 3.0f, 0.25f, 0.25f, 0.25f, 0.25f, 0.25f };
            for( u32 k = 0; k < shader::sh9_count; ++k )
            {
                radiance_sh[ k ] *= band[ k ];
            }
            return radiance_sh;
        }
    }

    std::size_t baked_texel_offset( const baked_environment& environment, u32 face, u32 mip ) noexcept
    {
        std::size_t face_texels = 0;
        std::size_t before = 0;
        for( u32 m = 0; m < environment.mip_count; ++m )
        {
            const std::size_t size = std::max( environment.face_size >> m, 1u );
            if( m == mip )
            {
                before = face_texels;
            }
            face_texels += size * size;
        }
        return ( face * face_texels + before ) * 4;
    }

    baked_environment bake_environment( const environment_panorama& panorama, const environment_bake_settings& settings )
    {
        baked_environment out;
        out.face_size = std::max( settings.face_size, 1u );
        out.mip_count = static_cast<u32>( std::bit_width( out.face_size ) );
        out.irradiance_sh = irradiance_sh( panorama );
        out.texels.resize( baked_texel_offset( out, face_count, 0 ) );

        const std::vector<panorama_level> levels = panorama_mips( panorama );
        for( u32 face = 0; face < face_count; ++face )
        {
            for( u32 mip = 0; mip < out.mip_count; ++mip )
            {
                const u32 size = std::max( out.face_size >> mip, 1u );
                const float roughness = out.mip_count > 1 ? static_cast<float>( mip ) / static_cast<float>( out.mip_count - 1 ) : 0.0f;
                u16* texel = out.texels.data() + baked_texel_offset( out, face, mip );
                for( u32 y = 0; y < size; ++y )
                {
                    for( u32 x = 0; x < size; ++x )
                    {
                        const sampling::cube_texel cube = sampling::cube_texel_at( face, x, y, size );
                        const glm::vec3 radiance = mip == 0 ? panorama_radiance( levels, cube.direction, cube.solid_angle, 0.0f )
                                                            : prefiltered_radiance( levels, cube.direction, roughness, settings.sample_count );
                        const glm::vec3 clamped = glm::clamp( radiance, 0.0f, 65504.0f );   // 半精度の範囲
                        texel[ 0 ] = glm::packHalf1x16( clamped.r );
                        texel[ 1 ] = glm::packHalf1x16( clamped.g );
                        texel[ 2 ] = glm::packHalf1x16( clamped.b );
                        texel[ 3 ] = glm::packHalf1x16( 1.0f );
                        texel += 4;
                    }
                }
            }
        }
        return out;
    }
}
