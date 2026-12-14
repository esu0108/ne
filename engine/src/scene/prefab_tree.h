#pragma once

// プレハブの中の共有(prefab.cpp と prefab_diff.cpp): パーツの木、差分の JSON の読み書き、比べる元のプレハブ

#include "ne/scene/prefab.h"

#include <map>
#include <memory>
#include <unordered_map>

namespace ne::scene::detail
{
    using entity_ids = std::unordered_map<u32, u64>;   // エンティティ → プレハブのファイルの中の id

    // 一番外のルートから下のパーツ(入れ子のプレハブのパーツも)
    struct part_tree
    {
        std::map<prefab_path, entt::entity> parts;                   // 並びの順
        std::unordered_map<entt::entity, prefab_path> paths;         // パーツ → 並び
        std::unordered_map<entt::entity, entity_ids> ids;            // インスタンスのルート → 直下のパーツの id(差分の JSON の中のエンティティ)
        std::vector<std::pair<prefab_path, entt::entity>> unbuilt;   // パーツをまだ作っていない入れ子のプレハブのルート

        const entity_ids& ids_of( entt::entity instance ) const;
        bool under_unbuilt( const prefab_path& path ) const;   // まだ作っていない入れ子のプレハブの中のパーツ
    };

    part_tree collect_part_tree( const entt::registry& registry, entt::entity instance );

    // 比べる元: プレハブだけから(差分を当てずに)入れ子まで作ったパーツ
    struct prefab_copy
    {
        entt::registry registry;
        entt::entity root = entt::null;
        part_tree tree;
    };

    // source が読み終わっていなければ nullptr
    std::unique_ptr<prefab_copy> make_prefab_copy( const scene_asset& source, const component_registry& components );

    // インスタンスのルートとパーツの id → パーツ(1 回作って、何回もたどるときに使う)
    class part_lookup
    {
    public:
        explicit part_lookup( const entt::registry& registry );
        entt::entity find( entt::entity instance, u64 id ) const;

    private:
        struct key
        {
            entt::entity instance;
            u64 id;
            bool operator==( const key& ) const = default;
        };
        struct key_hash
        {
            std::size_t operator()( const key& k ) const noexcept
            {
                return std::hash<u64>{}( k.id * 0x9E3779B97F4A7C15ull ^ static_cast<u64>( entt::to_integral( k.instance ) ) );
            }
        };
        std::unordered_map<key, entt::entity, key_hash> m_parts;
    };

    // パーツを作る(report が false なら警告を出さない。比べる元を作るとき)
    std::size_t build_instances( entt::registry& registry, const component_registry& components, bool report );

    // 値を1行の JSON にする(エンティティは ids の番号で書く)
    std::string override_text( const reflect::type_info& type, const void* value, const entity_ids& ids );
    // 差分の JSON を読むときの、エンティティの付け替えと警告の出し方
    struct override_reader
    {
        const std::unordered_map<u64, entt::entity>& parts;   // パーツの id → エンティティ
        u32 null_entity = 0;                                    // 指していないエンティティの値
        bool report = true;                                     // false なら警告を出さない(比べる元を作るとき)
    };
    // 1 行の JSON の text を type の値として value に読む(where は警告に出す差分の場所)
    bool read_override_text( const override_reader& reader, std::string_view text, const reflect::type_info& type, void* value,
                             std::string_view where );

    // 差分の場所を書く("[ 4, 2 ].point_light.range")
    std::string describe( const prefab_override& o );
}
