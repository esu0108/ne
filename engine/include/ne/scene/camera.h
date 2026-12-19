#pragma once

// カメラのコンポーネントと、自由に飛べるカメラの操作(fly_camera)、物を追って周りを回る三人称のカメラ(third_person_camera)、
// 地面の上の点を見下ろして動かすカメラ(strategy_camera)。
//
// カメラは transform(位置と向き。スケールは使わない)と camera(レンズ)を持つエンティティ。-Z 方向を向き、+Y が上。
// 描画には、ゲームスレッドでビュー行列とレンズを取り出してフレームパケットで渡す(常駐描画シーンの差分には入らない)。

#include "ne/core/math.h"
#include "ne/scene/components.h"

#include <entt/entity/registry.hpp>

#include <functional>

namespace ne::scene
{
    // レンズ。射影は reversed-Z・遠方無限(ne::math::perspective_reversed_z)。
    // ぼけ(被写界深度)は薄いレンズとして扱う: 焦点距離は縦の画角とセンサーの高さから決まり、ぼけの大きさは
    // 焦点距離の 2 乗に比例し F値に反比例する(広角ではほとんどぼけない)。描くのは描画の機能 ne.depth_of_field
    struct camera
    {
        float vertical_fov = glm::radians( 50.0f );   // 縦の画角(ラジアン)
        float near_plane = 0.1f;                      // 近い面までの距離(メートル。これより近い物は描かない)
        float focus_distance = 10.0f;                 // ピントの距離(メートル)
        float f_stop = 0.0f;                          // F値。0 ならピンホール(どこにもピントが合い、ぼけない)
        float sensor_height = 0.024f;                 // センサーの高さ(メートル。35mm 判は 0.024)

        glm::mat4 projection( float aspect ) const { return math::perspective_reversed_z( vertical_fov, aspect, near_plane ); }
    };

    // ワールド → ビュー(transform の位置と回転の逆。スケールは無視する)
    glm::mat4 view_matrix( const transform& t );

    // 光線(direction は長さ 1)
    struct camera_ray
    {
        glm::vec3 origin = glm::vec3( 0.0f );
        glm::vec3 direction = glm::vec3( 0.0f, 0.0f, -1.0f );
    };

    // 画面の点 point(物理ピクセル。左上が原点)を通る光線。viewport は画面の大きさ、t はカメラのワールドの位置と向き
    // (マウスで物や地面を指す。始まりはカメラの位置)
    camera_ray screen_ray( const camera& lens, const transform& t, glm::vec2 point, glm::vec2 viewport );

    // 自由に飛べるカメラ。操作の量(fly_camera_input)で動かす。キーとマウスの割り当ては scene の外
    // (app::fly_camera_input_from(): 右ドラッグで視点、W A S D / E Q で移動、Shift で速く、ホイールで速さ)。
    // 向きは yaw(ワールドの Y 軸まわり)と pitch(ローカルの X 軸まわり)で持ち、ロールは無い
    struct fly_camera
    {
        float yaw = 0.0f;                   // 左右の向き(ヨー。ラジアン。0 で -Z を向く)
        float pitch = 0.0f;                 // 上下の向き(ピッチ。ラジアン。正で上を向く)
        float move_speed = 5.0f;            // 動く速さ(メートル / 秒)
        float fast_multiplier = 4.0f;       // Shift を押している間に、速さに掛ける倍率
        float look_sensitivity = 0.0025f;   // マウスの移動量 1 あたりの回転(ラジアン)
        float wheel_step = 1.2f;            // ホイール 1 ノッチで速さに掛ける倍率

        // eye から target を向く向きにする
        static fly_camera looking_at( const glm::vec3& eye, const glm::vec3& target );

        glm::quat rotation() const;
    };

    // fly_camera を動かす操作の量(1 フレーム分)
    struct fly_camera_input
    {
        glm::vec2 look = glm::vec2( 0.0f );   // 向きを変える量(右・下が正。look_sensitivity を掛けて回す)
        glm::vec3 move = glm::vec3( 0.0f );   // x: 右、y: 上(ワールドの上下)、z: 後ろ(カメラの向きで。各 -1〜1。長さが 1 を超えたら 1 にする)
        float speed_steps = 0.0f;             // 移動の速さを変える段数(1 で wheel_step 倍)
        bool fast = false;                    // 速く動く(速さに fast_multiplier を掛ける)
    };

    // 1 つのカメラを操作の量で動かす(エンティティでないカメラにも使える。エディタの視点など)。位置か向きが変われば true
    bool move_fly_camera( fly_camera& fly, transform& t, const fly_camera_input& input, float delta_time );

