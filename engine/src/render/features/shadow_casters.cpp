// 影を落とす物を深度だけ描くパイプライン(マテリアルの種類ごと)

#include "render/features/shadow_casters.h"

#include <string>

namespace ne::render::features
{
    result<shadow_casters> shadow_casters::load( const feature_context& context )
    {
        shadow_casters out;
        auto opaque = context.load_graphics_shaders( "ne.shadow.vs" );
        if( !opaque )
        {
            return opaque.error();
        }
        auto mask = context.load_graphics_shaders( "ne.shadow_mask.vs", "ne.shadow_mask.ps" );
        if( !mask )
        {
            return mask.error();
        }
        out.m_opaque = std::move( opaque ).value();
        out.m_mask = std::move( mask ).value();
        return out;
    }

    result<void> shadow_casters::create( rhi::device& device, const rhi::graphics_pipeline_desc& desc )
    {
        // フェード中の組は影のパスに無いが、全部の範囲を描くよう普通の組と同じ種類にしておく
        const auto set = []( u8 bits ) { return indirect_draw_set{ .normal = bits, .fade = bits }; };
        const std::string base( desc.debug_name );
        const std::string names[] = { base, base + "_double_sided", base + "_mask", base + "_mask_double_sided" };
        const class_pipeline_desc pipelines[] = {
            { set( class_bits::of( shader::material_class_opaque ) ), &m_opaque, rhi::cull_mode::back, names[ 0 ] },
            { set( class_bits::of( shader::material_class_double_sided ) ), &m_opaque, rhi::cull_mode::none, names[ 1 ] },
            { set( class_bits::of( shader::material_class_alpha_mask ) ), &m_mask, rhi::cull_mode::back, names[ 2 ] },
            { set( class_bits::of( shader::material_class_alpha_mask_double_sided ) ), &m_mask, rhi::cull_mode::none, names[ 3 ] },
        };
        auto built = class_pipelines::create( device, desc, pipelines );
        if( !built )
        {
            return built.error();
        }
        m_pipelines = std::move( built ).value();
        return {};
    }
}
