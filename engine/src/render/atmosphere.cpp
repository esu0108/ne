#include "ne/render/atmosphere.h"

#include "ne/interop/sampling.h"
#include "ne/render/environment_bake.h"
#include "ne/render/render_feature.h"

#include <algorithm>

namespace ne::render
{
    namespace
    {
        namespace sky = shader::atmosphere;

        // 表の双線形(端の画素で止める。GPU の g_linear_clamp と同じ)
        glm::vec3 sample_table( const std::vector<glm::vec3>& table, u32 width, u32 height, const glm::vec2& uv ) noexcept
        {
            const glm::vec2 p = uv * glm::vec2( static_cast<float>( width ), static_cast<float>( height ) ) - 0.5f;
            const glm::vec2 base = glm::floor( p );
            const glm::vec2 f = p - base;
            const int x0 = std::clamp( static_cast<int>( base.x ), 0, static_cast<int>( width ) - 1 );
            const int x1 = std::clamp( static_cast<int>( base.x ) + 1, 0, static_cast<int>( width ) - 1 );
            const int y0 = std::clamp( static_cast<int>( base.y ), 0, static_cast<int>( height ) - 1 );
            const int y1 = std::clamp( static_cast<int>( base.y ) + 1, 0, static_cast<int>( height ) - 1 );
            const auto at = [ & ]( int x, int y ) { return table[ static_cast<std::size_t>( y ) * width + static_cast<std::size_t>( x ) ]; };
            return glm::mix( glm::mix( at( x0, y0 ), at( x1, y0 ), f.x ), glm::mix( at( x0, y1 ), at( x1, y1 ), f.x ), f.y );
        }

        // 共有の式に渡す引き方(表を指すだけ。値で渡す)。GPU の ne_atmosphere_transmittance_lut / ne_atmosphere_luts と同じ組

        // 透過率の表だけ(多重散乱は 0。多重散乱の表を作るとき)
        struct transmittance_lookups
        {
            const atmosphere_tables* tables = nullptr;

            glm::vec3 transmittance( const sky::parameters&, float r, float mu ) const { return tables->transmittance( r, mu ); }
            glm::vec3 multiple_scattering( const sky::parameters&, float, float ) const { return glm::vec3( 0.0f ); }
        };

        // 透過率と多重散乱の表
        struct table_lookups
        {
            const atmosphere_tables* tables = nullptr;

            glm::vec3 transmittance( const sky::parameters&, float r, float mu ) const { return tables->transmittance( r, mu ); }
            glm::vec3 multiple_scattering( const sky::parameters&, float r, float sun_zenith_cos ) const
            {
                return tables->multiple_scattering( r, sun_zenith_cos );
            }
        };

        glm::vec2 texel_uv( u32 x, u32 y, u32 width, u32 height ) noexcept
        {
            return { ( static_cast<float>( x ) + 0.5f ) / static_cast<float>( width ), ( static_cast<float>( y ) + 0.5f ) / static_cast<float>( height ) };
        }
    }

    atmosphere_tables::atmosphere_tables( const shader::atmosphere::parameters& values ) : m_parameters( values )
    {
        m_transmittance.resize( std::size_t{ sky::transmittance_width } * sky::transmittance_height );
        for( u32 y = 0; y < sky::transmittance_height; ++y )
        {
            for( u32 x = 0; x < sky::transmittance_width; ++x )
            {
                const glm::vec2 r_mu = sky::transmittance_r_mu( m_parameters, texel_uv( x, y, sky::transmittance_width, sky::transmittance_height ) );
                m_transmittance[ std::size_t{ y } * sky::transmittance_width + x ] = sky::march_transmittance( m_parameters, r_mu.x, r_mu.y );
            }
        }
        constexpr u32 n = sky::multiple_scattering_size;
        m_multiple_scattering.resize( std::size_t{ n } * n );
        const transmittance_lookups transmittance_only{ .tables = this };
        for( u32 y = 0; y < n; ++y )
        {
            for( u32 x = 0; x < n; ++x )
            {
                m_multiple_scattering[ std::size_t{ y } * n + x ] = sky::multiple_scattering_at( m_parameters, transmittance_only, texel_uv( x, y, n, n ) );
            }
        }
    }

