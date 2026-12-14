#include "material_preview_view.h"

#include "editor_pipeline.h"

#include "ne/asset/material_file.h"
#include "ne/render/material_assets.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <memory>
#include <vector>

namespace ne::editor
{
    namespace
    {
        constexpr float vertical_fov = 35.0f * 3.14159265f / 180.0f;   // 35 度
        constexpr float fit_margin = 1.15f;            // 収まる距離に掛ける(球の周りに余白)
        constexpr float min_zoom = 1.0f / fit_margin;  // ここで球の縁がフィールドの縁にちょうど触れる
        constexpr float max_zoom = 2.5f;
        constexpr float max_pitch = 1.45f;           // 真上・真下の手前で止める
        constexpr float radians_per_pixel = 0.008f;
        constexpr float zoom_per_notch = 0.9f;       // 1 ノッチで距離 × 0.9
        // カメラから見た光の来る向き(左上の手前。ビュー空間。+Z がカメラの側)
        const glm::vec3 light_from_view = glm::normalize( glm::vec3( -0.6f, 0.7f, 0.5f ) );
    }

    material_preview_view::material_preview_view( view_target_pool& targets, render::texture_assets& textures )
        : m_targets( targets ), m_textures( textures ), m_target( targets.acquire() ), m_value( asset::default_material() )
    {
    }

    material_preview_view::~material_preview_view()
    {
        m_targets.release( m_target );   // まだ描いていないパケットが指しているかもしれないので、捨てるのは置き場
    }

    void material_preview_view::set_material( const asset::material_format::material& value )
    {
        m_value = value;
        m_value_changed = true;
        // 値が使うテクスチャだけを持つ(足りないものは頼む)
        const std::vector<guid> used = render::material_textures( value );
        std::erase_if( m_loaded, [ & ]( const auto& entry ) { return std::ranges::find( used, entry.first ) == used.end(); } );
        for( const guid& id : used )
        {
            if( !m_loaded.contains( id ) )
            {
                m_loaded.emplace( id, m_textures.load( id ) );
            }
        }
    }

    void material_preview_view::orbit( glm::vec2 pixels ) noexcept
    {
        if( pixels == glm::vec2( 0.0f ) )
        {
            return;
        }
        m_yaw -= pixels.x * radians_per_pixel;
        m_pitch = std::clamp( m_pitch + pixels.y * radians_per_pixel, -max_pitch, max_pitch );
        m_camera_moved = true;
    }

    void material_preview_view::zoom( float notches ) noexcept
    {
        if( notches == 0.0f )
        {
            return;
        }
        m_zoom = std::clamp( m_zoom * std::pow( zoom_per_notch, notches ), min_zoom, max_zoom );
        m_camera_moved = true;
    }

    float material_preview_view::fit_distance() const noexcept
    {
        // 縦と横の狭い方の画角に、半径 1 の球(中心から見た半角 asin( 1 / d ))が収まる距離
        const float half_vertical = vertical_fov * 0.5f;
        const float half_horizontal = std::atan( std::tan( half_vertical ) * m_aspect );
        return fit_margin / std::sin( std::min( half_vertical, half_horizontal ) );
    }

    glm::mat4 material_preview_view::view_matrix() const noexcept
    {
        const glm::vec3 eye = distance() * glm::vec3( std::cos( m_pitch ) * std::sin( m_yaw ), std::sin( m_pitch ), std::cos( m_pitch ) * std::cos( m_yaw ) );
        return glm::lookAt( eye, glm::vec3( 0.0f ), glm::vec3( 0.0f, 1.0f, 0.0f ) );
    }

    render::material_preview material_preview_view::parameters() const
    {
        std::vector<render::texture_binding> bindings;
        render::material_preview preview;
        for( const auto& [ id, texture ] : m_loaded )
        {
            if( const render::gpu_texture* ready = texture.get() )
            {
                bindings.push_back( { id, ready->bindless } );
                preview.textures.push_back( texture );
            }
        }
        preview.material = render::gpu_material_of( m_value, bindings );
        preview.group_flags = render::material_group_flags( m_value );
        const glm::mat4 to_world = glm::inverse( view_matrix() );
        preview.light_direction = -glm::normalize( glm::vec3( to_world * glm::vec4( light_from_view, 0.0f ) ) );
        return preview;
    }

    u64 material_preview_view::ready_signature() const noexcept
    {
        u64 signature = 0;
        for( const auto& [ id, texture ] : m_loaded )
        {
            if( const render::gpu_texture* ready = texture.get() )
            {
                // 順に依らない(足し合わせる)。読み直して番号が変わっても変わる
                signature += std::hash<guid>{}( id ) * 0x9e3779b97f4a7c15ull ^ ( static_cast<u64>( ready->bindless ) + 1 );
            }
        }
        return signature;
    }

    void material_preview_view::submit( app::frame_context& frame, glm::uvec2 size )
    {
        if( size.x > 0 && size.y > 0 )
        {
            const float aspect = static_cast<float>( size.x ) / static_cast<float>( size.y );
            if( aspect != m_aspect )
            {
                m_aspect = aspect;
                m_camera_moved = true;   // 収まる距離が変わる
            }
        }
        m_target.resize( size, frame );
        if( !m_target.valid() )
        {
            return;
        }
        // 入力が変わったときだけ作り直す(ほかのフレームは同じものを渡す)
        const u64 ready = ready_signature();
        bool changed = m_target.texture() != m_drawn_texture;
        if( !m_shared || m_value_changed || m_camera_moved || ready != m_shared_ready )
        {
            m_shared = std::make_shared<const render::material_preview>( parameters() );
            m_shared_ready = ready;
            changed = changed || m_camera_moved || m_shared->group_flags != m_drawn_flags ||
                      std::memcmp( &m_shared->material, &m_drawn, sizeof( m_drawn ) ) != 0;
            m_drawn = m_shared->material;
            m_drawn_flags = m_shared->group_flags;
        }
        m_drawn_texture = m_target.texture();
        m_camera_moved = false;
        m_value_changed = false;

        app::offscreen_view view{ .pipeline = view_pipelines::material_preview,
                                  .target = m_target.target(),
                                  .view_key = m_target.id(),
                                  .view = view_matrix(),
                                  .background = { 0.18f, 0.185f, 0.2f, 1.0f },
                                  .changed = changed,
                                  .uses_scene = false };   // シーンは描かない
        view.lens.vertical_fov = vertical_fov;
        view.parameters.share( m_shared );
        frame.packet.offscreen_views.push_back( std::move( view ) );
    }
}
