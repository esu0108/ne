#include "ne/render/gpu_texture.h"

#include "ne/core/assert.h"
#include "ne/core/hash.h"

#include <algorithm>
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

    result<gpu_texture> create_gpu_texture( rhi::device& device, const asset::texture_file_view& file, std::string_view debug_name, u32 skipped_mips )
    {
        NE_ASSERT( skipped_mips < file.mip_count() );
        const asset::texture_format::file_header& header = file.header();
        rhi::texture_desc desc;
        desc.width = file.mip( skipped_mips ).width;
        desc.height = file.mip( skipped_mips ).height;
        desc.texture_format = to_rhi( header.format );
        desc.usage = rhi::texture_usage::shader_resource;
        desc.mip_levels = header.mip_count - skipped_mips;
        desc.debug_name = debug_name;

        std::array<rhi::texture_subresource_data, asset::texture_format::max_mips> mips = {};
        for( u32 i = 0; i < desc.mip_levels; ++i )
        {
            const u32 source = skipped_mips + i;
            mips[ i ] = { file.mip_bytes( source ), file.mip( source ).row_pitch, file.mip( source ).rows };
        }
        auto created = device.create_texture( desc, std::span( mips.data(), desc.mip_levels ) );
        if( !created )
        {
            return created.error();
        }
        gpu_texture texture;
        texture.id = file.asset_guid();
        texture.texture = created.value();
        texture.bindless = device.bindless_index( texture.texture );
        texture.width = desc.width;
        texture.height = desc.height;
        texture.mip_count = desc.mip_levels;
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
        auto created = create_gpu_texture( m_device, view.value(), source, skipped_mips_of( view.value() ) );
        if( !created )
        {
            return created.error();
        }
        created->content_hash = staged.content_hash;
        return std::optional<gpu_texture>( std::move( created ).value() );
    }

    void texture_assets::set_skipped_mips( u32 count )
    {
        if( m_skipped_mips.exchange( count, std::memory_order_relaxed ) != count )
        {
            reload_all();
        }
    }

    void texture_assets::keep_full_resolution( const guid& asset_id )
    {
        {
            const std::scoped_lock lock( m_full_mutex );
            if( !m_full_resolution.insert( asset_id ).second )
            {
                return;
            }
        }
        if( skipped_mips() > 0 )
        {
            reload( asset_id );   // もう解像度を下げて読んであるかもしれない
        }
    }

    u32 texture_assets::skipped_mips_of( const asset::texture_file_view& file ) const
    {
        constexpr u32 smallest = 32;   // 残す一番大きい mip の幅と高さの下限
        {
            const std::scoped_lock lock( m_full_mutex );
            if( m_full_resolution.contains( file.asset_guid() ) )
            {
                return 0;
            }
        }
        u32 skipped = 0;
        for( u32 i = 1; i <= skipped_mips() && i < file.mip_count(); ++i )
        {
            const asset::texture_format::mip_entry& mip = file.mip( i );
            if( std::min( mip.width, mip.height ) < smallest )
            {
                break;
            }
            if( mip.width % 4 == 0 && mip.height % 4 == 0 )   // BC の一番大きい mip は 4 の倍数でなければならない
            {
                skipped = i;
            }
        }
        return skipped;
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
