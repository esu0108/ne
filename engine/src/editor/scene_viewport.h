#pragma once

// シーンのパネル(editor_app が 1 つ持つ): パネルの大きさのテクスチャに 3D を描き、入力を振り分けて、ギズモ・クリックで選ぶ・
// エディタのカメラ・選んだものへ寄る動き・ツールの線(ギズモ・光とカメラのアイコン・太陽の光線)・選んだものの輪郭線を受け持つ。
//
//   viewport.update( frame, { .area = shell.scene_area(), ... }, selected );   // 入力の段(パネルの後)
//   … キー・コマンド・置く頼み(viewport.input()・camera() を使う) …
//   viewport.finish( frame, selected );                                       // 描く段(外枠の end_frame() の前)
//
// - 入力: scene_input_router。ポインタはパネルの上でどの UI も使っていないときだけ(押したら離すまで受け取り続ける)、キーは
//   UI の入力フィールド・ゲームが使っていないときだけ。位置はパネルの中(物理ピクセル)
// - ギズモは主(先祖を選んでいればその先祖)に出し、ほかの選んだもの(先祖を選んでいないもの)も一緒に動かす
// - 何も無い所から左ドラッグで矩形選択(marquee_select)。囲んでいる四角をパネルに出す
// - 必要なときだけ描く(offscreen_view::changed): カメラ・パネルの大きさ・輪郭線の対象・ツールの線が変わったか、クリックの結果を
//   待っているか、寄る動きの途中か、登録したコンポーネントが変わったとき(scene_changed()。ゲームのパネルも使う)
// - registry と document はこれより長く生きること

#include "ne/app/application.h"
#include "ne/app/view_target.h"
#include "ne/editor/gizmo.h"
#include "ne/editor/selection.h"
#include "ne/editor/selection_picker.h"
#include "ne/platform/input.h"
#include "ne/scene/camera.h"
#include "ne/scene/component_changes.h"
#include "ne/scene/component_registry.h"
#include "ne/scene/debug_draw.h"
#include "ne/ui/document.h"
#include "ne/ui/style_sheet.h"
#include "ne/ui/world_panel.h"

#include "editor_camera.h"
#include "marquee_select.h"
#include "scene_overlay.h"
#include "shared_style_sheet.h"
#include "view_focus.h"

#include <entt/entity/registry.hpp>
#include <glm/glm.hpp>

#include <optional>
#include <vector>

namespace ne::editor
{
    // UI が使ったポインタ・キーを 3D の画面・ゲームに渡さない(カーソルの位置は残す)
    void strip_pointer( platform::input_state& input ) noexcept;
    void strip_keys( platform::input_state& input ) noexcept;
    // 位置を origin からのもの(パネルの中)にする(押した・離した位置も)
    platform::input_state offset_input( const platform::input_state& input, glm::vec2 origin );

    // シーンのパネルに渡す入力を決める
    class scene_input_router
    {
    public:
        // over: ポインタがパネルの中身の上にあって、どの UI も使っていない。keyboard_taken: UI の入力フィールドかゲームがキーを使う
        platform::input_state route( const platform::input_state& raw, glm::vec2 origin, bool over, bool keyboard_taken );

        bool pointer() const noexcept { return m_pointer; }   // このフレーム、3D の画面がポインタを受ける
        bool active() const noexcept { return m_active; }     // 最後に押したのがシーンのパネル
        bool captured() const noexcept { return m_capture; }  // パネルの上で押したボタンを離すまで

    private:
        bool m_pointer = false;
        bool m_active = false;
        bool m_capture = false;
    };

    // シーンのパネルの上で働くツール(ナビゲーションの経路を試すなど。scene_viewport::set_tool())。
    // update() はギズモの後、矩形選択・クリックで選ぶの前。draw() はツールの線を足す(見た目が変われば描き直す)
    class viewport_tool
    {
    public:
        virtual ~viewport_tool() = default;
        // pointer: このフレーム 3D の画面がポインタを受ける。ポインタを使ったら true(矩形選択・クリックで選ぶに渡さない)
        virtual bool update( const platform::input_state& input, const ui::world_camera& camera, bool pointer ) = 0;
        virtual void draw( scene::debug_draw& lines ) = 0;
    };

    // 初めの視点: シーンの最初のカメラの所(無ければ原点を斜め上から)
    struct editor_view
    {
        editor_camera camera;
        scene::camera lens;
    };
    editor_view initial_view( const entt::registry& registry );

    struct scene_viewport_desc
    {
        rhi::device& device;
        entt::registry& registry;
        const scene::component_registry& components;
        ui::document& doc;
        ui::node content;   // シーンのパネルの中身(アイコンを重ねる)
    };