    // fly_camera を持つカメラを操作の量で動かし(move_fly_camera())、変わったものだけ transform を patch する
    void update_fly_cameras( entt::registry& registry, const fly_camera_input& input, float delta_time );

    // 物を追い、その周りを回る三人称のカメラ。カメラのエンティティ(transform + camera)に付け、update_third_person_cameras() で動かす。
    // 見る点は target のワールドの位置 + target_offset。そこから肩の横(shoulder_offset)へずらした所を中心に、yaw・pitch の向きで
    // distance だけ後ろに置き、中心の方を向く。間に物があれば(camera_obstruction)手前に寄り、無くなれば滑らかに戻る。
    // 向きは yaw(ワールドの Y 軸まわり)と pitch(正で上を向く。カメラは下がる)で持ち、ロールは無い
    struct third_person_camera
    {
        entt::entity target = entt::null;                       // 追うもの(transform を持つ。子でもワールドの位置を追う)
        glm::vec3 target_offset = glm::vec3( 0.0f, 1.5f, 0.0f );   // 見る点の、追うものからのずれ(ワールドの向き。追うものの回転に依らない)
        float shoulder_offset = 0.0f;                           // 中心をカメラの右へずらす量(肩越し。メートル)
        float distance = 4.0f;                                  // 中心からカメラまでの距離(メートル。ズームで変わる)
        float min_distance = 1.0f;
        float max_distance = 10.0f;
        float yaw = 0.0f;                                       // ラジアン。0 で -Z を向く(カメラは中心の +Z 側)
        float pitch = glm::radians( -15.0f );                   // 上下の向き(ピッチ。ラジアン。負で見下ろす)
        float min_pitch = glm::radians( -60.0f );
        float max_pitch = glm::radians( 70.0f );
        float look_sensitivity = 0.0025f;                       // マウスの移動量 1 あたりの回転(ラジアン)
        float stick_speed = glm::radians( 180.0f );             // スティックを倒しきったときの回転の速さ(ラジアン / 秒)
        float zoom_step = 1.15f;                                // ズーム 1 段で距離を割る(寄る)・掛ける(引く)倍率
        float follow_sharpness = 0.0f;                          // 見る点が追いつく速さ(1 / 秒。0 ならすぐ。大きいほど速い)
        float collision_radius = 0.2f;                          // 間の物を調べる球の半径(メートル)
        bool avoid_obstacles = true;                            // 間に物があれば手前に寄る

        // 動かしている間の状態(保存しない)
        glm::vec3 focus = glm::vec3( 0.0f );   // 今の見る点
        float current_distance = 0.0f;         // 今の距離(間の物で寄った後の値)
        bool tracking = false;                 // focus と current_distance が決まっている(追うものが変わったら false にする)

        glm::quat rotation() const;
    };

    // third_person_camera を動かす操作の量(1 フレーム分)
    struct third_person_camera_input
    {
        glm::vec2 look = glm::vec2( 0.0f );   // マウスで回す量(右・下が正。look_sensitivity を掛ける)
        glm::vec2 turn = glm::vec2( 0.0f );   // スティックで回す量(右・上が正。-1〜1。stick_speed × 秒を掛ける)
        float zoom = 0.0f;                    // ズームの段数(正で寄る。ホイールを奥へ回すと正)
    };

    // 中心(from)からカメラの場所(to)へ半径 radius の球を動かしたとき、進める割合(0〜1。何も無ければ 1)。ignore(追うもの)には当たらない。
    // 物理の球のキャストで作る(app::physics_module::camera_obstruction())。scene は物理を知らないので関数で受け取る
    using camera_obstruction = std::function<float( const glm::vec3& from, const glm::vec3& to, float radius, entt::entity ignore )>;

    // 1 つのカメラを動かす(target_position は見る点の元になるワールドの位置)。t はワールドの位置と向きを書く。変われば true
    bool move_third_person_camera( third_person_camera& orbit, transform& t, const glm::vec3& target_position, const third_person_camera_input& input,
                                   float delta_time, const camera_obstruction& obstruction = {} );

    // third_person_camera を持つカメラを動かし(move_third_person_camera())、変わったものだけ transform を patch する。
    // 追うものがいない・transform を持たないカメラは動かさない。カメラに親があれば、親から見た位置と向きにする
    void update_third_person_cameras( entt::registry& registry, const third_person_camera_input& input, float delta_time,
                                      const camera_obstruction& obstruction = {} );

