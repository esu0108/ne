#pragma once

// エンジンが値を決めるコンポーネント(ユーザーは読むだけ)を作るための道具。
//
// registry はユーザーにも開いているので、エンジンが持つ不変条件(親子の並び、ワールドの行列、プレハブのパーツのマーク、アニメーションのポーズなど)を
// 型で守る:
// - フィールドは private で、読む関数だけを公開する。書くのは、その型が friend にした中のエントリポイント(src の中の *_access)だけ
// - コンストラクタは engine_component_key<エントリポイント> を受け取る。鍵を作れるのはエントリポイントだけなので、registry.emplace<T>() をユーザーは書けない
// - pinned_component を継承し、コピーもムーブもできない(EnTT の pinned type。置き場は in-place delete になる)。
//   registry.replace() / patch() の中の代入や、ほかのエンティティの値のコピーでも書き換えられない
// - registry.remove() と破棄はできる(型ごとに、外れても壊れないようにする)

namespace ne
{
    template <class Access>
    class engine_component_key final
    {
        friend Access;
        engine_component_key() noexcept = default;
    };

    class pinned_component
    {
    public:
        pinned_component( const pinned_component& ) = delete;
        pinned_component& operator=( const pinned_component& ) = delete;

    protected:
        pinned_component() noexcept = default;
        ~pinned_component() = default;
    };
}
