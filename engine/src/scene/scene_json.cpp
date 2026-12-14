// scene_json.h の json_writer・json_reader・compact_text の中身

#include "scene_json.h"

#include <unordered_map>

namespace ne::scene::detail
{
    void json_writer::begin_object()
    {
        m_out += '{';
        ++m_depth;
        m_first = true;
    }

    void json_writer::end_object()
    {
        --m_depth;
        if( !m_first )
        {
            newline();
        }
        m_out += '}';
        m_first = false;
    }

    void json_writer::begin_array()
    {
        m_out += '[';
        ++m_depth;
        m_first = true;
    }

    void json_writer::end_array()
    {
        --m_depth;
        if( !m_first )
        {
            newline();
        }
        m_out += ']';
        m_first = false;
    }

    void json_writer::next_item()
    {
        if( !m_first )
        {
            m_out += ',';
        }
        newline();
        m_first = false;
    }

    void json_writer::key( std::string_view name )
    {
        next_item();
        string( name );
        m_out += ": ";
    }

    void json_writer::string( std::string_view text )
    {
        m_out += '"';
        for( const char c : text )
        {
            switch( c )
            {
            case '"': m_out += "\\\""; break;
            case '\\': m_out += "\\\\"; break;
            case '\n': m_out += "\\n"; break;
            case '\r': m_out += "\\r"; break;
            case '\t': m_out += "\\t"; break;
            default:
                if( static_cast<unsigned char>( c ) < 0x20 )
                {
                    m_out += std::format( "\\u{:04x}", static_cast<unsigned>( c ) );
                }
                else
                {
                    m_out += c;
                }
            }
        }
        m_out += '"';
    }

    void json_writer::value( const type_info& type, const void* v )
    {
        switch( type.kind )
        {
        case kind::boolean: m_out += reflect::read_bool( v ) ? "true" : "false"; break;
        case kind::signed_integer: number( reflect::read_signed( type, v ) ); break;
        case kind::unsigned_integer: number( reflect::read_unsigned( type, v ) ); break;
        case kind::floating:
            if( type.size == 4 )
            {
                number( static_cast<float>( reflect::read_floating( type, v ) ) );   // float の最短の表記
            }
            else
            {
                number( reflect::read_floating( type, v ) );
            }
            break;
        case kind::string: string( *static_cast<const std::string*>( v ) ); break;
        case kind::vector: floats( static_cast<const float*>( v ), type.components ); break;
        case kind::quaternion:
        {
            const glm::quat& q = *static_cast<const glm::quat*>( v );
            const float xyzw[] = { q.x, q.y, q.z, q.w };
            floats( xyzw, 4 );
            break;
        }
        case kind::guid: string( static_cast<const guid*>( v )->to_string() ); break;
        case kind::enumeration: enumeration( type, v ); break;
        case kind::structure: structure( type, v ); break;
        case kind::optional:
            if( type.has_value( v ) )
            {
                value( *type.element, type.value_of( v ) );
            }
            else
            {
                m_out += "null";
            }
            break;
        case kind::array: array( type, v ); break;
        case kind::variant:
        {
            const type_info& alternative = *type.alternatives[ type.variant_index( v ) ];
            begin_object();
            key( alternative.name );
            value( alternative, type.variant_value( v ) );
            end_object();
            break;
        }
        case kind::entity:
        {
            const auto it = m_ids.find( reflect::read_entity( v ) );
            if( it != m_ids.end() )
            {
                number( it->second );
            }
            else
            {
                m_out += "null";   // 指していないか、保存しないエンティティ
            }
            break;
        }
        case kind::asset:
        {
            const guid id = type.asset_id( v );
            if( id )
            {
                string( id.to_string() );
            }
            else
            {
                m_out += "null";
            }
            break;
        }
        }
    }

    void json_writer::structure( const type_info& type, const void* v )
    {
        begin_object();
        for( const reflect::field_info& f : type.fields )
        {
            key( f.name );
            value( *f.type, f.in( v ) );
        }
        end_object();
    }

    void json_writer::newline()
    {
        if( m_compact )
        {
            m_out += ' ';
            return;
        }
        m_out += '\n';
        m_out.append( static_cast<std::size_t>( m_depth ) * 2, ' ' );
    }

