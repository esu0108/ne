#include "ne/core/reflect.h"

#include <limits>

namespace ne::reflect
{
    // --- type_info ---

    const field_info* type_info::find_field( std::string_view field_name ) const noexcept
    {
        for( const field_info& f : fields )
        {
            if( f.name == field_name )
            {
                return &f;
            }
        }
        return nullptr;
    }

    const enumerator* type_info::find_enumerator( std::string_view enumerator_name ) const noexcept
    {
        for( const enumerator& e : enumerators )
        {
            if( e.name == enumerator_name )
            {
                return &e;
            }
        }
        return nullptr;
    }

    const enumerator* type_info::find_enumerator( i64 value ) const noexcept
    {
        for( const enumerator& e : enumerators )
        {
            if( e.value == value )
            {
                return &e;
            }
        }
        return nullptr;
    }

    std::size_t type_info::find_alternative( std::string_view alternative_name ) const noexcept
    {
        for( std::size_t i = 0; i < alternatives.size(); ++i )
        {
            if( alternatives[ i ]->name == alternative_name )
            {
                return i;
            }
        }
        return alternatives.size();
    }

    // --- 数の読み書き ---

    namespace
    {
        template <class T>
        T load( const void* value ) noexcept
        {
            T v;
            std::memcpy( &v, value, sizeof( T ) );
            return v;
        }

        template <class T>
        void store( void* value, T v ) noexcept
        {
            std::memcpy( value, &v, sizeof( T ) );
        }
    }

    bool read_bool( const void* value ) noexcept { return load<bool>( value ); }
    void write_bool( void* value, bool b ) noexcept { store( value, b ); }

    i64 read_signed( const type_info& type, const void* value ) noexcept
    {
        switch( type.size )
        {
        case 1: return load<i8>( value );
        case 2: return load<i16>( value );
        case 4: return load<i32>( value );
        default: return load<i64>( value );
        }
    }

    void write_signed( const type_info& type, void* value, i64 v ) noexcept
    {
        switch( type.size )
        {
        case 1: store( value, static_cast<i8>( v ) ); break;
        case 2: store( value, static_cast<i16>( v ) ); break;
        case 4: store( value, static_cast<i32>( v ) ); break;
        default: store( value, v ); break;
        }
    }

    u64 read_unsigned( const type_info& type, const void* value ) noexcept
    {
        switch( type.size )
        {
        case 1: return load<u8>( value );
        case 2: return load<u16>( value );
        case 4: return load<u32>( value );
        default: return load<u64>( value );
        }
    }

    void write_unsigned( const type_info& type, void* value, u64 v ) noexcept
    {
        switch( type.size )
        {
        case 1: store( value, static_cast<u8>( v ) ); break;
        case 2: store( value, static_cast<u16>( v ) ); break;
        case 4: store( value, static_cast<u32>( v ) ); break;
        default: store( value, v ); break;
        }
    }

    double read_floating( const type_info& type, const void* value ) noexcept
    {
        return type.size == 4 ? static_cast<double>( load<float>( value ) ) : load<double>( value );
    }

    void write_floating( const type_info& type, void* value, double v ) noexcept
    {
        if( type.size == 4 )
        {
            store( value, static_cast<float>( v ) );
        }
        else
        {
            store( value, v );
        }
    }

    bool fits( const type_info& type, i64 v ) noexcept
    {
        if( type.kind == kind::unsigned_integer )
        {
            return v >= 0 && fits( type, static_cast<u64>( v ) );
        }
        if( type.size >= 8 )
        {
            return true;
        }
        const i64 limit = i64( 1 ) << ( type.size * 8 - 1 );
        return v >= -limit && v < limit;
    }

    bool fits( const type_info& type, u64 v ) noexcept
    {
        if( type.kind == kind::signed_integer )
        {
            return v <= static_cast<u64>( std::numeric_limits<i64>::max() ) && fits( type, static_cast<i64>( v ) );
        }
        return type.size >= 8 || v < ( u64( 1 ) << ( type.size * 8 ) );
    }

    i64 read_enum( const type_info& type, const void* value ) noexcept
    {
        return type.signed_values ? read_signed( type, value ) : static_cast<i64>( read_unsigned( type, value ) );
    }

    void write_enum( const type_info& type, void* value, i64 v ) noexcept
    {
        if( type.signed_values )
        {
            write_signed( type, value, v );
        }
        else
        {
            write_unsigned( type, value, static_cast<u64>( v ) );
        }
    }

    u32 read_entity( const void* value ) noexcept { return load<u32>( value ); }
    void write_entity( void* value, u32 v ) noexcept { store( value, v ); }

    // --- type_registry ---

    type_registry::type_registry() = default;
    type_registry::~type_registry() = default;

    const type_info* type_registry::find( std::string_view name ) const noexcept
    {
        const auto it = m_by_name.find( name );
        return it != m_by_name.end() ? it->second : nullptr;
    }

    const type_info* type_registry::find_key( const void* key ) const noexcept
    {
        const auto it = m_by_key.find( key );
        return it != m_by_key.end() ? it->second : nullptr;
    }

    type_info* type_registry::find_key( const void* key ) noexcept
    {
        const auto it = m_by_key.find( key );
        return it != m_by_key.end() ? it->second : nullptr;
    }

    type_info& type_registry::add( const void* key, std::string name, kind k, std::size_t size )
    {
        NE_ASSERT( !m_by_key.contains( key ) );   // 同じ型を2回登録した
        auto info = std::make_unique<type_info>();
        info->name = std::move( name );
        info->kind = k;
        info->size = static_cast<u32>( size );
        type_info& out = *info;
        m_types.push_back( std::move( info ) );
        m_by_key.emplace( key, &out );
        m_by_name.try_emplace( out.name, &out );   // 作った名前(asset など)は最初のものだけ
        return out;
    }
}
