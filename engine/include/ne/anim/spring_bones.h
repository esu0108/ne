#pragma once

// 揺れもの(spring bone)。髪・しっぽ・布の端などのジョイントの鎖を、体の動きに遅れて揺らす二次的な動き。
// 計算は VRM 1.0 の SpringBone(VRMC_springBone)と同じ。パラメータの意味も同じなので、VRM の値をそのまま使える。
//
//   registry.emplace<anim::spring_bones>( fox, anim::spring_bones{
//       .chains = { { .joints = { "b_Tail01_012" }, .stiffness = 2.0f, .drag = 0.3f, .gravity_power = 0.3f } },
//       .colliders = { { .joint = "b_Hip_01", .shape = anim::spring_sphere{ .offset = { 0.1f, 0, 0 }, .radius = 0.08f } } } } );
//
// ジョイントごとに、ボーンの先端(次のジョイント、末端なら仮の先端)のワールドの位置と、前のステップの位置を持つ。
// 固定ステップ(120 Hz)ごとに、先端の位置を次の順に動かす:
//   1. 慣性: 前のステップからの動き × ( 1 − drag )
//   2. 戻る力: アニメーションのポーズのボーンの向きへ stiffness × 刻み
//   3. 重力: gravity_dir × gravity_power × 刻み
//   4. 長さ: 付けルートからボーンの長さに戻す
//   5. 当たり: collider の球・カプセル(+ hit_radius)の外へ押し出し、長さに戻す
// 動かした後、ジョイントの回転を「アニメーションのボーンの向き → 求めた先の向き」の最小の回転で直す(子へ伝わる)。
// 結果は anim::pose(model と skin)を書き直す。animation_world がポーズを作った後、フレームの secondary_animation のステージで動く。
//
// ジョイントは名前で指す(シーンのファイルに保存でき、インスペクターで直せる)。スケルトンが読み終わったら番号に直す。
// 強さなどの値は毎ステップ spring_bones から読むので、patch しても揺れは続く。計算は、初めて動くとき、ジョイントの並びか collider を
// 変えたとき、スケルトンが変わったとき、エンティティが 1 フレームに reset_distance より大きく動いたとき(瞬間移動)に、
// アニメーションのポーズからやり直す。

#include "ne/core/types.h"

#include <glm/glm.hpp>

#include <entt/entity/fwd.hpp>

#include <memory>
#include <string>
#include <variant>
#include <vector>

namespace ne::scene
{
    class scene;
}
namespace ne::job
{
    class scheduler;
}

namespace ne::anim
{
    // ジョイントの鎖と揺れ方
    struct spring_chain
    {
        // ルートから末端へのジョイントの名前(並びは親から子)。1 つだけなら、そのジョイントから最初の子をたどって末端まで。
        // 最後のジョイントには、自分の初期のポーズの移動(親から自分へのボーン)と同じ向き・長さの仮の先端を付ける
        std::vector<std::string> joints;
        float stiffness = 1.0f;       // アニメーションのポーズの向きへ戻る強さ(1 秒あたりに動かす長さ、m)
        float drag = 0.4f;            // 動きを抑える強さ(0〜1。大きいほど動きが早く止まる)
        float gravity_power = 0.0f;   // 重力の強さ(1 秒あたりに動かす長さ、m)
        glm::vec3 gravity_dir = glm::vec3( 0.0f, -1.0f, 0.0f );   // 重力の向き(ワールドの向き)
        float hit_radius = 0.02f;     // ボーンの先端の当たりの半径(m)
        std::vector<u32> colliders;   // 当たる spring_bones::colliders の番号(空なら全部)
    };

    // ジョイントに付ける当たりの形(ジョイントから見た位置。大きさはエンティティの拡大に影響されない m)
    struct spring_sphere
    {
        glm::vec3 offset = glm::vec3( 0.0f );
        float radius = 0.05f;

        bool operator==( const spring_sphere& ) const = default;
    };
    struct spring_capsule
    {
        glm::vec3 offset = glm::vec3( 0.0f );   // カプセルの一方の端(ジョイントから見た位置、m)
        glm::vec3 tail = glm::vec3( 0.0f );     // カプセルのもう一方の端(ジョイントから見た位置、m)
        float radius = 0.05f;

        bool operator==( const spring_capsule& ) const = default;
    };
    using spring_shape = std::variant<spring_sphere, spring_capsule>;

    struct spring_collider
    {
        std::string joint;
        spring_shape shape = spring_sphere{};

        bool operator==( const spring_collider& ) const = default;
    };

    // 揺れもののコンポーネント。animator(と pose)を持つエンティティに付ける
    struct spring_bones
    {
        std::vector<spring_chain> chains;
        std::vector<spring_collider> colliders;
        float reset_distance = 1.0f;   // 1 フレームにこれより大きく動いたら計算をやり直す(m)
    };

    struct spring_bone_statistics
    {
        u32 entities = 0;          // 直前の update() で揺らしたエンティティの数
        u32 joints = 0;            // 直前の update() で揺らしたジョイントの数
        u32 steps = 0;             // 進めた固定ステップの合計(全エンティティ。ステップはジョイントの数によらず 1 つと数える)
        double update_ms = 0.0;
    };

    // シーンの揺れもの。シーンごとに1つ持ち、ゲームスレッドで secondary_animation のステージに update() する
    // (anim::register_systems( schedule, animation, &springs ) が登録する)。
    // spring_bones と animator と pose を持つエンティティを、ジョブシステムで並列に揺らす
    class spring_bone_world final : non_copyable
    {
    public:
        static constexpr float step = 1.0f / 120.0f;   // 揺れものの計算を進める固定ステップの長さ(秒)
        static constexpr u32 max_steps = 4;             // 1 回の update() で進める固定ステップの数の上限(超えた分の時間は捨てる)

        spring_bone_world( scene::scene& world, job::scheduler& jobs );
        ~spring_bone_world();

        // delta_time が 0(一時停止)なら進めず、前の先端の位置でポーズだけを直す(アニメーションがポーズを作り直すので)
        void update( float delta_time );

        const spring_bone_statistics& statistics() const noexcept;

    private:
        struct impl;
        std::unique_ptr<impl> m_impl;
    };
}
