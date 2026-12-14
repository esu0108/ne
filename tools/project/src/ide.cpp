#include "ne/project/ide.h"

#include "ne/core/utf8.h"

#include "visual_studio.h"

#include <format>

#if defined( _WIN32 )
#include <windows.h>

#include <vector>
#endif

namespace ne::project
{
    std::string_view ide_name( ide which ) noexcept
    {
        return which == ide::vscode ? "VS Code" : "Visual Studio";
    }

    std::wstring quote_argument( std::wstring_view argument )
    {
        std::wstring quoted = L"\"";
        std::size_t backslashes = 0;
        for( const wchar_t c : argument )
        {
            if( c == L'\\' )
            {
                ++backslashes;
                continue;
            }
            // 引用符の前の \ は 2 倍にして、引用符自体も \ で逃がす。ほかの文字の前の \ はそのまま
            quoted.append( c == L'"' ? backslashes * 2 + 1 : backslashes, L'\\' );
            backslashes = 0;
            quoted.push_back( c );
        }
        quoted.append( backslashes * 2, L'\\' );   // 閉じる引用符の前
        quoted.push_back( L'"' );
        return quoted;
    }

    std::wstring ide_command_line( const std::filesystem::path& executable, const std::filesystem::path& folder )
    {
        return quote_argument( executable.wstring() ) + L" " + quote_argument( folder.wstring() );
    }

#if defined( _WIN32 )
    namespace
    {
        std::filesystem::path environment_path( const wchar_t* name )
        {
            wchar_t value[ MAX_PATH ] = {};
            const DWORD length = GetEnvironmentVariableW( name, value, MAX_PATH );
            return length == 0 || length >= MAX_PATH ? std::filesystem::path() : std::filesystem::path( value );
        }

        result<std::filesystem::path> find_vscode( const messages& texts )
        {
            std::vector<std::filesystem::path> candidates;
            wchar_t found[ MAX_PATH ] = {};
            if( SearchPathW( nullptr, L"code.cmd", nullptr, MAX_PATH, found, nullptr ) != 0 )
            {
                candidates.push_back( std::filesystem::path( found ).parent_path().parent_path() / "Code.exe" );   // <置き場>\bin\code.cmd
            }
            if( const std::filesystem::path local = environment_path( L"LOCALAPPDATA" ); !local.empty() )
            {
                candidates.push_back( local / "Programs" / "Microsoft VS Code" / "Code.exe" );   // 使う人ごとに入れたもの(既定)
            }
            if( const std::filesystem::path programs = environment_path( L"ProgramFiles" ); !programs.empty() )
            {
                candidates.push_back( programs / "Microsoft VS Code" / "Code.exe" );   // 全員に入れたもの
            }
            for( const std::filesystem::path& candidate : candidates )
            {
                std::error_code ec;
                if( std::filesystem::is_regular_file( candidate, ec ) )
                {
                    return candidate;
                }
            }
            return make_error( texts.format( message_id::vscode_missing ) );
        }
    }

    result<std::filesystem::path> find_ide( ide which, const messages& texts )
    {
        if( which == ide::vscode )
        {
            return find_vscode( texts );
        }
        auto product = visual_studio_property( "productPath", texts );
        if( !product )
        {
            return make_error( texts.format( message_id::visual_studio_hint, product.error().message ) );
        }
        std::filesystem::path devenv = utf8_to_path( product.value() );
        std::error_code ec;
        if( !std::filesystem::is_regular_file( devenv, ec ) )
        {
            return make_error( texts.format( message_id::devenv_missing, path_to_utf8( devenv ) ) );
        }
        return devenv;
    }

    result<void> open_in_ide( const project_info& project, ide which, const messages& texts )
    {
        auto executable = find_ide( which, texts );
        if( !executable )
        {
            return executable.error();
        }
        std::wstring command_line = ide_command_line( executable.value(), project.folder );
        STARTUPINFOW startup{};
        startup.cb = sizeof( startup );
        PROCESS_INFORMATION info{};
        if( !CreateProcessW( nullptr, command_line.data(), nullptr, nullptr, FALSE, 0, nullptr, project.folder.c_str(), &startup, &info ) )
        {
            return make_error( texts.format( message_id::ide_launch_failed, ide_name( which ), path_to_utf8( executable.value() ), GetLastError() ) );
        }
        CloseHandle( info.hThread );
        CloseHandle( info.hProcess );
        return {};
    }
#else
    result<std::filesystem::path> find_ide( ide which, const messages& texts )
    {
        return make_error( texts.format( message_id::ide_windows_only, ide_name( which ) ) );
    }

    result<void> open_in_ide( const project_info&, ide which, const messages& texts )
    {
        return find_ide( which, texts ).error();
    }
#endif
}
