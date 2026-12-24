#include "ne/render/material_assets.h"

#include "ne/asset/material_file.h"
#include "ne/core/hash.h"

#include "ne/interop/gpu_scene.h"

#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cstring>
#include <span>
#include <string_view>
#include <utility>

namespace ne::render
{
    std::vector<guid> material_textures( const asset::material_format::material& m )
    {
        std::vector<guid> ids;
        for( const guid& id : { m.base_color_texture, m.normal_texture, m.orm_texture, m.emissive_texture, m.model_texture } )
        {
            if( id.valid() && std::find( ids.begin(), ids.end(), id ) == ids.end() )
            {
                ids.push_back( id );
            }
        }
        return ids;
    }

    shader::material gpu_material_of( const asset::material_format::material& m, std::span<const texture_binding> textures ) noexcept
    {
        const auto bindless_of = [ & ]( const guid& id ) {
            for( const texture_binding& t : textures )
            {
                if( id.valid() && t.id == id )
                {
                    return t.bindless;
                }
            }
            return rhi::invalid_bindless_index;
        };
        return {
            .base_color = glm::make_vec4( m.base_color ),
            .emissive = glm::make_vec3( m.emissive ),
            .metallic = m.metallic,
            .roughness = m.roughness,
            .alpha_cutoff = m.alpha_cutoff,
            .normal_scale = m.normal_scale,
            .occlusion_strength = m.occlusion_strength,
            .base_color_texture = bindless_of( m.base_color_texture ),
            .normal_texture = bindless_of( m.normal_texture ),
            .orm_texture = bindless_of( m.orm_texture ),
            .emissive_texture = bindless_of( m.emissive_texture ),
            .shading_model = static_cast<u32>( m.model ),
            .model_flags = m.model_flags,
            .model_texture = bindless_of( m.model_texture ),
            .model_padding = 0,
            .model_color = glm::make_vec4( m.model_color ),
            .model_values = glm::make_vec4( m.model_values ),
        };
    }

    shader::material default_gpu_material() noexcept
    {
        asset::material_format::material value = asset::default_material();
        value.base_color[ 0 ] = value.base_color[ 1 ] = value.base_color[ 2 ] = 0.8f;
        value.metallic = 0.0f;
        value.roughness = 0.5f;
        return gpu_material_of( value, {} );
    }

    u32 material_group_flags( const asset::material_format::material& m ) noexcept
    {
        // 両面はカリングの範囲を分け、アルファで抜くものはピクセルシェーダーが捨てる
        return ( ( m.flags & asset::material_format::material_flag_double_sided ) != 0 ? shader::draw_group_flag_double_sided : 0u ) |
               ( m.alpha == asset::material_format::alpha_mode::mask ? shader::draw_group_flag_alpha_mask : 0u );
    }

    material_assets::material_assets( const asset::asset_database& database, job::scheduler& jobs, texture_assets& textures )
        : asset_loader( database, jobs, { .type = gpu_material::asset_type, .label = "マテリアル" } ),
          m_textures( textures )
    {
    }

    material_assets::~material_assets()
    {
        shutdown();
    }

    namespace
    {
        // 読めているテクスチャの番号
        std::vector<texture_binding> bindings_of( std::span<const texture_asset> textures )
        {
            std::vector<texture_binding> out;
            for( const texture_asset& t : textures )
            {
                if( const gpu_texture* texture = t.get() )
                {
                    out.push_back( { texture->id, texture->bindless } );
                }
            }
            return out;
        }
    }

    // ワーカー: 文字を読む
    result<staged_material> material_assets::stage( std::vector<std::byte>&& file, const guid& asset_id )
    {
        auto loaded = asset::parse_material( std::string_view( reinterpret_cast<const char*>( file.data() ), file.size() ) );
        if( !loaded )
        {
            return loaded.error();
        }
        return staged_material{ .id = asset_id, .value = loaded.value() };
    }

    result<std::optional<gpu_material>> material_assets::finish( staged_material& staged, std::string_view )
    {
        // 最初の 1 回: テクスチャを要求する
        if( !staged.textures_requested )
        {
            for( const guid& asset_id : material_textures( staged.value ) )
            {
                staged.textures.push_back( m_textures.load( asset_id ) );
            }
            staged.textures_requested = true;
        }
        if( std::ranges::any_of( staged.textures, []( const texture_asset& t ) { return t.state() == asset::asset_state::loading; } ) )
        {
            return std::optional<gpu_material>();   // まだ
        }
        fnv1a64 content;
        content.update( std::as_bytes( std::span( &staged.value, 1 ) ) );
        for( const texture_asset& t : staged.textures )
        {
            const gpu_texture* texture = t.get();
            content.update( texture ? texture->content_hash : 0 );
        }
        gpu_material material{ .id = staged.id,
                               .source = staged.value,
                               .gpu = gpu_material_of( staged.value, bindings_of( staged.textures ) ),
                               .group_flags = material_group_flags( staged.value ),
                               .textures = std::move( staged.textures ),
                               .content_hash = content.value() };
        return std::optional<gpu_material>( std::move( material ) );
    }

    void material_assets::sync_textures()
    {
        if( std::exchange( m_textures_revision, m_textures.revision() ) == m_textures.revision() )
        {
            return;
        }
        edit_loaded( []( gpu_material& material ) {
            const shader::material now = gpu_material_of( material.source, bindings_of( material.textures ) );
            if( std::memcmp( &now, &material.gpu, sizeof( now ) ) == 0 )
            {
                return false;
            }
            material.gpu = now;
            ++material.texture_changes;
            return true;
        } );
    }
}
