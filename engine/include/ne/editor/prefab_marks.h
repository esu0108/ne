#pragma once

// プレハブの上書きのマーク(インスペクタが使う): 選んだエンティティがプレハブのインスタンスのルートかパーツかと、一番外のルートの上書きの一覧。
// 求めるのは refresh() のときだけ(プレハブを別の registry に作って比べるため、毎フレームは求めない)。比べる元は使い回し、
// reset_baseline() で捨てる(読み直したプレハブを使うとき)。
//
//   marks.refresh( registry, components, selected );
//   if( marks.find( "point_light", "range", scene::prefab_change::set_field ) ) { … マーク … }

#include "ne/scene/component_registry.h"
#include "ne/scene/prefab.h"

#include <entt/entity/registry.hpp>

#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace ne::editor
{
    class prefab_marks final : non_copyable
    {
    public:
        prefab_marks();
        ~prefab_marks();

        // e の場所を調べ直し、一番外のルートの上書きを求め直す(e が null か、プレハブと関わらなければ空)
        void refresh( const entt::registry& registry, const scene::component_registry& components, entt::entity e );
        void clear() noexcept;
        void reset_baseline();

        const std::optional<scene::prefab_location>& location() const noexcept { return m_location; }   // 選んだエンティティのプレハブの中の場所(パーツなら)
        bool instance_root() const noexcept { return m_root; }                                           // 選んだエンティティがインスタンスのルート
        entt::entity instance() const noexcept { return m_instance; }                                     // 一番外のインスタンスのルート(無ければ null)
        std::span<const scene::prefab_override> overrides() const noexcept { return m_overrides; }

        // 選んだパーツの上書き(field が空なら項目を問わない。パーツでなければ無し)
        const scene::prefab_override* find( std::string_view component, std::string_view field, scene::prefab_change change ) const;
        // 選んだパーツから外したコンポーネント
        std::vector<std::string_view> removed_components() const;

    private:
        std::optional<scene::prefab_location> m_location;
        bool m_root = false;
        entt::entity m_instance = entt::null;
        std::vector<scene::prefab_override> m_overrides;
        std::unique_ptr<scene::prefab_baseline_cache> m_baseline;
    };
}
