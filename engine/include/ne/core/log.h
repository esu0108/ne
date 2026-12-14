#pragma once

// ログ(log_info() など)と、書いたログを受け取る log_subscription。スレッドセーフ。

#include <format>
#include <functional>
#include <string_view>
#include <utility>

namespace ne
{
    enum class log_level
    {
        trace,
        info,
        warning,
        error,
    };

    // デバッガの出力ウィンドウと標準エラー出力の両方に書き、log_subscription に渡す。スレッドセーフ
    void write_log( log_level level, std::string_view message );

    // 生きている間、書いたログを受け取る(エディタのコンソール)。listener はどのスレッドからも、ログのロックの中で呼ぶ:
    // コピーして返すだけにする(中でログを書かない・待たない)。作るのと壊すのもスレッドセーフ(壊した後は呼ばない)
    class log_subscription
    {
    public:
        using listener = std::function<void( log_level, std::string_view )>;
        explicit log_subscription( listener fn );
        ~log_subscription();
        log_subscription( const log_subscription& ) = delete;
        log_subscription& operator=( const log_subscription& ) = delete;

    private:
        unsigned long long m_id = 0;
    };

    template <class... Args>
    void log( log_level level, std::format_string<Args...> format, Args&&... args )
    {
        write_log( level, std::format( format, std::forward<Args>( args )... ) );
    }

    template <class... Args>
    void log_info( std::format_string<Args...> format, Args&&... args )
    {
        write_log( log_level::info, std::format( format, std::forward<Args>( args )... ) );
    }

    template <class... Args>
    void log_warning( std::format_string<Args...> format, Args&&... args )
    {
        write_log( log_level::warning, std::format( format, std::forward<Args>( args )... ) );
    }

    template <class... Args>
    void log_error( std::format_string<Args...> format, Args&&... args )
    {
        write_log( log_level::error, std::format( format, std::forward<Args>( args )... ) );
    }
}