    // 移動の入力(x: 右、y: 前。-1〜1)を、カメラの水平の向きでのワールドの向きにする(長さは 1 まで)。
    // キャラクターの速さを掛けて physics::character_input::move_velocity に使う
    glm::vec3 camera_relative_move( const third_person_camera& orbit, const glm::vec2& move );

    // 地面の上の点(見る点)を斜め上から見下ろすカメラ。カメラのエンティティ(transform + camera)に付け、
    // update_strategy_cameras() で動かす。見る点を水平に動かし(画面の向きで)、見る点の周りを回し、近づける・離す。
    // 見る点の高さは地面(strategy_camera_ground)に滑らかに合わせ、カメラは地面より clearance 以上高くする。
    // 向きは yaw(ワールドの Y 軸まわり)と pitch(負で見下ろす)で持ち、ロールは無い
    struct strategy_camera
    {
        glm::vec3 focus = glm::vec3( 0.0f );               // 見る点(ワールド。y は地面に合わせる)
        float yaw = 0.0f;                                  // ラジアン。0 で -Z を向く(カメラは見る点の +Z 側)
        float pitch = glm::radians( -50.0f );              // 上下の向き(ラジアン。負で見下ろす)
        float min_pitch = glm::radians( -88.0f );
        float max_pitch = glm::radians( -10.0f );
        float distance = 600.0f;                           // 見る点からカメラまでの距離(メートル。ズームで変わる)
        float min_distance = 30.0f;
        float max_distance = 6000.0f;
        float zoom_step = 1.2f;                            // ズーム 1 段で距離を割る(寄る)・掛ける(引く)倍率
        float pan_speed = 1.0f;                            // 見る点を動かす速さ(距離 × これ メートル / 秒。遠いほど速い)
        float drag_scale = 1.0f;                           // ドラッグで動かす量(画面の高さ分のドラッグで、見えている地面の高さ分 × これ)
        float rotate_speed = glm::radians( 90.0f );        // キーで回す速さ(ラジアン / 秒)
        float look_sensitivity = 0.004f;                   // マウスの移動量 1 あたりの回転(ラジアン)
        float sharpness = 12.0f;                           // 距離と見る点の高さが目標に追いつく速さ(1 / 秒。0 ならすぐ)
        float clearance = 5.0f;                            // カメラを地面からこれだけ上に保つ(メートル)
        glm::vec2 bounds_min = glm::vec2( -1.0e9f );       // 見る点を動かせる範囲(ワールドの x, z)
        glm::vec2 bounds_max = glm::vec2( 1.0e9f );

        // 動かしている間の状態(保存しない)
        float current_distance = 0.0f;   // 滑らかに追いついている距離
        bool tracking = false;           // current_distance と focus の高さが決まっている(置き直したら false にする)

        glm::quat rotation() const;
    };

    // strategy_camera を動かす操作の量(1 フレーム分)
    struct strategy_camera_input
    {
        glm::vec2 pan = glm::vec2( 0.0f );    // 見る点を動かす向き(x: 右、y: 奥。-1〜1。pan_speed × 距離 × 秒を掛ける)
        glm::vec2 drag = glm::vec2( 0.0f );   // 地面をつかんで動かすマウスの移動量(物理ピクセル。右・下が正。地面がマウスについてくる向き)
        glm::vec2 look = glm::vec2( 0.0f );   // マウスで回す量(右・下が正。look_sensitivity を掛ける)
        float rotate = 0.0f;                  // キーで回す向き(正で右回り。rotate_speed × 秒を掛ける)
        float zoom = 0.0f;                    // ズームの段数(正で寄る)
        float viewport_height = 0.0f;         // 画面の高さ(物理ピクセル。drag に使う。0 なら drag は効かない)
    };

    // ワールドの x, z の地面の高さ(見る点の高さとカメラが潜らないことに使う)。scene は地面の形を知らないので、
    // ゲームが関数で渡す。空なら高さ 0 の平らな地面
    using strategy_camera_ground = std::function<float( glm::vec2 world_xz )>;

    // 1 つのカメラを動かす。t はワールドの位置と向きを書く。vertical_fov は drag の量を決めるカメラの縦の画角。変われば true
    bool move_strategy_camera( strategy_camera& view, transform& t, const strategy_camera_input& input, float delta_time, float vertical_fov,
                               const strategy_camera_ground& ground = {} );

    // strategy_camera を持つカメラを動かし(move_strategy_camera())、変わったものだけ transform を patch する(親の無いカメラだけ)
    void update_strategy_cameras( entt::registry& registry, const strategy_camera_input& input, float delta_time,
                                  const strategy_camera_ground& ground = {} );
}
