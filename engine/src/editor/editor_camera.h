#pragma once

// エディタのシーンのカメラ(editor_app.cpp が使う)。
//
// - 右ドラッグの間: マウスで向きを変え、WASD で前後左右、Q / E で下 / 上、Shift で速く、ホイールで移動の速さ(1.2 倍ずつ)。
//   右ボタンを放すと WASD は効かない(ほかのキーと重ならないように)
// - 右ボタンを押していないときのホイール: 注視点へ寄る・離れる(注視点までの距離に比例)。目標の距離を変え、update() のたびに
//   近づける(対数で。時定数 dolly_time。注視点は動かさない。続けて回せば目標に掛け足す)。右ドラッグ・focus_on()・
//   set_distance() でやめる
// - Alt+左ドラッグ: 注視点の周りを回る(距離は保つ)
// - 中ボタンのドラッグ: 上下左右に平行移動(注視点も一緒に。注視点の所でカーソルと同じだけ動く)
// - 注視点はカメラの正面の distance の所。focus_on() で選んだものの中心にする(F)
// - 残さない(エディタを開くたびにシーンの最初のカメラから)

#include "ne/core/types.h"
#include "ne/platform/input.h"
#include "ne/scene/components.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>

namespace ne::editor
{
    struct editor_camera_options
    {
        float look_sensitivity = 0.0025f;   // マウスの移動量 1 あたりの回転(ラジアン)
        float speed_step = 1.2f;            // ホイール 1 ノッチで速さに掛ける
        float fast_multiplier = 4.0f;       // Shift
        float dolly_step = 0.15f;           // ホイール 1 ノッチで注視点までの距離を縮める割合
        float min_distance = 0.05f;
        float min_speed = 0.1f;
        float max_speed = 1000.0f;
        float dolly_time = 0.05f;           // ホイールで寄る・離れるアニメーションの時定数(秒。0 ならすぐ)
    };

    class editor_camera
    {
    public:
        explicit editor_camera( editor_camera_options options = {} ) : m_options( options ) {}

        // eye から target を見る(注視点は target)
        static editor_camera looking_at( const glm::vec3& eye, const glm::vec3& target, editor_camera_options options = {} );

        // 入力で動かす。pixel_size: 注視点の距離での 1 物理ピクセルの大きさ(メートル。中ボタンの平行移動)。
        // orbit_allowed が false なら Alt+左ドラッグで回らない(ギズモをつかんでいる)。人の操作で動いたら true
        // (ホイールで寄るアニメーションの続きは false。動いているかは animating())
        bool update( const platform::input_state& input, float delta_time, float pixel_size, bool orbit_allowed = true );

        // set_position: 位置だけ変える(F で寄る動きの途中。向きと注視点までの距離は変えない)。focus_on: 注視点を center にし、away 離れて見る
        void set_position( const glm::vec3& eye ) noexcept { m_position = eye; }
        void focus_on( const glm::vec3& center, float away ) noexcept;
        void set_distance( float away ) noexcept { m_distance = m_target_distance = std::max( away, m_options.min_distance ); }
        bool animating() const noexcept { return m_target_distance != m_distance; }   // ホイールで寄る・離れる途中
        float target_distance() const noexcept { return m_target_distance; }

        scene::transform pose() const noexcept { return { .position = m_position, .rotation = rotation() }; }
        glm::quat rotation() const noexcept;
        glm::vec3 forward() const noexcept { return rotation() * glm::vec3( 0.0f, 0.0f, -1.0f ); }
        const glm::vec3& position() const noexcept { return m_position; }
        glm::vec3 pivot() const noexcept { return m_position + forward() * m_distance; }
        float distance() const noexcept { return m_distance; }
        float speed() const noexcept { return m_speed; }
        // 速さを最後に変えてからの時間(秒。シーンのパネルに少しの間だけ出す)
        float since_speed_change() const noexcept { return m_since_speed; }

    private:
        void advance_dolly( float delta_time ) noexcept;

        editor_camera_options m_options;
        glm::vec3 m_position = glm::vec3( 0.0f );
        float m_yaw = 0.0f;      // 0 で -Z を向く
        float m_pitch = 0.0f;    // 正で上
        float m_distance = 5.0f;
        float m_target_distance = 5.0f;   // ホイールで決めた距離(m_distance をこれへ近づける)
        float m_speed = 5.0f;
        float m_since_speed = 1e9f;
    };
}
