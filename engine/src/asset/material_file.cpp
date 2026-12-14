#include "ne/asset/material_file.h"

#include "ne/core/ascii.h"
#include "ne/core/key_value.h"

#include <algorithm>
#include <charconv>
#include <format>
#include <optional>
#include <span>
#include <system_error>
#include <utility>
#include <vector>

namespace ne::asset
{
    namespace
    {
        namespace mf = material_format;

        // 空白で区切った数を out の数だけ読む(多くても少なくても失敗)
        bool read_floats( std::string_view text, std::span<float> out ) noexcept
        {
            for( float& value : out )
            {
                text = ascii::trim( text );
                const auto [ end, ec ] = std::from_chars( text.data(), text.data() + text.size(), value );
                if( ec != std::errc() )
                {
                    return false;
                }
                text.remove_prefix( static_cast<std::size_t>( end - text.data() ) );
            }
            return ascii::trim( text ).empty();
        }

        std::string floats_text( std::span<const float> values )
        {
            std::string text;
            for( const float v : values )
            {
                text += text.empty() ? std::format( "{}", v ) : std::format( " {}", v );
            }
            return text;
        }

        // テクスチャのキーと、マテリアルの中の場所
        struct texture_key
        {
            std::string_view name;
            guid mf::material::*member;
        };
        constexpr texture_key texture_keys[] = {
            { "base_color_texture", &mf::material::base_color_texture },
            { "normal_texture", &mf::material::normal_texture },
            { "orm_texture", &mf::material::orm_texture },
            { "emissive_texture", &mf::material::emissive_texture },
        };

        // 数のキー(1 つの float)
        struct float_key
        {
            std::string_view name;
            float mf::material::*member;
        };
        constexpr float_key float_keys[] = {
            { "metallic", &mf::material::metallic },
            { "roughness", &mf::material::roughness },
            { "normal_scale", &mf::material::normal_scale },
            { "occlusion_strength", &mf::material::occlusion_strength },
            { "alpha_cutoff", &mf::material::alpha_cutoff },
        };

        constexpr std::pair<std::string_view, mf::alpha_mode> alpha_names[] = {
            { "opaque", mf::alpha_mode::opaque },
            { "mask", mf::alpha_mode::mask },
            { "blend", mf::alpha_mode::blend },
        };

        // モデルのキー(どのモデルのものか)
        struct model_key
        {
            mf::shading_model model;
            const model_parameter* parameter;
        };
        std::optional<model_key> find_model_key( std::string_view key ) noexcept
        {
            for( const mf::shading_model model : all_shading_models )
            {
                for( const model_parameter& p : shading_model_parameters( model ) )
                {
                    if( p.key == key )
                    {
                        return model_key{ model, &p };
                    }
                }
            }
            return std::nullopt;
        }

        std::optional<std::string> apply_model( mf::material& m, const model_key& k, std::string_view value )
        {
            if( k.model != m.model )
            {
                return std::format( "shading_model が {} のときだけのキーです", shading_model_name( k.model ) );
            }
            const model_parameter& p = *k.parameter;
            switch( p.slot )
            {
            case model_slot::color:
                return read_floats( value, parameter_values( m, p ) ) ? std::nullopt : std::optional<std::string>( "数が 3 つ要ります" );
            case model_slot::value0:
            case model_slot::value1:
                return read_floats( value, parameter_values( m, p ) ) ? std::nullopt : std::optional<std::string>( "数ではありません" );
            case model_slot::texture:
            {
                const std::optional<guid> id = guid::parse( value );
                if( !id )
                {
                    return "GUID ではありません";
                }
                m.model_texture = *id;
                return std::nullopt;
            }
            case model_slot::flag:
                if( value != "true" && value != "false" )
                {
                    return "true か false です";
                }
                m.model_flags = value == "true" ? ( m.model_flags | p.flag ) : ( m.model_flags & ~p.flag );
                return std::nullopt;
            }
            return "知らないキーです";
        }

