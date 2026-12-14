#pragma once

// 物理のコンポーネント。POD に近い形にし、処理は physics::physics_world に置く。
//
//   collider だけ          : 動かない物体(static。地面や壁)
//   collider + rigid_body  : rigid_body::motion で kinematic(transform で動かす)か dynamic(物理で動く)
//   character_controller   : 歩くキャラクター(下の説明。collider は付けない)
//
// 物体(Jolt の body)は、physics_world::update() の初めに、collider を持つエンティティごとに作られる。
// 位置・向きは transform から取り、形には transform のスケールを掛ける(ボックスは軸ごと、球は xyz の最大値、
// カプセルは scaled_capsule(): 半径に x・z の最大値、高さに y)。
// collider / rigid_body を書き換えたときは patch() か replace() を使う(物体を作り直す)。
// transform の扱い:
//   static    : patch() すると、その位置へ移す(瞬間移動)
//   kinematic : patch() した位置を目標にし、次のステップで速度を付けて動かす(ぶつかった dynamic を押す)
//   dynamic   : 物理の結果を physics_world が書き戻す。patch() すると瞬間移動(速度はそのまま)
// 親を持つ(scene::set_parent())とき、トランスフォームはワールドのトランスフォーム(親をたどる)で扱う:
//   static / kinematic : 親が動いてワールドのトランスフォームが変われば、物体も動かす(static は移す、kinematic は目標にする)
//   dynamic / キャラクター : 物理がワールドのトランスフォームを決め、親から見たローカルに直して書き戻す(親が動いても引きずられない)。
//                         親のスケールが軸ごとに違うと、ローカルに直すときに誤差が出る(警告を1回出す)

#include "ne/core/guid.h"
#include "ne/core/types.h"
#include "ne/physics/collision.h"

#include <glm/glm.hpp>

#include <variant>

namespace ne::scene
{
    class component_registry;
}

namespace ne::physics
{
    // 直方体(中心が原点)
    struct box_shape
    {
        glm::vec3 half_extents = glm::vec3( 0.5f );   // 大きさの半分(メートル。軸ごと)
    };

    // 球(中心が原点)
    struct sphere_shape
    {
        float radius = 0.5f;
    };

    // カプセル(ローカルの Y 軸に沿う。中心が原点)
    struct capsule_shape
    {
        float half_height = 0.5f;   // 円柱の部分の高さの半分(メートル。両端の半球を含まない)
        float radius = 0.25f;
    };

    // スケールを掛けたカプセル(物体・デバッグ描画・NavMesh の入力が同じ規則を使う): 半径に |x|・|z| の最大値、高さに |y|
    inline capsule_shape scaled_capsule( const capsule_shape& capsule, const glm::vec3& scale ) noexcept
    {
        const glm::vec3 a = glm::abs( scale );
        return { .half_height = capsule.half_height * a.y, .radius = capsule.radius * glm::max( a.x, a.z ) };
    }

    // 三角形のメッシュ(変換済みの .nmesh。描画と同じアセットの GUID)。動かない物体と kinematic だけに使える
    // (dynamic には使えない)。形は physics::context が GUID ごとに1回だけ非同期に作り、できるまで物体は作られない。
    // 問い合わせ(overlap / cast)の形には使えない
    struct mesh_shape
    {
        guid mesh;
    };

    using shape = std::variant<box_shape, sphere_shape, capsule_shape, mesh_shape>;

    // 当たり判定の形と表面の性質
    struct collider
    {
        physics::shape shape = box_shape{};
        float friction = 0.5f;
        float restitution = 0.0f;       // 跳ね返りの係数(0: 跳ねない 〜 1: 完全に跳ねる)
        physics::layer layer = 0;       // 衝突のレイヤー(world_desc::layers で当たる組を決める)
        bool report_contacts = false;   // 接触のイベントを出す(physics_world::contact_events())
        // 当たり判定だけの形(センサー・トリガー)。物体を押し返さず、レイキャストなどの問い合わせにも当たらない。
        // 形の中に入った・出た dynamic と kinematic の物体とキャラクター(static は数えない)を、physics_world::sensor_events() と
        // sensor_overlaps() で知らせる。数えるのは、layer と当たるレイヤー(world_desc::layers)の物だけ。rigid_body は付けない
        // (付けても使わない。動かすには transform を書く)。形はボックス・球・カプセル(メッシュは使えない)
        bool sensor = false;
    };

    enum class motion_type : u8
    {
        kinematic,   // transform で動かす(力では動かない。当たった dynamic の物体は押す)
        dynamic,     // 重力と衝突で動く(物理が transform を決める)
    };

    // 動く物体の性質(collider と一緒に付ける)
    struct rigid_body
    {
        motion_type motion = motion_type::dynamic;
        float mass = 0.0f;              // kg。0 なら形の体積と密度(1000 kg/m^3)から求める
        float linear_damping = 0.05f;
        float angular_damping = 0.05f;
        float gravity_factor = 1.0f;
        bool continuous = false;        // 速い物体のすり抜けを防ぐ(連続的な衝突判定。少し重い)
        bool allow_sleeping = true;     // 止まったら眠らせて計算を省く
    };

    // 歩くキャラクター(Jolt の CharacterVirtual)。重力で落ち、段差を上り、急な坂では滑る。
    // transform の位置が足元(カプセルの底)。向き(回転)は読まず書かない(ゲームが決める)。
    // 物理は位置だけを補間して書き戻す。transform を patch すると瞬間移動。
    // 形は立ったカプセルで、dynamic の物体を押せる。問い合わせ(レイキャストなど)にも当たる(同じ形の内側の物体を持つ)。
    // この設定を patch するとキャラクターを作り直す(速度は失われる)。毎フレームの操作は character_input に書く
    struct character_controller
    {
        float height = 1.8f;                       // 背の高さ(足元から頭まで、メートル)
        float radius = 0.3f;
        float max_slope = glm::radians( 50.0f );   // これより急な坂は登れずに滑る(ラジアン)
        float step_height = 0.35f;                 // 自動で上る段差の高さ(メートル)
        float mass = 70.0f;                        // 質量(kg。押した物体への力の計算に使う)
        float max_push_force = 300.0f;             // 物体を押す力の上限(N)
        physics::layer layer = 0;
    };

    // キャラクターへの操作。ゲームが毎フレーム直接書く(patch しなくてよい。シグナルを使わない)
    struct character_input
    {
        glm::vec3 move_velocity = glm::vec3( 0.0f );   // 望む水平の速度(m/s。上下の成分は無視する)
        bool jump = false;                             // 次のステップで、地面にいれば跳ぶ(使ったら物理が false に戻す)
        float jump_speed = 5.0f;                       // 跳ぶときの上向きの速さ(m/s)
    };

    // キャラクターの足元の状態
    enum class ground_state : u8
    {
        on_ground,         // 歩ける地面の上
        on_steep_ground,   // 急な坂の上(滑る)
        not_supported,     // 何かに触れているが、支えにならない
        in_air,            // 空中
    };

    // シーンのファイルに保存するコンポーネント(collider、rigid_body、character_controller)。
    // character_input は毎フレームの操作なので保存しない
    void register_components( scene::component_registry& components );
}