    void json_writer::floats( const float* values, u32 count )
    {
        m_out += "[ ";
        for( u32 i = 0; i < count; ++i )
        {
            if( i > 0 )
            {
                m_out += ", ";
            }
            number( values[ i ] );
        }
        m_out += " ]";
    }

    void json_writer::enumeration( const type_info& type, const void* v )
    {
        const i64 raw = reflect::read_enum( type, v );
        if( const reflect::enumerator* e = type.find_enumerator( raw ) )
        {
            string( e->name );
        }
        else
        {
            number( raw );   // 名前の無い値(読むとエラーになる)
        }
    }

    void json_writer::array( const type_info& type, const void* v )
    {
        const std::size_t count = type.array_size( v );
        void* items = const_cast<void*>( v );
        if( is_inline( *type.element ) )
        {
            m_out += '[';
            for( std::size_t i = 0; i < count; ++i )
            {
                m_out += i > 0 ? ", " : " ";
                value( *type.element, type.array_at( items, i ) );
            }
            m_out += count > 0 ? " ]" : "]";
            return;
        }
        begin_array();
        for( std::size_t i = 0; i < count; ++i )
        {
            next_item();
            value( *type.element, type.array_at( items, i ) );
        }
        end_array();
    }

    void json_reader::fail( std::string_view message )
    {
        if( m_error.empty() )
        {
            m_error = std::format( "{}: {}", m_path, message );
        }
    }

    bool json_reader::read( yyjson_val* v, const type_info& type, void* value )
    {
        switch( type.kind )
        {
        case kind::boolean:
            if( !yyjson_is_bool( v ) )
            {
                return mismatch( "true か false", v );
            }
            reflect::write_bool( value, yyjson_get_bool( v ) );
            return true;
        case kind::signed_integer:
        case kind::unsigned_integer: return read_integer( v, type, value );
        case kind::floating:
            if( !yyjson_is_num( v ) )
            {
                return mismatch( "数", v );
            }
            reflect::write_floating( type, value, yyjson_get_num( v ) );
            return true;
        case kind::string:
            if( !yyjson_is_str( v ) )
            {
                return mismatch( "文字列", v );
            }
            *static_cast<std::string*>( value ) = std::string( text_of( v ) );
            return true;
        case kind::vector: return read_floats( v, static_cast<float*>( value ), type.components );
        case kind::quaternion:
        {
            float xyzw[ 4 ];
            if( !read_floats( v, xyzw, 4 ) )
            {
                return false;
            }
            *static_cast<glm::quat*>( value ) = glm::quat( xyzw[ 3 ], xyzw[ 0 ], xyzw[ 1 ], xyzw[ 2 ] );
            return true;
        }
        case kind::guid:
        {
            const std::optional<guid> id = read_guid( v );
            if( !id )
            {
                return false;
            }
            *static_cast<guid*>( value ) = *id;
            return true;
        }
        case kind::enumeration: return read_enumeration( v, type, value );
        case kind::structure: return read_structure( v, type, value );
        case kind::optional:
            if( yyjson_is_null( v ) )
            {
                type.reset_value( value );
                return true;
            }
            return read( v, *type.element, type.emplace_value( value ) );
        case kind::array: return read_array( v, type, value );
        case kind::variant: return read_variant( v, type, value );
        case kind::entity: return read_entity( v, value );
        case kind::asset: return read_asset( v, type, value );
        }
        return false;
    }

    bool json_reader::read_structure( yyjson_val* v, const type_info& type, void* value )
    {
        if( !yyjson_is_obj( v ) )
        {
            return mismatch( "オブジェクト", v );
        }
        std::size_t index = 0, count = 0;
        yyjson_val* key = nullptr;
        yyjson_val* item = nullptr;
        yyjson_obj_foreach( v, index, count, key, item )
        {
            const std::string_view name = text_of( key );
            const std::size_t length = m_path.size();
            m_path += '.';
            m_path += name;
            if( const reflect::field_info* f = type.find_field( name ) )
            {
                if( !read( item, *f->type, f->in( value ) ) )
                {
                    return false;
                }
            }
            else
            {
                warn( std::format( "{} に無い項目なので飛ばしました", type.name ) );
            }
            m_path.resize( length );
        }
        return true;
    }

