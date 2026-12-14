#pragma once

// エンティティを子ごと複製する(ヒエラルキーのパネルと、シーンのパネルの Ctrl+D)。
//
// - コピーするのは保存する中身(scene::entity_state_codec。登録したコンポーネントの値とプレハブ)。コピーしたものの中で指し合う値は、コピーした先どうしに
//   付け替える(外を指す値はそのまま)
// - プレハブのインスタンスはつながりとパーツの差分を保つ(パーツは次の build_prefab_instances() で作る)。プレハブのパーツを選んでいれば、
//   普通のエンティティとしてコピーする
// - コピーした先は元の直後の兄弟(ルートならルート。ルートの並びは作った順なので最後)。ローカルのトランスフォームは元と同じ
// - 名前は「箱 (1)」のように、兄弟の中で使っていない番号を付ける

#include "ne/scene/component_registry.h"

#include <entt/entity/registry.hpp>

#include <span>
#include <string>
#include <string_view>

namespace ne::editor
{
    // name の後ろの " (数字)" を外したもの
    std::string_view duplicate_base_name( std::string_view name ) noexcept;
    // name を複製したものの名前: 元の名前(" (n)" を外す)に、siblings で使っていない一番小さい番号を付ける
    std::string duplicate_name( std::string_view name, std::span<const std::string> siblings );

    // source を子ごと複製し、コピーしたルートを返す(source が無ければ entt::null)
    entt::entity duplicate_entity( entt::registry& registry, const scene::component_registry& components, entt::entity source );
}
