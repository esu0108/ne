#pragma once

// エンティティの親子関係と、ワールド空間のトランスフォーム。
//
// scene::transform は親から見たトランスフォーム(ローカル。親が無ければワールド)。
// scene::world_transform はワールド空間の行列で、scene::scene::extract_changes()(か update_world_transforms())が
// 変わったものだけ求め直す。
//
// 親子は scene::hierarchy で表し、下の関数だけで付け外しする。
// hierarchy と world_transform はエンジンが持つコンポーネントで、ユーザーは読むだけ(型が書き換えを許さない。下の説明)。
// 親を消したときに子を外す処理は、set_parent() が registry につなぐ(scene::scene が無くても正しく動く)。
//
// 読むときの使い分け:
//   world_transform     : 描画のように、多くのエンティティを毎フレーム読む(前の extract_changes() の時点の値)
//   world_matrix() など : いくつかのエンティティの、今のローカルから求めた値が要る(カメラ、音、物理)

#include "ne/core/types.h"
#include "ne/scene/component_key.h"
#include "ne/scene/components.h"

#include <entt/entity/registry.hpp>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <span>
#include <string_view>
#include <vector>

namespace ne::scene
{
    namespace detail
    {
        // 親子のつながりの中身(hierarchy の中に private で持つ。書くのは scene の実装だけ)
        struct hierarchy_links
        {
            entt::entity parent = entt::null;
            entt::entity first_child = entt::null;
            entt::entity next = entt::null;       // 次の兄弟
            entt::entity previous = entt::null;   // 前の兄弟
            double order = 0.0;                   // ルートの並びのキー(ordered のときだけ。子になると捨てる)
            bool ordered = false;
        };
    }

    // エンジンが持つコンポーネント: 値を決めるのはエンジンで、ユーザーは読むだけ(決まりは ne/core/engine_component.h)。
    // registry.remove() と破棄はできる(hierarchy は後片付けで並びを直し、world_transform は次の update_world_transforms() で作り直す)

    // 親子のつながり(子は兄弟の両方向のリスト)。set_parent() / detach() / destroy_recursive() が書く。
    // 一度付けたら外さない(親も子も無ければルート。外すかどうかを親子の操作のたびに決めないので、操作がその場で済む)
    class hierarchy final : pinned_component
    {
    public:
        explicit hierarchy( detail::engine_component_key ) noexcept {}

        entt::entity parent() const noexcept { return m_links.parent; }
        entt::entity first_child() const noexcept { return m_links.first_child; }
        entt::entity next() const noexcept { return m_links.next; }
        entt::entity previous() const noexcept { return m_links.previous; }

    private:
        friend struct detail::scene_component_access;
        detail::hierarchy_links m_links;
    };

    // ワールド空間の行列(親の行列 × ローカルの行列)。scene::update_world_transforms() が書く
    class world_transform final : pinned_component
    {
    public:
        world_transform( detail::engine_component_key, const glm::mat4& world ) noexcept : m_matrix( world ) {}

        const glm::mat4& matrix() const noexcept { return m_matrix; }
        glm::vec3 position() const noexcept { return glm::vec3( m_matrix[ 3 ] ); }
        glm::vec3 forward() const noexcept;   // 前の向き(ワールド空間の -Z。カメラが見る向き、平行光源の進む向き)
        transform decompose() const noexcept;

    private:
        friend struct detail::scene_component_access;
        glm::mat4 m_matrix;
    };

    // 行列を位置・回転・スケールに分ける(せん断は捨てる。スケールが負の軸は扱わない)
    transform decompose( const glm::mat4& matrix ) noexcept;

    // ルートの並び: ルート(親の無いエンティティ)は、決めたキーか、決めていなければエンティティの番号の順に並ぶ(scene::roots())。
    // set_parent( …, entt::null ) で外したもの・before で入れたもの・move_to_index() で動かしたものはキーを持つ。キーを持てるのは
    // transform を持つものだけ。保存はルートをこの順に書き、読み込みはファイルの順にルートの並びの最後へ入れる

    // child の親を parent にする(entt::null ならルートにする)。子は親の子の並び(ルートならルートの並び)の before の前(entt::null なら最後)に入る。
    // 親が今と同じなら、before があれば並びだけ変え、無ければ何もしない(並びはそのまま)。
    // keep_world なら、ワールドのトランスフォームが変わらないようにローカルを直す(違えば、今のローカルが新しい親から見たトランスフォームになる)。
    // child が transform を持たない、parent が child 自身かその子孫(循環)、before が parent の子でないなら false(何もしない)
    bool set_parent( entt::registry& registry, entt::entity child, entt::entity parent, bool keep_world = true,
                     entt::entity before = entt::null );
    void detach( entt::registry& registry, entt::entity child, bool keep_world = true );

    entt::entity parent_of( const entt::registry& registry, entt::entity entity ) noexcept;

    // ルートを並びの順に返す(O(エンティティの数 × log))
    std::vector<entt::entity> roots( const entt::registry& registry );
    // ルートの並びのキー(小さいほど前。同じなら番号の小さいほうが前)
    double root_order( const entt::registry& registry, entt::entity entity ) noexcept;
    // 兄弟の並び(ルートならルートの並び)での位置(先頭が 0。ルートは scene::roots() を作るので O(エンティティの数 × log))
    u32 sibling_index( const entt::registry& registry, entt::entity entity );
    // parent の index 番目の子(parent が entt::null ならルート。無ければ entt::null)
    entt::entity child_at( const entt::registry& registry, entt::entity parent, u32 index );
    // entity を今の並び(ルートならルートの並び)の index 番目へ移す(大きすぎれば最後)。transform が無ければ false
    bool move_to_index( entt::registry& registry, entt::entity entity, u32 index );
    // entities のルート(親の無い、transform を持つもの)を、この順にルートの並びの最後へ入れる(読み込み)
    void append_roots( entt::registry& registry, std::span<const entt::entity> entities );

    // 名前(entity_name)が name のエンティティ。いくつかあれば作った順で最初のもの、無ければ entt::null。
    // ゲームが、エディタで編集したシーンから自分の使うものを探す(シーンの数だけ調べるので、毎フレームではなく始めに 1 回)
    entt::entity find_by_name( const entt::registry& registry, std::string_view name );

    // 子を並びの順に fn( entt::entity ) に渡す(fn の中で親子を変えない)
    template <class F>
    void for_each_child( const entt::registry& registry, entt::entity entity, F&& fn )
    {
        const hierarchy* h = registry.try_get<hierarchy>( entity );
        for( entt::entity child = h ? h->first_child() : entt::null; child != entt::null; )
        {
            const entt::entity next = registry.get<hierarchy>( child ).next();
            fn( child );
            child = next;
        }
    }

    // entity と子孫をすべて消す
    void destroy_recursive( entt::registry& registry, entt::entity entity );

    // 今のローカルから求めたワールドの行列とトランスフォーム(親をたどる。キャッシュを使わない)
    glm::mat4 world_matrix( const entt::registry& registry, entt::entity entity );
    transform world_pose( const entt::registry& registry, entt::entity entity );
    // 親のワールドの行列(親が無ければ単位行列)
    glm::mat4 parent_world_matrix( const entt::registry& registry, entt::entity entity );
}
