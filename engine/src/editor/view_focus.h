#pragma once

// 選んだものへ視点を合わせる(F キー・表示メニュー。scene_viewport が使う)。
//
// - mesh_bounds(): 1 つのエンティティのメッシュの境界の箱(矩形選択が使う)
// - selection_bounds(): 選んだものと子孫のワールドの境界の箱。メッシュ(読み終わったもの)は境界の箱を、ほかは位置の周りの
//   半径 point_radius の球を足す
// - focus_position(): 向きを保ったまま、箱を包む球が縦と横の画角に収まる距離(余白 margin 倍)で、中心を真正面に見る位置
// - view_focus: 位置を duration 秒かけて滑らかに動かす(終わりで減速)。操作でカメラを動かしたら cancel()

#include "ne/core/types.h"
#include "ne/scene/components.h"

#include <entt/entity/registry.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <optional>
#include <span>

namespace ne::editor
{
    struct world_box
    {
        glm::vec3 min = glm::vec3( 0.0f );
        glm::vec3 max = glm::vec3( 0.0f );
        glm::vec3 center() const noexcept { return ( min + max ) * 0.5f; }
        float radius() const noexcept { return glm::length( max - min ) * 0.5f; }
    };

    inline constexpr float point_radius = 0.5f;

    // e のメッシュ(読み終わったもの)の境界の箱をワールドへ(子孫は含めない)。メッシュが無いか読み込み中なら無し
    std::optional<world_box> mesh_bounds( const entt::registry& registry, entt::entity e );

    // 無ければ(選んでいない・どれも位置を持たない)無し
    std::optional<world_box> selection_bounds( const entt::registry& registry, std::span<const entt::entity> selected );

    glm::vec3 focus_position( const glm::quat& rotation, float vertical_fov, float aspect, const world_box& box, float margin = 1.15f ) noexcept;

    class view_focus
    {
    public:
        void start( const glm::vec3& from, const glm::vec3& to, float duration = 0.25f ) noexcept;
        void cancel() noexcept { m_active = false; }
        bool active() const noexcept { return m_active; }
        // 進めて今の位置を返す(動いていなければ無し)。終わったフレームは to を返して止まる
        std::optional<glm::vec3> update( float delta_time ) noexcept;

    private:
        glm::vec3 m_from = glm::vec3( 0.0f );
        glm::vec3 m_to = glm::vec3( 0.0f );
        float m_duration = 0.25f;
        float m_time = 0.0f;
        bool m_active = false;
    };
}
