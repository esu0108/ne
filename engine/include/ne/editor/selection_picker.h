#pragma once

// 3D の画面でクリックしてエンティティを選ぶ(エディタのツール)。
//
//   // ゲームスレッドで毎フレーム。input は手前の UI とギズモが使った分を消したもの(focus.game_input())
//   picker.update( registry, components, frame.focus.game_input(), camera, frame.packet.parameters );
//   for( const app::render_result& r : frame.rendered )
//       if( auto chosen = picker.receive( registry, r.outputs, inspector.selected() ) ) inspector.select( *chosen );
//   // 選んだものを光らせる(ne/editor/selection.h、描画の機能 ne.outline)
//   frame.packet.parameters.set( render::selection_outline{ editor::outline_targets( registry, inspector.selected() ) } );
//
// - 左ボタンを押して、ほとんど動かさずに離したらクリック(ドラッグは選ばない)。右ボタンを押している間(カメラ)も選ばない
// - メッシュは GPU で画素単位に当てる(描画の機能 ne.pick。結果は数フレーム後に receive() に届く)。メッシュの無い、場所だけの
//   もの(component_traits::marker のコンポーネントを持つもの。光・カメラ・音など)は、画面の上の位置から icon_radius 以内なら
//   候補にし、メッシュと近い方(カメラから)を選ぶ
// - プレハブ: 最初のクリックは一番外のインスタンスのルートを選ぶ。すでに同じインスタンスの中(ルートかパーツ)を選んでいれば、クリックした
//   ウィジェットを選ぶ。Alt を押しながらなら、いつもクリックしたものを選ぶ
// - Ctrl を押しながらのクリックは additive()(エディタは選んだものに足す・外す)
// - 何も無い所をクリックすると、選びを外す(entt::null を返す)。新しいクリックは、届いていない前のクリックを捨てる

#include "ne/core/types.h"
#include "ne/platform/input.h"
#include "ne/render/picking.h"
#include "ne/render/render_feature.h"
#include "ne/scene/component_registry.h"
#include "ne/ui/world_panel.h"

#include <entt/entity/registry.hpp>
#include <glm/glm.hpp>

#include <optional>
#include <vector>

namespace ne::editor
{

    struct picker_options
    {
        float click_distance = 4.0f;   // 押してから離すまでにこれより動いたらドラッグ(物理ピクセル)
        float icon_radius = 10.0f;     // 光とカメラを当てる半径(論理ピクセル。camera.scale を掛ける)
    };

    class selection_picker final : non_copyable
    {
    public:
        explicit selection_picker( picker_options options = {} ) : m_options( options ) {}

        // クリックしたら parameters(frame_packet::parameters)の render::picking に要求を足す。skip はアプリのカメラ(候補にしない)
        void update( const entt::registry& registry, const scene::component_registry& components, const platform::input_state& input,
                     const ui::world_camera& camera, render::view_parameters& parameters, entt::entity skip = entt::null );

        // 描画の結果(render_result::outputs の render::pick_hits)を受け取る。待っていたクリックの結果なら、選ぶもの
        // (何も無ければ entt::null)を返す。current は今選んでいるもの
        std::optional<entt::entity> receive( const entt::registry& registry, const render::view_outputs& outputs, entt::entity current );

        bool waiting() const noexcept { return m_pending.has_value(); }   // GPU のピックの結果を待っている
        // 最後に receive() が返したクリックで Ctrl を押していた(選んだものに足す・外す)
        bool additive() const noexcept { return m_additive; }

    private:
        struct pending_click
        {
            u64 id = 0;
            bool exact = false;                     // Alt: プレハブのルートに上げない
            bool additive = false;                  // Ctrl: 選んだものに足す・外す
            entt::entity icon = entt::null;         // 画面の上で当たった場所だけのもの
            float icon_distance = 0.0f;             // カメラからの距離
            glm::vec3 camera = glm::vec3( 0.0f );   // クリックしたときのカメラの位置
        };

        // 当てる対象(update() の引数のうち、クリックで使うもの)
        struct pick_scene
        {
            const entt::registry& registry;
            const scene::component_registry& components;
            const ui::world_camera& camera;
            entt::entity skip;
        };

        void click( const pick_scene& pickables, glm::vec2 pixel, bool exact, render::view_parameters& parameters );

        picker_options m_options;
        bool m_additive = false;
        std::optional<glm::vec2> m_press;           // 左ボタンを押した所(押している間)
        std::optional<pending_click> m_pending;
        u64 m_next_id = 1;
    };

    // クリックで当たったもの hit から、選ぶものを決める(プレハブのルートからパーツへ。selection_picker と同じ決まり)
    entt::entity prefab_aware_selection( const entt::registry& registry, entt::entity hit, entt::entity current, bool exact = false );
}
