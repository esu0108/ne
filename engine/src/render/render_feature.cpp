#include "ne/render/render_feature.h"

#include "ne/core/assert.h"
#include "ne/platform/platform.h"

#include "ne/interop/types.h"

#include <cmath>
#include <format>

namespace ne::render
{
    static_assert( shader::invalid_index == rhi::invalid_bindless_index );

    float render_camera::near_plane() const noexcept
    {
        return unjittered_projection[ 3 ][ 2 ];   // math::perspective_reversed_z(遠方無限)
    }

    float render_camera::vertical_fov() const noexcept
    {
        return 2.0f * std::atan( 1.0f / unjittered_projection[ 1 ][ 1 ] );
    }

    render_camera render_camera::from( const glm::mat4& view_matrix, const glm::mat4& projection_matrix ) noexcept
    {
        render_camera camera;
        camera.view = view_matrix;
        camera.projection = projection_matrix;
        camera.view_projection = projection_matrix * view_matrix;
        camera.unjittered_projection = projection_matrix;
        camera.unjittered_view_projection = camera.view_projection;
        camera.position = glm::vec3( glm::inverse( view_matrix )[ 3 ] );
        return camera;
    }

    void render_camera::set_jitter( const glm::vec2& pixels, u32 width, u32 height ) noexcept
    {
        // クリップ空間で x += dx * w、y += dy * w(透視でも平行投影でも、NDC がちょうど dx, dy だけずれる)
        glm::mat4 offset( 1.0f );
        offset[ 3 ][ 0 ] = 2.0f * pixels.x / static_cast<float>( width );
        offset[ 3 ][ 1 ] = -2.0f * pixels.y / static_cast<float>( height );   // NDC の y は上向き
        jitter = pixels;
        projection = offset * unjittered_projection;
        view_projection = projection * view;
    }

    glm::vec3 render_camera::forward() const noexcept
    {
        return -glm::vec3( view[ 0 ][ 2 ], view[ 1 ][ 2 ], view[ 2 ][ 2 ] );
    }

    result<std::vector<std::byte>> feature_context::load_shader( std::string_view name ) const
    {
        return platform::read_file( shader_directory / std::format( "{}.cso", name ) );
    }

    result<rhi::unique_pipeline> graphics_shaders::create_pipeline( rhi::device& device, rhi::graphics_pipeline_desc desc ) const
    {
        NE_ASSERT( desc.vertex_shader.empty() && desc.pixel_shader.empty() );
        desc.vertex_shader = vertex;
        desc.pixel_shader = pixel;
        return rhi::adopt( device, device.create_graphics_pipeline( desc ) );
    }

    result<graphics_shaders> feature_context::load_graphics_shaders( std::string_view vertex, std::string_view pixel ) const
    {
        graphics_shaders shaders;
        auto vs = load_shader( vertex );
        if( !vs )
        {
            return vs.error();
        }
        shaders.vertex = std::move( vs ).value();
        if( !pixel.empty() )
        {
            auto ps = load_shader( pixel );
            if( !ps )
            {
                return ps.error();
            }
            shaders.pixel = std::move( ps ).value();
        }
        return shaders;
    }

    result<rhi::unique_pipeline> feature_context::create_graphics_pipeline( std::string_view vertex, std::string_view pixel,
                                                                            const rhi::graphics_pipeline_desc& desc ) const
    {
        auto shaders = load_graphics_shaders( vertex, pixel );
        if( !shaders )
        {
            return shaders.error();
        }
        return shaders.value().create_pipeline( device, desc );
    }

    result<rhi::unique_pipeline> feature_context::create_compute_pipeline( std::string_view shader_name ) const
    {
        auto bytes = load_shader( shader_name );
        if( !bytes )
        {
            return bytes.error();
        }
        rhi::compute_pipeline_desc desc;
        desc.compute_shader = bytes.value();
        desc.debug_name = shader_name;
        return rhi::adopt( device, device.create_compute_pipeline( desc ) );
    }
}
