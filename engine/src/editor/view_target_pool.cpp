#include "view_target_pool.h"

#include "ne/core/assert.h"

#include <algorithm>
#include <utility>

namespace ne::editor
{
    view_target_pool::view_target_pool( rhi::device& device, std::string name ) : m_device( device ), m_name( std::move( name ) ) {}

    app::view_target& view_target_pool::acquire()
    {
        if( !m_free.empty() )
        {
            app::view_target& reused = *m_free.back();
            m_free.pop_back();
            return reused;
        }
        return *m_targets.emplace_back( std::make_unique<app::view_target>( m_device, m_name ) );
    }

    void view_target_pool::release( app::view_target& target )
    {
        NE_ASSERT( std::ranges::any_of( m_targets, [ & ]( const auto& t ) { return t.get() == &target; } ) );
        NE_ASSERT( std::ranges::find( m_free, &target ) == m_free.end() );
        m_free.push_back( &target );
    }

    void view_target_pool::update( const app::frame_context& frame )
    {
        for( app::view_target* target : m_free )
        {
            target->resize( glm::uvec2( 0 ), frame );   // 退けて、描き終えたフレームの後で捨てる
        }
    }
}
