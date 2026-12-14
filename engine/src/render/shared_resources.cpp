#include "ne/render/shared_resources.h"

#include "ne/asset/brdf_lut_format.h"
#include "ne/platform/platform.h"

#include <format>
#include <span>

namespace ne::render
{
    namespace
    {
        result<rhi::unique_texture> load_brdf_lut( rhi::device& device, const std::filesystem::path& shader_directory )
        {
            namespace lut = asset::brdf_lut_format;
            auto file = platform::read_file( shader_directory / lut::file_name );
            if( !file )
            {
                return make_error( std::format( "BRDF の表を読めません: {}", file.error().message ) );
            }
            if( file->size() != lut::file_size )
            {
                return make_error( std::format( "BRDF の表の大きさが {} バイトではありません({} バイト)", lut::file_size, file->size() ) );
            }
            const rhi::texture_desc desc{ .width = lut::size,
                                          .height = lut::size,
                                          .texture_format = rhi::format::r16g16_float,
                                          .usage = rhi::texture_usage::shader_resource,
                                          .debug_name = "ne.brdf_lut" };
            const rhi::texture_subresource_data data{ file.value(), lut::size * lut::pixel_bytes, lut::size };
            return rhi::adopt( device, device.create_texture( desc, std::span( &data, 1 ) ) );
        }
    }

    result<shared_texture> shared_resources::brdf_lut( rhi::device& device, const std::filesystem::path& shader_directory )
    {
        const std::scoped_lock lock( m_mutex );
        if( !m_brdf_lut.texture )
        {
            auto loaded = load_brdf_lut( device, shader_directory );
            if( !loaded )
            {
                return loaded.error();
            }
            const u32 bindless = device.bindless_index( loaded->get() );
            m_brdf_lut = { std::make_shared<const rhi::unique_texture>( std::move( loaded ).value() ), bindless };
        }
        return m_brdf_lut;
    }
}
