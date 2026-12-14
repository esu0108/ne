#include "ne/asset/shading_models.h"

#include <algorithm>
#include <cmath>
#include <type_traits>
#include <utility>

namespace ne::asset
{
    namespace
    {
        namespace mf = material_format;

        constexpr std::pair<std::string_view, mf::shading_model> model_names[] = {
            { "default_lit", mf::shading_model::default_lit }, { "unlit", mf::shading_model::unlit },
            { "sheen", mf::shading_model::sheen },             { "clearcoat", mf::shading_model::clearcoat },
            { "subsurface", mf::shading_model::subsurface },   { "hair", mf::shading_model::hair },
        };

        // M は material か const material(値のフィールドの span の const を合わせる)
        template <class M>
        auto values_of( M& m, const model_parameter& p ) noexcept -> std::span<std::remove_reference_t<decltype( m.model_color[ 0 ] )>>
        {
            switch( p.slot )
            {
            case model_slot::color: return std::span( m.model_color, 3 );
            case model_slot::value0: return std::span( m.model_values, 1 );
            case model_slot::value1: return std::span( m.model_values + 1, 1 );
            case model_slot::texture:
            case model_slot::flag: break;
            }
            return {};
        }
    }

    std::string_view shading_model_name( material_format::shading_model model ) noexcept
    {
        for( const auto& [ name, m ] : model_names )
        {
            if( m == model )
            {
                return name;
            }
        }
        return "default_lit";
    }

    std::optional<material_format::shading_model> parse_shading_model( std::string_view name ) noexcept
    {
        for( const auto& [ n, model ] : model_names )
        {
            if( n == name )
            {
                return model;
            }
        }
        return std::nullopt;
    }

    void set_shading_model( material_format::material& m, material_format::shading_model model ) noexcept
    {
        m.model = model;
        m.model_flags = 0;
        m.model_texture = {};
        std::ranges::fill( m.model_color, 0.0f );
        std::ranges::fill( m.model_values, 0.0f );
        for( const model_parameter& p : shading_model_parameters( model ) )
        {
            switch( p.slot )
            {
            case model_slot::color:
                for( int i = 0; i < 3; ++i )
                {
                    const float base = std::max( m.base_color[ i ], 0.0f );
                    m.model_color[ i ] = p.color == color_default::sqrt_base_color ? std::sqrt( base ) : base;
                }
                break;
            case model_slot::value0:
            case model_slot::value1: parameter_values( m, p )[ 0 ] = p.default_value; break;
            case model_slot::texture:
            case model_slot::flag: break;
            }
        }
    }

    std::span<float> parameter_values( material_format::material& m, const model_parameter& p ) noexcept { return values_of( m, p ); }

    std::span<const float> parameter_values( const material_format::material& m, const model_parameter& p ) noexcept { return values_of( m, p ); }
}
