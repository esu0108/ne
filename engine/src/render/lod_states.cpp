#include "lod_states.h"

#include "gpu_buffers.h"

#include <algorithm>

namespace ne::render::detail
{
    void lod_states::resize( u32 instance_capacity )
    {
        m_capacity = instance_capacity;
        if( m_slots.empty() )
        {
            m_slots.emplace_back();   // 0 番は必ずある
        }
        for( slot& s : m_slots )
        {
            if( s.capacity != 0 || &s == &m_slots.front() )
            {
                (void)create( s );
            }
        }
    }

    bool lod_states::create( slot& s )
    {
        const auto usage = rhi::buffer_usage::shader_resource | rhi::buffer_usage::unordered_access;
        rhi::unique_buffer states[ 2 ];
        u64 sizes[ 2 ] = {};
        const u64 size = static_cast<u64>( m_capacity ) * sizeof( u32 );
        if( !ensure_buffer( m_device, states[ 0 ], sizes[ 0 ], size, "ne.gpu_scene.lod_states0", usage ) ||
            !ensure_buffer( m_device, states[ 1 ], sizes[ 1 ], size, "ne.gpu_scene.lod_states1", usage ) )
        {
            return false;
        }
        s.states[ 0 ] = std::move( states[ 0 ] );   // 前のバッファは、使用中のフレームが終わってから解放される
        s.states[ 1 ] = std::move( states[ 1 ] );
        s.capacity = m_capacity;
        s.clear = true;
        return true;
    }

    void lod_states::next_frame( u64 revision )
    {
        m_parity ^= 1u;   // 前のフレームに書いた LOD の段を、このフレームは読む
        constexpr u64 unused_frames = 600;
        for( std::size_t i = 1; i < m_slots.size(); ++i )
        {
            slot& s = m_slots[ i ];
            if( s.key != 0 && s.used + unused_frames < revision )
            {
                s = {};   // 空いた枠(key 0)。次に足すビューが使う
            }
        }
    }

    u32 lod_states::slot_for( u64 view_key, u64 revision )
    {
        if( m_slots.empty() )
        {
            m_slots.emplace_back();   // 0 番(ビューの番号 0)
        }
        // そのビューの枠、無ければ空いている枠(捨てたもの)、それも無ければ足す
        std::size_t index = 0;
        if( view_key != 0 )
        {
            const auto with_key = [ & ]( u64 key ) {
                for( std::size_t i = 1; i < m_slots.size(); ++i )
                {
                    if( m_slots[ i ].key == key )
                    {
                        return i;
                    }
                }
                return m_slots.size();
            };
            index = with_key( view_key );
            if( index == m_slots.size() )
            {
                index = with_key( 0 );
            }
            if( index == m_slots.size() )
            {
                m_slots.emplace_back();
            }
        }
        slot& s = m_slots[ index ];
        s.key = view_key;
        s.used = revision;
        if( m_capacity != 0 && s.capacity != m_capacity )
        {
            (void)create( s );
        }
        return static_cast<u32>( index );
    }

    u32 lod_states::count() const noexcept
    {
        return static_cast<u32>( std::ranges::count_if( m_slots, []( const slot& s ) { return s.capacity != 0; } ) );
    }

    lod_states::buffers lod_states::of( u32 index ) const noexcept
    {
        const slot* s = index < m_slots.size() && m_slots[ index ].capacity != 0 ? &m_slots[ index ]
                        : !m_slots.empty()                                         ? &m_slots.front()
                                                                                   : nullptr;
        if( s == nullptr )
        {
            return {};
        }
        return { s->states[ m_parity ].get(), s->states[ m_parity ^ 1u ].get() };
    }

    void lod_states::upload_targets( function_ref<void( rhi::buffer_handle )> visit ) const
    {
        for( const slot& s : m_slots )
        {
            if( s.clear && s.states[ 0 ] )
            {
                visit( s.states[ 0 ].get() );
                visit( s.states[ 1 ].get() );
            }
        }
    }

    void lod_states::upload( rhi::command_context& context )
    {
        for( slot& s : m_slots )   // 作ったばかりの枠は 0(1 段目)にする
        {
            if( s.clear && s.states[ 0 ] )
            {
                const std::vector<u32> zeros( s.capacity, 0u );
                context.update_buffer( s.states[ 0 ].get(), 0, as_bytes( zeros ) );
                context.update_buffer( s.states[ 1 ].get(), 0, as_bytes( zeros ) );
                s.clear = false;
            }
        }
    }
}
