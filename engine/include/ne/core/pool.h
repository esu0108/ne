#pragma once

// 世代付きハンドルで要素を管理するプール(pool<Tag, T>)。

#include "ne/core/assert.h"
#include "ne/core/handle.h"

#include <optional>
#include <utility>
#include <vector>

namespace ne
{
    // 世代付きハンドルで要素を管理するプール。スレッドセーフではない
    //
    // - destroy() したスロットは世代を進めて再利用する
    // - 世代が handle::max_generation に達したスロットは退役させ、二度と使わない
    template <class Tag, class T>
    class pool
    {
    public:
        using handle_type = handle<Tag>;
        static constexpr u32 capacity = handle_type::index_mask + 1;

        template <class... Args>
        handle_type create( Args&&... args )
        {
            u32 index = npos;
            if( m_free_head != npos )
            {
                index = m_free_head;
                m_free_head = m_slots[ index ].next_free;
            }
            else
            {
                if( m_slots.size() >= capacity )
                {
                    return {};
                }
                index = static_cast<u32>( m_slots.size() );
                m_slots.emplace_back();
            }

            slot& s = m_slots[ index ];
            s.value.emplace( std::forward<Args>( args )... );
            s.next_free = npos;
            ++m_count;
            return handle_type( index, s.generation );
        }

        void destroy( handle_type h )
        {
            if( !contains( h ) )
            {
                NE_ASSERT_FAIL( "invalid handle" );
                return;
            }

            const u32 index = h.index();
            slot& s = m_slots[ index ];
            s.value.reset();
            --m_count;

            if( s.generation >= handle_type::max_generation )
            {
                s.retired = true;   // 世代を使い切ったので再利用しない
                return;
            }

            ++s.generation;
            s.next_free = m_free_head;
            m_free_head = index;
        }

        bool contains( handle_type h ) const noexcept
        {
            if( !h.valid() || h.index() >= m_slots.size() )
            {
                return false;
            }
            const slot& s = m_slots[ h.index() ];
            return s.value.has_value() && s.generation == h.generation();
        }

        T* get( handle_type h ) noexcept { return contains( h ) ? &*m_slots[ h.index() ].value : nullptr; }
        const T* get( handle_type h ) const noexcept { return contains( h ) ? &*m_slots[ h.index() ].value : nullptr; }

        u32 size() const noexcept { return m_count; }
        bool empty() const noexcept { return m_count == 0; }

        // 生きている要素をすべて走査する。f( handle_type, T& )
        template <class F>
        void for_each( F&& f )
        {
            for( u32 i = 0; i < m_slots.size(); ++i )
            {
                slot& s = m_slots[ i ];
                if( s.value.has_value() )
                {
                    f( handle_type( i, s.generation ), *s.value );
                }
            }
        }

        // すべて destroy() する(世代を進めるので、前のハンドルは無効のまま。退役したスロットは使わない)
        void clear()
        {
            m_free_head = npos;
            for( u32 i = static_cast<u32>( m_slots.size() ); i-- > 0; )   // 番号の小さい順に再利用する
            {
                slot& s = m_slots[ i ];
                if( s.value.has_value() )
                {
                    s.value.reset();
                    if( s.generation >= handle_type::max_generation )
                    {
                        s.retired = true;
                        continue;
                    }
                    ++s.generation;
                }
                if( !s.retired )
                {
                    s.next_free = m_free_head;
                    m_free_head = i;
                }
            }
            m_count = 0;
        }

    private:
        static constexpr u32 npos = 0xFFFFFFFFu;

        struct slot
        {
            std::optional<T> value;
            u32 generation = 0;
            u32 next_free = npos;
            bool retired = false;   // 世代を使い切った(空き一覧に入れない。clear() が見る)
        };

        std::vector<slot> m_slots;
        u32 m_free_head = npos;
        u32 m_count = 0;
    };
}
