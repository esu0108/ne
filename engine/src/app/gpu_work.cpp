#include "ne/app/gpu_work.h"

#include "ne/core/assert.h"
#include "ne/rhi/types.h"

#include <algorithm>
#include <utility>

namespace ne::app
{
    bool gpu_work::run( record_function record )
    {
        NE_ASSERT( std::this_thread::get_id() != m_render_thread.load() );   // 描画スレッドが自分の記録を待つと止まる
        request r{ .record = std::move( record ) };
        std::function<void()> wake;
        {
            const std::scoped_lock lock( m_mutex );
            if( m_closed )
            {
                return false;
            }
            m_requests.push_back( &r );
            wake = m_wake;
        }
        if( wake )
        {
            wake();
        }
        std::unique_lock lock( m_mutex );
        m_finished.wait( lock, [ & ] { return r.finished; } );
        return r.succeeded;
    }

    void gpu_work::open( std::function<void()> wake )
    {
        const std::scoped_lock lock( m_mutex );
        m_closed = false;
        m_wake = std::move( wake );
    }

    void gpu_work::close()
    {
        const std::scoped_lock lock( m_mutex );
        m_closed = true;
        m_wake = {};
        for( request* r : m_requests )
        {
            finish( *r, r->submitted );
        }
        m_requests.clear();
    }

    bool gpu_work::pending() const
    {
        const std::scoped_lock lock( m_mutex );
        return !m_requests.empty();
    }

    void gpu_work::process( u64 frame, function_ref<void( const record_function& )> record_one )
    {
        m_render_thread.store( std::this_thread::get_id() );
        m_recording.clear();
        {
            const std::scoped_lock lock( m_mutex );
            std::erase_if( m_requests, [ & ]( request* r ) {
                if( !r->submitted || frame < r->frame + rhi::frames_in_flight )
                {
                    return false;
                }
                finish( *r, true );
                return true;
            } );
            for( request* r : m_requests )
            {
                if( !r->submitted )
                {
                    r->submitted = true;
                    r->frame = frame;
                    m_recording.push_back( r );
                }
            }
        }
        // 記録はロックの外で(記録の間もほかのスレッドが頼める)。知らせるのはこのスレッドの後の process() か、
        // 描画スレッドが終わった後の close() なので、記録の間に r が消えることはない
        for( request* r : m_recording )
        {
            record_one( r->record );
        }
    }

    void gpu_work::finish( request& r, bool succeeded )
    {
        r.succeeded = succeeded;
        r.finished = true;
        m_finished.notify_all();
    }
}
