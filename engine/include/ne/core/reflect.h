#pragma once

// 型の情報(リフレクション)。値を名前で読み書きするために、型の形(項目、列挙子、要素の型)を実行時に持つ。
// シーンのファイル(ne/scene/scene_file.h)と、値を見て直すツールが使う。
//
//   reflect::type_registry types;
//   types.enumeration<motion_type>( "motion_type", { { "kinematic", motion_type::kinematic }, { "dynamic", motion_type::dynamic } } );
//   types.structure<rigid_body>( "rigid_body" )
//       .field<&rigid_body::motion>( "motion" )
//       .field<&rigid_body::mass>( "mass" );
//
// 扱える型:
//   - 組み込み: bool、整数(8〜64 bit)、float / double、std::string、glm::vec2〜4、glm::quat、guid
//   - コンテナ: std::optional<T>、std::vector<T>、std::variant<T...>(T はどれも扱える型。初めて使ったときに作る)
//   - アセットの参照(asset::asset<T>。GUID で読み書きする。読むときの関数は asset_loader<T>() で登録する)。reflect は asset の型を
//     名指ししない(core は asset より下のレイヤー): 参照の形(asset_reference)で見分ける
//   - 構造体と列挙型(先に structure() / enumeration() で登録する)
//   - エンティティ(entity_type<E>() で登録する。ne_core は EnTT を知らないので、32 bit の列挙型として扱う)
//
// 名前と項目の名前は文字列リテラルを渡す(登録した型が持ち続ける)。
// 登録はゲームスレッドで起動のときに行う。登録が終わった後は、どのスレッドから読んでもよい。

