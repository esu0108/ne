#include "ne/render/parameter.h"

#include "ne/core/overloaded.h"

#include <charconv>
#include <cmath>
#include <format>
#include <optional>

namespace ne::render
{
    namespace
    {
        template <class T>
        std::optional<T> parse_number( std::string_view text ) noexcept
        {
            T value{};
            const auto [ end, error ] = std::from_chars( text.data(), text.data() + text.size(), value );
            if( error != std::errc() || end != text.data() + text.size() )
            {
                return std::nullopt;
            }
            return value;
        }
    }

    parameter_type parameter::type() const noexcept
    {
        return std::visit( overloaded{
                               []( bool* ) { return parameter_type::boolean; },
                               []( i32* ) { return parameter_type::integer; },
                               []( u32* ) { return parameter_type::integer; },
                               []( float* ) { return parameter_type::real; },
                               []( const choice_value& ) { return parameter_type::choice; },
                               []( glm::vec3* ) { return parameter_type::color; },
                           },
                           m_value );
    }

    double parameter::value() const noexcept
    {
        return std::visit( overloaded{
                               []( bool* v ) { return *v ? 1.0 : 0.0; },
                               []( i32* v ) { return static_cast<double>( *v ); },
                               []( u32* v ) { return static_cast<double>( *v ); },
                               []( float* v ) { return static_cast<double>( *v ); },
                               []( const choice_value& c ) { return static_cast<double>( c.get( c.value ) ); },
                               []( glm::vec3* ) { return 0.0; },
                           },
                           m_value );
    }

    result<void> parameter::set_value( double number )
    {
        if( type() == parameter_type::color )
        {
            return make_error( std::format( "パラメータ {} は色です(r,g,b で指定してください)", m_name ) );
        }
        if( !( number >= m_min && number <= m_max ) )
        {
            return make_error( std::format( "パラメータ {} の値 {} は範囲 {}〜{} の外です", m_name, number, m_min, m_max ) );
        }
        if( type() != parameter_type::real && number != std::floor( number ) )
        {
            return make_error( std::format( "パラメータ {} は整数です({})", m_name, number ) );
        }
        std::visit( overloaded{
                        [ & ]( bool* v ) { *v = number != 0.0; },
                        [ & ]( i32* v ) { *v = static_cast<i32>( number ); },
                        [ & ]( u32* v ) { *v = static_cast<u32>( number ); },
                        [ & ]( float* v ) { *v = static_cast<float>( number ); },
                        [ & ]( const choice_value& c ) { c.set( c.value, static_cast<u32>( number ) ); },
                        []( glm::vec3* ) {},
                    },
                    m_value );
        return {};
    }

    std::string parameter::to_text() const
    {
        return std::visit( overloaded{
                               []( bool* v ) { return std::string( *v ? "true" : "false" ); },
                               []( i32* v ) { return std::format( "{}", *v ); },
                               []( u32* v ) { return std::format( "{}", *v ); },
                               []( float* v ) { return std::format( "{}", *v ); },
                               [ this ]( const choice_value& c ) { return std::string( m_choices[ c.get( c.value ) ] ); },
                               []( glm::vec3* v ) { return std::format( "{},{},{}", v->x, v->y, v->z ); },
                           },
                           m_value );
    }

    std::optional<glm::vec3> parameter::color() const noexcept
    {
        glm::vec3* const* rgb = std::get_if<glm::vec3*>( &m_value );
        return rgb != nullptr ? std::optional<glm::vec3>( **rgb ) : std::nullopt;
    }

    result<void> parameter::set_color( const glm::vec3& rgb )
    {
        glm::vec3* const* target = std::get_if<glm::vec3*>( &m_value );
        if( target == nullptr )
        {
            return make_error( std::format( "パラメータ {} は色ではありません", m_name ) );
        }
        for( int i = 0; i < 3; ++i )
        {
            if( !( rgb[ i ] >= m_min && rgb[ i ] <= m_max ) )
            {
                return make_error( std::format( "パラメータ {} の成分 {} は範囲 {}〜{} の外です", m_name, rgb[ i ], m_min, m_max ) );
            }
        }
        **target = rgb;
        return {};
    }

    result<void> parameter::set_text( std::string_view text )
    {
        std::optional<double> number;
        switch( type() )
        {
        case parameter_type::boolean:
            if( text == "true" || text == "false" )
            {
                number = text == "true" ? 1.0 : 0.0;
            }
            break;
        case parameter_type::integer:
            if( const std::optional<i64> integer = parse_number<i64>( text ) )
            {
                number = static_cast<double>( *integer );
            }
            break;
        case parameter_type::real:
            number = parse_number<double>( text );
            break;
        case parameter_type::color:
            return set_text_color( text );
        case parameter_type::choice:
            for( std::size_t i = 0; i < m_choices.size(); ++i )
            {
                if( m_choices[ i ] == text )
                {
                    number = static_cast<double>( i );
                }
            }
            break;
        }
        if( !number )
        {
            return make_error( std::format( "パラメータ {} に {} は使えません", m_name, text ) );
        }
        return set_value( *number );
    }

    // "r,g,b"(空白なし)
    result<void> parameter::set_text_color( std::string_view text )
    {
        glm::vec3 rgb( 0.0f );
        for( int i = 0; i < 3; ++i )
        {
            const std::size_t comma = text.find( ',' );
            const bool last = i == 2;
            if( last != ( comma == std::string_view::npos ) )
            {
                return make_error( std::format( "パラメータ {} は r,g,b で指定してください", m_name ) );
            }
            const std::optional<float> component = parse_number<float>( text.substr( 0, comma ) );
            if( !component )
            {
                return make_error( std::format( "パラメータ {} は r,g,b で指定してください", m_name ) );
            }
            rgb[ i ] = *component;
            text = last ? std::string_view() : text.substr( comma + 1 );
        }
        return set_color( rgb );
    }

    void parameter_list::add( std::string_view name, bool& value )
    {
        m_items.push_back( parameter( name, &value, 0.0, 1.0 ) );
    }

    void parameter_list::add( std::string_view name, i32& value, i32 min, i32 max )
    {
        m_items.push_back( parameter( name, &value, min, max ) );
    }

    void parameter_list::add( std::string_view name, u32& value, u32 min, u32 max )
    {
        m_items.push_back( parameter( name, &value, min, max ) );
    }

    void parameter_list::add( std::string_view name, float& value, float min, float max )
    {
        m_items.push_back( parameter( name, &value, min, max ) );
    }

    void parameter_list::add( std::string_view name, glm::vec3& value, float min, float max )
    {
        m_items.push_back( parameter( name, &value, min, max ) );
    }

    parameter* parameter_list::find( std::string_view name ) noexcept
    {
        for( parameter& item : m_items )
        {
            if( item.name() == name )
            {
                return &item;
            }
        }
        return nullptr;
    }
}
