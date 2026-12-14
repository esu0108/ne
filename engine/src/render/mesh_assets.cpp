#include "ne/render/mesh_assets.h"

#include "ne/core/hash.h"

namespace ne::render
{
    mesh_assets::mesh_assets( rhi::device& device, const asset::asset_database& database, job::scheduler& jobs )
        : asset_loader( database, jobs, { .type = asset::mesh_format::asset_type, .label = "メッシュ", .ordered = true, .upload_budget = 64ull * 1024 * 1024 } ),
          m_device( device )
    {
    }

    mesh_assets::~mesh_assets()
    {
        shutdown();
    }

    // ワーカー: 検証だけ(GPU への転送は finish() で)
    result<staged_mesh> mesh_assets::stage( std::vector<std::byte>&& file, const guid& asset_id )
    {
        auto view = asset::mesh_file_view::open( file );
        if( !view )
        {
            return view.error();
        }
        if( view->asset_guid() != asset_id )
        {
            return make_error( "ファイル内の GUID がマニフェストと一致しません" );
        }
        const u64 hash = hash_bytes( file );
        return staged_mesh{ .file = std::move( file ), .file_hash = hash };
    }

    result<std::optional<gpu_mesh>> mesh_assets::finish( staged_mesh& staged, std::string_view source )
    {
        auto view = asset::mesh_file_view::open( staged.file );   // ワーカーで検証済み
        if( !view )
        {
            return view.error();
        }
        auto created = create_gpu_mesh( m_device, view.value(), source );
        if( !created )
        {
            return created.error();
        }
        created->content_hash = staged.file_hash;
        return std::optional<gpu_mesh>( std::move( created ).value() );
    }

    void mesh_assets::destroy( gpu_mesh& mesh )
    {
        destroy_gpu_mesh( m_device, mesh );
    }

    u64 mesh_assets::staged_bytes( const staged_mesh& staged ) const
    {
        return staged.file.size();
    }
}