#include "ne/core/assert.h"
#include "ne/core/guid.h"
#include "ne/core/types.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <concepts>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <span>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace ne::reflect
{
    enum class kind : u8
    {
        boolean,
        signed_integer,
        unsigned_integer,
        floating,      // 浮動小数(float / double)
        string,        // 文字列(std::string)
        vector,        // glm::vec2〜4(components が要素の数)
        quaternion,    // クォータニオン(glm::quat)
        guid,
        enumeration,
        structure,
        optional,      // std::optional(element が中身の型)
        array,         // 配列(std::vector。element が要素の型)
        variant,       // alternatives が選択肢の型(並びは std::variant の順)
        entity,        // エンティティ(entt::entity など、32bit の列挙型)
        asset,         // アセットの参照(asset_reference。asset::asset<T>)
    };

    struct type_info;

    // GUID で読み書きするアセットの参照(asset::asset<T>)の形: 参照先の型 value_type と、id()・ready()・failed()・reset() を持つ
    template <class T>
    concept asset_reference = requires( const T& c, T& m ) {
        typename T::value_type;
        { c.id() } -> std::same_as<guid>;
        { c.ready() } -> std::same_as<bool>;
        { c.failed() } -> std::same_as<bool>;
        m.reset();
    };

    // 構造体の項目
    struct field_info
    {
        std::string_view name;
        const type_info* type = nullptr;
        void* ( *address )( void* object ) = nullptr;   // object の中の、この項目の場所
        // エディタ向け(struct_builder::editor() / edited())
        std::string_view editor;                        // インスペクタのウィジェットの名前(空なら型のウィジェット)
        void ( *edited )( void* object ) = nullptr;     // インスペクタで人がこの項目を直した後に、所有者に呼ぶ

        void* in( void* object ) const { return address( object ); }
        const void* in( const void* object ) const { return address( const_cast<void*>( object ) ); }
    };

    struct enumerator
    {
        std::string_view name;
        i64 value = 0;
    };

    // 型の形と、型を消した操作。kind で使うものが決まる(ほかは空)
    struct type_info
    {
        std::string name;
        reflect::kind kind = kind::structure;
        u32 size = 0;          // 型の大きさ(sizeof。バイト)
        u32 components = 0;    // kind::vector のときの成分の数

        std::vector<field_info> fields;               // kind::structure のときの項目
        std::vector<enumerator> enumerators;          // kind::enumeration のときの列挙子
        const type_info* element = nullptr;           // kind::optional のときは中身の型、kind::array のときは要素の型
        std::vector<const type_info*> alternatives;   // kind::variant のときの選択肢の型
        u32 null_entity = 0;                          // kind::entity のときの、何も指していないことを表す値
        bool signed_values = false;                   // kind::enumeration のとき、元の整数の型に符号がある

        bool ( *has_value )( const void* ) = nullptr;   // optional のとき: 値がある
        void* ( *emplace_value )( void* ) = nullptr;   // optional のとき: 既定の値を入れて、中身の場所を返す
        void ( *reset_value )( void* ) = nullptr;
        const void* ( *value_of )( const void* ) = nullptr;
        std::size_t ( *array_size )( const void* ) = nullptr;   // array のとき: 要素の数
        void ( *array_resize )( void*, std::size_t ) = nullptr;
        void* ( *array_at )( void*, std::size_t ) = nullptr;
        void ( *array_insert )( void*, std::size_t ) = nullptr;              // array のとき: index の前に既定の値を入れる(index == size なら最後)
        void ( *array_erase )( void*, std::size_t ) = nullptr;
        void ( *array_swap )( void*, std::size_t, std::size_t ) = nullptr;
        void ( *array_duplicate )( void*, std::size_t ) = nullptr;           // array のとき: index のコピーを直後に入れる(コピーできない要素なら nullptr)
        std::size_t ( *variant_index )( const void* ) = nullptr;   // variant のとき: 今の選択肢の番号
        void* ( *variant_emplace )( void*, std::size_t ) = nullptr;   // variant のとき: index の選択肢を既定の値で入れて、その場所を返す
        const void* ( *variant_value )( const void* ) = nullptr;     // variant のとき: 今の選択肢の値の場所
        guid ( *asset_id )( const void* ) = nullptr;   // asset のとき: 参照しているアセットの GUID
        bool ( *asset_ready )( const void* ) = nullptr;    // asset のとき: 読み終わった
        bool ( *asset_failed )( const void* ) = nullptr;   // asset のとき: 読めなかった(空の参照も)。ready でも failed でもなければ読み込み中
        void ( *asset_reset )( void* ) = nullptr;
        std::function<void( void*, const guid& )> asset_load;   // asset_loader<T>() で登録する(無ければ読めない)
        std::string_view asset_type;                            // asset_loader<T>() で、T::asset_type があれば(asset_entry::type と比べる)

        const field_info* find_field( std::string_view field_name ) const noexcept;
        const enumerator* find_enumerator( std::string_view enumerator_name ) const noexcept;
        const enumerator* find_enumerator( i64 value ) const noexcept;
        std::size_t find_alternative( std::string_view alternative_name ) const noexcept;   // 名前の選択肢の番号(無ければ alternatives.size())
    };

    // --- 数の読み書き(bool、整数、浮動小数点、列挙型、エンティティ。size で幅を決める) ---
    bool read_bool( const void* value ) noexcept;
    void write_bool( void* value, bool b ) noexcept;
    i64 read_signed( const type_info& type, const void* value ) noexcept;
    void write_signed( const type_info& type, void* value, i64 v ) noexcept;
    u64 read_unsigned( const type_info& type, const void* value ) noexcept;
    void write_unsigned( const type_info& type, void* value, u64 v ) noexcept;
    double read_floating( const type_info& type, const void* value ) noexcept;
    void write_floating( const type_info& type, void* value, double v ) noexcept;
    // 整数の型(signed_integer / unsigned_integer)に v が入るか
    bool fits( const type_info& type, i64 v ) noexcept;
    bool fits( const type_info& type, u64 v ) noexcept;
    // enumeration は enumerators の値で読み書きする(幅と符号は元の型の通り)
    i64 read_enum( const type_info& type, const void* value ) noexcept;
    void write_enum( const type_info& type, void* value, i64 v ) noexcept;
    u32 read_entity( const void* value ) noexcept;
    void write_entity( void* value, u32 v ) noexcept;

    namespace detail
    {
        template <class T>
        struct type_key
        {
            static constexpr char id = 0;
        };

        template <class T>
        struct is_optional : std::false_type
        {
        };
        template <class T>
        struct is_optional<std::optional<T>> : std::true_type
        {
        };

        template <class T>
        struct is_vector : std::false_type
        {
        };
        template <class T>
        struct is_vector<std::vector<T>> : std::true_type
        {
        };

        template <class T>
        struct is_variant : std::false_type
        {
        };
        template <class... T>
        struct is_variant<std::variant<T...>> : std::true_type
        {
        };

        template <class T>
        struct member_pointer;
        template <class C, class M>
        struct member_pointer<M C::*>
        {
            using object = C;
            using type = M;
        };

        template <class T, auto Member>
        void* member_address( void* object )
        {
            return &( static_cast<T*>( object )->*Member );
        }

        template <class Variant, std::size_t... I>
        void* emplace_alternative( void* object, std::size_t index, std::index_sequence<I...> )
        {
            Variant& v = *static_cast<Variant*>( object );
            void* out = nullptr;
            ( ( index == I ? ( out = &v.template emplace<I>(), true ) : false ) || ... );
            return out;
        }
    }

    class type_registry;

    // 構造体の項目を並べる(type_registry::structure() が返す)
    template <class T>
    class struct_builder
    {
    public:
        struct_builder( type_registry& types, type_info& entry ) noexcept : m_types( types ), m_info( entry ) {}

        // Member は &T::項目。項目の型は扱える型であること
        template <auto Member>
        struct_builder& field( std::string_view name );

        // 直前の項目を、インスペクタで名前のウィジェットで見せる(型のウィジェットでは足りないもの)
        struct_builder& editor( std::string_view name )
        {
            NE_ASSERT( !m_info.fields.empty() );
            m_info.fields.back().editor = name;
            return *this;
        }
        // 直前の項目をインスペクタで人が直したら、同じ操作の中で所有者に Fn を呼ぶ(例: メッシュを替えたらマテリアルの差し替えを外す)
        template <void ( *Fn )( T& )>
        struct_builder& edited()
        {
            NE_ASSERT( !m_info.fields.empty() );
            m_info.fields.back().edited = []( void* object ) { Fn( *static_cast<T*>( object ) ); };
            return *this;
        }

        const type_info& info() const noexcept { return m_info; }

    private:
        type_registry& m_types;
        type_info& m_info;
    };

    class type_registry : non_copyable
    {
    public:
        type_registry();
        ~type_registry();

        // T の型の情報。組み込みの型とコンテナは初めてのときに作る。構造体・列挙型・エンティティは登録されていなければアサート
        template <class T>
        const type_info& of()
        {
            return entry<T>();
        }

        // 登録済みの型だけを探す(作らない)
        template <class T>
        const type_info* find() const noexcept
        {
            return find_key( &detail::type_key<T>::id );
        }

        // 名前で探す(構造体、列挙型、組み込みの型の名前)
        const type_info* find( std::string_view name ) const noexcept;

        template <class T>
        struct_builder<T> structure( std::string_view name )
        {
            static_assert( std::is_class_v<T> && std::is_default_constructible_v<T>, "構造体は既定の値で作れること" );
            type_info& info = add( &detail::type_key<T>::id, std::string( name ), kind::structure, sizeof( T ) );
            return struct_builder<T>( *this, info );
        }

        template <class E>
        void enumeration( std::string_view name, std::initializer_list<std::pair<std::string_view, E>> values )
        {
            enumeration<E>( name, std::span( values.begin(), values.size() ) );
        }

        // 値の名前は登録の後も生きていること(文字列の定数など)
        template <class E>
        void enumeration( std::string_view name, std::span<const std::pair<std::string_view, E>> values )
        {
            static_assert( std::is_enum_v<E> );
            type_info& info = add( &detail::type_key<E>::id, std::string( name ), kind::enumeration, sizeof( E ) );
            info.signed_values = std::is_signed_v<std::underlying_type_t<E>>;
            info.enumerators.reserve( values.size() );
            for( const auto& [ value_name, value ] : values )
            {
                info.enumerators.push_back( { value_name, static_cast<i64>( value ) } );
            }
        }

        // エンティティを表す 32 bit の列挙型(entt::entity)。null は指していない値
        template <class E>
        void entity_type( std::string_view name, E null )
        {
            static_assert( std::is_enum_v<E> && sizeof( E ) == sizeof( u32 ) );
            type_info& info = add( &detail::type_key<E>::id, std::string( name ), kind::entity, sizeof( E ) );
            info.null_entity = static_cast<u32>( null );
        }

        // アセットの参照(asset::asset<T>)を GUID から読む関数(シーンを読むときに使う)。T は参照先の型、load は参照を返す。
        // 同じ T に登録し直すと置き換える
        template <class T, class Load>
        void asset_loader( Load load )
        {
            using reference = std::invoke_result_t<Load&, const guid&>;
            static_assert( asset_reference<reference> && std::is_same_v<typename reference::value_type, T> );
            type_info& info = entry<reference>();
            info.asset_load = [ load = std::move( load ) ]( void* value, const guid& id ) mutable {
                *static_cast<reference*>( value ) = load( id );
            };
            if constexpr( requires { T::asset_type; } )
            {
                info.asset_type = T::asset_type;
            }
        }

    private:
        const type_info* find_key( const void* key ) const noexcept;
        type_info* find_key( const void* key ) noexcept;
        type_info& add( const void* key, std::string name, kind k, std::size_t size );

        // T の型の情報(書き換えられる)。無ければ作る
        template <class T>
        type_info& entry()
        {
            if( type_info* found = find_key( &detail::type_key<T>::id ) )
            {
                return *found;
            }
            return describe<T>();
        }

        // 型の形ごとに作る(describe が振り分ける)
        template <class T>
        type_info& describe();
        template <class T>
        type_info& describe_scalar();
        template <class T>
        type_info& describe_optional();
        template <class T>
        type_info& describe_array();
        template <class T>
        type_info& describe_variant();
        template <class T>
        type_info& describe_asset();

        std::vector<std::unique_ptr<type_info>> m_types;
        std::unordered_map<const void*, type_info*> m_by_key;
        std::unordered_map<std::string_view, type_info*> m_by_name;
    };

    // ---------------------------------------------------------------------------

    template <class T>
    template <auto Member>
    struct_builder<T>& struct_builder<T>::field( std::string_view name )
    {
        using traits = detail::member_pointer<decltype( Member )>;
        static_assert( std::is_same_v<typename traits::object, T>, "T の項目を渡すこと" );
        NE_ASSERT( m_info.find_field( name ) == nullptr );
        m_info.fields.push_back( { name, &m_types.of<typename traits::type>(), &detail::member_address<T, Member> } );
        return *this;
    }

    template <class T>
    type_info& type_registry::describe()
    {
        if constexpr( detail::is_optional<T>::value )
        {
            return describe_optional<T>();
        }
        else if constexpr( detail::is_vector<T>::value )
        {
            return describe_array<T>();
        }
        else if constexpr( detail::is_variant<T>::value )
        {
            return describe_variant<T>();
        }
        else if constexpr( asset_reference<T> )
        {
            return describe_asset<T>();
        }
        else
        {
            return describe_scalar<T>();
        }
    }

    // 組み込みの型(bool、整数、浮動小数点、string、vec、quat、guid)
    template <class T>
    type_info& type_registry::describe_scalar()
    {
        const void* key = &detail::type_key<T>::id;
        if constexpr( std::is_same_v<T, bool> )
        {
            return add( key, "bool", kind::boolean, sizeof( T ) );
        }
        else if constexpr( std::is_integral_v<T> )
        {
            const std::string name = std::string( std::is_signed_v<T> ? "i" : "u" ) + std::to_string( sizeof( T ) * 8 );
            return add( key, name, std::is_signed_v<T> ? kind::signed_integer : kind::unsigned_integer, sizeof( T ) );
        }
        else if constexpr( std::is_floating_point_v<T> )
        {
            static_assert( sizeof( T ) == 4 || sizeof( T ) == 8 );
            return add( key, sizeof( T ) == 4 ? "f32" : "f64", kind::floating, sizeof( T ) );
        }
        else if constexpr( std::is_same_v<T, std::string> )
        {
            return add( key, "string", kind::string, sizeof( T ) );
        }
        else if constexpr( std::is_same_v<T, glm::vec2> || std::is_same_v<T, glm::vec3> || std::is_same_v<T, glm::vec4> )
        {
            type_info& info = add( key, "vec" + std::to_string( T::length() ), kind::vector, sizeof( T ) );
            info.components = static_cast<u32>( T::length() );
            return info;
        }
        else if constexpr( std::is_same_v<T, glm::quat> )
        {
            return add( key, "quat", kind::quaternion, sizeof( T ) );
        }
        else if constexpr( std::is_same_v<T, guid> )
        {
            return add( key, "guid", kind::guid, sizeof( T ) );
        }
        else
        {
            NE_ASSERT_FAIL( "構造体・列挙型・エンティティの型は先に登録すること" );
            return add( key, "unregistered", kind::structure, sizeof( T ) );
        }
    }

    template <class T>
    type_info& type_registry::describe_optional()
    {
        const type_info& element = of<typename T::value_type>();
        type_info& info = add( &detail::type_key<T>::id, "optional<" + element.name + ">", kind::optional, sizeof( T ) );
        info.element = &element;
        info.has_value = []( const void* o ) { return static_cast<const T*>( o )->has_value(); };
        info.emplace_value = []( void* o ) -> void* { return &static_cast<T*>( o )->emplace(); };
        info.reset_value = []( void* o ) { static_cast<T*>( o )->reset(); };
        info.value_of = []( const void* o ) -> const void* { return &**static_cast<const T*>( o ); };
        return info;
    }

    template <class T>
    type_info& type_registry::describe_array()
    {
        using value_type = typename T::value_type;
        static_assert( !std::is_same_v<value_type, bool>, "std::vector<bool> は扱えない" );
        const type_info& element = of<value_type>();
        type_info& info = add( &detail::type_key<T>::id, "array<" + element.name + ">", kind::array, sizeof( T ) );
        info.element = &element;
        info.array_size = []( const void* o ) { return static_cast<const T*>( o )->size(); };
        info.array_resize = []( void* o, std::size_t n ) { static_cast<T*>( o )->resize( n ); };
        info.array_at = []( void* o, std::size_t i ) -> void* { return &( *static_cast<T*>( o ) )[ i ]; };
        info.array_insert = []( void* o, std::size_t i ) {
            T& a = *static_cast<T*>( o );
            a.emplace( a.begin() + static_cast<std::ptrdiff_t>( i ) );
        };
        info.array_erase = []( void* o, std::size_t i ) {
            T& a = *static_cast<T*>( o );
            a.erase( a.begin() + static_cast<std::ptrdiff_t>( i ) );
        };
        info.array_swap = []( void* o, std::size_t i, std::size_t j ) {
            T& a = *static_cast<T*>( o );
            std::swap( a[ i ], a[ j ] );
        };
        if constexpr( std::is_copy_constructible_v<value_type> )
        {
            info.array_duplicate = []( void* o, std::size_t i ) {
                T& a = *static_cast<T*>( o );
                value_type copy = a[ i ];
                a.insert( a.begin() + static_cast<std::ptrdiff_t>( i ) + 1, std::move( copy ) );
            };
        }
        return info;
    }

    template <class T>
    type_info& type_registry::describe_variant()
    {
        std::vector<const type_info*> alternatives;
        std::string name = "variant<";
        [ & ]<std::size_t... I>( std::index_sequence<I...> ) {
            ( alternatives.push_back( &of<std::variant_alternative_t<I, T>>() ), ... );
        }( std::make_index_sequence<std::variant_size_v<T>>() );
        for( std::size_t i = 0; i < alternatives.size(); ++i )
        {
            name += ( i > 0 ? ", " : "" ) + alternatives[ i ]->name;
        }
        type_info& info = add( &detail::type_key<T>::id, name + ">", kind::variant, sizeof( T ) );
        info.alternatives = std::move( alternatives );
        info.variant_index = []( const void* o ) { return static_cast<const T*>( o )->index(); };
        info.variant_emplace = []( void* o, std::size_t index ) {
            return detail::emplace_alternative<T>( o, index, std::make_index_sequence<std::variant_size_v<T>>() );
        };
        info.variant_value = []( const void* o ) -> const void* {
            return std::visit( []( const auto& value ) -> const void* { return &value; }, *static_cast<const T*>( o ) );
        };
        return info;
    }

    template <class T>
    type_info& type_registry::describe_asset()
    {
        type_info& info = add( &detail::type_key<T>::id, "asset", kind::asset, sizeof( T ) );
        info.asset_id = []( const void* o ) { return static_cast<const T*>( o )->id(); };
        info.asset_ready = []( const void* o ) { return static_cast<const T*>( o )->ready(); };
        info.asset_failed = []( const void* o ) { return static_cast<const T*>( o )->failed(); };
        info.asset_reset = []( void* o ) { static_cast<T*>( o )->reset(); };
        return info;
    }
}
