// テクスチャの定義の確認、作成(初期データ、深度・SRV・UAV のビュー)、破棄、メモリの要件

#include "rhi/device_impl.h"

#include "ne/core/log.h"

#include <D3D12MemAlloc.h>

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstring>
#include <format>
#include <optional>
#include <string_view>
#include <type_traits>

namespace ne::rhi
{
    namespace
    {
        bool is_depth_format( format value ) noexcept
        {
            return value == format::d32_float;
        }
    }

    namespace
    {
        // texture_desc の検証と、D3D12 のリソースの定義(create_texture とメモリの要件の計算で共通)
        struct texture_layout
        {
            D3D12_RESOURCE_DESC resource;
            bool depth;
            bool render_target;
            bool shader_resource;
            bool unordered_access;
            bool depth_srv;
            bool cube;
            bool is_array;
            u32 array_size;
            u32 mip_levels;
            u32 sample_count;   // 2 以上は MSAA(ビューは TEXTURE2DMS)
        };

        // 使い方の組み合わせ(検証の前に、desc から読み取るだけ)
        texture_layout classify( const texture_desc& desc ) noexcept
        {
            const bool depth = has_flag( desc.usage, texture_usage::depth_stencil );
            const bool shader_resource = has_flag( desc.usage, texture_usage::shader_resource );
            const bool cube = desc.dimension == texture_dimension::cube;
            const u32 array_size = std::max( desc.array_size, 1u );
            return { .resource = {},
                     .depth = depth,
                     .render_target = has_flag( desc.usage, texture_usage::render_target ),
                     .shader_resource = shader_resource,
                     .unordered_access = has_flag( desc.usage, texture_usage::unordered_access ),
                     .depth_srv = depth && shader_resource,   // 深度を SRV でも読む場合は、TYPELESS で作り DSV と SRV で形式を変える
                     .cube = cube,
                     .is_array = !cube && array_size > 1,
                     .array_size = array_size,
                     .mip_levels = std::max( desc.mip_levels, 1u ),
                     .sample_count = desc.sample_count };
        }

        // 対応していない組み合わせ。最初に当てはまったものをエラーにする
        std::optional<std::string_view> find_unsupported( const texture_desc& desc, const texture_layout& l ) noexcept
        {
            const format f = desc.texture_format;
            const bool srgb = f == format::r8g8b8a8_unorm_srgb || f == format::b8g8r8a8_unorm_srgb;
            const bool writable = l.depth || l.render_target || l.unordered_access;
            struct rule
            {
                bool violated;
                std::string_view message;
            };
            const rule rules[] = {
                { desc.width == 0 || desc.height == 0, "テクスチャのサイズが 0 です" },
                { l.depth != is_depth_format( f ), "depth_stencil には深度フォーマットを指定してください" },
                { l.depth && l.render_target, "深度テクスチャをレンダーターゲットとして使うことはできません" },
                { l.unordered_access && ( l.depth || srgb ), "深度や sRGB 形式のテクスチャは UAV にできません" },
                { l.cube && ( l.array_size != 6 || writable ), "キューブマップは array_size = 6 で、シェーダーから読むだけにしてください" },
                { l.array_size > max_texture_array_size || ( l.is_array && ( !l.depth || l.render_target || l.unordered_access ) ),
                  "テクスチャ配列は、今は深度(最大 8 枚)だけに対応しています" },
                { l.mip_levels > max_texture_mip_levels || ( l.mip_levels > 1 && ( l.depth || l.render_target || l.is_array ) ),
                  "mip 付きのテクスチャは、今は深度・レンダーターゲット・テクスチャ配列以外(最大 16 段)だけに対応しています" },
                { l.unordered_access && l.mip_levels > max_texture_uav_mip_levels, "UAV のテクスチャの mip は最大 8 段です" },
                { is_block_compressed( f ) && ( writable || desc.width % 4 != 0 || desc.height % 4 != 0 ),
                  "ブロック圧縮のテクスチャは、シェーダーから読むだけで、大きさは 4 の倍数にしてください" },
            };
            for( const rule& r : rules )
            {
                if( r.violated )
                {
                    return r.message;
                }
            }
            return sample_count_error( desc );   // MSAA の条件(偽の rhi と同じ)
        }

