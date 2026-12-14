#include "ne/render/environment.h"

#include "ne/render/environment_bake.h"

#include <algorithm>
#include <array>
#include <format>
#include <span>
#include <string>
#include <vector>

namespace ne::render
{
    namespace
    {
        namespace ef = asset::environment_format;

        result<rhi::texture_handle> create_cube( rhi::device& device, const asset::environment_file_view& file, std::string_view debug_name )
        {
            const ef::environment_info& info = file.info();
            const std::string name = std::format( "{}.cube", debug_name );
            const rhi::texture_desc desc{ .width = info.face_size,
                                          .height = info.face_size,
                                          .texture_format = rhi::format::bc6h_ufloat,
                                          .usage = rhi::texture_usage::shader_resource,
                                          .dimension = rhi::texture_dimension::cube,
                                          .array_size = ef::face_count,
                                          .mip_levels = info.mip_count,
                                          .debug_name = name };
            std::array<rhi::texture_subresource_data, ef::face_count * ef::max_mips> data = {};
            for( u32 face = 0; face < ef::face_count; ++face )
            {
                for( u32 mip = 0; mip < info.mip_count; ++mip )
                {
                    const ef::subresource_layout layout = ef::layout_of( info.face_size, mip );
                    data[ face * info.mip_count + mip ] = { file.cube_bytes( face, mip ), layout.row_pitch, layout.rows };
                }
            }
            return device.create_texture( desc, std::span( data.data(), ef::face_count * info.mip_count ) );
        }
    }

    result<gpu_environment> create_gpu_environment( rhi::device& device, const asset::environment_file_view& file, std::string_view debug_name )
    {
        auto cube = create_cube( device, file, debug_name );
        if( !cube )
        {
            return cube.error();
        }
        gpu_environment environment;
        environment.id = file.asset_guid();
        environment.cube = cube.value();
        environment.cube_bindless = device.bindless_index( environment.cube );
        environment.face_size = file.info().face_size;
        environment.mip_count = file.info().mip_count;
        const auto sh = file.irradiance();
        for( u32 i = 0; i < shader::sh9_count; ++i )
        {
            environment.irradiance_sh[ i ] = glm::vec3( sh[ i ].r, sh[ i ].g, sh[ i ].b );
        }
        return environment;
    }

    result<std::shared_ptr<const gpu_environment>> create_gpu_environment( rhi::device& device, const baked_environment& baked, const guid& id,
                                                                           std::string_view debug_name )
    {
        const std::string name = std::format( "{}.cube", debug_name );
        const rhi::texture_desc desc{ .width = baked.face_size,
                                      .height = baked.face_size,
                                      .texture_format = rhi::format::r16g16b16a16_float,
                                      .usage = rhi::texture_usage::shader_resource,
                                      .dimension = rhi::texture_dimension::cube,
                                      .array_size = ef::face_count,
                                      .mip_levels = baked.mip_count,
                                      .debug_name = name };
        std::vector<rhi::texture_subresource_data> data;
        for( u32 face = 0; face < ef::face_count; ++face )
        {
            for( u32 mip = 0; mip < baked.mip_count; ++mip )
            {
                const u32 size = std::max( baked.face_size >> mip, 1u );
                const std::span<const u16> texels( baked.texels.data() + baked_texel_offset( baked, face, mip ), std::size_t{ size } * size * 4 );
                data.push_back( { std::as_bytes( texels ), size * 8, size } );
            }
        }
        auto cube = device.create_texture( desc, data );
        if( !cube )
        {
            return cube.error();
        }
        gpu_environment environment;
        environment.id = id;
        environment.cube = cube.value();
        environment.cube_bindless = device.bindless_index( environment.cube );
        environment.face_size = baked.face_size;
        environment.mip_count = baked.mip_count;
        environment.irradiance_sh = baked.irradiance_sh;
        return std::shared_ptr<const gpu_environment>( new gpu_environment( environment ), [ &device ]( const gpu_environment* p ) {
            gpu_environment owned = *p;
            destroy_gpu_environment( device, owned );
            delete p;
        } );
    }

    void destroy_gpu_environment( rhi::device& device, gpu_environment& environment )
    {
        if( environment.cube )
        {
            device.destroy( environment.cube );
            environment.cube = {};
        }
        environment.cube_bindless = rhi::invalid_bindless_index;
    }

    environment_assets::environment_assets( rhi::device& device, const asset::asset_database& database, job::scheduler& jobs )
        : asset_loader( database, jobs, { .type = "environment", .label = "環境", .upload_budget = 64ull * 1024 * 1024 } ), m_device( device )
    {
    }

    environment_assets::~environment_assets()
    {
        shutdown();
    }

    // ワーカー: 検証だけ(GPU への転送は finish() で)
    result<std::vector<std::byte>> environment_assets::stage( std::vector<std::byte>&& file, const guid& asset_id )
    {
        auto view = asset::environment_file_view::open( file );
        if( !view )
        {
            return view.error();
        }
        if( view->asset_guid() != asset_id )
        {
            return make_error( "ファイル内の GUID がマニフェストと一致しません" );
        }
        return std::move( file );
    }

    result<std::optional<gpu_environment>> environment_assets::finish( std::vector<std::byte>& file, std::string_view source )
    {
        auto view = asset::environment_file_view::open( file );   // ワーカーで検証済み
        if( !view )
        {
            return view.error();
        }
        auto created = create_gpu_environment( m_device, view.value(), source );
        if( !created )
        {
            return created.error();
        }
        return std::optional<gpu_environment>( std::move( created ).value() );
    }

    void environment_assets::destroy( gpu_environment& environment )
    {
        destroy_gpu_environment( m_device, environment );
    }

    u64 environment_assets::staged_bytes( const std::vector<std::byte>& file ) const
    {
        return file.size();
    }
}