    std::optional<u64> json_reader::read_id( yyjson_val* v )
    {
        if( !yyjson_is_uint( v ) )
        {
            mismatch( "0 以上の整数", v );
            return std::nullopt;
        }
        return yyjson_get_uint( v );
    }

    bool json_reader::mismatch( std::string_view expected, yyjson_val* v )
    {
        fail( std::format( "{}が要ります(書いてあるのは {})", expected, yyjson_get_type_desc( v ) ) );
        return false;
    }

    bool json_reader::read_integer( yyjson_val* v, const type_info& type, void* value )
    {
        if( yyjson_is_uint( v ) && reflect::fits( type, static_cast<u64>( yyjson_get_uint( v ) ) ) )
        {
            if( type.kind == kind::signed_integer )
            {
                reflect::write_signed( type, value, static_cast<i64>( yyjson_get_uint( v ) ) );
            }
            else
            {
                reflect::write_unsigned( type, value, yyjson_get_uint( v ) );
            }
            return true;
        }
        if( yyjson_is_sint( v ) && reflect::fits( type, static_cast<i64>( yyjson_get_sint( v ) ) ) )
        {
            reflect::write_signed( type, value, yyjson_get_sint( v ) );
            return true;
        }
        if( yyjson_is_int( v ) )
        {
            fail( std::format( "{} の範囲を超えています", type.name ) );
            return false;
        }
        return mismatch( "整数", v );
    }

    bool json_reader::read_floats( yyjson_val* v, float* out, u32 count )
    {
        if( !yyjson_is_arr( v ) || yyjson_arr_size( v ) != count )
        {
            return mismatch( std::format( "{} 個の数の配列", count ), v );
        }
        std::size_t index = 0, size = 0;
        yyjson_val* item = nullptr;
        yyjson_arr_foreach( v, index, size, item )
        {
            if( !yyjson_is_num( item ) )
            {
                return mismatch( std::format( "{} 個の数の配列", count ), item );
            }
            out[ index ] = static_cast<float>( yyjson_get_num( item ) );
        }
        return true;
    }

    std::optional<guid> json_reader::read_guid( yyjson_val* v )
    {
        if( !yyjson_is_str( v ) )
        {
            mismatch( "GUID の文字列", v );
            return std::nullopt;
        }
        std::optional<guid> id = guid::parse( text_of( v ) );
        if( !id )
        {
            fail( std::format( "GUID として読めません: \"{}\"", text_of( v ) ) );
        }
        return id;
    }

    bool json_reader::read_enumeration( yyjson_val* v, const type_info& type, void* value )
    {
        if( !yyjson_is_str( v ) )
        {
            return mismatch( std::format( "{} の名前", type.name ), v );
        }
        const reflect::enumerator* e = type.find_enumerator( text_of( v ) );
        if( e == nullptr )
        {
            std::string names;
            for( const reflect::enumerator& candidate : type.enumerators )
            {
                names += names.empty() ? "" : "、";
                names += candidate.name;
            }
            fail( std::format( "{} に \"{}\" はありません({} のどれか)", type.name, text_of( v ), names ) );
            return false;
        }
        reflect::write_enum( type, value, e->value );
        return true;
    }

    bool json_reader::read_array( yyjson_val* v, const type_info& type, void* value )
    {
        if( !yyjson_is_arr( v ) )
        {
            return mismatch( "配列", v );
        }
        type.array_resize( value, yyjson_arr_size( v ) );
        std::size_t index = 0, count = 0;
        yyjson_val* item = nullptr;
        yyjson_arr_foreach( v, index, count, item )
        {
            const std::size_t length = m_path.size();
            m_path += std::format( "[{}]", index );
            if( !read( item, *type.element, type.array_at( value, index ) ) )
            {
                return false;
            }
            m_path.resize( length );
        }
        return true;
    }

