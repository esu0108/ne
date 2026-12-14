#pragma once

// rhi のハンドルの所有者(std::unique_ptr のハンドル版)。破棄すると device::destroy() を呼ぶ
// (GPU の使用が終わってから解放される)。device はこれより長く生きていること。
//
//     auto pipeline = rhi::adopt( device, device.create_compute_pipeline( desc ) );   // result<unique_pipeline>

#include "ne/core/result.h"
#include "ne/rhi/device.h"

#include <utility>

namespace ne::rhi
{
    template <class Handle>
    class unique_handle final
    {
    public:
        unique_handle() noexcept = default;
        unique_handle( device& owner, Handle handle ) noexcept : m_device( &owner ), m_handle( handle ) {}
        ~unique_handle() { reset(); }

        unique_handle( unique_handle&& other ) noexcept
            : m_device( other.m_device ), m_handle( std::exchange( other.m_handle, Handle{} ) )
        {
        }
        unique_handle& operator=( unique_handle&& other ) noexcept
        {
            if( this != &other )
            {
                reset();
                m_device = other.m_device;
                m_handle = std::exchange( other.m_handle, Handle{} );
            }
            return *this;
        }
        unique_handle( const unique_handle& ) = delete;
        unique_handle& operator=( const unique_handle& ) = delete;

        Handle get() const noexcept { return m_handle; }
        explicit operator bool() const noexcept { return static_cast<bool>( m_handle ); }

        void reset() noexcept
        {
            if( m_handle )
            {
                m_device->destroy( std::exchange( m_handle, Handle{} ) );
            }
        }

    private:
        device* m_device = nullptr;
        Handle m_handle;
    };

    using unique_pipeline = unique_handle<pipeline_handle>;
    using unique_buffer = unique_handle<buffer_handle>;
    using unique_texture = unique_handle<texture_handle>;
    using unique_memory = unique_handle<memory_handle>;
    using unique_acceleration_structure = unique_handle<acceleration_structure_handle>;

    // device::create_*() の結果を所有者に渡す
    template <class Handle>
    result<unique_handle<Handle>> adopt( device& owner, result<Handle> created )
    {
        if( !created )
        {
            return created.error();
        }
        return unique_handle<Handle>( owner, created.value() );
    }
}
