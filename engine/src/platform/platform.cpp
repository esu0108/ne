#include "ne/platform/platform.h"
#include "ne/core/log.h"
#include "ne/core/utf8.h"

#include <windows.h>

#include <knownfolders.h>
#include <shlobj.h>

#include <format>

namespace ne::platform
{
    result<void> initialize()
    {
        // Per-Monitor V2: モニターごとの DPI と、非クライアント領域の自動スケーリングに対応する
        if( !SetProcessDpiAwarenessContext( DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 ) )
        {
            const DWORD error_code = GetLastError();
            // 既に設定済み(マニフェストなど)の場合は ERROR_ACCESS_DENIED になるので問題ない
            if( error_code != ERROR_ACCESS_DENIED )
            {
                return make_error( std::format( "SetProcessDpiAwarenessContext に失敗しました ({})", error_code ),
                                   static_cast<i32>( error_code ) );
            }
        }

        // コンソールに UTF-8 のログを正しく表示する
        SetConsoleOutputCP( CP_UTF8 );
        return {};
    }

    bool pump_messages( bool wait )
    {
        if( wait )
        {
            // メッセージが来るまで眠る(描画が不要なときに CPU を使わない)
            MsgWaitForMultipleObjectsEx( 0, nullptr, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE );
        }

        MSG msg = {};
        while( PeekMessageW( &msg, nullptr, 0, 0, PM_REMOVE ) )
        {
            if( msg.message == WM_QUIT )
            {
                return false;
            }
            TranslateMessage( &msg );
            DispatchMessageW( &msg );
        }
        return true;
    }

    int wait_for_messages_or( std::span<void* const> handles )
    {
        const DWORD count = static_cast<DWORD>( handles.size() );
        const DWORD status = MsgWaitForMultipleObjectsEx( count, reinterpret_cast<const HANDLE*>( handles.data() ), INFINITE,
                                                          QS_ALLINPUT, MWMO_INPUTAVAILABLE );
        if( status < WAIT_OBJECT_0 + count )
        {
            return static_cast<int>( status - WAIT_OBJECT_0 );
        }
        return -1;
    }

    void request_quit( int exit_code )
    {
        PostQuitMessage( exit_code );
    }

    std::filesystem::path executable_directory()
    {
        std::wstring buffer( MAX_PATH, L'\0' );
        for( ;; )
        {
            const DWORD length = GetModuleFileNameW( nullptr, buffer.data(), static_cast<DWORD>( buffer.size() ) );
            if( length == 0 )
            {
                return {};
            }
            if( length < buffer.size() )
            {
                buffer.resize( length );
                break;
            }
            buffer.resize( buffer.size() * 2 );
        }
        return std::filesystem::path( buffer ).parent_path();
    }

    std::filesystem::path user_data_directory()
    {
        PWSTR folder = nullptr;
        if( FAILED( SHGetKnownFolderPath( FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &folder ) ) )
        {
            return {};
        }
        std::filesystem::path out = std::filesystem::path( folder ) / L"ne";
        CoTaskMemFree( folder );
        return out;
    }

    std::string ui_language()
    {
        // 使う順の UI の言語の一覧(\0 で区切り、\0\0 で終わる)の先頭
        ULONG count = 0;
        ULONG size = 0;
        if( GetUserPreferredUILanguages( MUI_LANGUAGE_NAME, &count, nullptr, &size ) && size > 1 )
        {
            std::wstring names( size, L'\0' );
            if( GetUserPreferredUILanguages( MUI_LANGUAGE_NAME, &count, names.data(), &size ) && names[ 0 ] != L'\0' )
            {
                return wide_to_utf8( names.c_str() );
            }
        }
        return "en";
    }

    void show_error( std::string_view title, std::string_view body )
    {
        MessageBoxW( nullptr, utf8_to_wide( body ).c_str(), utf8_to_wide( title ).c_str(), MB_OK | MB_ICONERROR | MB_SETFOREGROUND );
    }

    result<std::vector<std::byte>> read_file( const std::filesystem::path& path )
    {
        const HANDLE file = CreateFileW( path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                         FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr );
        if( file == INVALID_HANDLE_VALUE )
        {
            const DWORD error_code = GetLastError();
            return make_error( std::format( "ファイルを開けません: {} ({})", path_to_utf8( path ), error_code ),
                               static_cast<i32>( error_code ) );
        }

        LARGE_INTEGER size = {};
        if( !GetFileSizeEx( file, &size ) || size.QuadPart > 0x7FFFFFFF )
        {
            CloseHandle( file );
            return make_error( std::format( "ファイルサイズを取得できません: {}", path_to_utf8( path ) ) );
        }

        std::vector<std::byte> data( static_cast<std::size_t>( size.QuadPart ) );
        DWORD read = 0;
        const BOOL ok = data.empty() ? TRUE : ReadFile( file, data.data(), static_cast<DWORD>( data.size() ), &read, nullptr );
        CloseHandle( file );

        if( !ok || read != data.size() )
        {
            return make_error( std::format( "ファイルを読み込めません: {}", path_to_utf8( path ) ) );
        }
        return std::move( data );
    }
}
