#pragma once

// カメラの操作の量(scene の *_camera_input)を入力から作る。カメラの種類ごとに *_camera_input_from() が 1 つある。
//
//   scene::update_third_person_cameras( registry, app::third_person_camera_input_from( input.actions() ), frame.delta_time,
//                                       rt.module<app::physics_module>().camera_obstruction() );
//
// - 自由に飛べるカメラ(エディタとデバッグ用)は、キーとマウスの状態から作る(割り当ては fly_camera_input_from() に固定)
// - ゲームのカメラは、ゲームの入力の割り当て(.ninput のアクション)から作る。アクションの名前はどのカメラでも同じで、
//   カメラは使うものだけを読む(どれを読むかは、それぞれの *_camera_input_from() に書く):
//
//   camera_look    2 軸     マウスの移動量で回す                       例: camera_look mouse.delta
//   camera_turn    2 軸     スティックで回す                           例: camera_turn pad.right_stick
//   camera_zoom    1 軸     寄る・引く(正で寄る)                     例: camera_zoom mouse.wheel
//   camera_pan     2 軸     見る点を動かす(右・奥が正)               例: camera_pan pad.left_stick
//   camera_rotate  1 軸     キーで回す(正で右回り)                   例: camera_rotate key.e / camera_rotate key.q -
//   camera_orbit   ボタン   押している間だけ camera_look で回す         例: camera_orbit mouse.right
//   camera_drag    ボタン   押している間、camera_look で地面をつかんで動かす   例: camera_drag mouse.middle

#include "ne/platform/input.h"
#include "ne/platform/input_map.h"
#include "ne/scene/camera.h"

namespace ne::app
{
    // 自由に飛べるカメラ(scene::fly_camera)。割り当てはここに固定する(Unreal Engine のビューポートに近い):
    // 右ドラッグで回す、W A S D で前後左右、E Q で上下(ワールドの上下)、Shift で速く、ホイールで移動の速さを変える。
    // UI がキーを使っている間は、キーを消した input_state を渡す(マウスとホイールは効く)
    scene::fly_camera_input fly_camera_input_from( const platform::input_state& input ) noexcept;

    // 三人称のカメラ(scene::third_person_camera)。読むアクション: camera_look・camera_turn・camera_zoom
    scene::third_person_camera_input third_person_camera_input_from( const platform::input_actions& actions ) noexcept;

    // 地面を見下ろすカメラ(scene::strategy_camera)。読むアクション: camera_pan・camera_rotate・camera_turn(x で回す)・
    // camera_zoom と、camera_orbit・camera_drag を押している間の camera_look。viewport_height は画面の高さ(物理ピクセル。
    // 地面をつかんで動かす量に使う)
    scene::strategy_camera_input strategy_camera_input_from( const platform::input_actions& actions, float viewport_height ) noexcept;
}
