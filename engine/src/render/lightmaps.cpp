#include "ne/render/lightmaps.h"

#include <format>
#include <string>

namespace ne::render
{
    namespace
    {
        namespace lmf = asset::lightmap_format;

        result<rhi::texture_handle> create_page( rhi::device& device, std::span<const std::byte> blocks, u32 resolution, rhi::format format,
                                                 const std::string& name )
        {
            const rhi::texture_desc desc{ .width = resolution,
                                          .height = resolution,
                                          .texture_format = format,
                                          .usage = rhi::texture_usage::shader_resource,
                                          .debug_name = name };
            const rhi::texture_subresource_data data{ blocks, resolution / 4 * 16, resolution / 4 };
            return device.create_texture( desc, std::span( &data, 1 ) );
        }
    }

    result<gpu_lightmap> create_gpu_lightmap( rhi::device& device, const asset::lightmap_file_view& file, std::string_view debug_name )
    {
        const lmf::lightmap_info& info = file.info();
        if( info.direction != lmf::direction_encoding::bc7 )
        {
            return make_error( "ライトマップが変換されていません(向きが BC7 ではありません)" );
        }
        gpu_lightmap lightmap;
        lightmap.id = file.asset_guid();
        lightmap.page_count = info.page_count;
        lightmap.resolution = info.resolution;
        std::vector<glm::uvec2> pages;
        for( u32 page = 0; page < info.page_count; ++page )
        {
            glm::uvec2 bindless( rhi::invalid_bindless_index );
            for( u32 kind = 0; kind < 2; ++kind )
            {
                const bool color = kind == 0;
                auto created = create_page( device, color ? file.color( page ) : file.direction( page ), info.resolution,
                                            color ? rhi::format::bc6h_ufloat : rhi::format::bc7_unorm,
                                            std::format( "{}.{}{}", debug_name, color ? "color" : "direction", page ) );
                if( !created )
                {
                    destroy_gpu_lightmap( device, lightmap );
                    return created.error();
                }
                lightmap.textures.push_back( created.value() );
                bindless[ static_cast<int>( kind ) ] = device.bindless_index( created.value() );
            }
            pages.push_back( bindless );
        }
        if( !pages.empty() )
        {
            const std::string name = std::format( "{}.pages", debug_name );
            auto buffer = device.create_buffer( { .size = pages.size() * sizeof( glm::uvec2 ), .usage = rhi::buffer_usage::shader_resource, .debug_name = name },
                                                std::as_bytes( std::span( pages ) ) );
            if( !buffer )
            {
                destroy_gpu_lightmap( device, lightmap );
                return buffer.error();
            }
            lightmap.pages = buffer.value();
            lightmap.pages_bindless = device.bindless_index( lightmap.pages );
        }
        return lightmap;
    }

    void destroy_gpu_lightmap( rhi::device& device, gpu_lightmap& lightmap )
    {
        for( const rhi::texture_handle texture : lightmap.textures )
        {
            device.destroy( texture );
        }
        lightmap.textures.clear();
        if( lightmap.pages )
        {
            device.destroy( lightmap.pages );
            lightmap.pages = {};
        }
        lightmap.pages_bindless = rhi::invalid_bindless_index;
    }

    lightmap_assets::lightmap_assets( rhi::device& device, const asset::asset_database& database, job::scheduler& jobs )
        : asset_loader( database, jobs, { .type = "lightmaps", .label = "ライトマップ", .upload_budget = 64ull * 1024 * 1024 } ), m_device( device )
    {
    }

    lightmap_assets::~lightmap_assets()
    {
        shutdown();
    }

    // ワーカー: 検証だけ(GPU への転送は finish() で)
    result<std::vector<std::byte>> lightmap_assets::stage( std::vector<std::byte>&& file, const guid& asset_id )
    {
        auto view = asset::lightmap_file_view::open( file );
        if( !view )
        {
            return view.error();
        }
        if( view->asset_guid() != asset_id )
        {
            return make_error( "ファイル内の GUID がマニフェストと一致しません" );
        }
        if( view->info().direction != asset::lightmap_format::direction_encoding::bc7 )
        {
            return make_error( "ライトマップが変換されていません(向きが BC7 ではありません)" );
        }
        return std::move( file );
    }

    result<std::optional<gpu_lightmap>> lightmap_assets::finish( std::vector<std::byte>& file, std::string_view source )
    {
        auto view = asset::lightmap_file_view::open( file );
        if( !view )
        {
            return view.error();
        }
        auto created = create_gpu_lightmap( m_device, view.value(), source );
        if( !created )
        {
            return created.error();
        }
        return std::optional<gpu_lightmap>( std::move( created ).value() );
    }

    void lightmap_assets::destroy( gpu_lightmap& lightmap )
    {
        destroy_gpu_lightmap( m_device, lightmap );
    }

    u64 lightmap_assets::staged_bytes( const std::vector<std::byte>& file ) const
    {
        return file.size();
    }
}
