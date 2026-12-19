#include "ne/terrain/far_layer.h"

#include <cmath>

namespace ne::terrain
{
    namespace
    {
        // value が step の整数倍か(浮動小数の誤差を許す)
        bool multiple_of( double value, double step ) noexcept
        {
            const double n = value / step;
            return std::abs( n - std::round( n ) ) < 1e-6;
        }
    }

    float far_layer_aligned_spacing( const height_field_desc& inner, const height_field_desc& layer ) noexcept
    {
        if( inner.spacing <= 0.0f || layer.spacing <= 0.0f )
        {
            return 0.0f;
        }
        const double ratio = double( layer.spacing ) / double( inner.spacing );
        if( ratio < 1.0 || !multiple_of( std::log2( ratio ), 1.0 ) )
        {
            return 0.0f;
        }
        // 内側の層の縁(x, z の両側)
        const double inner_size[ 2 ] = { double( inner.cells_x ) * inner.spacing, double( inner.cells_z ) * inner.spacing };
        const double offset[ 2 ] = { double( inner.origin.x ) - layer.origin.x, double( inner.origin.y ) - layer.origin.y };
        float aligned = 0.0f;
        for( double spacing = layer.spacing; spacing < 1.0e7; spacing *= 2.0 )
        {
            const double pair = 2.0 * spacing;   // 偶数番目の頂点の間隔
            for( int axis = 0; axis < 2; ++axis )
            {
                // 縁が層の格子の偶数番目、内側の層の格子(原点から)の偶数番目
                if( !multiple_of( offset[ axis ], pair ) || !multiple_of( offset[ axis ] + inner_size[ axis ], pair ) || !multiple_of( inner_size[ axis ], pair ) )
                {
                    return aligned;
                }
            }
            aligned = float( spacing );
        }
        return aligned;
    }
}
