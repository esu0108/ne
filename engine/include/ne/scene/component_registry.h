#pragma once

// シーンのファイルに保存するコンポーネントの一覧。型の情報(reflect::type_registry)と、registry への読み書きを持つ。
//
//   scene::component_registry components;
//   scene::register_components( components );     // scene の標準のコンポーネント
//   anim::register_components( components );      // ほかのモジュールも同じ形で登録する(physics、audio)
//   components.component<my_health>( "my_health" ).field<&my_health::value>( "value" );   // ゲームのコンポーネント
//   components.component<my_sound_zone>( "my_sound_zone", { .marker = true } );            // 形の無いもの(エディタがマークで選ぶ)
//
// 登録したコンポーネントだけが保存される。実行中にだけある状態(world_transform、pose、物理や音の内部の状態など)は登録しない。
// 登録はゲームスレッドで起動のときに行う(app::runtime::components() が scene・anim・audio の分を登録済み)。

#include "ne/core/function_ref.h"
#include "ne/core/reflect.h"
#include "ne/scene/entity_set.h"

#include <entt/entity/registry.hpp>
#include <entt/signal/sigh.hpp>

#include <span>
#include <string_view>
#include <vector>

namespace ne::scene
{
    // インスペクタのウィジェットの名前(reflect::struct_builder::editor())
    namespace field_editors
    {
        // mesh_renderer::materials: メッシュのマテリアルのスロットの数だけフィールドを出す(増やせない。空のフィールドは既定のマテリアル)
        inline constexpr std::string_view material_slots = "material_slots";
        // guid の項目: その種類のアセット(asset_entry::type)を選ぶフィールド(一覧・ドラッグ・外す。保存は GUID のまま)。"asset_id:<種類>"
        inline constexpr std::string_view asset_id_prefix = "asset_id:";
        inline constexpr std::string_view mesh_asset_id = "asset_id:mesh";   // physics::mesh_shape::mesh(.nmesh)
        // vec3・vec4 の色(線形 0〜1。vec4 は不透明度付き): 色見本(押すと色を選ぶポップアップ)
        inline constexpr std::string_view color = "color";
        // vec3 の明るさのある色(1 を超えてよい。発光など): 色見本と「強さ」のフィールド(値 = 色 × 強さ。色は一番明るい成分を 1 にしたもの)
        inline constexpr std::string_view hdr_color = "hdr_color";
        // float の範囲: スライダーと数のフィールド。"range:<最小>:<最大>"
        inline constexpr std::string_view range_prefix = "range:";
        inline constexpr std::string_view unit_range = "range:0:1";
    }

    // コンポーネントの性質(使う側が読む。保存の形は変えない)
    struct component_traits
    {
        // 形(メッシュ)の無い、場所だけのもの(光、カメラ、音)。これを持つエンティティは、エディタが画面の上のマークで選べる
        bool marker = false;
    };

    struct component_info
    {
        std::string_view name;
        const reflect::type_info* type = nullptr;
        component_traits traits;
        // e が持っていればその値、無ければ nullptr
        const void* ( *find )( const entt::registry& registry, entt::entity e ) = nullptr;
        // 既定の値を fill で書き換えてから e に付ける(既にあれば置き換える。シグナルは付けた後に1回だけ)
        void ( *assign )( entt::registry& registry, entt::entity e, function_ref<void( void* value )> fill ) = nullptr;
        // 書き換えられる値(無ければ nullptr)。直接書いたら touch() で知らせる
        void* ( *get )( entt::registry& registry, entt::entity e ) = nullptr;
        // 書き換えたことを知らせる(registry.patch() と同じシグナル。物理の作り直しなどが走る)
        void ( *touch )( entt::registry& registry, entt::entity e ) = nullptr;
        void ( *remove )( entt::registry& registry, entt::entity e ) = nullptr;
        // 付け外しと patch のシグナルで、エンティティを changed に記録する接続を connections に足す(component_changes が使う)
        void ( *watch )( entt::registry& registry, change_set& changed, std::vector<entt::scoped_connection>& connections ) = nullptr;
    };

    class component_registry : non_copyable
    {
    public:
        component_registry();

        reflect::type_registry& types() noexcept { return m_types; }
        const reflect::type_registry& types() const noexcept { return m_types; }

        // T を構造体の型として登録し、コンポーネントの一覧に加える。項目は返り値に並べる
        template <class T>
        reflect::struct_builder<T> component( std::string_view name, component_traits traits = {} )
        {
            reflect::struct_builder<T> builder = m_types.structure<T>( name );
            m_components.push_back( {
                .name = name,
                .type = &builder.info(),
                .traits = traits,
                .find = []( const entt::registry& registry, entt::entity e ) -> const void* { return registry.try_get<T>( e ); },
                .assign =
                    []( entt::registry& registry, entt::entity e, function_ref<void( void* )> fill ) {
                        T value{};
                        fill( &value );
                        registry.emplace_or_replace<T>( e, std::move( value ) );
                    },
                .get = []( entt::registry& registry, entt::entity e ) -> void* { return registry.try_get<T>( e ); },
                .touch = []( entt::registry& registry, entt::entity e ) { registry.patch<T>( e ); },
                .remove = []( entt::registry& registry, entt::entity e ) { registry.remove<T>( e ); },
                .watch =
                    []( entt::registry& registry, change_set& changed, std::vector<entt::scoped_connection>& connections ) {
                        connections.emplace_back( registry.on_construct<T>().template connect<&record_change>( changed ) );
                        connections.emplace_back( registry.on_update<T>().template connect<&record_change>( changed ) );
                        connections.emplace_back( registry.on_destroy<T>().template connect<&record_change>( changed ) );
                    },
            } );
            return builder;
        }

        // 登録した順(ファイルにもこの順で書く)
        std::span<const component_info> components() const noexcept { return m_components; }
        const component_info* find( std::string_view name ) const noexcept;

    private:
        static void record_change( change_set& changed, entt::registry&, entt::entity e ) { changed.add( e ); }

        reflect::type_registry m_types;
        std::vector<component_info> m_components;
    };

    // scene の標準のコンポーネント: name、transform、mesh_renderer、morph_weights、光(directional / point / spot / ambient)、camera、
    // fly_camera。mesh_renderer のメッシュを読む関数は app::runtime が登録する(types().asset_loader())
    void register_components( component_registry& components );
}
