// マテリアルの種類ごとに描き分けるパイプラインの組

#include "render/features/class_pipelines.h"

#include <format>

namespace ne::render::features
{
    result<class_pipelines> class_pipelines::create( rhi::device& device, const rhi::graphics_pipeline_desc& base,
                                                     std::span<const class_pipeline_desc> descs )
    {
        if( descs.size() > class_draws::max_pipelines )
        {
            return make_error( std::format( "パイプラインが多すぎます({} 個。{} 個まで)", descs.size(), class_draws::max_pipelines ) );
        }
        class_pipelines out;
        for( const class_pipeline_desc& d : descs )
        {
            rhi::graphics_pipeline_desc desc = base;
            desc.cull = d.cull;
            desc.debug_name = d.debug_name;
            auto created = d.shaders->create_pipeline( device, desc );
            if( !created )
            {
                return created.error();
            }
            out.m_pipelines[ out.m_count ] = std::move( created ).value();
            out.m_sets[ out.m_count ] = d.set;
            ++out.m_count;
        }
        return out;
    }

    class_draws class_pipelines::draws() const noexcept
    {
        class_draws out;
        for( std::size_t i = 0; i < m_count; ++i )
        {
            out.m_entries[ i ] = { m_pipelines[ i ].get(), m_sets[ i ] };
        }
        out.m_count = m_count;
        return out;
    }
}
