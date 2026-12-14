#include "render/features/sky_environment.h"

#include "ne/core/hash.h"
#include "ne/core/log.h"

#include <cstring>
#include <span>

namespace ne::render::features
{
    namespace
    {
        constexpr u32 panorama_width = 128;   // 1 画素 2.8 度(空はなめらか。太陽の円盤は入れない)
        constexpr u32 panorama_height = 64;
        constexpr float sun_direction_cos = 0.99999048f;   // 0.25 度
        constexpr float illuminance_tolerance = 1e-3f;

        bool close( const glm::vec3& a, const glm::vec3& b, float relative ) noexcept
        {
            const glm::vec3 scale = glm::max( glm::abs( a ), glm::abs( b ) );
            return glm::all( glm::lessThanEqual( glm::abs( a - b ), scale * relative ) );
        }

        template <class T>
        std::span<const std::byte> bytes_of( const T& value ) noexcept
        {
            return std::as_bytes( std::span( &value, 1 ) );
        }
    }

    sky_environment::key sky_environment::key::of( const atmosphere_lighting& lighting ) noexcept
    {
        return { .parameters = lighting.parameters,
                 .sun_direction = glm::normalize( lighting.sun_direction ),
                 .sun_illuminance = lighting.sun_illuminance };
    }

    bool sky_environment::key::same_atmosphere( const key& other ) const noexcept
    {
        return std::memcmp( &parameters, &other.parameters, sizeof( parameters ) ) == 0;
    }

    bool sky_environment::key::close_to( const key& other ) const noexcept
    {
        return same_atmosphere( other ) && glm::dot( sun_direction, other.sun_direction ) >= sun_direction_cos &&
               close( sun_illuminance, other.sun_illuminance, illuminance_tolerance );
    }

    guid sky_environment::key::id() const noexcept
    {
        fnv1a64 h;
        h.update( "ne.atmosphere.sky" ).update( bytes_of( parameters ) ).update( bytes_of( sun_direction ) ).update( bytes_of( sun_illuminance ) );
        const u64 high = h.value();
        return { high, h.update( high ).value() | 1u };   // 0 にならない
    }

    sky_environment::baked_sky sky_environment::bake( const key& sky, std::shared_ptr<const atmosphere_tables> tables )
    {
        if( !tables )
        {
            tables = std::make_shared<const atmosphere_tables>( sky.parameters );
        }
        const atmosphere_lighting lighting{ .parameters = sky.parameters, .sun_direction = sky.sun_direction, .sun_illuminance = sky.sun_illuminance };
        const environment_panorama panorama = atmosphere_sky_panorama( *tables, lighting, panorama_width, panorama_height );
        return { sky, std::move( tables ), bake_environment( panorama ) };
    }

    void sky_environment::finish( baked_sky&& baked )
    {
        m_tables = std::move( baked.tables );
        m_shown = baked.sky;   // 作れなくても、同じ空では作り直さない
        auto created = create_gpu_environment( m_device, baked.environment, baked.sky.id(), "ne.atmosphere.sky" );
        if( !created )
        {
            log_error( "ne.atmosphere: 空の環境光を作れません: {}", created.error().message );
            return;
        }
        m_environment = std::move( created.value() );
    }

    sky_environment::~sky_environment()
    {
        if( m_baking )
        {
            m_jobs->wait( m_task );
        }
    }

    std::shared_ptr<const gpu_environment> sky_environment::update( const atmosphere_lighting& lighting )
    {
        if( m_baking && m_task.done() )
        {
            m_baking = false;
            finish( std::move( *m_task.output ) );
            m_task.output.reset();
        }
        const key wanted = key::of( lighting );
        if( ( m_shown && m_shown->close_to( wanted ) ) || m_baking )
        {
            return m_environment;   // 作っている途中なら、出来てから比べ直す
        }
        std::shared_ptr<const atmosphere_tables> tables = m_shown && m_shown->same_atmosphere( wanted ) ? m_tables : nullptr;
        if( !m_jobs || !m_environment )
        {
            finish( bake( wanted, std::move( tables ) ) );
        }
        else
        {
            m_task.sky = wanted;
            m_task.tables = std::move( tables );
            m_jobs->submit( m_task );
            m_baking = true;
        }
        return m_environment;
    }
}