        D3D12_RESOURCE_DESC to_resource_desc( const texture_desc& desc, const texture_layout& l ) noexcept
        {
            D3D12_RESOURCE_DESC resource = {};
            resource.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            resource.Width = desc.width;
            resource.Height = desc.height;
            resource.DepthOrArraySize = static_cast<UINT16>( l.array_size );
            resource.MipLevels = static_cast<UINT16>( l.mip_levels );
            resource.Format = l.depth_srv ? DXGI_FORMAT_R32_TYPELESS : to_dxgi( desc.texture_format );
            resource.SampleDesc = { l.sample_count, 0 };
            resource.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
            resource.Flags = D3D12_RESOURCE_FLAG_NONE;
            if( l.depth )
            {
                resource.Flags |= D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
                if( !l.shader_resource )
                {
                    resource.Flags |= D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE;
                }
            }
            if( l.render_target )
            {
                resource.Flags |= D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
            }
            if( l.unordered_access )
            {
                resource.Flags |= D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
            }
            return resource;
        }

        result<texture_layout> describe_texture( const texture_desc& desc )
        {
            texture_layout layout = classify( desc );
            if( const std::optional<std::string_view> unsupported = find_unsupported( desc, layout ) )
            {
                return make_error( std::string( *unsupported ) );
            }
            layout.resource = to_resource_desc( desc, layout );
            return layout;
        }
    }

    namespace
    {
        // テクスチャのリソースを作る(desc.memory があればそのメモリに重ねて置く)
        result<void> allocate_texture( device::impl& d, const texture_desc& desc, const texture_layout& layout, texture_entry& entry )
        {
            D3D12_CLEAR_VALUE clear = {};
            clear.Format = to_dxgi( desc.texture_format );
            const D3D12_CLEAR_VALUE* clear_ptr = nullptr;
            if( layout.depth )
            {
                clear.DepthStencil.Depth = desc.clear_depth;
                clear.DepthStencil.Stencil = 0;
                clear_ptr = &clear;
            }
            else if( layout.render_target )
            {
                std::memcpy( clear.Color, desc.clear_color.data(), sizeof( clear.Color ) );
                clear_ptr = &clear;
            }
            // 初期状態。レンダーグラフはこの状態から追跡する(texture_initial_state())
            const D3D12_RESOURCE_STATES initial_state = layout.depth           ? D3D12_RESOURCE_STATE_DEPTH_WRITE
                                                        : layout.render_target ? D3D12_RESOURCE_STATE_RENDER_TARGET
                                                                               : D3D12_RESOURCE_STATE_COMMON;
            if( desc.memory )
            {
                const memory_entry* memory = d.memories.get( desc.memory );
                const memory_category category = layout.depth || layout.render_target ? memory_category::render_targets : memory_category::textures;
                if( !memory || memory->category != category )
                {
                    return make_error( "テクスチャを置くメモリが無効か、区分が違います" );
                }
                if( HRESULT hr = d.allocator->CreateAliasingResource( memory->allocation, desc.memory_offset, &layout.resource, initial_state, clear_ptr,
                                                                      IID_PPV_ARGS( entry.resource.put() ) );
                    FAILED( hr ) )
                {
                    return hresult_error( hr, "CreateAliasingResource(テクスチャ)" );
                }
                return {};
            }
            D3D12MA::ALLOCATION_DESC allocation_desc = {};
            allocation_desc.HeapType = D3D12_HEAP_TYPE_DEFAULT;
            if( HRESULT hr = d.allocator->CreateResource( &allocation_desc, &layout.resource, initial_state, clear_ptr, &entry.allocation,
                                                          IID_PPV_ARGS( entry.resource.put() ) );
                FAILED( hr ) )
            {
                return hresult_error( hr, "CreateResource(テクスチャ)" );
            }
            return {};
        }

