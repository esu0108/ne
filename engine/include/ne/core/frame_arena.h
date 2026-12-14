#pragma once

// フレームごとのアリーナ(frame_arena): 先頭から詰めて確保し、reset() でまとめて捨てる。

#include "ne/core/assert.h"
#include "ne/core/types.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <memory>
#include <new>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace ne
{
    // フレームごとのアリーナ。確保は先頭から詰めるだけで、reset() でまとめて捨てる。
    // create<T>() で作ったオブジェクトのデストラクタは reset() のときに逆順で呼ぶ(自明なものは呼ばない)。
    // ブロックは解放せずに使い回すので、慣れてくるとフレーム中のメモリ確保は起きない。
    // スレッドセーフではない(スレッドごと、または用途ごとに持つ)。
    class frame_arena final : non_copyable
    {
    public:
        explicit frame_arena( std::size_t block_size = 64 * 1024 ) : m_block_size( block_size ) {}
        ~frame_arena() { reset(); }

        // size バイトを alignment(2 のべき乗)の境界に置いて返す。揃えるのはアドレスそのもの
        // (ブロックの先頭は普通の型の境界にしか揃わないので、オフセットではなくアドレスで揃える)。
        // 大きすぎて計算があふれる size は続けられない誤り(detail::fatal_error。例外は使わない)
        void* allocate( std::size_t size, std::size_t alignment )
        {
            NE_ASSERT( alignment != 0 && ( alignment & ( alignment - 1 ) ) == 0 );
            if( size > std::numeric_limits<std::size_t>::max() - ( alignment - 1 ) )
            {
                detail::fatal_error( "frame_arena: 確保する大きさが大きすぎます" );
            }
            for( ;; )
            {
                if( m_current < m_blocks.size() )
                {
                    block& b = m_blocks[ m_current ];
                    const std::uintptr_t base = reinterpret_cast<std::uintptr_t>( b.data.get() );
                    const std::uintptr_t address = ( base + m_offset + ( alignment - 1 ) ) & ~static_cast<std::uintptr_t>( alignment - 1 );
                    const std::size_t aligned = static_cast<std::size_t>( address - base );
                    if( aligned <= b.size && size <= b.size - aligned )
                    {
                        m_offset = aligned + size;
                        return b.data.get() + aligned;
                    }
                    ++m_current;   // 次のブロックへ(残りは捨てる)
                    m_offset = 0;
                    continue;
                }
                // 先頭がどこでも揃えられるように、alignment - 1 バイトの余裕を足す(上で、あふれないことを確認した)
                const std::size_t new_size = std::max( m_block_size, size + ( alignment - 1 ) );
                m_blocks.push_back( { std::make_unique_for_overwrite<std::byte[]>( new_size ), new_size } );
                m_current = m_blocks.size() - 1;
                m_offset = 0;
            }
        }

        template <class T, class... Args>
        T* create( Args&&... args )
        {
            void* memory = allocate( sizeof( T ), alignof( T ) );
            T* object = ::new( memory ) T( std::forward<Args>( args )... );
            if constexpr( !std::is_trivially_destructible_v<T> )
            {
                m_destructors.push_back( { []( void* p ) { static_cast<T*>( p )->~T(); }, object } );
            }
            return object;
        }

        // parts をつないだ文字列をアリーナにコピーする(reset() まで有効)。毎フレームの名前(レンダーグラフのパス・リソースなど)を
        // ヒープに確保せずに持つのに使う
        std::string_view join( std::initializer_list<std::string_view> parts )
        {
            std::size_t size = 0;
            for( const std::string_view part : parts )
            {
                size += part.size();
            }
            if( size == 0 )
            {
                return {};
            }
            char* text = static_cast<char*>( allocate( size, 1 ) );
            std::size_t offset = 0;
            for( const std::string_view part : parts )
            {
                if( !part.empty() )
                {
                    std::memcpy( text + offset, part.data(), part.size() );
                    offset += part.size();
                }
            }
            return std::string_view( text, size );
        }

        // 中身を捨てる(デストラクタを逆順に呼び、先頭に戻る)
        void reset() noexcept
        {
            for( auto it = m_destructors.rbegin(); it != m_destructors.rend(); ++it )
            {
                it->destroy( it->object );
            }
            m_destructors.clear();
            m_current = 0;
            m_offset = 0;
        }

    private:
        struct block
        {
            std::unique_ptr<std::byte[]> data;
            std::size_t size = 0;
        };
        struct destructor
        {
            void ( *destroy )( void* );
            void* object;
        };

        std::size_t m_block_size;
        std::vector<block> m_blocks;
        std::size_t m_current = 0;
        std::size_t m_offset = 0;
        std::vector<destructor> m_destructors;
    };
}
