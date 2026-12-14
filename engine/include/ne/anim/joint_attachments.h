#pragma once

// ジョイントアタッチメント: エンティティを、親のスケルトンのジョイントに付けて動かす(手に剣を持たせる、頭に帽子を載せるなど)。
//
//   const entt::entity hat = registry.create();
//   registry.emplace<scene::transform>( hat );
//   scene::set_parent( registry, hat, fox, false );   // 親は animator(と pose)を持つエンティティ
//   registry.emplace<anim::joint_attachment>( hat, anim::joint_attachment{ .joint = "b_Head_05",
//                                                                          .offset = { .position = { 0.1f, 0.05f, 0.0f } } } );
//
// place_joint_attachments() が、子の transform(親から見たトランスフォーム)を「ジョイントのモデル空間の行列 × offset」に合わせる
// (値が変わったときだけ patch するので、物理・音・描画の差分にも伝わる)。フレームの secondary_animation のステージで、
// 揺れものの後に動く(揺れたジョイントにも付く)。transform を毎フレーム書くので、付けた物の位置は offset で直す
// (ギズモで transform を動かしても戻る)。ジョイントは名前で指す。スケルトンに無い名前は警告を 1 回出して transform に触らない。
// transform は位置・回転・スケールだけなので、ジョイントに不均一なスケールがあり offset が回っていると、せん断は落ちる。

#include "ne/scene/components.h"

#include <entt/entity/fwd.hpp>

#include <string>

namespace ne::anim
{
    struct joint_attachment
    {
        std::string joint;          // 親のスケルトンのジョイントの名前
        scene::transform offset;    // ジョイントから見た位置・回転・拡大(付けたものをジョイントからずらす量)
    };

    // ジョイントアタッチメントの transform を、親の anim::pose のジョイントに合わせる。ゲームスレッドで、揺れものの後に呼ぶ
    // (anim::register_systems() が secondary_animation のステージにその順で登録する)
    void place_joint_attachments( entt::registry& registry );
}