        // 初期データを転送する(格納先を指定しないテクスチャに、全 mip 分)
        result<void> upload_initial_data( device::impl& d, const texture_desc& desc, const texture_layout& layout, const texture_entry& entry,
                                          std::span<const texture_subresource_data> initial_data )
        {
            if( is_block_compressed( desc.texture_format ) && initial_data.empty() )
            {
                return make_error( "ブロック圧縮のテクスチャは初期データが必要です" );
            }
            if( initial_data.empty() )
            {
                return {};
            }
            if( desc.memory || initial_data.size() != static_cast<std::size_t>( layout.mip_levels ) * layout.array_size )
            {
                return make_error( "テクスチャの初期データは、格納先を指定しないテクスチャに、全 mip 分を渡してください" );
            }
            return d.upload_texture( entry.resource.get(), layout.resource, initial_data );
        }

        // DSV(配列ならスライスごと。entry.dsv はスライス 0)と、読み取り専用の DSV
        result<void> create_depth_views( device::impl& d, const texture_desc& desc, const texture_layout& layout, texture_entry& entry )
        {
            const auto out_of_descriptors = [] { return make_error( "DSV ディスクリプタが足りません" ); };
            entry.dsv = d.dsv_heap.allocate();
            if( entry.dsv == cpu_descriptor_heap::invalid_index )
            {
                return out_of_descriptors();
            }
            D3D12_DEPTH_STENCIL_VIEW_DESC dsv = {};
            dsv.Format = to_dxgi( desc.texture_format );
            if( layout.is_array )
            {
                for( u32 slice = 0; slice < layout.array_size; ++slice )
                {
                    const u32 index = slice == 0 ? entry.dsv : d.dsv_heap.allocate();
                    if( index == cpu_descriptor_heap::invalid_index )
                    {
                        return out_of_descriptors();
                    }
                    if( slice != 0 )
                    {
                        entry.slice_dsvs[ slice ] = index;
                    }
                    dsv.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DARRAY;
                    dsv.Texture2DArray.MipSlice = 0;
                    dsv.Texture2DArray.FirstArraySlice = slice;
                    dsv.Texture2DArray.ArraySize = 1;
                    d.d3d->CreateDepthStencilView( entry.resource.get(), &dsv, d.dsv_heap.cpu( index ) );
                }
                return {};
            }
            dsv.ViewDimension = layout.sample_count > 1 ? D3D12_DSV_DIMENSION_TEXTURE2DMS : D3D12_DSV_DIMENSION_TEXTURE2D;
            d.d3d->CreateDepthStencilView( entry.resource.get(), &dsv, d.dsv_heap.cpu( entry.dsv ) );
            if( layout.depth_srv )
            {
                entry.dsv_read_only = d.dsv_heap.allocate();
                if( entry.dsv_read_only == cpu_descriptor_heap::invalid_index )
                {
                    return out_of_descriptors();
                }
                dsv.Flags = D3D12_DSV_FLAG_READ_ONLY_DEPTH;
                d.d3d->CreateDepthStencilView( entry.resource.get(), &dsv, d.dsv_heap.cpu( entry.dsv_read_only ) );
            }
            return {};
        }

