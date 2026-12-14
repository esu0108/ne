#pragma once

#include <unknwn.h>

#include <utility>

namespace ne::rhi
{
    // COM インターフェースの参照カウントを管理するスマートポインタ(WRL::ComPtr の最小版)
    template <class T>
    class com_ptr
    {
    public:
        com_ptr() noexcept = default;
        com_ptr( std::nullptr_t ) noexcept {}

        explicit com_ptr( T* ptr ) noexcept : m_ptr( ptr )
        {
            if( m_ptr )
            {
                m_ptr->AddRef();
            }
        }

        com_ptr( const com_ptr& other ) noexcept : m_ptr( other.m_ptr )
        {
            if( m_ptr )
            {
                m_ptr->AddRef();
            }
        }

        com_ptr( com_ptr&& other ) noexcept : m_ptr( std::exchange( other.m_ptr, nullptr ) ) {}

        ~com_ptr() { reset(); }

        com_ptr& operator=( const com_ptr& other ) noexcept
        {
            if( this != &other )
            {
                com_ptr( other ).swap( *this );
            }
            return *this;
        }

        com_ptr& operator=( com_ptr&& other ) noexcept
        {
            if( this != &other )
            {
                reset();
                m_ptr = std::exchange( other.m_ptr, nullptr );
            }
            return *this;
        }

        com_ptr& operator=( std::nullptr_t ) noexcept
        {
            reset();
            return *this;
        }

        void reset() noexcept
        {
            if( m_ptr )
            {
                std::exchange( m_ptr, nullptr )->Release();
            }
        }

        void swap( com_ptr& other ) noexcept { std::swap( m_ptr, other.m_ptr ); }

        T* get() const noexcept { return m_ptr; }
        T* operator->() const noexcept { return m_ptr; }
        explicit operator bool() const noexcept { return m_ptr != nullptr; }

        // 受け取り用の引数として渡す。現在の値は解放される
        T** put() noexcept
        {
            reset();
            return &m_ptr;
        }

        // 所有権を手放さずに生ポインタを渡す(IUnknown** を受け取る API 用ではない)
        T* const* address() const noexcept { return &m_ptr; }

        // 参照カウントを増やさずに所有権を移す
        T* detach() noexcept { return std::exchange( m_ptr, nullptr ); }

        template <class U>
        HRESULT as( com_ptr<U>& out ) const noexcept
        {
            if( !m_ptr )
            {
                out.reset();
                return E_POINTER;
            }
            return m_ptr->QueryInterface( __uuidof( U ), reinterpret_cast<void**>( out.put() ) );
        }

        template <class U>
        com_ptr<U> as() const noexcept
        {
            com_ptr<U> out;
            (void)as( out );
            return out;
        }

    private:
        T* m_ptr = nullptr;
    };
}
