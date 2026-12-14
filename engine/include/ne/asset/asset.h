#pragma once

// 参照カウント付きのアセット参照 asset<T> と、そのストレージ asset_storage<T>。
//
// - asset<T> は強参照。コピーで参照カウントが増え、破棄で減る(どのスレッドからでもよい)。
// - 参照カウントはスロット側に置く(asset<T> 自体は「ストレージへのポインタ＋スロット番号」の 16 バイト)。
// - 状態は loading / ready / failed。読み込み完了前から asset<T> は存在できる(非同期読み込み)。
// - 参照カウントが 0 になったスロットは、ストレージの所有スレッドが collect() で解放する。
//   0 になった時点で他に参照は無く、新しい参照は「所有者の操作」でしか作れないので、復活の競合は起きない。
// - 「所有スレッドだけ」の操作(find・allocate・collect など)は、1 つのスレッドから呼ぶか、派生クラスが 1 つのロックで
//   まとめて守る(asset_loader は load() をどのスレッドからでも呼べるように、これらを m_mutex の中で呼ぶ)。
// - 中身は ready になってからだけ読める(get() は ready でなければ nullptr)。
//
// ストレージ(asset_storage<T> の派生クラス)は、それを指す asset<T> がすべて破棄されるまで生きている必要がある。

#include "ne/core/assert.h"
#include "ne/core/guid.h"
#include "ne/core/types.h"

