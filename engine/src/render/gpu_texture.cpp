#include "ne/render/gpu_texture.h"

#include "ne/core/hash.h"

#include <array>

namespace ne::render
{
    namespace
    {
        rhi::format to_rhi( asset::texture_format::pixel_format format ) noexcept
        {
            using asset::texture_format::pixel_format;
            switch( format )
            {
            case pixel_format::bc7_srgb: return rhi::format::bc7_unorm_srgb;
            case pixel_format::bc7: return rhi::format::bc7_unorm;
            case pixel_format::bc5: return rhi::format::bc5_unorm;
            }
            return rhi::format::unknown;
        }
    }

    result<gpu_texture> create_gpu_texture( rhi::device& device, const asset::texture_file_view& file, std::string_view debug_name )
    {
        const asset::texture_format::file_header& header = file.header();
        rhi::texture_desc desc;
        desc.width = header.width;
        desc.height = header.height;
        desc.texture_format = to_rhi( header.format );
        desc.usage = rhi::texture_usage::shader_resource;
        desc.mip_levels = header.mip_count;
        desc.debug_name = debug_name;

        std::array<rhi::texture_subresource_data, asset::texture_format::max_mips> mips = {};
        for( u32 i = 0; i < header.mip_count; ++i )
        {
            mips[ i ] = { file.mip_bytes( i ), file.mip( i ).row_pitch, file.mip( i ).rows };
        }
        auto created = device.create_texture( desc, std::span( mips.data(), header.mip_count ) );
        if( !created )
        {
            return created.error();
        }
        gpu_texture texture;
        texture.id = file.asset_guid();
        texture.texture = created.value();
        texture.bindless = device.bindless_index( texture.texture );
        texture.width = header.width;
        texture.height = header.height;
        texture.mip_count = header.mip_count;
        texture.usage = header.texture_usage;
        return texture;
    }

    void destroy_gpu_texture( rhi::device& device, gpu_texture& texture )
    {
        if( texture.texture )
        {
            device.destroy( texture.texture );
            texture.texture = {};
            texture.bindless = rhi::invalid_bindless_index;
        }
    }

    // ワーカーで実行する読み込み(ファイルの読み込みと形式の検証だけ。rhi には触れない)
    texture_assets::texture_assets( rhi::device& device, const asset::asset_database& database, job::scheduler& jobs )
        : asset_loader( database, jobs, { .type = "texture", .label = "テクスチャ", .upload_budget = 64ull * 1024 * 1024 } ), m_device( device )
    {
    }

    texture_assets::~texture_assets()
    {
        shutdown();
    }

    // ワーカー: 検証だけ(GPU への転送は finish() で)
    result<staged_texture> texture_assets::stage( std::vector<std::byte>&& file, const guid& asset_id )
    {
        auto view = asset::texture_file_view::open( file );
        if( !view )
        {
            return view.error();
        }
        if( view->asset_guid() != asset_id )
        {
            return make_error( "ファイル内の GUID がマニフェストと一致しません" );
        }
        const u64 hash = hash_bytes( file );
        return staged_texture{ .file = std::move( file ), .content_hash = hash };
    }

    result<std::optional<gpu_texture>> texture_assets::finish( staged_texture& staged, std::string_view source )
    {
        auto view = asset::texture_file_view::open( staged.file );   // ワーカーで検証済み
        if( !view )
        {
            return view.error();
        }
        auto created = create_gpu_texture( m_device, view.value(), source );
        if( !created )
        {
            return created.error();
        }
        created->content_hash = staged.content_hash;
        return std::optional<gpu_texture>( std::move( created ).value() );
    }

    void texture_assets::destroy( gpu_texture& texture )
    {
        destroy_gpu_texture( m_device, texture );
    }

    u64 texture_assets::staged_bytes( const staged_texture& staged ) const
    {
        return staged.file.size();
    }
}
