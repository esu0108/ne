#include "grass_rings.h"

#include "interop/terrain.h"

#include <algorithm>
#include <cmath>

namespace ne::terrain
{
    namespace
    {
        // 葉の束が覆う面積 ÷( 幅 × 長さ ): 切り抜きの決まり(shader::terrain_grass::strand_cover())を、束の高さ・葉の長さ・葉のずれについて平均する。
        // 束は扇の形なので、高さ along の所の幅は along に比例する。葉が持ち分の外へはみ出す分は描かれない(terrain_grass.hlsl の grass_strand())
        float bundle_shape()
        {
            constexpr int heights = 128, tops = 16, offsets = 8;
            double sum = 0.0;
            for( int i = 0; i < heights; ++i )
            {
                const float along = ( float( i ) + 0.5f ) / float( heights );
                for( int j = 0; j < tops; ++j )
                {
                    const float top = std::lerp( shader::terrain_grass_strand_top_min, 1.0f, ( float( j ) + 0.5f ) / float( tops ) );
                    const float half_width = 0.5f * shader::terrain_grass::strand_cover( along, top );
                    for( int k = 0; k < offsets; ++k )
                    {
                        const float center = 0.5f + ( ( float( k ) + 0.5f ) / float( offsets ) - 0.5f ) * shader::terrain_grass_strand_wander;
                        sum += along * std::max( std::min( center + half_width, 1.0f ) - std::max( center - half_width, 0.0f ), 0.0f );
                    }
                }
            }
            return float( sum / double( heights * tops * offsets ) );
        }
    }

    float grass_leaf_shape( u32 leaf_kind, u32 segments )
    {
        if( leaf_kind == shader::terrain_grass_leaf_bundle )
        {
            static const float shape = bundle_shape();
            return shape;
        }
        // 節ごとの台形と、先の三角形
        const auto width_at = [ & ]( u32 level ) { return shader::terrain_grass::blade_width( float( level ) / float( segments ) ); };
        float area = 0.5f * width_at( segments - 1u );
        for( u32 level = 0; level + 1u < segments; ++level )
        {
            area += 0.5f * ( width_at( level ) + width_at( level + 1u ) );
        }
        return area / float( segments );
    }

    float grass_ring_amount( u32 k )
    {
        return std::pow( 2.0f, float( k ) * shader::terrain_grass_amount_power );
    }

    std::vector<grass_ring> make_grass_rings( const grass_look& look )
    {
        const u32 count = std::min( look.rings, 8u );
        const u32 base_blades = std::max( look.blades, 1u );
        const u32 base_vertices = shader::terrain_grass::leaf_vertices( shader::terrain_grass_leaf_blade, shader::terrain_grass_segments );
        const float base_shape = grass_leaf_shape( shader::terrain_grass_leaf_blade, shader::terrain_grass_segments );
        std::vector<grass_ring> rings;
        rings.reserve( count );
        for( u32 k = 0; k < count; ++k )
        {
            grass_ring ring;
            const float scale = float( 1u << k );
            // 形: 節を輪ごとに半分に。1 つになったら葉の束
            ring.segments = std::max( shader::terrain_grass_segments >> k, 1u );
            ring.leaf_kind = ring.segments > 1u ? shader::terrain_grass_leaf_blade : shader::terrain_grass_leaf_bundle;
            // 数: 株 1 つの頂点の数を輪 2 つで半分にし、その頂点で描けるだけの葉
            const float vertices = float( base_blades * base_vertices ) / std::pow( scale, shader::terrain_grass_ring_blades_power );
            ring.blades = std::max( u32( std::round( vertices / float( shader::terrain_grass::leaf_vertices( ring.leaf_kind, ring.segments ) ) ) ), 1u );
            // 幅: 葉の量(葉の数 × 幅 × 形 ÷ 間隔²)が grass_ring_amount( k ) 倍になるように
            ring.spacing = look.spacing * scale;
            ring.width = look.width * grass_ring_amount( k ) * scale * scale * ( float( base_blades ) / float( ring.blades ) ) *
                         ( base_shape / grass_leaf_shape( ring.leaf_kind, ring.segments ) );
            ring.inner_radius = k == 0 ? 0.0f : look.radius * scale * 0.5f;
            ring.outer_radius = look.radius * scale;
            ring.keep_end = k + 1 < count ? grass_ring_amount( k + 1 ) / grass_ring_amount( k ) : 1.0f;   // 一番外は fade で消すので間引かない
            ring.clump_scale = scale;
            rings.push_back( ring );
        }
        return rings;
    }
}
