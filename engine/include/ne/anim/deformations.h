#pragma once

// アニメーションの結果(スキンの行列とブレンドシェイプの重み)を、描画スレッドへ渡す差分に加える。
// gpu_scene が変形(スキニングとブレンドシェイプ)に使う。

#include <entt/entity/fwd.hpp>

namespace ne::scene
{
    struct scene_delta;
}

namespace ne::anim
{
    // pose と mesh_renderer を持つエンティティのスキンの行列と、scene::morph_weights と mesh_renderer を持つエンティティの
    // ブレンドシェイプの重みを delta に加える(ゲームスレッドで、animation_world::update() と scene::extract_changes() の後に呼ぶ)
    void extract_deformations( const entt::registry& registry, scene::scene_delta& delta );
}