#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ne::asset
{
    enum class asset_state : u8
    {
        loading,
        ready,
        failed,
    };

    // 要素のアドレスが変わらない配列。拡張は所有スレッドだけが行い、
    // 拡張済みの要素はどのスレッドからでも読める(チャンクへのポインタを atomic で公開する)
    template <class T, u32 ChunkSize = 256, u32 MaxChunks = 4096>
    class chunked_array final : non_copyable
    {
    public:
        static constexpr u32 max_size = ChunkSize * MaxChunks;

        chunked_array() = default;
        ~chunked_array()
        {
            for( auto& chunk_pointer : m_chunks )
            {
                delete chunk_pointer.load( std::memory_order_relaxed );
            }
        }

        // 要素を count 個まで使えるようにする(足りなければチャンクを足す。所有スレッドだけが呼ぶ)
        bool ensure( u32 count )
        {
            if( count > max_size )
            {
                return false;
            }
            for( u32 c = 0; c * ChunkSize < count; ++c )
            {
                if( !m_chunks[ c ].load( std::memory_order_relaxed ) )
                {
                    m_chunks[ c ].store( new chunk(), std::memory_order_release );
                }
            }
            return true;
        }

        T& operator[]( u32 index ) noexcept
        {
            return m_chunks[ index / ChunkSize ].load( std::memory_order_acquire )->items[ index % ChunkSize ];
        }
        const T& operator[]( u32 index ) const noexcept
        {
            return m_chunks[ index / ChunkSize ].load( std::memory_order_acquire )->items[ index % ChunkSize ];
        }

    private:
        struct chunk
        {
            std::array<T, ChunkSize> items;
        };
        std::array<std::atomic<chunk*>, MaxChunks> m_chunks = {};
    };

    template <class T>
    class asset_storage;

    // 型に依存しない部分(参照カウント、状態、GUID、解放の受け付け)
    class asset_storage_base : non_copyable
    {
    public:
        static constexpr u32 invalid_index = 0xFFFFFFFFu;

        void add_ref( u32 index ) noexcept { header_at( index ).refs.fetch_add( 1, std::memory_order_relaxed ); }

        void release( u32 index ) noexcept
        {
            if( header_at( index ).refs.fetch_sub( 1, std::memory_order_acq_rel ) == 1 )
            {
                std::scoped_lock lock( m_released_mutex );
                m_released.push_back( index );
            }
        }

        asset_state state( u32 index ) const noexcept { return header_at( index ).state.load( std::memory_order_acquire ); }
        const guid& id( u32 index ) const noexcept { return header_at( index ).id; }
        u32 ref_count( u32 index ) const noexcept { return header_at( index ).refs.load( std::memory_order_relaxed ); }

    protected:
        asset_storage_base() = default;
        ~asset_storage_base() = default;

        // --- 以下は所有スレッドだけが呼ぶ ---

        u32 find( const guid& asset_id ) const noexcept
        {
            const auto it = m_index_of.find( asset_id );
            return it != m_index_of.end() ? it->second : invalid_index;
        }

        // 参照カウント 0・loading 状態のスロットを確保する(すぐに参照を作ること)
        u32 allocate( const guid& asset_id )
        {
            u32 index;
            if( !m_free.empty() )
            {
                index = m_free.back();
                m_free.pop_back();
            }
            else
            {
                if( !m_headers.ensure( m_slot_count + 1 ) )
                {
                    return invalid_index;
                }
                index = m_slot_count++;
            }
            header& h = header_at( index );
            h.refs.store( 0, std::memory_order_relaxed );
            h.state.store( asset_state::loading, std::memory_order_relaxed );
            h.id = asset_id;
            h.allocated = true;
            m_index_of.emplace( asset_id, index );
            return index;
        }

        void set_state( u32 index, asset_state new_state ) noexcept
        {
            header_at( index ).state.store( new_state, std::memory_order_release );
        }

        bool allocated( u32 index ) const noexcept { return index < m_slot_count && header_at( index ).allocated; }
        u32 slot_count() const noexcept { return m_slot_count; }

        // 参照カウントが 0 になったスロットを解放する。読み込み中のものは完了するまで残す。
        // free_slot( index ) で中身を破棄する
        template <class FreeSlot>
        void collect( FreeSlot&& free_slot )
        {
            std::vector<u32> released;
            {
                std::scoped_lock lock( m_released_mutex );
                released.swap( m_released );
            }
            std::vector<u32> keep;
            for( const u32 index : released )
            {
                if( !allocated( index ) )
                {
                    continue;   // 同じスロットが重複して積まれていた(既に解放済み)
                }
                header& h = header_at( index );
                if( h.refs.load( std::memory_order_acquire ) != 0 )
                {
                    continue;   // 解放待ちの間に、所有スレッドで再び参照された
                }
                if( h.state.load( std::memory_order_acquire ) == asset_state::loading )
                {
                    keep.push_back( index );   // 読み込みが終わってから解放する
                    continue;
                }
                free_slot( index );
                m_index_of.erase( h.id );
                h.allocated = false;
                m_free.push_back( index );
            }
            if( !keep.empty() )
            {
                std::scoped_lock lock( m_released_mutex );
                m_released.insert( m_released.end(), keep.begin(), keep.end() );
            }
        }

    private:
        struct header
        {
            std::atomic<u32> refs = 0;
            std::atomic<asset_state> state = asset_state::loading;
            guid id;
            bool allocated = false;   // 所有スレッドだけが読み書きする
        };

        header& header_at( u32 index ) noexcept { return m_headers[ index ]; }
        const header& header_at( u32 index ) const noexcept { return m_headers[ index ]; }

        chunked_array<header> m_headers;
        u32 m_slot_count = 0;
        std::vector<u32> m_free;
        std::unordered_map<guid, u32> m_index_of;

        std::mutex m_released_mutex;
        std::vector<u32> m_released;
    };

    // アセットへの強参照(持っている間はアセットを捨てない)
    template <class T>
    class asset
    {
    public:
        using value_type = T;   // 参照先の型(reflect::asset_reference が見分けに使う)

        asset() noexcept = default;

        asset( const asset& other ) noexcept : m_storage( other.m_storage ), m_index( other.m_index )
        {
            if( m_storage )
            {
                m_storage->add_ref( m_index );
            }
        }

        asset( asset&& other ) noexcept
            : m_storage( std::exchange( other.m_storage, nullptr ) ),
              m_index( std::exchange( other.m_index, asset_storage_base::invalid_index ) )
        {
        }

        asset& operator=( const asset& other ) noexcept
        {
            asset copy( other );
            swap( copy );
            return *this;
        }

        asset& operator=( asset&& other ) noexcept
        {
            asset moved( std::move( other ) );
            swap( moved );
            return *this;
        }

        ~asset() { reset(); }

        void reset() noexcept
        {
            if( m_storage )
            {
                m_storage->release( m_index );
                m_storage = nullptr;
                m_index = asset_storage_base::invalid_index;
            }
        }

        void swap( asset& other ) noexcept
        {
            std::swap( m_storage, other.m_storage );
            std::swap( m_index, other.m_index );
        }

        explicit operator bool() const noexcept { return m_storage != nullptr; }

        asset_state state() const noexcept { return m_storage ? m_storage->state( m_index ) : asset_state::failed; }
        bool ready() const noexcept { return state() == asset_state::ready; }
        bool failed() const noexcept { return state() == asset_state::failed; }
        guid id() const noexcept { return m_storage ? m_storage->id( m_index ) : guid{}; }

        // ストレージの中での番号(同じアセットなら同じ値。表のキーに使う)
        u32 index() const noexcept { return m_index; }

        // 中身(ready のときだけ。そうでなければ nullptr)
        const T* get() const noexcept
        {
            return m_storage ? static_cast<const asset_storage<T>*>( m_storage )->value( m_index ) : nullptr;
        }

        friend bool operator==( const asset& a, const asset& b ) noexcept
        {
            return a.m_storage == b.m_storage && a.m_index == b.m_index;
        }

    private:
        friend class asset_storage<T>;

        // 参照を1つ増やして作る(asset_storage<T> だけが使う)
        asset( asset_storage_base* storage, u32 asset_index ) noexcept : m_storage( storage ), m_index( asset_index )
        {
            m_storage->add_ref( m_index );
        }

        asset_storage_base* m_storage = nullptr;
        u32 m_index = asset_storage_base::invalid_index;
    };

    // T 型のアセットのストレージ。読み込み方は派生クラスが決める(例: ne::render::mesh_assets)
    template <class T>
    class asset_storage : public asset_storage_base
    {
    public:
        // ready なら中身、そうでなければ nullptr(どのスレッドからでもよい)
        const T* value( u32 index ) const noexcept
        {
            if( state( index ) != asset_state::ready )
            {
                return nullptr;
            }
            return &*m_values[ index ];
        }

    protected:
        asset_storage() = default;
        ~asset_storage() = default;

        // --- 以下は所有スレッドだけが呼ぶ ---

        asset<T> make_reference( u32 index ) noexcept { return asset<T>( this, index ); }

        u32 allocate_slot( const guid& asset_id )
        {
            const u32 index = allocate( asset_id );
            if( index != invalid_index )
            {
                m_values.ensure( index + 1 );
            }
            return index;
        }

        // 中身を入れて ready にする
        void set_value( u32 index, T&& loaded )
        {
            m_values[ index ].emplace( std::move( loaded ) );
            set_state( index, asset_state::ready );
        }

        T* mutable_value( u32 index ) noexcept
        {
            auto& slot = m_values[ index ];
            return slot ? &*slot : nullptr;
        }

        void reset_value( u32 index ) noexcept { m_values[ index ].reset(); }

    private:
        chunked_array<std::optional<T>> m_values;
    };
}
