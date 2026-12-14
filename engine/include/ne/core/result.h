#pragma once

// 成功の値か失敗(error)のどちらかを持つ result<T>(std::expected の代わり)。

#include "ne/core/assert.h"
#include "ne/core/types.h"

#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>

namespace ne
{
    // 失敗の内容。code には HRESULT などの元のエラーコードを入れる
    struct error
    {
        std::string message;
        i32 code = 0;
    };

    namespace detail
    {
        // result の使い方の誤り(失敗の値を読んだ、成功のエラーを読んだ)。ビルドの種類によらず止める
        [[noreturn]] void bad_result_access( const ne::error* failure );
    }

    // 成功時の値か、失敗時の error のどちらか一方を持つ(C++23 の std::expected に相当。C++20 なので自前)。
    //
    // - T は参照・配列・const / volatile 付き・ne::error 自体でないオブジェクトの型(値の無い成功は result<void>)
    // - value() / operator* / operator-> は成功のときだけ、error() は失敗のときだけ呼ぶ。逆に呼ぶのは使い方の誤りで、
    //   ビルドの種類によらず、ログに出して止める(value() のときは失敗の内容も出す)
    // - value_or( 既定の値 ): 失敗なら既定の値
    template <class T>
    class [[nodiscard]] result
    {
        static_assert( std::is_object_v<T> && !std::is_array_v<T>, "result<T> の T はオブジェクトの型(参照・配列は使えない)" );
        static_assert( std::is_same_v<T, std::remove_cv_t<T>>, "result<T> の T に const / volatile は付けない" );
        static_assert( !std::is_same_v<T, ne::error>, "result<ne::error> は成功と失敗の区別が付かないので使えない" );

    public:
        result( T success ) : m_state( std::in_place_index<0>, std::move( success ) ) {}
        result( ne::error failure ) : m_state( std::in_place_index<1>, std::move( failure ) ) {}

        // T に変換できる値(例: std::unique_ptr<derived> → result<std::unique_ptr<base>>)
        template <class U>
            requires( std::is_convertible_v<U &&, T> && !std::is_same_v<std::remove_cvref_t<U>, T> &&
                      !std::is_same_v<std::remove_cvref_t<U>, ne::error> )
        result( U&& success ) : m_state( std::in_place_index<0>, std::forward<U>( success ) )
        {
        }

        bool has_value() const noexcept { return m_state.index() == 0; }
        explicit operator bool() const noexcept { return has_value(); }

        T& value() &
        {
            check_value();
            return *std::get_if<0>( &m_state );
        }
        const T& value() const&
        {
            check_value();
            return *std::get_if<0>( &m_state );
        }
        T&& value() &&
        {
            check_value();
            return std::move( *std::get_if<0>( &m_state ) );
        }

        template <class U>
        T value_or( U&& fallback ) const&
        {
            return has_value() ? *std::get_if<0>( &m_state ) : static_cast<T>( std::forward<U>( fallback ) );
        }
        template <class U>
        T value_or( U&& fallback ) &&
        {
            return has_value() ? std::move( *std::get_if<0>( &m_state ) ) : static_cast<T>( std::forward<U>( fallback ) );
        }

        T* operator->() { return &value(); }
        const T* operator->() const { return &value(); }
        T& operator*() & { return value(); }
        const T& operator*() const& { return value(); }

        const ne::error& error() const
        {
            if( has_value() )
            {
                detail::bad_result_access( nullptr );
            }
            return *std::get_if<1>( &m_state );
        }

    private:
        void check_value() const
        {
            if( !has_value() )
            {
                detail::bad_result_access( std::get_if<1>( &m_state ) );
            }
        }

        std::variant<T, ne::error> m_state;
    };

    template <>
    class [[nodiscard]] result<void>
    {
    public:
        result() = default;
        result( ne::error failure ) : m_error( std::move( failure ) ) {}

        bool has_value() const noexcept { return !m_error.has_value(); }
        explicit operator bool() const noexcept { return has_value(); }

        const ne::error& error() const
        {
            if( has_value() )
            {
                detail::bad_result_access( nullptr );
            }
            return *m_error;
        }

    private:
        std::optional<ne::error> m_error;
    };

    inline ne::error make_error( std::string message, i32 code = 0 )
    {
        return ne::error{ std::move( message ), code };
    }
}
