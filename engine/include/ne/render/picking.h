#pragma once

// 画面の点に描かれたもの(常駐描画シーンのインスタンス)を GPU で調べる(描画の機能 ne.pick)。
//
//   // 要求は view.parameters に入れる(アプリは frame_packet::parameters に入れる。editor::selection_picker が入れる)
//   view.parameters.set( render::picking{ .requests = requests } );
//   renderer.render( target, pipeline, view, &outputs );
//   // 数フレーム後(GPU が描き終えてから)の render() で、outputs の pick_hits に結果が足される(アプリは render_result::outputs で読む)
//
// - 要求ごとに、その画素だけを 1×1 の描く先にコピーする射影(ジッター無し)で、GBuffer と同じ形(スキン・ブレンドシェイプで変形した後)を
//   描き、一番手前のインスタンスと深度を読み戻す。要求の無いフレームはパスを作らない
// - 結果のエンティティは、要求したフレームのスロットからエンティティへの表(クリックのあったフレームだけコピーする)で引く。
//   結果が届くまでに消えたものもあるので、受け取った側で registry.valid() を確認する
// - 1 フレームに受け付ける要求は max_pick_requests まで(超えた分は何も当たらなかった結果を返す)

#include "ne/core/types.h"

#include <entt/entity/entity.hpp>
#include <glm/glm.hpp>

#include <span>
#include <vector>

namespace ne::render
{
    inline constexpr u32 max_pick_requests = 8;

    struct pick_request
    {
        u64 id = 0;                    // 結果と組にする番号(要求する側が決める)
        glm::vec2 pixel = glm::vec2( 0.0f );   // 調べる点(出力先の物理ピクセル。左上が原点)
    };

    struct pick_hit
    {
        u64 id = 0;                            // 要求の番号(pick_request::id)
        entt::entity entity = entt::null;      // 当たったエンティティ(何も描かれていなければ null)
        glm::vec3 position = glm::vec3( 0.0f );   // 当たった点(ワールド。entity があるときだけ)
    };

    // view.parameters に入れる型(このフレームの要求)
    struct picking
    {
        std::vector<pick_request> requests;
    };

    // view_outputs に出る型(読み戻せた結果。要求した順)
    struct pick_hits
    {
        std::vector<pick_hit> hits;
    };

    // 出力先の点 pixel だけを [-1, 1] の 1 画素にコピーする行列(view_projection の前に掛ける。gluPickMatrix と同じ)
    glm::mat4 pick_matrix( glm::vec2 pixel, glm::vec2 viewport ) noexcept;
}