        // 1 行のキーと値をマテリアルに入れる(モデルのキーは除く)。読めなければ理由
        std::optional<std::string> apply( mf::material& m, std::string_view key, std::string_view value )
        {
            if( key == "shading_model" )
            {
                const std::optional<mf::shading_model> model = parse_shading_model( value );
                if( !model )
                {
                    return "default_lit・unlit・sheen・clearcoat・subsurface・hair のどれかです";
                }
                m.model = *model;
                return std::nullopt;
            }
            if( key == "base_color" )
            {
                return read_floats( value, m.base_color ) ? std::nullopt : std::optional<std::string>( "数が 4 つ要ります" );
            }
            if( key == "emissive" )
            {
                return read_floats( value, m.emissive ) ? std::nullopt : std::optional<std::string>( "数が 3 つ要ります" );
            }
            for( const float_key& f : float_keys )
            {
                if( key == f.name )
                {
                    return read_floats( value, std::span( &( m.*f.member ), 1 ) ) ? std::nullopt : std::optional<std::string>( "数ではありません" );
                }
            }
            for( const texture_key& t : texture_keys )
            {
                if( key == t.name )
                {
                    const std::optional<guid> id = guid::parse( value );
                    if( !id )
                    {
                        return "GUID ではありません";
                    }
                    m.*t.member = *id;
                    return std::nullopt;
                }
            }
            if( key == "alpha" )
            {
                for( const auto& [ name, mode ] : alpha_names )
                {
                    if( value == name )
                    {
                        m.alpha = mode;
                        return std::nullopt;
                    }
                }
                return "opaque・mask・blend のどれかです";
            }
            if( key == "double_sided" )
            {
                if( value != "true" && value != "false" )
                {
                    return "true か false です";
                }
                m.flags = value == "true" ? ( m.flags | mf::material_flag_double_sided ) : ( m.flags & ~mf::material_flag_double_sided );
                return std::nullopt;
            }
            return "知らないキーです";
        }
    }

    material_format::material default_material() noexcept
    {
        mf::material m{};
        m.base_color[ 0 ] = m.base_color[ 1 ] = m.base_color[ 2 ] = m.base_color[ 3 ] = 1.0f;
        m.metallic = 0.0f;
        m.roughness = 0.5f;
        m.alpha_cutoff = 0.5f;
        m.alpha = mf::alpha_mode::opaque;
        m.normal_scale = 1.0f;
        m.occlusion_strength = 1.0f;
        return m;
    }

    // モデルのキーは、ほかのキー(base_color と shading_model)を読んでからモデルの既定に重ねる
    result<material_format::material> parse_material( std::string_view text )
    {
        struct line_entry
        {
            u32 number;
            std::string_view key;
            std::string_view value;
        };
        std::vector<line_entry> lines;
        for( const key_value::line& l : key_value::lines( text ) )
        {
            if( !l.has_equal )
            {
                return make_error( std::format( "{} 行目に '=' がありません", l.number ) );
            }
            lines.push_back( { l.number, l.key, l.value } );
        }
        mf::material m = default_material();
        for( const line_entry& l : lines )
        {
            if( !find_model_key( l.key ) )
            {
                if( const std::optional<std::string> problem = apply( m, l.key, l.value ) )
                {
                    return make_error( std::format( "{} 行目の {}: {}", l.number, l.key, *problem ) );
                }
            }
        }
        set_shading_model( m, m.model );
        for( const line_entry& l : lines )
        {
            if( const std::optional<model_key> k = find_model_key( l.key ) )
            {
                if( const std::optional<std::string> problem = apply_model( m, *k, l.value ) )
                {
                    return make_error( std::format( "{} 行目の {}: {}", l.number, l.key, *problem ) );
                }
            }
        }
        return m;
    }

    std::string serialize_material( const material_format::material& m )
    {
        std::string text = "# ne material\n";
        text += std::format( "base_color = {}\n", floats_text( m.base_color ) );
        if( m.base_color_texture.valid() )
        {
            text += std::format( "base_color_texture = {}\n", m.base_color_texture.to_string() );
        }
        text += std::format( "metallic = {}\nroughness = {}\n", m.metallic, m.roughness );
        for( const texture_key& t : std::span( texture_keys ).subspan( 1 ) )
        {
            if( ( m.*t.member ).valid() )
            {
                text += std::format( "{} = {}\n", t.name, ( m.*t.member ).to_string() );
            }
        }
        text += std::format( "emissive = {}\n", floats_text( m.emissive ) );
        text += std::format( "normal_scale = {}\nocclusion_strength = {}\n", m.normal_scale, m.occlusion_strength );
        std::string_view alpha = "opaque";
        for( const auto& [ name, mode ] : alpha_names )
        {
            if( m.alpha == mode )
            {
                alpha = name;
            }
        }
        text += std::format( "alpha = {}\nalpha_cutoff = {}\n", alpha, m.alpha_cutoff );
        text += std::format( "double_sided = {}\n", ( m.flags & mf::material_flag_double_sided ) != 0 );
        if( m.model == mf::shading_model::default_lit )
        {
            return text;
        }
        text += std::format( "shading_model = {}\n", shading_model_name( m.model ) );
        for( const model_parameter& p : shading_model_parameters( m.model ) )
        {
            switch( p.slot )
            {
            case model_slot::color:
            case model_slot::value0:
            case model_slot::value1: text += std::format( "{} = {}\n", p.key, floats_text( parameter_values( m, p ) ) ); break;
            case model_slot::texture:
                if( m.model_texture.valid() )
                {
                    text += std::format( "{} = {}\n", p.key, m.model_texture.to_string() );
                }
                break;
            case model_slot::flag: text += std::format( "{} = {}\n", p.key, ( m.model_flags & p.flag ) != 0 ); break;
            }
        }
        return text;
    }
}
