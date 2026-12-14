#pragma once

// 1 つのエンティティの保存する中身(登録したコンポーネントの値とプレハブ)をコピー、戻す。エディタの元に戻す(Undo)が使う。
//
//   scene::entity_state_codec codec( registry );                  // エンティティを指す値の表(作るのは O(シーンの数))
//   const scene::entity_state before = codec.capture( registry, components, e );
//   ...                                                            // 値を変える
//   codec.restore( before, registry, components, e );              // 戻す(無いコンポーネントは外す)
//
// - 値はシーンのファイルと同じ JSON(1 行)。エンティティを指す値はエンティティの値そのもので書き、戻すときに今あるものを指す
//   (消して作り直したものは指せない)
// - プレハブのインスタンスのルートは、パーツの差分を求め直した prefab_instance を持つ(作り直すときにパーツも作る)。親子は持たない

#include "ne/core/result.h"
#include "ne/scene/component_registry.h"
#include "ne/scene/prefab.h"

#include <entt/entity/registry.hpp>

#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ne::scene
{
    struct entity_state
    {
        std::vector<std::pair<std::string, std::string>> components;   // コンポーネントの名前と値(値は JSON 1 行)。登録した順
        std::optional<prefab_instance> prefab;                          // プレハブのインスタンスのルート(パーツはまだ作っていない形)

        const std::string* find( std::string_view component ) const noexcept;
        // 値と、プレハブのルートかどうかが同じ(差分は比べない。パーツの変化はパーツの値に出る)
        friend bool operator==( const entity_state& a, const entity_state& b ) noexcept
        {
            return a.components == b.components && a.prefab.has_value() == b.prefab.has_value();
        }
    };

    class entity_state_codec
    {
    public:
        explicit entity_state_codec( const entt::registry& registry );

        entity_state capture( const entt::registry& registry, const component_registry& components, entt::entity e ) const;
        // 戻す: state に無い登録したコンポーネントは外す。プレハブは、まだルートでなければ prefab_instance を付ける(パーツは次の
        // build_prefab_instances() で作る)、state がルートでなければ外す。読めない値はエラー(その時点まで戻した形のまま)
        result<void> restore( const entity_state& state, entt::registry& registry, const component_registry& components, entt::entity e ) const;
        // from の component の値の、一番上の項目 field(構造体の項目の番号。無ければ値の全部)を to にコピーして知らせる(touch)。
        // エディタで何個か選んで直したとき、直した項目だけをほかにも当てる。どちらかが持っていなければ false
        bool copy_field( entt::registry& registry, const component_registry& components, std::string_view component,
                         std::optional<std::size_t> field, entt::entity from, entt::entity to ) const;
        // 戻すとき、from を指す値を to を指すようにする(複製: コピーしたものの中で指し合う値を、コピーした先どうしに付け替える)
        void redirect( entt::entity from, entt::entity to );

    private:
        std::unordered_map<u32, u64> m_write;            // エンティティ → 書く値(そのまま)
        std::unordered_map<u64, entt::entity> m_read;    // 書いた値 → 今あるエンティティ
    };
}
