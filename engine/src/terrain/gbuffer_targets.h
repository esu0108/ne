#pragma once

// ne.terrain・ne.terrain_grass・ne.foliage が GBuffer に描き足す先(ne/render/slots.h の「描き足し」)。terrain の中だけで使う

#include "ne/render/render_graph.h"
#include "ne/render/slots.h"

#include <array>
#include <format>
#include <string_view>

namespace ne::terrain::detail
{
    // ne.gbuffer と同じ形式(ne/render/slots.h)
    inline constexpr rhi::format gbuffer_formats[] = { rhi::format::r8g8b8a8_unorm_srgb, rhi::format::r10g10b10a2_unorm, rhi::format::r8g8b8a8_unorm,
                                                       rhi::format::r8g8b8a8_unorm,      rhi::format::r16g16b16a16_float, rhi::format::r16g16_float };

    // GBuffer に描き足す先(ne.gbuffer が書いたもの。無いか形式が違えば空)
    struct slot_targets
    {
        std::array<render::rg_texture, 6> colors;   // gbuffer_a〜d、scene_color、motion_vectors
        render::rg_texture depth;
        explicit operator bool() const noexcept { return static_cast<bool>( depth ); }
    };

    inline slot_targets find_targets( render::render_graph& graph, const render::rg_blackboard& blackboard, std::string_view feature )
    {
        slot_targets t{ { blackboard.find( render::slots::gbuffer_a ), blackboard.find( render::slots::gbuffer_b ), blackboard.find( render::slots::gbuffer_c ),
                          blackboard.find( render::slots::gbuffer_d ), blackboard.find( render::slots::scene_color ),
                          blackboard.find( render::slots::motion_vectors ) },
                        blackboard.find( render::slots::scene_depth ) };
        for( std::size_t i = 0; i < t.colors.size(); ++i )
        {
            if( !t.colors[ i ] || !t.depth )
            {
                return {};
            }
            if( graph.desc( t.colors[ i ] ).format != gbuffer_formats[ i ] )
            {
                graph.error( std::format( "{}: GBuffer の形式が ne.gbuffer と違います(描き足せません)", feature ) );
                return {};
            }
        }
        return t;
    }

    // 描き足した結果を後の機能が読む
    inline void publish_targets( render::rg_blackboard& blackboard, const slot_targets& targets )
    {
        blackboard.set( render::slots::gbuffer_a, targets.colors[ 0 ] );
        blackboard.set( render::slots::gbuffer_b, targets.colors[ 1 ] );
        blackboard.set( render::slots::gbuffer_c, targets.colors[ 2 ] );
        blackboard.set( render::slots::gbuffer_d, targets.colors[ 3 ] );
        blackboard.set( render::slots::scene_color, targets.colors[ 4 ] );
        blackboard.set( render::slots::motion_vectors, targets.colors[ 5 ] );
        blackboard.set( render::slots::scene_depth, targets.depth );
    }
}
