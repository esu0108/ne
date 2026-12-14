#pragma once

// シーンのファイルの JSON の書き方と読み方(scene_file_save.cpp・scene_file_load.cpp・prefab*.cpp が使う。内部)。
// 値の書き方はファイルの形(ne/scene/scene_file.h の説明)と同じ

#include "ne/core/reflect.h"
#include "ne/core/types.h"

#include <entt/entity/registry.hpp>
#include <yyjson.h>

#include <charconv>
#include <cmath>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ne::scene::detail
{
    using reflect::kind;
    using reflect::type_info;

    // ファイルの見出し(書く側と読む側で共有)
    inline constexpr std::string_view scene_format = "ne.scene";
    inline constexpr u64 scene_version = 1;

    // 1 行に収める値(数、文字列、vec、数の配列など)。構造体と variant は行を分ける
    inline bool is_inline( const type_info& type ) noexcept
    {
        switch( type.kind )
        {
        case kind::structure:
        case kind::variant: return false;
        case kind::optional:
        case kind::array: return is_inline( *type.element );
        default: return true;
        }
    }

    class json_writer
    {
    public:
        // ids: エンティティ → ファイルの中の番号(無いものは null と書く)。compact なら改行せずに1行で書く
        explicit json_writer( const std::unordered_map<u32, u64>& ids, bool compact = false ) : m_ids( ids ), m_compact( compact ) {}

        std::string& out() noexcept { return m_out; }

        void begin_object();
        void end_object();
        void begin_array();
        void end_array();
        // 行を分ける並びの、次の要素の前
        void next_item();
        void key( std::string_view name );
        void string( std::string_view text );

        template <class T>
        void number( T scalar )
        {
            if constexpr( std::is_floating_point_v<T> )
            {
                if( !std::isfinite( scalar ) )
                {
                    m_out += "null";   // JSON に無い値(読むとエラーになる)
                    return;
                }
            }
            char buffer[ 32 ];
            const auto [ end, ec ] = std::to_chars( buffer, buffer + sizeof( buffer ), scalar );
            m_out.append( buffer, end );
        }

        void value( const type_info& type, const void* v );
        void structure( const type_info& type, const void* v );
        void floats( const float* values, u32 count );   // [ x, y, … ]

    private:
        void newline();
        void enumeration( const type_info& type, const void* v );
        void array( const type_info& type, const void* v );
        const std::unordered_map<u32, u64>& m_ids;
        bool m_compact = false;
        std::string m_out;
        int m_depth = 0;
        bool m_first = true;
    };

    struct doc_deleter
    {
        void operator()( yyjson_doc* doc ) const noexcept { yyjson_doc_free( doc ); }
    };

    inline std::string_view text_of( const yyjson_val* v ) noexcept
    {
        return { yyjson_get_str( v ), yyjson_get_len( v ) };
    }

    class json_reader
    {
    public:
        json_reader( const std::unordered_map<u64, entt::entity>& entities, u32 null_entity, std::vector<std::string>& warnings )
            : m_entities( entities ), m_null_entity( null_entity ), m_warnings( warnings )
        {
        }

        std::string& path() noexcept { return m_path; }
        bool failed() const noexcept { return !m_error.empty(); }
        const std::string& error() const noexcept { return m_error; }

        void fail( std::string_view message );
        void warn( std::string_view message ) { m_warnings.push_back( std::format( "{}: {}", m_path, message ) ); }

        // v を type の値として value に書く。合わなければ fail() して false
        bool read( yyjson_val* v, const type_info& type, void* value );
        bool read_structure( yyjson_val* v, const type_info& type, void* value );
        std::optional<u64> read_id( yyjson_val* v );

    private:
        bool mismatch( std::string_view expected, yyjson_val* v );
        bool read_integer( yyjson_val* v, const type_info& type, void* value );
        bool read_floats( yyjson_val* v, float* out, u32 count );
        std::optional<guid> read_guid( yyjson_val* v );
        bool read_enumeration( yyjson_val* v, const type_info& type, void* value );
        bool read_array( yyjson_val* v, const type_info& type, void* value );
        bool read_variant( yyjson_val* v, const type_info& type, void* value );
        bool read_entity( yyjson_val* v, void* value );
        bool read_asset( yyjson_val* v, const type_info& type, void* value );
        const std::unordered_map<u64, entt::entity>& m_entities;
        u32 m_null_entity;
        std::vector<std::string>& m_warnings;
        std::string m_path;
        std::string m_error;
    };

    // v を1行の JSON の文字列にする(プレハブの差分を、プレハブが読み終わるまで持っておく)
    std::string compact_text( const yyjson_val* v );
}