    bool json_reader::read_variant( yyjson_val* v, const type_info& type, void* value )
    {
        if( !yyjson_is_obj( v ) || yyjson_obj_size( v ) != 1 )
        {
            return mismatch( "{ \"選択肢の型の名前\": 中身 } の形のオブジェクト", v );
        }
        yyjson_obj_iter it = yyjson_obj_iter_with( v );
        yyjson_val* key = yyjson_obj_iter_next( &it );
        const std::string_view name = text_of( key );
        const std::size_t index = type.find_alternative( name );
        if( index == type.alternatives.size() )
        {
            std::string names;
            for( const type_info* alternative : type.alternatives )
            {
                names += names.empty() ? "" : "、";
                names += alternative->name;
            }
            fail( std::format( "\"{}\" は選べません({} のどれか)", name, names ) );
            return false;
        }
        const std::size_t length = m_path.size();
        m_path += '.';
        m_path += name;
        const bool ok = read( yyjson_obj_iter_get_val( key ), *type.alternatives[ index ], type.variant_emplace( value, index ) );
        if( ok )
        {
            m_path.resize( length );
        }
        return ok;
    }

    bool json_reader::read_entity( yyjson_val* v, void* value )
    {
        if( yyjson_is_null( v ) )
        {
            reflect::write_entity( value, m_null_entity );
            return true;
        }
        const std::optional<u64> id = read_id( v );
        if( !id )
        {
            return false;
        }
        const auto it = m_entities.find( *id );
        if( it == m_entities.end() )
        {
            fail( std::format( "id {} のエンティティはありません", *id ) );
            return false;
        }
        reflect::write_entity( value, static_cast<u32>( it->second ) );
        return true;
    }

    bool json_reader::read_asset( yyjson_val* v, const type_info& type, void* value )
    {
        if( yyjson_is_null( v ) )
        {
            type.asset_reset( value );
            return true;
        }
        const std::optional<guid> id = read_guid( v );
        if( !id )
        {
            return false;
        }
        if( !type.asset_load )
        {
            warn( "このアセットの型を読む関数が登録されていないので、空のままにしました(type_registry::asset_loader())" );
            return true;
        }
        type.asset_load( value, *id );
        return true;
    }

    // yyjson の値を1行の JSON の文字列にする(yyjson の書き出しは使わないので自前。文字列は json_writer と同じ書き方)
    std::string compact_text( const yyjson_val* v )
    {
        std::unordered_map<u32, u64> no_entities;
        json_writer writer( no_entities, true );
        std::string& out = writer.out();
        const auto write = [ & ]( auto& self, const yyjson_val* value ) -> void {
            yyjson_val* mutable_value = const_cast<yyjson_val*>( value );
            switch( yyjson_get_type( mutable_value ) )
            {
            case YYJSON_TYPE_NULL: out += "null"; break;
            case YYJSON_TYPE_BOOL: out += yyjson_get_bool( mutable_value ) ? "true" : "false"; break;
            case YYJSON_TYPE_NUM:
                if( yyjson_is_uint( mutable_value ) )
                {
                    writer.number( yyjson_get_uint( mutable_value ) );
                }
                else if( yyjson_is_sint( mutable_value ) )
                {
                    writer.number( yyjson_get_sint( mutable_value ) );
                }
                else
                {
                    writer.number( yyjson_get_real( mutable_value ) );
                }
                break;
            case YYJSON_TYPE_STR: writer.string( text_of( mutable_value ) ); break;
            case YYJSON_TYPE_ARR:
            {
                out += '[';
                std::size_t index = 0, count = 0;
                yyjson_val* item = nullptr;
                yyjson_arr_foreach( mutable_value, index, count, item )
                {
                    out += index > 0 ? ", " : " ";
                    self( self, item );
                }
                out += count > 0 ? " ]" : "]";
                break;
            }
            case YYJSON_TYPE_OBJ:
            {
                out += '{';
                std::size_t index = 0, count = 0;
                yyjson_val* key = nullptr;
                yyjson_val* item = nullptr;
                yyjson_obj_foreach( mutable_value, index, count, key, item )
                {
                    out += index > 0 ? ", " : " ";
                    writer.string( text_of( key ) );
                    out += ": ";
                    self( self, item );
                }
                out += count > 0 ? " }" : "}";
                break;
            }
            default: out += "null"; break;
            }
        };
        write( write, v );
        return std::move( out );
    }
}