        // バインドレスの SRV(深度は R32_FLOAT で読む。MSAA は TEXTURE2DMS)
        result<void> create_shader_resource_view( device::impl& d, const texture_layout& layout, texture_entry& entry )
        {
            entry.srv = d.shader_heap.allocate_persistent();
            if( entry.srv == shader_visible_heap::invalid_index )
            {
                return make_error( "バインドレスのディスクリプタが足りません" );
            }
            if( layout.cube )
            {
                D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
                srv.Format = layout.resource.Format;
                srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
                srv.TextureCube.MipLevels = layout.mip_levels;
                d.d3d->CreateShaderResourceView( entry.resource.get(), &srv, d.shader_heap.cpu( entry.srv ) );
                return {};
            }
            if( !layout.depth_srv && layout.sample_count <= 1 )
            {
                d.d3d->CreateShaderResourceView( entry.resource.get(), nullptr, d.shader_heap.cpu( entry.srv ) );
                return {};
            }
            D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
            srv.Format = layout.depth_srv ? DXGI_FORMAT_R32_FLOAT : layout.resource.Format;
            srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            if( layout.sample_count > 1 )
            {
                srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DMS;   // Texture2DMS g_ms_textures[](同じ番号)
            }
            else if( layout.is_array )
            {
                srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
                srv.Texture2DArray.MipLevels = 1;
                srv.Texture2DArray.ArraySize = layout.array_size;
            }
            else
            {
                srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
                srv.Texture2D.MipLevels = 1;
            }
            d.d3d->CreateShaderResourceView( entry.resource.get(), &srv, d.shader_heap.cpu( entry.srv ) );
            return {};
        }

        // UAV(mip が複数なら mip ごと。entry.uav は mip 0)
        result<void> create_unordered_access_views( device::impl& d, const texture_desc& desc, const texture_layout& layout, texture_entry& entry )
        {
            const auto out_of_descriptors = [] { return make_error( "UAV ディスクリプタが足りません" ); };
            entry.uav = d.uav_heap.allocate();
            if( entry.uav == cpu_descriptor_heap::invalid_index )
            {
                return out_of_descriptors();
            }
            if( layout.mip_levels == 1 )
            {
                d.d3d->CreateUnorderedAccessView( entry.resource.get(), nullptr, nullptr, d.uav_heap.cpu( entry.uav ) );
                return {};
            }
            D3D12_UNORDERED_ACCESS_VIEW_DESC uav = {};
            uav.Format = to_dxgi( desc.texture_format );
            uav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
            for( u32 mip = 0; mip < layout.mip_levels; ++mip )
            {
                const u32 index = mip == 0 ? entry.uav : d.uav_heap.allocate();
                if( index == cpu_descriptor_heap::invalid_index )
                {
                    return out_of_descriptors();
                }
                if( mip != 0 )
                {
                    entry.mip_uavs[ mip ] = index;
                }
                uav.Texture2D.MipSlice = mip;
                d.d3d->CreateUnorderedAccessView( entry.resource.get(), nullptr, &uav, d.uav_heap.cpu( index ) );
            }
            return {};
        }

        // 初期データを送り、使い方に合わせたビューを作る
        result<void> initialize_texture( device::impl& d, const texture_desc& desc, const texture_layout& layout, texture_entry& entry,
                                         std::span<const texture_subresource_data> initial_data )
        {
            if( auto r = upload_initial_data( d, desc, layout, entry, initial_data ); !r )
            {
                return r;
            }
            if( layout.depth )
            {
                if( auto r = create_depth_views( d, desc, layout, entry ); !r )
                {
                    return r;
                }
            }
            if( layout.render_target )
            {
                entry.rtv = d.rtv_heap.allocate();
                if( entry.rtv == cpu_descriptor_heap::invalid_index )
                {
                    return make_error( "RTV ディスクリプタが足りません" );
                }
                d.d3d->CreateRenderTargetView( entry.resource.get(), nullptr, d.rtv_heap.cpu( entry.rtv ) );
            }
            if( layout.shader_resource )
            {
                if( auto r = create_shader_resource_view( d, layout, entry ); !r )
                {
                    return r;
                }
            }
            if( layout.unordered_access )
            {
                return create_unordered_access_views( d, desc, layout, entry );
            }
            return {};
        }
    }

