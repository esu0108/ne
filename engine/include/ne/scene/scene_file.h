#pragma once

// シーンのファイル(JSON)。登録したコンポーネント(scene::component_registry)と親子のつながりを保存し、読み直す。
//
//   const std::string text = scene::save_scene( registry, components );
//   auto loaded = scene::load_scene( text, registry, components );   // 新しいエンティティとして作る
//
// プレハブ: 同じファイルから何回でも作れる。ファイルは cook がアセット(種類 "scene"、元ファイルは .nscene)にする
//   scene::scene_assets scenes( rt.assets(), rt.jobs() );            // asset::file_assets<scene_document>
//   const scene::scene_asset crate = scenes.load( id );               // 読み込みはワーカー。scenes.update() で ready になる
//   auto made = scene::instantiate( crate, registry, components, parent );   // ファイルのルートを parent の子にして作る
//
// 形:
//   {
//     "format": "ne.scene",
//     "version": 1,
//     "entities": [
//       { "id": 0, "components": { "name": { "value": "床" }, "transform": { "position": [ 0, 0, 0 ], ... } } },
//       { "id": 1, "parent": 0, "components": { ... } }
//     ]
//   }
//
// 値の書き方: bool / 数 / 文字列はそのまま、vec2〜4 は [ x, y, z, w ]、quat は [ x, y, z, w ]、guid と asset は 32 桁の
// 16進数の文字列(空の asset は null)、列挙型は列挙子の名前、optional は null か中身、std::vector は配列、
// variant は { "選択肢の型の名前": 中身 }、エンティティはファイルの中の id(指していなければ null)。
//
// 保存するもの: 登録したコンポーネントを1つ以上持つエンティティと、プレハブのインスタンスのルート(scene/prefab.h。パーツは書かずに
// "prefab" に差分を書く)。親が保存されるものの子は、子の並びの順に親の後に書く。
// 読むとき:
//   - id はファイルの中だけの番号(新しいエンティティに付け替える)。エンティティを指す項目も付け替える。
//     読んだ id は file_id に覚え、保存のときに同じ id で書く(同じ id が2つあれば、後のものに新しい番号を付ける)
//   - 書いていない項目は既定の値のまま。知らないコンポーネントと項目は警告にして飛ばす(ファイルのバージョンが少し違っても読める)
//   - 型の合わない値、無い id、壊れた JSON はエラー(作りかけのエンティティは消す)。JSON のコメントと末尾のカンマは許す
//   - 親子は最後につなぐ(子の transform は親から見たトランスフォームのまま)
//   - JSON の形・id・親(無い id、輪)は scene_document::parse() で、コンポーネントの中身は instantiate() で確認する

#include "ne/asset/file_assets.h"
#include "ne/core/result.h"
#include "ne/scene/component_key.h"
#include "ne/scene/component_registry.h"

#include <cstddef>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne::scene
{
    // コンポーネント(エンジンが持つ。読むだけ): シーンのファイルの中の id(scene_file が読んだときに付け、保存のときに同じ id で書く。
    // プレハブを読み直して保存してもパーツの id が変わらないように)。外すと次の保存で使っていない番号が付く
    class file_id final : pinned_component
    {
    public:
        file_id( detail::engine_component_key, u64 raw ) noexcept : m_value( raw ) {}
        u64 value() const noexcept { return m_value; }

    private:
        friend struct detail::scene_component_access;
        u64 m_value;
    };

    // saved を渡すと、書いたエンティティをファイルの順に入れる(load_scene() の loaded_scene::entities と同じ順。プレハブのパーツは書かない)
    std::string save_scene( const entt::registry& registry, const component_registry& components, std::vector<entt::entity>* saved = nullptr );
    // roots を子ごと、シーンのファイルの形で書く(エディタのコピー)。id は 0 から振り直す。roots の中で指し合う値はそのまま読めて、外を指す値は
    // 空になる。プレハブのインスタンスはつながりと差分を書き、パーツは書かない(パーツの下に足したものは書く)。roots にパーツがあれば、普通の
    // エンティティとして(その下のパーツも)書く。roots のルートは親を書かない
    std::string save_entities( const entt::registry& registry, const component_registry& components, std::span<const entt::entity> roots );

    struct loaded_scene
    {
        std::vector<entt::entity> entities;   // 作ったエンティティ(ファイルの順)
        std::vector<std::string> warnings;    // 飛ばしたもの(知らないコンポーネントと項目、読む関数の無いアセット)
    };

    // 読んだシーンのファイル。形を確認してあり、中身(コンポーネントの値)は instantiate() で読む。
    // 読んだ後は変わらないので、どのスレッドから instantiate() してもよい(registry は所有スレッドで)
    class scene_document
    {
    public:
        static constexpr std::string_view asset_type = "scene";
        static constexpr std::string_view label = "シーン";

        static result<scene_document> parse( std::string_view text );
        static result<scene_document> load( std::vector<std::byte> file, const guid& id );   // 変換済みのファイルを読む(asset::file_assets が使う)

        std::size_t entity_count() const noexcept;
        u64 file_id( std::size_t index ) const noexcept;   // index 番目のエンティティの、ファイルの中の id

        struct parsed;   // 読んだ中身(定義は scene_file_load.cpp の中だけ)

    private:
        friend result<loaded_scene> instantiate( const scene_document&, entt::registry&, const component_registry&, entt::entity );

        std::shared_ptr<const parsed> m_parsed;   // コピーしても中身は共有する
    };

    using scene_asset = asset::asset<scene_document>;
    using scene_assets = asset::file_assets<scene_document>;

    // document のエンティティを新しく作る。parent を渡すと、ファイルで親を持たないエンティティを parent の子にする
    result<loaded_scene> instantiate( const scene_document& document, entt::registry& registry, const component_registry& components,
                                      entt::entity parent = entt::null );
    // プレハブ(読み終わったシーンのファイル)のエンティティを新しく作る(読み込み中か読めなかったプレハブはエラー)
    result<loaded_scene> instantiate( const scene_asset& prefab, entt::registry& registry, const component_registry& components,
                                      entt::entity parent = entt::null );
    // parse() と instantiate() を続けて行う
    result<loaded_scene> load_scene( std::string_view text, entt::registry& registry, const component_registry& components,
                                     entt::entity parent = entt::null );
}
