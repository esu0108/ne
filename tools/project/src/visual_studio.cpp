#include "visual_studio.h"

#include <format>

#if defined( _WIN32 )
#include <windows.h>

#include <filesystem>
#include <string>
#endif

namespace ne::project
{
#if defined( _WIN32 )
    result<std::string> visual_studio_property( std::string_view property, const messages& texts )
    {
        wchar_t program_files[ MAX_PATH ] = {};
        if( GetEnvironmentVariableW( L"ProgramFiles(x86)", program_files, MAX_PATH ) == 0 )
        {
            return make_error( texts.format( message_id::program_files_missing ) );
        }
        const std::filesystem::path vswhere = std::filesystem::path( program_files ) / "Microsoft Visual Studio" / "Installer" / "vswhere.exe";
        if( !std::filesystem::exists( vswhere ) )
        {
            return make_error( texts.format( message_id::vswhere_missing ) );
        }
        // vswhere を直接、コンソールの画面なしで動かし、標準出力をパイプで読む
        // (_wpopen は cmd.exe を挟むので、コンソールの無いランチャーから呼ぶと画面が一瞬出る)
        std::wstring command_line = L"\"" + vswhere.wstring() +
                                    L"\" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property " +
                                    std::wstring( property.begin(), property.end() ) + L" -utf8";
        SECURITY_ATTRIBUTES inherit{ .nLength = sizeof( SECURITY_ATTRIBUTES ), .lpSecurityDescriptor = nullptr, .bInheritHandle = TRUE };
        HANDLE read_end = nullptr;
        HANDLE write_end = nullptr;
        if( !CreatePipe( &read_end, &write_end, &inherit, 0 ) )
        {
            return make_error( texts.format( message_id::vswhere_failed ) );
        }
        SetHandleInformation( read_end, HANDLE_FLAG_INHERIT, 0 );   // 子は書く側だけを受け継ぐ
        STARTUPINFOW startup{};
        startup.cb = sizeof( startup );
        startup.dwFlags = STARTF_USESTDHANDLES;
        startup.hStdInput = GetStdHandle( STD_INPUT_HANDLE );
        startup.hStdOutput = write_end;
        startup.hStdError = GetStdHandle( STD_ERROR_HANDLE );
        PROCESS_INFORMATION info{};
        const BOOL started = CreateProcessW( nullptr, command_line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &info );
        CloseHandle( write_end );   // 子が終わるとパイプが閉じ、読み終わる
        if( !started )
        {
            CloseHandle( read_end );
            return make_error( texts.format( message_id::vswhere_failed ) );
        }
        std::string output;
        char buffer[ 512 ];
        DWORD read = 0;
        while( ReadFile( read_end, buffer, sizeof( buffer ), &read, nullptr ) && read > 0 )
        {
            output.append( buffer, read );
        }
        CloseHandle( read_end );
        WaitForSingleObject( info.hProcess, INFINITE );
        CloseHandle( info.hThread );
        CloseHandle( info.hProcess );
        while( !output.empty() && ( output.back() == '\n' || output.back() == '\r' ) )
        {
            output.pop_back();
        }
        if( output.empty() )
        {
            return make_error( texts.format( message_id::visual_studio_missing ) );
        }
        return output;
    }
#else
    result<std::string> visual_studio_property( std::string_view property, const messages& texts )
    {
        return make_error( texts.format( message_id::visual_studio_windows_only, property ) );
    }
#endif
}
