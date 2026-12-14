#pragma once

// プレハブのインスタンス: プレハブ(シーンのファイル)とのつながりを保ったまま置き、置いたものごとの差分(上書き)を持つ。
//
//   const entt::entity enemy = scene::place_prefab( registry, prefab );   // ルートのエンティティ(transform で置く場所を決める)
//   scene::build_prefab_instances( registry, components );                  // 毎フレーム(app::run() が呼ぶ)
//
// - ルートのエンティティ(prefab_instance を持つ)の子として、プレハブのエンティティ(パーツ。prefab_part を持つ)を作る。
//   プレハブの読み込みを待つので、パーツができるのは読み終わった後の build_prefab_instances()
// - パーツは「ルートからたどるパーツの id の並び」(prefab_path)で指す。id はプレハブのファイルの中の id。プレハブの中のプレハブ
//   (入れ子)のパーツは [ 外のパーツの id, 中のパーツの id ](中のプレハブのルートも外のプレハブのパーツの1つ)
// - 保存(save_scene)では、パーツは書かずに、ルートに「どのプレハブか」と、プレハブとの差分だけを書く:
//     "prefab": { "source": "<GUID>", "overrides": [
//         { "part": 1, "component": "transform", "field": "position", "value": [ 3, 0, 8 ] },   // 項目の値
//         { "part": [ 4, 2 ], "component": "point_light", "field": "range", "value": 9 },      // 入れ子のプレハブのパーツ
//         { "part": 2, "component": "point_light", "value": { ... } },                         // 足したコンポーネント
//         { "part": 2, "component": "mesh_renderer", "remove": true },                         // 外したコンポーネント
//         { "part": 3, "remove": "entity" } ] }                                                // 消したパーツ(子のパーツも)
//   差分は保存のときに、パーツの今の値とプレハブの値を項目ごとに比べて求める(直した記録は取らない。プレハブの値は、別の registry に
//   プレハブを入れ子まで作って求める)。読むときは、プレハブの今の中身から作り、差分を当てる。プレハブを直すと、上書きしていない
//   項目は次に読んだときに変わる
// - 入れ子: 外の差分のうち中のプレハブのパーツを指すものは、中のプレハブのルートの差分の後ろに足して当てる(中のプレハブ自身の差分より
//   後に当たるので、外の上書きが勝つ)
// - パーツの下に足したエンティティ(パーツでないもの)は、普通のエンティティとして保存し、親を「インスタンスのルートとパーツ」で書く:
//     { "id": 7, "parent": 3, "parent_part": [ 1 ], "components": { ... } }   // 3 はインスタンスのルートの id
//   読んだ直後と作り直しの間は prefab_attachment を持ってパーツができるのを待ち、できたらその子にする
// - パーツはプレハブのファイルの中の id で区別する(保存し直しても変わらないように、scene_file は読んだ id を file_id に覚えて、
//   保存のときに使う)
// - 扱わないもの: パーツの親の付け替え(差分に入らない)、プレハブの外のエンティティとパーツの間で指すエンティティの項目(null で
//   保存する。同じインスタンスのパーツどうしは保つ)

#include "ne/core/types.h"
#include "ne/scene/scene_file.h"