    struct scene_viewport_frame
    {
        std::optional<ui::rect> area;          // パネルの中身(前のフレームのレイアウト。無ければ見えていない)
        glm::vec2 viewport = glm::vec2( 1.0f );   // ウィンドウの大きさ(見えていないときのカメラの縦横比)
        float scale = 1.0f;                     // UI の大きさ
        bool pointer_over = false;              // ポインタがパネルの上で、どの UI も使っていない
        bool keyboard_taken = false;            // UI の入力フィールドかゲームがキーを使う
        std::optional<float> game_aspect;       // ゲームのパネルの縦横比(見えていなければ無し: 前のものを使う)。カメラの視錐台に
    };

    class scene_viewport final : non_copyable
    {
    public:
        explicit scene_viewport( const scene_viewport_desc& desc );
        ~scene_viewport();
        scene_viewport( scene_viewport&& ) = delete;
        scene_viewport& operator=( scene_viewport&& ) = delete;

        // 入力の段: テクスチャを合わせ、入力を振り分け、ギズモ(frame.focus に足す)と、クリックで選ぶ(描き終えた当たりを受け取る)
        void update( app::frame_context& frame, const scene_viewport_frame& in, selection& selected );
        // 描く段: ツールの線と輪郭線、カメラを進め、見えていればビューを frame.packet に入れる
        void finish( app::frame_context& frame, const selection& selected );

        // ツール(無ければ nullptr)。ツールはこれより長く生かす
        void set_tool( viewport_tool* tool ) noexcept { m_tool = tool; }

        // このフレームのビューの描画の機能への入力(update() から finish() の間に足す。ライトマップのベイクの頼みなど)
        render::view_parameters& view_parameters() noexcept { return m_view_desc.parameters; }
        // このフレームは見た目が変わらなくても描く(続けて描いてほしい間、毎フレーム)
        void request_draw() noexcept { m_draw_requested = true; }

        // 選んだものにカメラを合わせる(向きを保って滑らかに寄る)
        void frame_selected( const selection& selected );

        const platform::input_state& input() const noexcept { return m_input; }   // 3D の画面に渡した入力(パネルの中の位置)
        bool active() const noexcept { return m_router.active(); }
        const ui::world_camera& camera() const noexcept { return m_camera; }
        std::optional<ui::rect> area() const noexcept { return m_area; }
        u32 image() const noexcept;                                               // パネルに出す画像(無ければ invalid_index)
        glm::vec2 image_size() const noexcept { return m_size / m_scale; }        // 論理ピクセル
        std::optional<float> speed_hint() const noexcept;                         // 速さを変えたすぐ後なら m/s
        bool scene_changed() const noexcept { return m_scene_changed; }           // このフレームに登録したコンポーネントが変わった(finish() で決まる)
        bool view_changed() const noexcept { return m_view_changed; }             // このフレームにビューを描き直す(調べる用)

        gizmo& tools() noexcept { return m_gizmo; }
        const gizmo& tools() const noexcept { return m_gizmo; }
        editor_view& view() noexcept { return m_view; }
        const marquee_select& marquee() const noexcept { return m_marquee; }

    private:
        entt::registry& m_registry;
        const scene::component_registry& m_components;
        app::view_target m_target;   // runtime_desc::view_pipelines の 0 で描く
        scene_overlay m_overlay;
        gizmo m_gizmo;
        viewport_tool* m_tool = nullptr;
        scene::debug_draw m_lines;   // ツールの線(シーンのビューだけ)
        selection_picker m_picker{ { .icon_radius = 14.0f } };   // 光とカメラはアイコン(scene_overlay)の大きさで当てる
        editor_view m_view;
        view_focus m_focus;
        scene_input_router m_router;
        marquee_select m_marquee;
        ui::document& m_doc;
        shared_style_sheet m_sheet;
        ui::node m_marquee_box;   // 囲んでいる四角(ドラッグしている間だけ見せる)

        // このフレーム
        std::optional<ui::rect> m_area;
        glm::vec2 m_size = glm::vec2( 1.0f );
        float m_scale = 1.0f;
        float m_game_aspect = 16.0f / 9.0f;   // 選んだカメラの視錐台の縦横比(ゲームのパネルの最後に見えた大きさ)
        ui::world_camera m_camera;
        platform::input_state m_input;
        app::offscreen_view m_view_desc;
        entt::entity m_pivot = entt::null;

        // 必要なときだけ描く: 前に描いたときの見た目を決めるもの
        struct look
        {
            glm::mat4 view = glm::mat4( 0.0f );
            glm::mat4 projection = glm::mat4( 0.0f );
            glm::vec2 size = glm::vec2( 0.0f );
            std::vector<entt::entity> outline;
            u64 lines = 0;
            friend bool operator==( const look&, const look& ) = default;
        };
        look m_look;
        scene::component_changes m_changes;
        bool m_scene_changed = true;
        bool m_view_changed = true;
        bool m_draw_requested = false;   // request_draw()(finish() で戻す)
    };
}
