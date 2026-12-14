#pragma once

// 親を持つ物体とキャラクター。static / kinematic の子は親を追い、dynamic の子とキャラクターは物理の結果を
// 親から見たトランスフォームに直して書き戻す(親が動いても引きずられない)。engine/src/physics の中だけで読む

#include <entt/entity/registry.hpp>
#include <entt/entity/sparse_set.hpp>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <optional>

namespace ne::physics::detail
{
    class parent_links
    {
    public:
        explicit parent_links( entt::registry& registry ) : m_registry( registry ) {}

        void track( entt::entity e );    // 親の有無を見て、追うかどうかを決め直す
        void forget( entt::entity e );   // 物体もキャラクターも無くなった

        const entt::sparse_set& entities() const noexcept { return m_parented; }

        // ワールドの位置と向き(無ければ位置だけ)を transform に書く。親があればローカルに直す。変わらなければ書かない。書いたら true
        bool write_world_pose( entt::entity e, const glm::vec3& position, const std::optional<glm::quat>& rotation );

    private:
        entt::registry& m_registry;
        entt::sparse_set m_parented;
        bool m_warned_parent_scale = false;
    };
}