    result<texture_handle> device::create_texture( const texture_desc& desc, std::span<const texture_subresource_data> initial_data )
    {
        const std::scoped_lock lock( m_impl->resource_mutex );
        impl& d = *m_impl;
        const auto layout = describe_texture( desc );
        if( !layout )
        {
            return layout.error();
        }
        texture_entry entry;
        entry.width = desc.width;
        entry.height = desc.height;
        entry.texture_format = desc.texture_format;
        entry.usage = desc.usage;
        entry.dimension = desc.dimension;
        entry.array_size = layout.value().array_size;
        entry.mip_levels = layout.value().mip_levels;
        entry.sample_count = layout.value().sample_count;
        if( !supports_sample_count( desc.texture_format, entry.sample_count ) )
        {
            return make_error( std::format( "この GPU は形式 {} の見本の数 {} の MSAA に対応していません", static_cast<int>( desc.texture_format ),
                                            entry.sample_count ) );
        }
        if( !initial_data.empty() && entry.sample_count > 1 )
        {
            return make_error( "MSAA のテクスチャに初期データは渡せません" );
        }
        if( auto r = allocate_texture( d, desc, layout.value(), entry ); !r )
        {
            return r.error();
        }
        set_debug_name( entry.resource.get(), desc.debug_name );
        if( auto r = initialize_texture( d, desc, layout.value(), entry, initial_data ); !r )
        {
            // 作りかけのリソースとディスクリプタは、GPU が使い終わってから解放する
            d.defer_release( release_of( entry ) );
            return r.error();
        }
        const texture_handle handle = d.textures.create( std::move( entry ) );
        if( !handle )
        {
            d.defer_release( release_of( entry ) );   // 入れられなかった(entry はそのまま): 実体とディスクリプタを返す
            return make_error( "テクスチャの数が上限に達しました" );
        }
        return handle;
    }

    void device::destroy( texture_handle texture )
    {
        const std::scoped_lock lock( m_impl->resource_mutex );
        texture_entry* entry = m_impl->textures.get( texture );
        if( !entry )
        {
            NE_ASSERT_FAIL( "invalid handle" );
            return;
        }
        m_impl->defer_release( release_of( *entry ) );
        m_impl->textures.destroy( texture );
    }

    u32 device::bindless_index( texture_handle texture ) const noexcept
    {
        const std::scoped_lock lock( m_impl->resource_mutex );
        const texture_entry* entry = m_impl->textures.get( texture );
        return entry && entry->srv != shader_visible_heap::invalid_index ? entry->srv : invalid_bindless_index;
    }

    bool device::supports_sample_count( format f, u32 count ) const noexcept
    {
        if( count == 1 )
        {
            return true;
        }
        if( !is_valid_sample_count( count ) )
        {
            return false;
        }
        D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS levels = {};
        levels.Format = to_dxgi( f );
        levels.SampleCount = count;
        return SUCCEEDED( m_impl->check_feature( D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS, levels ) ) && levels.NumQualityLevels > 0;
    }

    texture_desc device::texture_description( texture_handle texture ) const noexcept
    {
        const std::scoped_lock lock( m_impl->resource_mutex );
        texture_desc desc;
        if( const texture_entry* entry = m_impl->textures.get( texture ) )
        {
            desc.width = entry->width;
            desc.height = entry->height;
            desc.texture_format = entry->texture_format;
            desc.usage = entry->usage;
            desc.dimension = entry->dimension;
            desc.array_size = entry->array_size;
            desc.mip_levels = entry->mip_levels;
            desc.sample_count = entry->sample_count;
        }
        return desc;
    }

    resource_state device::texture_initial_state( const texture_desc& desc ) noexcept
    {
        if( has_flag( desc.usage, texture_usage::depth_stencil ) )
        {
            return resource_state::depth_write;
        }
        if( has_flag( desc.usage, texture_usage::render_target ) )
        {
            return resource_state::render_target;
        }
        return resource_state::common;
    }

    memory_requirements device::texture_memory_requirements( const texture_desc& desc ) const
    {
        auto layout = describe_texture( desc );
        if( !layout )
        {
            return {};
        }
        const D3D12_RESOURCE_ALLOCATION_INFO info = allocation_info( m_impl->d3d.get(), layout.value().resource );
        memory_requirements requirements;
        requirements.size = info.SizeInBytes;
        requirements.alignment = info.Alignment;
        requirements.category = layout.value().depth || layout.value().render_target ? memory_category::render_targets
                                                                                     : memory_category::textures;
        return requirements;
    }
}
