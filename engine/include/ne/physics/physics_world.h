#pragma once

// 物理の世界(Jolt Physics)。シーンごとに1つ持つ。Jolt のヘッダーはここに出さない(engine/src/physics だけが読む)。
//
//   auto world = physics::physics_world::create( physics_context, scene ).value();   // physics::context は全体で1つ
//   physics::register_systems( runtime.schedule(), *world );   // simulation のステージで world->update( frame.simulation ) を呼ぶ
//
// コンポーネントの変化の受け取り方: 変化はその場では物体に反映せず、記録だけする(シグナルの中で Jolt に触らない)。
// 反映は apply_changes()(update() の初めにも呼ぶ)だけが行う。
//   | 変化                                   | 記録                     | 反映(apply_changes() の中の順)              |
//   | transform の patch(親の付け替えも)    | 動いたもの               | 1. 瞬間移動(static / dynamic)、kinematic の目標、キャラクター。スケールが変われば作り直しへ |
//   | collider / rigid_body / character_controller の追加・変更・削除 | 作り直すもの | 2. 消してから作り直す(まとめて作り、まとめて消す) |
//   | エンティティや物体の削除               | (その場で後片付け)     | 3. 消す物体をまとめて消す                     |
// patch した直後の body_pose() や問い合わせは、apply_changes() を呼ぶまで前のトランスフォームを見る。同じフレームの何回の patch も1回の反映にまとまる。
//
// update() がすること:
//   1. apply_changes()(上の表)と、static / kinematic の子が親を追うこと
//   2. kinematic の目標(transform)へ向けて動かし、キャラクターを character_input で動かしながら、
//      frame.steps 回だけ固定ステップで進める
//      (Jolt の計算は physics::context のスレッドで並列に動く)
//   3. 動いている dynamic とキャラクターの transform に、前のステップと最後のステップの間を frame.alpha で補間した値を書く(patch)。
//      止まった(眠った)物体は書かないので、シーンの差分にも出ない
//
// ゲームスレッドだけが使う(シーンと同じ)。シーンより先に、physics::context より先に破棄する。

#include "ne/core/result.h"
#include "ne/core/types.h"
#include "ne/physics/collision.h"
#include "ne/physics/components.h"
#include "ne/physics/context.h"
#include "ne/scene/components.h"
#include "ne/scene/frame_schedule.h"
#include "ne/scene/scene.h"
#include "ne/scene/simulation.h"

#include <glm/glm.hpp>

#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace ne::physics
{
    struct world_desc
    {
        glm::vec3 gravity = glm::vec3( 0.0f, -9.81f, 0.0f );
        u32 max_bodies = 65536;
        u32 max_body_pairs = 65536;              // 広域判定で重なっている物体の組の数の上限
        u32 max_contact_constraints = 32768;     // 接触の数の上限(超えた接触は無視し、警告をログに出す)
        u32 collision_steps = 1;                 // 1 ステップの中で衝突判定を行う回数(速い物体が多いときに増やす)
        u32 temp_allocator_bytes = 32u << 20;    // ステップ中の一時メモリ(足りない分は malloc で確保する)
        layer_table layers;                      // 衝突のレイヤーどうしの当たり方(既定はすべて当たる)
    };

    // update() の時間の内訳(reset_statistics() からの合計。ミリ秒)
    struct physics_statistics
    {
        u32 updates = 0;          // update() を呼んだ回数
        u32 steps = 0;            // 進めた固定ステップの数
        double apply_ms = 0.0;    // コンポーネントの変化を物体に反映した時間(ミリ秒。物体の作成と削除)
        double simulate_ms = 0.0; // ステップ: kinematic の移動、Jolt の計算、接触のイベント
        double read_ms = 0.0;     // ステップのうち、動いている物体のトランスフォームを読んだ時間(ミリ秒)
        double write_ms = 0.0;    // フレームごと: 補間したトランスフォームを transform に書き戻す
        u64 written = 0;          // 書き戻した transform の数(値が変わったもの)
    };

    class physics_world final : non_copyable
    {
    public:
        static result<std::unique_ptr<physics_world>> create( context& physics_context, scene::scene& target_scene, const world_desc& desc = {} );
        ~physics_world();   // 物体をすべて消す(シーンのエンティティとコンポーネントはそのまま)

        // frame.steps 回だけ進め、動いた dynamic の transform を書き戻す(上の説明)。steps が 0 でも、
        // コンポーネントの変化の反映と補間は行う
        void update( const scene::simulation_frame& frame );

        // 記録したコンポーネントの変化(上の表)を、すぐに物体に反映する(update() の初めにも行う)。
        // 作ったばかりのエンティティに速度を付けるとき、動かした直後に問い合わせるときなどに使う
        void apply_changes();

        // --- 速度と力(dynamic の物体。無ければ何もしない / 0 を返す) ---
        void set_linear_velocity( entt::entity entity, const glm::vec3& velocity );
        glm::vec3 linear_velocity( entt::entity entity ) const;
        void add_impulse( entt::entity entity, const glm::vec3& impulse );   // 重心に力積を加える(N・s。dynamic の物体だけ)

        // --- 問い合わせ(物理の側の、最後のステップの状態に対して行う。ゲームスレッドで update() の外から呼ぶ) ---

        // origin から direction(正規化済み)へ max_distance まで、最初に当たる物体
        std::optional<ray_hit> raycast( const glm::vec3& origin, const glm::vec3& direction, float max_distance,
                                        const query_filter& filter = {} ) const;

        // 形 s を pose に置いたとき重なる物体を out に入れる(out は先に空にする。同じ物体は1回だけ)
        void overlap( const shape& s, const scene::transform& pose, std::vector<entt::entity>& out, const query_filter& filter = {} ) const;

        // 形 s を start から displacement だけ動かしたとき、最初に当たる物体
        std::optional<shape_hit> cast( const shape& s, const scene::transform& start, const glm::vec3& displacement,
                                       const query_filter& filter = {} ) const;

        // 直前の update() の間(全ステップ)に起きた接触のイベント。ステップの順、その中ではエンティティの番号の順
        const std::vector<contact_event>& contact_events() const;

        // --- センサー(collider::sensor) ---
        // 直前の update() の間(全ステップ)のセンサーのイベント。ステップの順、その中ではセンサー → 相手のエンティティの番号の順
        const std::vector<sensor_event>& sensor_events() const;
        // センサーの中に今ある物(最後のステップの状態。エンティティの番号の順。センサーでなければ空)
        std::span<const entt::entity> sensor_overlaps( entt::entity sensor ) const;

        // --- キャラクター(character_controller) ---
        // 足元の状態(キャラクターが無ければ in_air)。速度は linear_velocity() で読める
        ground_state character_ground( entt::entity entity ) const;

        // 物理の側の、最後のステップの位置と向き(物体が無ければ nullopt)。transform は補間した値なので、少し遅れる
        std::optional<scene::transform> body_pose( entt::entity entity ) const;

        const physics_statistics& statistics() const;
        void reset_statistics();

        u32 body_count() const;
        u32 active_body_count() const;   // 眠っていない(動いている)物体の数

    private:
        physics_world();
        struct impl;
        std::unique_ptr<impl> m_impl;
    };

    // simulation のステージに world.update( frame.simulation ) を登録する(world は schedule.clear() まで生かしておく)
    void register_systems( scene::frame_schedule& schedule, physics_world& world );
}
