#include "scene_viewport.h"

#include "ne/core/hash.h"
#include "ne/render/outline.h"

#include "editor_theme.h"
#include "ne/scene/hierarchy.h"

#include <algorithm>

namespace ne::editor
{
    void strip_pointer( platform::input_state& input ) noexcept
    {
        input.buttons_down.reset();
        input.buttons_pressed.reset();
        input.pointer_events.clear();
        input.mouse_delta = glm::vec2( 0.0f );
        input.wheel = 0.0f;
        input.wheel_horizontal = 0.0f;
    }

    void strip_keys( platform::input_state& input ) noexcept
    {
        input.keys_down.reset();
        input.keys_pressed.reset();
        input.text_events.clear();
    }

    platform::input_state offset_input( const platform::input_state& input, glm::vec2 origin )
    {
        platform::input_state out = input;
        out.cursor -= origin;
        for( platform::pointer_event& e : out.pointer_events )
        {
            e.position -= origin;
        }
        return out;
    }

    // --- 入力の振り分け ---

    platform::input_state scene_input_router::route( const platform::input_state& raw, glm::vec2 origin, bool over, bool keyboard_taken )
    {
        // パネルの上で押したら、離すまで 3D の画面が受け取る(ギズモや視点のドラッグがほかのパネルの上に出ても続く)
        const bool any_button = raw.buttons_down.any();
        if( !any_button )
        {
            m_capture = false;
        }
        m_pointer = over || m_capture;
        if( std::ranges::any_of( raw.pointer_events, []( const platform::pointer_event& p ) { return p.down; } ) )
        {
            m_active = over;
        }
        if( m_pointer && !raw.pointer_events.empty() && any_button )
        {
            m_capture = true;
        }
        platform::input_state out = offset_input( raw, origin );
        if( !m_pointer )
        {
            strip_pointer( out );
        }
        if( keyboard_taken )
        {
            strip_keys( out );
        }
        return out;
    }

    editor_view initial_view( const entt::registry& registry )
    {
        for( const auto [ entity, lens ] : registry.view<scene::camera>().each() )
        {
            if( registry.all_of<scene::transform>( entity ) )
            {
                const scene::transform pose = scene::world_pose( registry, entity );
                const glm::vec3 direction = pose.rotation * glm::vec3( 0.0f, 0.0f, -1.0f );
                return { .camera = editor_camera::looking_at( pose.position, pose.position + direction * 5.0f ), .lens = lens };
            }
        }
        return { .camera = editor_camera::looking_at( glm::vec3( 0.0f, 3.0f, 8.0f ), glm::vec3( 0.0f ) ), .lens = {} };
    }

    // --- シーンのパネル ---

