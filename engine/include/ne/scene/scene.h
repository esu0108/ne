#pragma once

// シーン(scene::scene): entt::registry を持ち、ワールドのトランスフォームと、描画に関係する変化(scene_delta)を記録する。

#include "ne/core/guid.h"
#include "ne/core/types.h"
#include "ne/scene/components.h"
#include "ne/scene/entity_set.h"
#include "ne/scene/hierarchy.h"

#include <entt/entity/registry.hpp>
#include <entt/signal/sigh.hpp>

#include <glm/glm.hpp>

#include <optional>

#include <vector>

namespace ne::scene
{
    // 描画に関係する変化(常駐描画シーンへ送る差分)
    struct render_instance_update
    {
        entt::entity entity = entt::null;
        glm::mat4 world = glm::mat4( 1.0f );
        asset::asset<render::gpu_mesh> mesh;
        std::vector<asset::asset<render::gpu_material>> materials;   // サブメッシュごとの差し替え(mesh_renderer::materials)
        bool cast_shadows = true;
        bool static_object = false;
        bool ground = false;
        std::optional<lightmap_instance> lightmap;   // ライトマップの割り当て(scene::lightmap_instance を持つもの)
    };

    // スキンのあるインスタンスの、このフレームのスキンの行列(skin_matrices の [ first, first + count ))
    struct skin_update
    {
        entt::entity entity = entt::null;
        u32 first = 0;
        u32 count = 0;
    };

    // ブレンドシェイプのあるインスタンスの、このフレームの重み(morph_weights の [ first, first + count ))
    struct morph_update
    {
        entt::entity entity = entt::null;
        u32 first = 0;
        u32 count = 0;
    };

    struct scene_delta
    {
        std::vector<render_instance_update> updated;   // 追加または変更(world_transform と mesh_renderer の両方を持つもの)
        std::vector<entt::entity> removed;              // 描く物でなくなった、または破棄されたエンティティ
        // スキン(差分ではなく毎フレームのスナップショット。anim::extract_deformations() が加える)。
        // ここに無いインスタンスは、スキンのあるメッシュでもバインドポーズのまま描く
        std::vector<skin_update> skins;
        std::vector<glm::mat4> skin_matrices;
        // ブレンドシェイプの重み(スナップショット。anim::extract_deformations() が加える。値は scene::morph_weights と同じ)
        std::vector<morph_update> morphs;
        std::vector<std::optional<float>> morph_weights;
        bool empty() const noexcept { return updated.empty() && removed.empty() && skins.empty() && morphs.empty(); }
    };

    // シーン。entt::registry を1つ持ち、ワールドのトランスフォームと、描画に関係するコンポーネントの変化を記録する。
    //
    // transform の変化と親子の付け替えを記録し、update_world_transforms() で変わったものとその子孫の world_transform を求め直す。
    // world_transform / mesh_renderer / lightmap_instance の変化(world_transform は mesh_renderer を持つものだけ)を記録し、
    // extract_changes() でフレームの差分として取り出す(差分だけを GPU に送るため)。
    // 親を持つエンティティを消すと、その子はルートになる(ワールドのトランスフォームは保つ。子も消すなら destroy_recursive())。
    //
    // シグナルの中では記録(record_*)と、消える前の後片付け(release_*)だけを行う。
    //   | 変化                                   | 記録                   | 反映                          |
    //   | transform の追加・patch                | 動いたもの             | update_world_transforms()     |
    //   | world_transform / mesh_renderer の変化 | 描画の差分             | extract_changes() で取り出す  |
    //   | mesh_renderer / transform の削除       | 描画対象でなくなった   | extract_changes() で取り出す  |
    //
    // registry はそのまま開いている(ゲームのコンポーネントとシステムは registry に直接書く)。ただしエンジンが値を決めるコンポーネント
    // (hierarchy、world_transform、prefab_part、prefab_attachment、file_id、anim::pose)は読むだけで、型がユーザーの書き換えを許さない
    // (ne/core/engine_component.h)。
    // 親子は set_parent() / detach() / destroy_recursive() で変え、world_transform は update_world_transforms() が書く
    class scene final : non_copyable
    {
    public:
        scene();
        ~scene();

        entt::registry& registry() noexcept { return m_registry; }
        const entt::registry& registry() const noexcept { return m_registry; }

        // 前回の呼び出し以降に transform が変わったものと、その子孫の world_transform を求め直す(求めた数を返す)。
        // 祖先も変わっていれば祖先の側でまとめて求める。変化が無ければ何もしない
        u32 update_world_transforms();

        // world_transform を求め直してから、前回の呼び出し以降の差分を取り出し、記録をクリアする
        scene_delta extract_changes();

        // extract_changes() で取り出す描画の差分があるか(「必要なときだけ描画」の判定に使う)。
        // world_transform の変化は、update_world_transforms() で求めた分までを見る(描画されないもの、カメラなどが動いただけなら false)
        bool has_changes() const noexcept { return !m_dirty.empty() || !m_removed.empty(); }

    private:
        void record_change( entt::registry& entities, entt::entity entity );
        void record_removal( entt::registry& entities, entt::entity entity );
        void record_move( entt::registry& entities, entt::entity entity );
        void release_transform( entt::registry& entities, entt::entity entity );
        void record_world_change( entt::registry& entities, entt::entity entity );
        void update_subtree( entt::entity root );

        entt::registry m_registry;
        change_set m_moved;   // transform が変わった(world_transform を求め直す)
        change_set m_dirty;   // 描画の差分に入れる
        std::vector<entt::entity> m_removed;
        std::vector<entt::entity> m_stack;   // update_subtree() の作業領域
        u32 m_updated = 0;
        std::vector<entt::scoped_connection> m_connections;   // m_registry より後に宣言する(先に外れる)
    };
}
