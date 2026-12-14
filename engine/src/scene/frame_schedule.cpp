#include "ne/scene/frame_schedule.h"

#include <utility>

namespace ne::scene
{
    void frame_schedule::add( frame_stage stage, system fn )
    {
        m_systems[ static_cast<std::size_t>( stage ) ].push_back( std::move( fn ) );
    }

    void frame_schedule::run( frame_stage stage, const frame_info& frame ) const
    {
        for( const system& fn : m_systems[ static_cast<std::size_t>( stage ) ] )
        {
            fn( frame );
        }
    }

    void frame_schedule::clear() noexcept
    {
        for( std::vector<system>& systems : m_systems )
        {
            systems.clear();
        }
    }
}