#include <entt/entity/registry.hpp>

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ne::scene
{
    // ルートからたどるパーツの id(入れ子のプレハブのパーツなら外から順に)
    using prefab_path = std::vector<u64>;

    enum class prefab_change : u8
    {
        set_field,          // フィールドの値を変えた
        add_component,      // プレハブに無いコンポーネントを足した
        remove_component,   // プレハブのコンポーネントを外した
        remove_part,        // パーツを消した(子のパーツも消える)
    };

    struct prefab_override
    {
        prefab_path part;        // どのパーツか
        std::string component;   // コンポーネントの名前(component_registry)。remove_part では空
        std::string field;       // set_field のときのフィールドの名前
        prefab_change change = prefab_change::set_field;
        std::string value;       // JSON(1 行)。set_field は項目の値、add_component はコンポーネントの値
    };

    // コンポーネント: プレハブのインスタンスのルート
    struct prefab_instance
    {
        scene_asset source;
        std::vector<prefab_override> overrides;   // パーツを作るときに当てる差分(作った後は使わない。保存のときに求め直す)
        bool built = false;                       // パーツを作った(プレハブが読めなかったときも true)
    };

    // コンポーネント(エンジンが持つ。読むだけ): プレハブから作ったパーツ。build_prefab_instances() などが付ける。
    // 外すとそのエンティティはパーツでなくなる(保存では、パーツを消して普通のエンティティを足したことになる)
    class prefab_part final : pinned_component
    {
    public:
        prefab_part( detail::engine_component_key, entt::entity entity, u64 part_id ) noexcept : m_instance( entity ), m_id( part_id ) {}

        entt::entity instance() const noexcept { return m_instance; }   // このパーツを作ったルート(入れ子なら中のプレハブのルート)
        u64 id() const noexcept { return m_id; }                         // このパーツの、プレハブのファイルの中の id

    private:
        friend struct detail::scene_component_access;
        entt::entity m_instance;
        u64 m_id;
    };

    // コンポーネント(エンジンが持つ。読むだけ): パーツの下に足したエンティティが、パーツができるのを待つ間の親(読んだ直後と作り直しの間)。
    // 外すと待つのをやめ、ルートのまま残る
    class prefab_attachment final : pinned_component
    {
    public:
        prefab_attachment( detail::engine_component_key, entt::entity entity, prefab_path part_path )
            : m_instance( entity ), m_part( std::move( part_path ) )
        {
        }

        entt::entity instance() const noexcept { return m_instance; }   // 一番外のルート(上書きを保存するインスタンス)
        const prefab_path& part() const noexcept { return m_part; }

    private:
        friend struct detail::scene_component_access;
        entt::entity m_instance;
        prefab_path m_part;
    };

    // パーツの場所: 一番外のルート(パーツでないインスタンス。差分を保存する所)と、そこからの並び
    struct prefab_location
    {
        entt::entity instance = entt::null;
        prefab_path part;
    };

    // prefab を置くルートのエンティティを作る(transform と prefab_instance を持つ。parent の子にもできる)
    entt::entity place_prefab( entt::registry& registry, const scene_asset& prefab, entt::entity parent = entt::null );

    // 読み終わったプレハブのパーツを作って差分を当て、パーツを待っているエンティティをつなぐ。入れ子のプレハブも、読み終わっていれば
    // 同じ呼び出しの中で作る。作ったルートの数を返す。読めなかったプレハブは警告を1回出して、パーツを作らない(差分は持ったまま)
    std::size_t build_prefab_instances( entt::registry& registry, const component_registry& components );

    namespace detail
    {
        struct prefab_copy;   // 比べる元(prefab_diff.cpp の中)
    }

    // 比べる元(差分を当てずにプレハブだけから作ったパーツ)を、同じプレハブのインスタンスの間で使い回す。呼ぶ側が持つ
    // (save_scene は1回の保存の間だけ持つ)。中でプレハブのアセットを持つので、持っている間に読み直したプレハブは使われない
    class prefab_baseline_cache : non_copyable
    {
    public:
        prefab_baseline_cache();
        ~prefab_baseline_cache();

        // source の比べる元(初めてなら作る。読み終わっていなければ nullptr)。使うのは prefab_overrides()。
        // components は持っている間ずっと同じもの
        const detail::prefab_copy* baseline( const scene_asset& source, const component_registry& components );

    private:
        struct impl;
        std::unique_ptr<impl> m_impl;
    };

    // パーツの今の値とプレハブの値の差分(パーツを作っていなければ、持っている差分のまま)。cache があれば比べる元を使い回す
    std::vector<prefab_override> prefab_overrides( const entt::registry& registry, const component_registry& components, entt::entity instance,
                                                   prefab_baseline_cache* cache = nullptr );

    // パーツの場所(パーツでなければ無し)
    std::optional<prefab_location> locate_prefab_part( const entt::registry& registry, entt::entity part );
    // instance から part をたどったパーツ(無ければ null)
    entt::entity find_prefab_part( const entt::registry& registry, entt::entity instance, std::span<const u64> part );

    // パーツを作り直す(今の差分を残してパーツを消し、次の build_prefab_instances() でプレハブの今の中身から作る)。
    // パーツの下に足したエンティティは残し、作り直したパーツの子に戻す。instance は一番外のルート
    void rebuild_prefab_instance( entt::registry& registry, const component_registry& components, entt::entity instance );
    // 上書きを全部捨てて作り直す(パーツの下に足したエンティティは残す)
    void revert_prefab_instance( entt::registry& registry, const component_registry& components, entt::entity instance );
    // パーツの1つの上書きをプレハブの値に戻す。field が空ならコンポーネントごと(足したものは外し、外したものは付け直す)。
    // 戻したら true
    bool revert_prefab_override( entt::registry& registry, const component_registry& components, entt::entity part,
                                 std::string_view component, std::string_view field = {} );
    // プレハブとのつながりを切って、パーツを普通のエンティティにする(中のプレハブは、それぞれのプレハブのインスタンスのまま)。
    // instance はパーツを作り終えた一番外のルート。できたら true
    bool unpack_prefab_instance( entt::registry& registry, entt::entity instance );
}
