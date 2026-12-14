#include "mesh_preview_view.h"

#include "editor_pipeline.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ne::editor
{
    namespace
    {
        constexpr float max_pitch = 1.5f;            // 真上・真下の手前で止める
        constexpr float radians_per_pixel = 0.008f;
        constexpr float zoom_per_notch = 0.9f;       // 1 ノッチで距離 × 0.9
        constexpr float vertical_fov = glm::radians( 35.0f );
        // カメラから見た光の来る向き(左上の手前。ビュー空間。+Z がカメラの側)
        const glm::vec3 light_from_view = glm::normalize( glm::vec3( -0.6f, 0.7f, 0.5f ) );
    }

    mesh_preview_view::mesh_preview_view( view_target_pool& targets, render::mesh_assets& meshes )
        : m_targets( targets ), m_meshes( meshes ), m_target( targets.acquire() )
    {
    }

    mesh_preview_view::~mesh_preview_view()
    {
        m_targets.release( m_target );   // まだ描いていないパケットが指しているかもしれないので、捨てるのは置き場
    }

    void mesh_preview_view::set_mesh( guid id )
    {
        if( id == m_id && m_mesh )
        {
            return;
        }
        m_id = id;
        m_mesh = m_meshes.load( id );
        m_changed = true;
    }

    void mesh_preview_view::set_mode( render::mesh_preview_mode next ) noexcept
    {
        m_changed = m_changed || next != m_mode;
        m_mode = next;
    }

    void mesh_preview_view::set_lod( u32 level ) noexcept
    {
        m_changed = m_changed || level != m_lod;
        m_lod = level;
    }

    void mesh_preview_view::set_selected_joint( i32 joint ) noexcept
    {
        m_changed = m_changed || joint != m_joint;
        m_joint = joint;
    }

    void mesh_preview_view::set_morph_weights( std::span<const float> weights )
    {
        if( std::ranges::equal( weights, m_morph_weights ) )
        {
            return;
        }
        m_morph_weights.assign( weights.begin(), weights.end() );
        m_changed = true;
    }

    void mesh_preview_view::set_materials( std::span<const render::material_asset> materials )
    {
        if( std::ranges::equal( materials, m_materials, []( const render::material_asset& a, const render::material_asset& b ) { return a.id() == b.id(); } ) )
        {
            return;
        }
        m_materials.assign( materials.begin(), materials.end() );
        m_changed = true;
    }

    void mesh_preview_view::set_lines( scene::debug_lines lines )
    {
        const auto same = []( const std::vector<scene::debug_vertex>& a, const std::vector<scene::debug_vertex>& b ) {
            return a.size() == b.size() && ( a.empty() || std::memcmp( a.data(), b.data(), a.size() * sizeof( scene::debug_vertex ) ) == 0 );
        };
        static const scene::debug_lines no_lines;
        const scene::debug_lines& shown = m_lines ? *m_lines : no_lines;
        if( same( lines.depth_tested, shown.depth_tested ) && same( lines.overlay, shown.overlay ) )
        {
            return;
        }
        m_lines = lines.empty() ? nullptr : std::make_shared<const scene::debug_lines>( std::move( lines ) );
        m_changed = true;
    }

    void mesh_preview_view::orbit( glm::vec2 pixels ) noexcept
    {
        if( pixels == glm::vec2( 0.0f ) )
        {
            return;
        }
        m_yaw -= pixels.x * radians_per_pixel;
        m_pitch = std::clamp( m_pitch + pixels.y * radians_per_pixel, -max_pitch, max_pitch );
        m_changed = true;
    }

    void mesh_preview_view::pan( glm::vec2 pixels, float height ) noexcept
    {
        if( pixels == glm::vec2( 0.0f ) || height <= 0.0f )
        {
            return;
        }
        // 注目点の奥行きで、1 ピクセルの動きがカーソルに付いていく量
        const float per_pixel = 2.0f * m_distance * std::tan( vertical_fov * 0.5f ) / height;
        const glm::mat4 to_world = glm::inverse( view_matrix() );
        const glm::vec3 right = glm::vec3( to_world[ 0 ] );
        const glm::vec3 up = glm::vec3( to_world[ 1 ] );
        m_target_point += ( -right * pixels.x + up * pixels.y ) * per_pixel;
        m_changed = true;
    }

    void mesh_preview_view::zoom( float notches ) noexcept
    {
        if( notches == 0.0f )
        {
            return;
        }
        m_distance = std::clamp( m_distance * std::pow( zoom_per_notch, notches ), m_scale * 0.05f, m_scale * 50.0f );
        m_changed = true;
    }

    void mesh_preview_view::frame( const asset::mesh_format::bounds& area ) noexcept
    {
        m_scale = std::max( area.radius, 1e-3f );
        m_target_point = glm::vec3( area.center[ 0 ], area.center[ 1 ], area.center[ 2 ] );
        m_distance = m_scale / std::sin( vertical_fov * 0.5f ) * 1.1f;
        m_changed = true;
    }

    glm::mat4 mesh_preview_view::view_matrix() const noexcept
    {
        const glm::vec3 offset = m_distance * glm::vec3( std::cos( m_pitch ) * std::sin( m_yaw ), std::sin( m_pitch ), std::cos( m_pitch ) * std::cos( m_yaw ) );
        return glm::lookAt( m_target_point + offset, m_target_point, glm::vec3( 0.0f, 1.0f, 0.0f ) );
    }

    render::mesh_preview mesh_preview_view::parameters() const
    {
        render::mesh_preview preview{
            .mesh = m_mesh, .materials = m_materials, .lod = m_lod, .mode = m_mode, .selected_joint = m_joint, .morph_weights = m_morph_weights };
        const glm::mat4 to_world = glm::inverse( view_matrix() );
        preview.light_direction = -glm::normalize( glm::vec3( to_world * glm::vec4( light_from_view, 0.0f ) ) );
        return preview;
    }

    void mesh_preview_view::submit( app::frame_context& context, glm::uvec2 size )
    {
        m_target.resize( size, context );
        if( !m_target.valid() )
        {
            return;
        }
        const render::gpu_mesh* loaded = m_mesh.get();
        u64 hash = loaded != nullptr ? loaded->content_hash : 0;
        for( const render::material_asset& material : m_materials )   // 読み終えた・読み直したマテリアル
        {
            const render::gpu_material* value = material.get();
            hash = hash * 0x100000001b3ull ^ ( value != nullptr ? value->content_hash : static_cast<u64>( material.state() ) );
        }
        const bool changed = m_changed || loaded != m_drawn_mesh || hash != m_drawn_hash || m_target.texture() != m_drawn_texture;
        m_drawn_mesh = loaded;
        m_drawn_hash = hash;
        m_drawn_texture = m_target.texture();
        if( m_changed || !m_shared )   // 入力(メッシュ・マテリアル・カメラ …)を変えたときだけ作り、ほかのフレームは同じものを渡す
        {
            m_shared = std::make_shared<const render::mesh_preview>( parameters() );
        }
        m_changed = false;

        app::offscreen_view view{ .pipeline = view_pipelines::mesh_preview,
                                  .target = m_target.target(),
                                  .view_key = m_target.id(),
                                  .view = view_matrix(),
                                  .background = { 0.18f, 0.185f, 0.2f, 1.0f },
                                  .changed = changed,
                                  .uses_scene = false };
        view.lens.vertical_fov = vertical_fov;
        view.lens.near_plane = std::max( m_distance - m_scale * 2.0f, m_scale * 0.01f );
        view.parameters.share( m_shared );
        if( m_lines )
        {
            view.parameters.share( m_lines );
        }
        context.packet.offscreen_views.push_back( std::move( view ) );
    }
}
