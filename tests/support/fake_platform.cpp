#include "support/fake_platform.h"
#include "support/temp_folder.h"

#include "ne/core/file.h"
#include "ne/platform/clipboard.h"
#include "ne/platform/file_dialog.h"
#include "ne/platform/platform.h"
#include "ne/core/utf8.h"

#include <atomic>
#include <functional>
#include <mutex>
#include <random>
#include <thread>
#include <utility>

namespace ne::test
{
    namespace
    {
        std::atomic<long long> g_read_delay_us = 0;
        std::atomic<bool> g_loop_may_end = false;
        std::atomic<bool> g_one_more_message = false;   // 終えてよくなった後、もう1回だけ「メッセージが来た」と返す
        std::mutex g_errors_mutex;
        std::vector<std::string> g_shown_errors;          // show_error() に渡した文
    }

    std::vector<std::string> take_shown_errors()
    {
        const std::lock_guard lock( g_errors_mutex );
        return std::exchange( g_shown_errors, {} );
    }

    void set_file_read_delay( std::chrono::microseconds max ) { g_read_delay_us = max.count(); }
    void allow_message_loop_to_end()
    {
        g_one_more_message = true;
        g_loop_may_end = true;
    }

    void reset_message_loop()
    {
        g_loop_may_end = false;
        g_one_more_message = false;
    }
}

namespace ne::platform
{
    result<void> initialize() { return {}; }

    bool pump_messages( bool ) { return true; }

    int wait_for_messages_or( std::span<void* const> handles )
    {
        if( test::g_loop_may_end && !handles.empty() && !test::g_one_more_message.exchange( false ) )
        {
            return 0;
        }
        std::this_thread::sleep_for( std::chrono::microseconds( 200 ) );
        return -1;
    }

    void request_quit( int ) {}

    std::filesystem::path executable_directory() { return std::filesystem::current_path(); }

    std::string ui_language() { return "en"; }

    void show_error( std::string_view title, std::string_view body )
    {
        const std::lock_guard lock( test::g_errors_mutex );
        test::g_shown_errors.push_back( std::string( title ) + ": " + std::string( body ) );
    }

    // クリップボード: プロセスの中だけ(エディタのヒエラルキーの入力フィールド)
    namespace
    {
        std::string& clipboard_storage()
        {
            static std::string text;
            return text;
        }
    }
    std::string clipboard_text() { return clipboard_storage(); }
    bool set_clipboard_text( std::string_view utf8 )
    {
        clipboard_storage() = std::string( utf8 );
        return true;
    }

    bool reveal_in_explorer( const std::filesystem::path& ) { return false; }
    std::vector<std::filesystem::path> choose_files( std::string_view, std::span<const file_filter>, const std::filesystem::path& ) { return {}; }

    // 使う人ごとの設定の置き場: プロセスごとの一時フォルダ(並べて走らせたテストと分け合わない。終わると消す)
    std::filesystem::path user_data_directory()
    {
        static const test::temp_folder folder( "user_data" );
        return folder.path();
    }

    result<std::vector<std::byte>> read_file( const std::filesystem::path& path )
    {
        if( const long long max = test::g_read_delay_us; max > 0 )
        {
            thread_local std::mt19937 rng( static_cast<unsigned>( std::hash<std::thread::id>{}( std::this_thread::get_id() ) ) );
            std::this_thread::sleep_for( std::chrono::microseconds( rng() % static_cast<unsigned>( max ) ) );
        }
        return read_binary_file( path );
    }
}