    glm::vec3 atmosphere_tables::transmittance( float r, float mu ) const noexcept
    {
        return sample_table( m_transmittance, sky::transmittance_width, sky::transmittance_height, sky::transmittance_uv( m_parameters, r, mu ) );
    }

    glm::vec3 atmosphere_tables::multiple_scattering( float r, float sun_zenith_cos ) const noexcept
    {
        return sample_table( m_multiple_scattering, sky::multiple_scattering_size, sky::multiple_scattering_size,
                             sky::multiple_scattering_uv( m_parameters, r, sun_zenith_cos ) );
    }

    environment_panorama atmosphere_sky_panorama( const atmosphere_tables& tables, const atmosphere_lighting& lighting, u32 width, u32 height )
    {
        const sky::parameters& a = tables.parameters();
        const glm::vec3 origin( 0.0f, a.bottom_radius + sky::ground_offset, 0.0f );   // 地面のすぐ上(軸はワールドと同じ)
        const glm::vec3 sun = glm::normalize( lighting.sun_direction );
        const table_lookups lookups{ .tables = &tables };
        environment_panorama panorama{ width, height, {} };
        panorama.radiance.resize( std::size_t{ width } * height );
        for( u32 y = 0; y < height; ++y )
        {
            for( u32 x = 0; x < width; ++x )
            {
                const glm::vec3 direction = shader::sampling::panorama_direction( texel_uv( x, y, width, height ) );
                panorama.radiance[ std::size_t{ y } * width + x ] =
                    sky::environment_luminance( a, lookups, origin, direction, sun ) * lighting.sun_illuminance;
            }
        }
        return panorama;
    }

    glm::vec3 atmosphere_position( const atmosphere_lighting& lighting, const glm::vec3& world_position ) noexcept
    {
        const glm::vec3 above_ground = world_position - glm::vec3( 0.0f, lighting.ground_height, 0.0f );
        return above_ground * 0.001f + glm::vec3( 0.0f, lighting.parameters.bottom_radius, 0.0f );
    }

    glm::vec3 atmosphere_sun_transmittance( const shader::atmosphere::parameters& parameters, const glm::vec3& position,
                                            const glm::vec3& sun ) noexcept
    {
        const float r = glm::clamp( glm::length( position ), parameters.bottom_radius + sky::ground_offset, parameters.top_radius );
        const glm::vec3 up = glm::normalize( position );
        const glm::vec3 inside = up * r;   // 地面の下・大気の外は、その上下の端の値
        return sky::march_transmittance( parameters, r, glm::dot( up, sun ) ) * sky::planet_shadow( parameters, inside, sun );
    }

    shader::atmosphere::parameters to_gpu( const atmosphere_settings& a ) noexcept
    {
        const auto density_scale = []( float scale_height ) { return scale_height > 0.0f ? -1.0f / scale_height : -1e6f; };
        return {
            .rayleigh_scattering = a.rayleigh_scattering,
            .bottom_radius = a.planet_radius,
            .mie_scattering = a.mie_scattering,
            .top_radius = a.planet_radius + std::max( a.atmosphere_height, 0.01f ),
            .mie_extinction = a.mie_scattering + a.mie_absorption,
            .rayleigh_density_scale = density_scale( a.rayleigh_scale_height ),
            .absorption_extinction = a.ozone_absorption,
            .mie_density_scale = density_scale( a.mie_scale_height ),
            .ground_albedo = a.ground_albedo,
            .mie_phase_g = glm::clamp( a.mie_anisotropy, -0.999f, 0.999f ),
            .absorption_center = a.ozone_center,
            .absorption_half_width = std::max( a.ozone_width * 0.5f, 1e-3f ),
            .multiple_scattering_factor = a.multiple_scattering,
            .padding = 0.0f,
        };
    }

    void apply_atmosphere( const atmosphere_settings& settings, render_view& view )
    {
        atmosphere_lighting lighting{ .parameters = to_gpu( settings ),
                                        .ground_height = settings.ground_height,
                                        .sun_direction = glm::normalize( -view.light.direction ),
                                        .sun_illuminance = view.light.illuminance,
                                        .sun_angular_radius = settings.sun_angular_radius };
        if( settings.tint_sun )
        {
            view.light.illuminance *= atmosphere_sun_transmittance( lighting.parameters, atmosphere_position( lighting, view.camera.position ),
                                                                    lighting.sun_direction );
        }
        view.parameters.set( lighting );
    }
}
