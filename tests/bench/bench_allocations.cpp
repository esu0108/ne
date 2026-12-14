// ne_bench のメモリ確保の数え: 置き換えた operator new / delete(全スレッドの回数とバイト数。bench::allocations())。
//
// 中身は malloc / free(揃えるものは aligned_alloc、Windows は _aligned_malloc)。AddressSanitizer は malloc を置き換えるので、
// ASan のビルドでもはみ出し・解放後の使用は見つかる(new と delete[] の食い違いだけは見なくなる)。
// malloc を直接使う所(yyjson・HarfBuzz など)は数えない

#include "bench.h"

#include <atomic>
#include <cstdlib>
#include <new>

#if defined( _WIN32 )
#include <malloc.h>
#endif

namespace
{
    std::atomic<ne::u64> g_count{ 0 };
    std::atomic<ne::u64> g_bytes{ 0 };

    void* allocate( std::size_t size ) noexcept
    {
        g_count.fetch_add( 1, std::memory_order_relaxed );
        g_bytes.fetch_add( size, std::memory_order_relaxed );
        return std::malloc( size == 0 ? 1 : size );
    }

    void* allocate_aligned( std::size_t size, std::align_val_t alignment ) noexcept
    {
        g_count.fetch_add( 1, std::memory_order_relaxed );
        g_bytes.fetch_add( size, std::memory_order_relaxed );
        const std::size_t align = static_cast<std::size_t>( alignment );
        const std::size_t rounded = ( ( size == 0 ? 1 : size ) + align - 1 ) / align * align;   // aligned_alloc は倍数の大きさ
#if defined( _WIN32 )
        return _aligned_malloc( rounded, align );
#else
        return std::aligned_alloc( align, rounded );
#endif
    }

    void release( void* p ) noexcept { std::free( p ); }

    void release_aligned( void* p ) noexcept
    {
#if defined( _WIN32 )
        _aligned_free( p );
#else
        std::free( p );
#endif
    }

    // 例外を使わないので、確保できなければ止める
    void* allocate_or_abort( std::size_t size ) noexcept
    {
        void* p = allocate( size );
        if( !p )
        {
            std::abort();
        }
        return p;
    }

    void* allocate_aligned_or_abort( std::size_t size, std::align_val_t alignment ) noexcept
    {
        void* p = allocate_aligned( size, alignment );
        if( !p )
        {
            std::abort();
        }
        return p;
    }
}

namespace ne::bench
{
    allocation_counts allocations() noexcept
    {
        return { g_count.load( std::memory_order_relaxed ), g_bytes.load( std::memory_order_relaxed ) };
    }
}

void* operator new( std::size_t size ) { return allocate_or_abort( size ); }
void* operator new[]( std::size_t size ) { return allocate_or_abort( size ); }
void* operator new( std::size_t size, const std::nothrow_t& ) noexcept { return allocate( size ); }
void* operator new[]( std::size_t size, const std::nothrow_t& ) noexcept { return allocate( size ); }
void* operator new( std::size_t size, std::align_val_t alignment ) { return allocate_aligned_or_abort( size, alignment ); }
void* operator new[]( std::size_t size, std::align_val_t alignment ) { return allocate_aligned_or_abort( size, alignment ); }
void* operator new( std::size_t size, std::align_val_t alignment, const std::nothrow_t& ) noexcept { return allocate_aligned( size, alignment ); }
void* operator new[]( std::size_t size, std::align_val_t alignment, const std::nothrow_t& ) noexcept { return allocate_aligned( size, alignment ); }

void operator delete( void* p ) noexcept { release( p ); }
void operator delete[]( void* p ) noexcept { release( p ); }
void operator delete( void* p, std::size_t ) noexcept { release( p ); }
void operator delete[]( void* p, std::size_t ) noexcept { release( p ); }
void operator delete( void* p, const std::nothrow_t& ) noexcept { release( p ); }
void operator delete[]( void* p, const std::nothrow_t& ) noexcept { release( p ); }
void operator delete( void* p, std::align_val_t ) noexcept { release_aligned( p ); }
void operator delete[]( void* p, std::align_val_t ) noexcept { release_aligned( p ); }
void operator delete( void* p, std::size_t, std::align_val_t ) noexcept { release_aligned( p ); }
void operator delete[]( void* p, std::size_t, std::align_val_t ) noexcept { release_aligned( p ); }
void operator delete( void* p, std::align_val_t, const std::nothrow_t& ) noexcept { release_aligned( p ); }
void operator delete[]( void* p, std::align_val_t, const std::nothrow_t& ) noexcept { release_aligned( p ); }