    scene_viewport::scene_viewport( const scene_viewport_desc& desc )
        : m_registry( desc.registry ),
          m_components( desc.components ),
          m_target( desc.device, "editor_scene" ),
          m_overlay( desc.doc, desc.content ),
          m_view( initial_view( desc.registry ) ),
          m_doc( desc.doc ),
          m_changes( desc.registry, desc.components )
    {
        constexpr std::string_view style = R"nss(
.scene-marquee { border: 1px $accent; background: $accent-14; }
.scene-marquee-hidden { display: none; }
)nss";
        m_sheet = shared_style_sheet( m_doc, "editor_scene.nss", style );
        ui::layout_style box;
        box.position = ui::position::absolute;
        m_marquee_box = m_doc.create( desc.content, "scene-marquee scene-marquee-hidden", box );
    }

    scene_viewport::~scene_viewport()
    {
        m_doc.destroy( m_marquee_box );
    }

    void scene_viewport::update( app::frame_context& frame, const scene_viewport_frame& in, selection& selected )
    {
        // その大きさのテクスチャに描く(前のフレームのレイアウト。隠れていれば今のまま)
        m_area = in.area;
        m_scale = in.scale;
        if( in.game_aspect && *in.game_aspect > 0.0f )
        {
            m_game_aspect = *in.game_aspect;
        }
        if( m_area )
        {
            m_size = glm::max( glm::round( m_area->size() ), glm::vec2( 1.0f ) );
            m_target.resize( glm::uvec2( m_size ), frame );
        }
        else
        {
            // 隠れている: テクスチャはそのまま。カメラの縦横比はテクスチャに合わせる
            m_size = m_target.size().x > 0 ? glm::vec2( m_target.size() ) : in.viewport;
        }
        m_camera = ui::world_camera::from( scene::view_matrix( m_view.camera.pose() ), m_view.lens.projection( m_size.x / m_size.y ), m_size, m_scale );
        m_view_desc = app::offscreen_view{ .pipeline = 0, .target = m_target.target(), .view_key = m_target.id() };

        m_input = m_router.route( frame.input, m_area ? m_area->min : glm::vec2( 0.0f ), in.pointer_over, in.keyboard_taken );

        // ギズモ: 主(先祖を選んでいればその先祖)に出し、ほかの選んだもの(先祖を選んでいないもの)も一緒に動かす
        std::vector<entt::entity> moving = selected.roots( m_registry );
        m_pivot = selected.entity();
        for( entt::entity p = m_pivot; p != entt::null; p = scene::parent_of( m_registry, p ) )
        {
            if( std::ranges::find( moving, p ) != moving.end() )
            {
                m_pivot = p;
            }
        }
        std::erase( moving, m_pivot );
        m_gizmo.update( m_registry, m_pivot, m_input, m_camera, m_router.pointer(), moving );
        frame.focus.add( m_gizmo );
        if( m_gizmo.wants_pointer() )
        {
            strip_pointer( m_input );
        }
        if( m_tool != nullptr && m_tool->update( m_input, m_camera, m_router.pointer() ) )
        {
            strip_pointer( m_input );
        }
        (void)m_marquee.update( m_input, m_registry, m_components, m_camera, selected );   // 何も無い所からのドラッグ

        // クリックで選ぶ: 描き終えたシーンのビュー(ne.pick)の当たり
        for( const app::render_result& rendered : frame.rendered )
        {
            for( const render::view_outputs& outputs : rendered.offscreen_outputs )
            {
                if( const auto chosen = m_picker.receive( m_registry, outputs, selected.entity() ) )
                {
                    if( !m_picker.additive() )
                    {
                        selected.select( *chosen );
                    }
                    else if( *chosen != entt::null )
                    {
                        selected.toggle( *chosen );   // Ctrl+クリック: 足す・外す
                    }
                }
            }
        }
        m_picker.update( m_registry, m_components, m_input, m_camera, m_view_desc.parameters );
    }

    void scene_viewport::finish( app::frame_context& frame, const selection& selected )
    {
        // ツールの線(ギズモ・太陽の光線)はシーンのビューだけに描く(runtime::debug_draw() はゲームのビューにも行く)
        const entt::entity primary = selected.entity();
        m_gizmo.draw( m_registry, m_registry.valid( m_pivot ) ? m_pivot : primary, m_camera, m_lines );
        m_overlay.update( m_registry, primary, m_camera );   // 光とカメラのアイコン、太陽の光線
        m_overlay.draw( m_registry, primary, m_camera, m_lines );
        m_overlay.draw_frustums( m_registry, selected.entities(), m_game_aspect, m_lines );   // 選んだカメラの視錐台
        m_overlay.draw_ddgi( m_registry, selected.entities(), m_lines );                       // 選んだ DDGI の範囲
        m_overlay.draw_irradiance_volumes( m_registry, selected.entities(), m_lines );   // 選んだ照度のボリュームとブリック
        m_overlay.draw_particle_emitters( m_registry, selected.entities(), m_lines );          // 選んだエミッターの出す形
        if( m_tool != nullptr )
        {
            m_tool->draw( m_lines );
        }
        look next;
        if( scene::debug_lines lines = m_lines.take( frame.delta_time ); !lines.empty() )
        {
            next.lines = fnv1a64{}
                             .update( hash_bytes( std::as_bytes( std::span( lines.depth_tested ) ) ) )
                             .update( hash_bytes( std::as_bytes( std::span( lines.overlay ) ) ) )
                             .value();
            m_view_desc.parameters.set( std::move( lines ) );
        }
        next.outline = outline_targets_of( m_registry, selected );
        m_view_desc.parameters.set( render::selection_outline{ .entities = next.outline } );

        // 囲んでいる四角(物理ピクセル → 論理ピクセル)
        const std::optional<ui::rect> dragged = m_marquee.area();
        if( m_doc.has_class( m_marquee_box, "scene-marquee-hidden" ) == dragged.has_value() )
        {
            m_doc.toggle_class( m_marquee_box, "scene-marquee-hidden", !dragged );
        }
        if( dragged )
        {
            ui::layout_style& box = m_doc.edit_layout( m_marquee_box );
            box.inset.left = dragged->min.x / m_scale;
            box.inset.top = dragged->min.y / m_scale;
            box.width = ui::length::px( dragged->width() / m_scale );
            box.height = ui::length::px( dragged->height() / m_scale );
        }

        // カメラ: 右ドラッグで飛ぶ、Alt+左ドラッグで回る、中ボタンで平行移動、ホイールで寄る
        if( m_view.camera.update( m_input, frame.delta_time, m_camera.pixel_size_at( m_view.camera.distance() ), !m_gizmo.dragging() ) )
        {
            m_focus.cancel();   // 操作でカメラを動かしたら、寄るのをやめる
        }
        if( const std::optional<glm::vec3> position = m_focus.update( frame.delta_time ) )
        {
            m_view.camera.set_position( *position );
        }
        m_view_desc.view = scene::view_matrix( m_view.camera.pose() );
        m_view_desc.lens = m_view.lens;

        // 必要なときだけ描く(シーンの差分・読み込みの進みはエンジンが見る)
        next.view = m_view_desc.view;
        next.projection = m_view.lens.projection( m_size.x / m_size.y );
        next.size = m_size;
        m_scene_changed = !m_changes.empty();
        m_changes.clear();
        m_view_changed = next != m_look || m_scene_changed || m_picker.waiting() || m_focus.active() || m_draw_requested;
        m_draw_requested = false;
        m_view_desc.changed = m_view_changed;
        m_look = std::move( next );
        if( m_area && m_view_desc.target.valid() )
        {
            frame.packet.offscreen_views.push_back( std::move( m_view_desc ) );
        }
        m_view_desc = {};
    }

    void scene_viewport::frame_selected( const selection& selected )
    {
        const std::optional<math::box> box = selection_bounds( m_registry, selected.entities() );
        if( !box )
        {
            return;
        }
        const float aspect = m_area && m_area->height() > 0.0f ? m_area->width() / m_area->height() : 16.0f / 9.0f;
        const glm::vec3 target = focus_position( m_view.camera.rotation(), m_view.lens.vertical_fov, aspect, *box );
        m_view.camera.set_distance( glm::length( box->center() - target ) );   // 注視点は選んだものの中心
        m_focus.start( m_view.camera.position(), target );
    }

    u32 scene_viewport::image() const noexcept { return m_target.valid() ? m_target.bindless() : shader::invalid_index; }

    std::optional<float> scene_viewport::speed_hint() const noexcept
    {
        return m_view.camera.since_speed_change() < 1.5f ? std::optional<float>( m_view.camera.speed() ) : std::nullopt;
    }
}
