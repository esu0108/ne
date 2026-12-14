#pragma once

// 呼び出し可能なものへの、所有しない参照(function_ref)。

#include <memory>
#include <type_traits>
#include <utility>

namespace ne
{
    template <class Signature>
    class function_ref;

    // 呼び出し可能なものへの、所有しない参照(C++26 の std::function_ref 相当)。
    // メモリ確保をしない。参照先は function_ref を使い終わるまで生きている必要がある。
    template <class R, class... Args>
    class function_ref<R( Args... )>
    {
    public:
        template <class F>
            requires( !std::is_same_v<std::remove_cvref_t<F>, function_ref> && std::is_invocable_r_v<R, F&, Args...> )
        function_ref( F&& function ) noexcept   // NOLINT: 呼べるもの(関数・ラムダ)から暗黙に変換して作る(引数にそのまま渡せるように)
            : m_object( const_cast<void*>( static_cast<const void*>( std::addressof( function ) ) ) ),
              m_call( []( void* object, Args... args ) -> R {
                  return ( *static_cast<std::remove_reference_t<F>*>( object ) )( std::forward<Args>( args )... );
              } )
        {
        }

        R operator()( Args... args ) const { return m_call( m_object, std::forward<Args>( args )... ); }

    private:
        void* m_object;
        R ( *m_call )( void*, Args... );
    };
}
