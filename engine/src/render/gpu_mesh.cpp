#include "ne/render/gpu_mesh.h"

#include "ne/interop/gpu_scene.h"

#include <cstddef>
#include <format>
#include <initializer_list>

namespace ne::render
{
    // .nmesh の頂点の属性をそのまま転送するので、シェーダーの並び(shader::vertex_attributes)と一致させる
    static_assert( sizeof( shader::vertex_attributes ) == sizeof( asset::mesh_format::vertex_attributes ) );
    static_assert( offsetof( shader::vertex_attributes, tangent ) == offsetof( asset::mesh_format::vertex_attributes, tangent ) );
    static_assert( offsetof( shader::vertex_attributes, uv ) == offsetof( asset::mesh_format::vertex_attributes, uv ) );

    namespace
    {
        namespace mf = asset::mesh_format;

        // メッシュのバッファを作る段(作ったものは mesh に入れる。失敗したら呼ぶ側が mesh を片付ける)
        class mesh_uploader
        {
        public:
            mesh_uploader( rhi::device& device, const asset::mesh_file_view& file, std::string_view debug_name ) noexcept
                : m_device( device ), m_file( file ), m_name( debug_name )
            {
            }

            // チャンクの中身をそのまま GPU のバッファにする
            result<void> chunk( u32 id, rhi::buffer_usage usage, std::string_view suffix, rhi::buffer_handle& out )
            {
                return buffer( m_file.chunk_bytes( id ), usage, suffix, out );
            }

            result<void> buffer( std::span<const std::byte> data, rhi::buffer_usage usage, std::string_view suffix, rhi::buffer_handle& out )
            {
                const std::string name = std::format( "{}.{}", m_name, suffix );
                rhi::buffer_desc desc;
                desc.size = data.size();
                desc.usage = usage;
                desc.memory = rhi::memory_type::gpu;
                desc.debug_name = name;
                auto created = m_device.create_buffer( desc, data );
                if( !created )
                {
                    return created.error();
                }
                out = created.value();
                return {};
            }

        private:
            rhi::device& m_device;
            const asset::mesh_file_view& m_file;
            std::string_view m_name;
        };

        // スキンとブレンドシェイプ(あれば)
        result<void> upload_deformation( mesh_uploader& upload, const asset::mesh_file_view& file, gpu_mesh& mesh )
        {
            if( file.skin_info() )
            {
                if( auto r = upload.chunk( mf::chunk_skin, rhi::buffer_usage::shader_resource, "skin", mesh.skin ); !r )
                {
                    return r;
                }
                mesh.skeleton = file.skin_info()->skeleton;
                mesh.skin_joint_count = file.skin_info()->joint_count;
                mesh.joint_bounds.assign( file.joint_bounds().begin(), file.joint_bounds().end() );
            }
            if( !file.morph_info() )
            {
                return {};
            }
            for( const mf::morph_target& t : file.morph_targets() )
            {
                mesh.morph_targets.push_back( { std::string( file.morph_name( t ) ), t.default_weight, t.max_displacement } );
            }
            if( file.morph_info()->delta_count == 0 )
            {
                return {};   // 差分の無いターゲットだけなら、変形しない
            }
            if( auto r = upload.chunk( mf::chunk_morph_ranges, rhi::buffer_usage::shader_resource, "morph_ranges", mesh.morph_ranges ); !r )
            {
                return r;
            }
            return upload.chunk( mf::chunk_morph_deltas, rhi::buffer_usage::shader_resource, "morph_deltas", mesh.morph_deltas );
        }

        // サブメッシュ・マテリアルのスロット・LOD の段(1 段目は元のメッシュ)
        void read_submeshes( const asset::mesh_file_view& file, gpu_mesh& mesh )
        {
            u32 base_index_count = 0;
            for( const mf::submesh& s : file.submeshes() )
            {
                mesh.submeshes.push_back( { s.index_offset, s.index_count, s.material_index, s.submesh_bounds } );
                base_index_count += s.index_count;
            }
            for( u32 slot = 0; slot < file.material_slots().size(); ++slot )
            {
                mesh.material_slots.emplace_back( file.material_slot_name( slot ) );
                mesh.default_materials.push_back( file.material_slot_default( slot ) );
            }
            mesh.lods.push_back( { .error = 0.0f, .index_count = base_index_count, .submeshes = mesh.submeshes } );
            const auto lods = file.lods();
            const auto ranges = file.lod_ranges();
            for( std::size_t level = 1; level < lods.size(); ++level )
            {
                gpu_lod& lod = mesh.lods.emplace_back();
                lod.error = lods[ level ].error;
                lod.index_count = lods[ level ].index_count;
                for( std::size_t s = 0; s < mesh.submeshes.size(); ++s )
                {
                    const mf::lod_range& r = ranges[ ( level - 1 ) * mesh.submeshes.size() + s ];
                    gpu_submesh sub = mesh.submeshes[ s ];
                    sub.index_offset = r.index_offset;
                    sub.index_count = r.index_count;
                    lod.submeshes.push_back( sub );
                }
            }
        }

        result<void> upload_mesh( mesh_uploader& upload, const asset::mesh_file_view& file, gpu_mesh& mesh )
        {
            if( auto r = upload.chunk( mf::chunk_positions, rhi::buffer_usage::shader_resource, "positions", mesh.positions ); !r )
            {
                return r;
            }
            if( auto r = upload.chunk( mf::chunk_attributes, rhi::buffer_usage::shader_resource, "attributes", mesh.attributes ); !r )
            {
                return r;
            }
            if( auto r = upload.chunk( mf::chunk_indices, rhi::buffer_usage::index | rhi::buffer_usage::shader_resource, "indices", mesh.indices ); !r )
            {
                return r;
            }
            if( file.lightmap_info() )
            {
                if( auto r = upload.chunk( mf::chunk_lightmap_uvs, rhi::buffer_usage::shader_resource, "lightmap_uvs", mesh.lightmap_uvs ); !r )
                {
                    return r;
                }
                mesh.lightmap = *file.lightmap_info();
            }
            return upload_deformation( upload, file, mesh );
        }
    }

    result<gpu_mesh> create_gpu_mesh( rhi::device& device, const asset::mesh_file_view& file, std::string_view debug_name )
    {
        gpu_mesh mesh;
        mesh.id = file.asset_guid();
        mesh.source = std::string( debug_name );
        mesh.vertex_count = file.info().vertex_count;
        mesh.index_count = file.info().index_count;
        mesh.bounds = file.info().mesh_bounds;
        mesh_uploader upload( device, file, debug_name );
        if( auto r = upload_mesh( upload, file, mesh ); !r )
        {
            destroy_gpu_mesh( device, mesh );
            return r.error();
        }
        read_submeshes( file, mesh );
        return mesh;
    }

    i32 gpu_mesh::find_morph_target( std::string_view name ) const noexcept
    {
        for( std::size_t i = 0; i < morph_targets.size(); ++i )
        {
            if( morph_targets[ i ].name == name )
            {
                return static_cast<i32>( i );
            }
        }
        return -1;
    }

    void destroy_gpu_mesh( rhi::device& device, gpu_mesh& mesh )
    {
        for( rhi::buffer_handle* buffer :
             { &mesh.positions, &mesh.attributes, &mesh.indices, &mesh.skin, &mesh.morph_ranges, &mesh.morph_deltas, &mesh.lightmap_uvs } )
        {
            if( *buffer )
            {
                device.destroy( *buffer );
                *buffer = {};
            }
        }
        mesh.submeshes.clear();
        mesh.lods.clear();
    }
}
