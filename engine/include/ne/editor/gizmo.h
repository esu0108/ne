#pragma once

// editor::gizmo: 選んだエンティティを、画面の上のハンドルをドラッグして動かす・回す・大きさを変える。
//
//   editor::gizmo gizmo;
//   // ゲームスレッドで毎フレーム。手前の UI の後、カメラの前に
//   gizmo.update( registry, selected, frame.input, camera, frame.focus.pointer_free() );
//   frame.focus.add( gizmo );                                  // ハンドルの上とドラッグの間はポインタを使う
//   gizmo.draw( registry, selected, camera, rt.debug_draw() ); // 物の陰でも見える線で描く
//
// - 移動: 3 つの軸の矢印(その軸の向きにだけ動く)
// - 回転: 3 つの軸の輪(画面の上でエンティティの周りを回した角度だけ、その軸の周りに回す)
// - 大きさ: 3 つの軸の先のボックス(その軸だけ)と中心のボックス(全体を同じ割合で。マウスの左右の動き)
// - 軸の向き: ワールドかエンティティ(local)。大きさはいつもエンティティの軸(スケールはエンティティの軸ごとの値なので)
// - 画面の上の大きさは、カメラからの距離によらず gizmo_options::size(物理ピクセル)
// - 左ボタンでハンドルをつかみ、離すまで動かす。つかんでいる間に Esc で元に戻す(キーボードも使う)。右ボタンを押している間
//   (カメラを回している間)はつかまない
// - 書くのは transform(親から見た値)。親を持つエンティティは、ワールドで動かした値を親から見た値に直す。
//   書くたびに patch のシグナルを出す(物理や音にもそのまま伝わる)
// - いくつか選んだとき: entity(主)にハンドルを出し、つかんだときの others も一緒に動かす。主のワールドのトランスフォームの変化
//   (つかんだときから)を、それぞれのワールドのトランスフォームに当てる(移動はずらす、回転は主の位置の周りに回す、大きさは主の軸で主の位置から)。
//   others に entity の子孫を入れないこと(親と一緒に二重に動く)。Esc で全部戻す
// - app::input_focus のレイヤー(app::input_layer)として渡せる

#include "ne/core/types.h"
#include "ne/platform/input.h"
#include "ne/scene/components.h"
#include "ne/ui/draw_list.h"
#include "ne/ui/world_panel.h"

#include <entt/entity/registry.hpp>
#include <glm/glm.hpp>

#include <array>
#include <optional>
#include <span>
#include <vector>

namespace ne::scene
{
    class debug_draw;
}

namespace ne::editor
{
    enum class gizmo_mode : u8
    {
        translate,
        rotate,
        scale,
    };

    enum class gizmo_space : u8
    {
        world,   // ワールドの X Y Z
        local,   // エンティティの向き(親を含めたワールドの回転)
    };

    struct gizmo_options
    {
        float size = 110.0f;           // 軸の長さ(物理ピクセル)
        float pick_distance = 8.0f;    // ハンドルをつかめる距離(物理ピクセル)
        float line_width = 3.0f;       // 線の太さ(物理ピクセル)
    };

    class gizmo final
    {
    public:
        explicit gizmo( gizmo_options options = {} ) : m_options( options ) {}

        void set_mode( gizmo_mode new_mode ) noexcept;   // 操作を変える(つかんでいる間は変えない)
        gizmo_mode mode() const noexcept { return m_mode; }
        void set_space( gizmo_space new_space ) noexcept;
        gizmo_space space() const noexcept { return m_space; }

        // 入力を処理する。entity が無効か transform を持たなければ何もしない(つかんでいれば離す)。
        // pointer_allowed が false なら、新しくつかまない(手前の UI の上。つかんでいる間は続ける)
        void update( entt::registry& registry, entt::entity entity, const platform::input_state& input, const ui::world_camera& camera,
                     bool pointer_allowed, std::span<const entt::entity> others = {} );
        // ハンドルを描く(マウスが乗っている・つかんでいるものは黄色)
        void draw( const entt::registry& registry, entt::entity entity, const ui::world_camera& camera, scene::debug_draw& debug ) const;

        bool dragging() const noexcept { return m_drag.has_value(); }

        // ポインタを使っている(ハンドルの上にある・ドラッグ中。app::input_layer の関数)
        bool wants_pointer() const noexcept { return m_hovered != part::none || dragging(); }
        bool wants_keyboard() const noexcept { return dragging(); }   // キーボードを使っている(ドラッグ中。Esc で戻す。カメラにキーを渡さない)
        platform::cursor_shape cursor() const noexcept;
        std::optional<ui::rect> text_input_area() const noexcept { return std::nullopt; }
        bool committed_composition() const noexcept { return false; }

    private:
        // ハンドル: 3 つの軸(移動の矢印、回転の輪、大きさのボックス)と中心(大きさ)
        enum class part : u8
        {
            none,
            axis_x,
            axis_y,
            axis_z,
            center,
        };

        // ハンドルを置く場所(ワールド)
        struct frame
        {
            glm::vec3 origin;
            std::array<glm::vec3, 3> axes;   // 長さ 1
            float length;                    // 軸の長さ(メートル)
        };

        struct drag_state
        {
            part handle = part::none;
            entt::entity entity = entt::null;
            scene::transform start_local;    // つかんだときの transform(Esc で戻す)
            scene::transform start_world;    // つかんだときのワールドのトランスフォーム
            frame start_frame;
            glm::vec3 start_point = glm::vec3( 0.0f );    // 移動: つかんだ点(ワールド)
            glm::vec2 start_cursor = glm::vec2( 0.0f );
            float last_angle = 0.0f;                      // 回転: 前のフレームの画面の上の角度
            float angle = 0.0f;                           // 回転: つかんでから回した角度(ラジアン)
            struct follower
            {
                entt::entity entity = entt::null;
                scene::transform start_local;
                glm::mat4 start_world = glm::mat4( 1.0f );
                glm::mat4 parent_inverse = glm::mat4( 1.0f );   // つかんだときの親のワールドの逆行列
            };
            std::vector<follower> followers;              // 一緒に動かすもの
        };

        std::optional<frame> frame_of( const entt::registry& registry, entt::entity entity, const ui::world_camera& camera ) const;
        part pick( const frame& f, const ui::world_camera& camera, glm::vec2 pointer ) const;
        void begin_drag( const entt::registry& registry, entt::entity entity, const frame& f, const ui::world_camera& camera, glm::vec2 pointer,
                         std::span<const entt::entity> others );
        void move_followers( entt::registry& registry, const scene::transform& local );   // 主の新しいローカルから
        void restore_followers( entt::registry& registry );
        void continue_drag( entt::registry& registry, const ui::world_camera& camera, glm::vec2 pointer );
        std::optional<glm::vec3> drag_point( const frame& f, int axis, const ui::world_camera& camera, glm::vec2 pointer ) const;
        float screen_angle( const ui::world_camera& camera, glm::vec2 pointer ) const;
        static void write_local( entt::registry& registry, entt::entity entity, const scene::transform& local );

        bool highlighted( part p ) const noexcept { return m_drag ? m_drag->handle == p : m_hovered == p; }

        gizmo_options m_options;
        gizmo_mode m_mode = gizmo_mode::translate;
        gizmo_space m_space = gizmo_space::world;
        part m_hovered = part::none;
        std::optional<drag_state> m_drag;
    };
}
