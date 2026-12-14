#pragma once

// キーとマウスから、自由に飛べるカメラ(scene::fly_camera)の操作の量を作る。割り当てはここに1か所だけ書く
// (Unreal Engine のビューポートに近い操作):
//   右ドラッグ: 視点を回す / W A S D: 前後左右 / E Q: 上下(ワールドの上下) / Shift: 速く / ホイール: 移動の速さを変える
//
//   scene::update_fly_cameras( registry, app::fly_camera_input_from( frame.input ), frame.delta_time );
//
// UI がキーを使っている間は、キーを消した input_state を渡す(マウスとホイールは効く)。
//
// 三人称のカメラ(scene::third_person_camera)は、ゲームの入力の割り当て(.ninput のアクション)から作る:
//   camera_look  2 軸(マウスの移動量)   例: camera_look mouse.delta
//   camera_turn  2 軸(スティック)       例: camera_turn pad.right_stick
//   camera_zoom  1 軸(正で寄る)         例: camera_zoom mouse.wheel
//
//   scene::update_third_person_cameras( registry, app::third_person_camera_input_from( input.actions() ), frame.delta_time,
//                                       rt.module<app::physics_module>().camera_obstruction() );

#include "ne/platform/input.h"
#include "ne/platform/input_map.h"
#include "ne/scene/camera.h"

namespace ne::app
{
    scene::fly_camera_input fly_camera_input_from( const platform::input_state& input ) noexcept;
    scene::third_person_camera_input third_person_camera_input_from( const platform::input_actions& actions ) noexcept;
}
