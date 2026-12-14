#include "ne/core/file.h"
#include "ne/project/build.h"

#include "ne/core/utf8.h"

#include "visual_studio.h"

#include <format>
#include <utility>

#if defined( _WIN32 )
#include <windows.h>

#include <atomic>
#endif

namespace ne::project
{
    void line_splitter::feed( std::string_view bytes )
    {
        for( std::size_t newline = bytes.find( '\n' ); newline != std::string_view::npos; newline = bytes.find( '\n' ) )
        {
            m_pending.append( bytes.substr( 0, newline ) );
            if( !m_pending.empty() && m_pending.back() == '\r' )
            {
                m_pending.pop_back();
            }
            m_sink( m_pending );
            m_pending.clear();
            bytes.remove_prefix( newline + 1 );
        }
        m_pending.append( bytes );
    }

    void line_splitter::flush()
    {
        if( !m_pending.empty() && m_pending.back() == '\r' )
        {
            m_pending.pop_back();
        }
        if( !m_pending.empty() )
        {
            m_sink( m_pending );
            m_pending.clear();
        }
    }

    line_kind classify_line( std::string_view line ) noexcept
    {
        const auto has = [ line ]( std::string_view word ) { return line.find( word ) != std::string_view::npos; };
        if( line.starts_with( "---" ) )
        {
            return line_kind::note;
        }
        if( has( ": error" ) || has( ": fatal error" ) || has( "CMake Error" ) || line.starts_with( "FAILED:" ) )
        {
            return line_kind::error;
        }
        if( has( ": warning" ) || has( "CMake Warning" ) )
        {
            return line_kind::warning;
        }
        return line_kind::normal;
    }

    std::optional<build_progress> parse_progress( std::string_view line ) noexcept
    {
        // 数字を読む(1 桁以上。読んだ分だけ line を進める)
        const auto number = [ &line ]() -> std::optional<u32> {
            u32 value = 0;
            std::size_t digits = 0;
            while( digits < line.size() && digits < 9 && line[ digits ] >= '0' && line[ digits ] <= '9' )
            {
                value = value * 10 + static_cast<u32>( line[ digits ] - '0' );
                ++digits;
            }
            if( digits == 0 )
            {
                return std::nullopt;
            }
            line.remove_prefix( digits );
            return value;
        };
        if( !line.starts_with( '[' ) )
        {
            return std::nullopt;
        }
        line.remove_prefix( 1 );
        const std::optional<u32> done = number();
        if( !done || !line.starts_with( '/' ) )
        {
            return std::nullopt;
        }
        line.remove_prefix( 1 );
        const std::optional<u32> total = number();
        if( !total || !line.starts_with( ']' ) || *total == 0 || *done > *total )
        {
            return std::nullopt;
        }
        return build_progress{ .done = *done, .total = *total };
    }

    std::string_view preset_name( configuration config ) noexcept
    {
        return config == configuration::release ? "windows-release" : "windows-debug";
    }

    std::filesystem::path build_folder( const project_info& info, configuration config )
    {
        return info.folder / "out" / "build" / utf8_to_path( preset_name( config ) );
    }

    result<std::filesystem::path> executable_path( const project_info& info, configuration config, executable_kind kind, const messages& texts )
    {
        const char* config_name = config == configuration::release ? "Release" : "Debug";
        const char* file_name = kind == executable_kind::editor ? "editor_executable.txt" : "executable.txt";
        const std::filesystem::path record = build_folder( info, config ) / "ne_project" / config_name / file_name;
        const result<std::string> read = read_text_file( record );
        if( !read )
        {
            return make_error( texts.format( message_id::executable_record_missing, path_to_utf8( record ) ) );
        }
        const std::string& text = *read;
        const std::size_t first = text.find_first_not_of( " \t\r\n" );
        const std::string_view exe =
            first == std::string::npos ? std::string_view() : std::string_view( text ).substr( first, text.find_last_not_of( " \t\r\n" ) + 1 - first );
        if( exe.empty() )
        {
            return make_error( texts.format( message_id::executable_record_empty, path_to_utf8( record ) ) );
        }
        std::filesystem::path path = utf8_to_path( exe );
        path.make_preferred();
        return path;
    }

    background_build::background_build( project_info target, configuration config, const messages& texts, std::optional<executable_kind> after )
        : m_project( std::move( target ) ),
          m_config( config ),
          m_after( after ),
          m_texts( texts ),
          m_thread( [ this ]( std::stop_token token ) { work( token ); } )
    {
    }

    std::vector<std::string> background_build::take_output()
    {
        const std::lock_guard lock( m_mutex );
        return std::exchange( m_output, {} );
    }

    void background_build::push( std::string line )
    {
        const std::lock_guard lock( m_mutex );
        m_output.push_back( std::move( line ) );
    }

    void background_build::work( std::stop_token token )
    {
        const auto finish = [ this ]( std::string message, bool ok ) {
            push( std::move( message ) );
            m_succeeded = ok;
            m_finished = true;
        };
        push( m_texts.format( message_id::build_started, m_project.name, preset_name( m_config ) ) );
        auto built = build( m_project, m_config, m_texts, { .output = [ this ]( std::string_view line ) { push( std::string( line ) ); }, .stop = token } );
        if( !built )
        {
            finish( built.error().message, false );
            return;
        }
        if( built.value() != 0 )
        {
            finish( m_texts.format( message_id::build_failed, built.value() ), false );
            return;
        }
        if( !m_after )
        {
            finish( m_texts.format( message_id::build_succeeded ), true );
            return;
        }
        auto exe = executable_path( m_project, m_config, *m_after, m_texts );
        if( !exe )
        {
            finish( exe.error().message, false );
            return;
        }
        auto launched = launch( exe.value(), m_texts );
        finish( launched ? m_texts.format( message_id::launched, path_to_utf8( exe.value().filename() ) ) : launched.error().message, launched.has_value() );
    }

#if defined( _WIN32 )
    namespace
    {
        // C++ のツールのある Visual Studio の vcvars64.bat
        result<std::filesystem::path> find_vcvars( const messages& texts )
        {
            auto installation = visual_studio_property( "installationPath", texts );
            if( !installation )
            {
                return installation.error();
            }
            const std::filesystem::path vcvars = utf8_to_path( installation.value() ) / "VC" / "Auxiliary" / "Build" / "vcvars64.bat";
            if( !std::filesystem::exists( vcvars ) )
            {
                return make_error( texts.format( message_id::vcvars_missing, path_to_utf8( vcvars ) ) );
            }
            return vcvars;
        }

        struct handle
        {
            HANDLE value = nullptr;
            handle() = default;
            explicit handle( HANDLE h ) : value( h ) {}
            handle( const handle& ) = delete;
            handle& operator=( const handle& ) = delete;
            ~handle() { reset(); }
            void reset()
            {
                if( value && value != INVALID_HANDLE_VALUE )
                {
                    CloseHandle( value );
                }
                value = nullptr;
            }
        };

        // コマンドを動かして終わるまで待つ。options.output があれば出力(標準出力と標準エラー)を行にして渡し、無ければこのコンソールへ。
        // 子とその子孫(cmake・ninja・cl)はジョブにまとめ、止めたら全部を終わらせる
        result<int> run_process( std::wstring command_line, const std::filesystem::path& folder, const messages& texts, const build_options& options )
        {
            handle job( CreateJobObjectW( nullptr, nullptr ) );
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
            limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;   // ne_project が先に終わっても残さない
            if( !job.value || !SetInformationJobObject( job.value, JobObjectExtendedLimitInformation, &limits, sizeof( limits ) ) )
            {
                return make_error( texts.format( message_id::job_failed, GetLastError() ) );
            }

            STARTUPINFOW startup{};
            startup.cb = sizeof( startup );
            handle read_end;
            handle write_end;
            if( options.output )
            {
                SECURITY_ATTRIBUTES inherit{ .nLength = sizeof( SECURITY_ATTRIBUTES ), .lpSecurityDescriptor = nullptr, .bInheritHandle = TRUE };
                if( !CreatePipe( &read_end.value, &write_end.value, &inherit, 0 ) || !SetHandleInformation( read_end.value, HANDLE_FLAG_INHERIT, 0 ) )
                {
                    return make_error( texts.format( message_id::pipe_failed, GetLastError() ) );
                }
                startup.dwFlags = STARTF_USESTDHANDLES;
                startup.hStdInput = GetStdHandle( STD_INPUT_HANDLE );
                startup.hStdOutput = write_end.value;
                startup.hStdError = write_end.value;
            }

            PROCESS_INFORMATION info{};
            const DWORD flags = CREATE_SUSPENDED | ( options.output ? CREATE_NO_WINDOW : 0 );
            if( !CreateProcessW( nullptr, command_line.data(), nullptr, nullptr, TRUE, flags, nullptr, folder.c_str(), &startup, &info ) )
            {
                return make_error( texts.format( message_id::process_failed, GetLastError() ) );
            }
            handle process( info.hProcess );
            handle thread( info.hThread );
            AssignProcessToJobObject( job.value, process.value );
            ResumeThread( thread.value );
            write_end.reset();   // 子だけが持つ(子と孫が終わるとパイプが閉じ、読み終わる)

            std::atomic<bool> stopped = false;   // 止めるのは別のスレッド
            const std::stop_callback on_stop( options.stop, [ & ] {
                stopped = true;
                TerminateJobObject( job.value, 1 );
            } );
            if( options.output )
            {
                line_splitter lines( options.output );
                char buffer[ 4096 ];
                DWORD read = 0;
                while( ReadFile( read_end.value, buffer, sizeof( buffer ), &read, nullptr ) && read > 0 )
                {
                    lines.feed( std::string_view( buffer, read ) );
                }
                lines.flush();
            }
            WaitForSingleObject( process.value, INFINITE );
            if( stopped )
            {
                return make_error( texts.format( message_id::build_stopped ) );
            }
            DWORD code = 1;
            GetExitCodeProcess( process.value, &code );
            return static_cast<int>( code );
        }
    }

    result<int> build( const project_info& info, configuration config, const messages& texts, const build_options& options )
    {
        auto vcvars = find_vcvars( texts );
        if( !vcvars )
        {
            return vcvars.error();
        }
        // 格納先は ne_project が決める(-B。プリセットの binaryDir と同じ場所なので、Visual Studio で開いても同じビルドを使う)。
        // chcp 65001 で出力を UTF-8 にする(パスの日本語が化けない)。VSLANG で cl と link の出力の言語を texts に合わせる
        // (1041 は日本語、1033 は英語。Visual Studio にその言語が入っていなければ、入っている言語で出る)
        const std::wstring preset = utf8_to_wide( preset_name( config ) );
        const std::wstring binary = L"\"" + build_folder( info, config ).wstring() + L"\"";
        const std::wstring compiler_language = texts.language() == "ja" ? L"1041" : L"1033";
        std::wstring line = L"cmd.exe /d /s /c \"chcp 65001 >nul && set \"VSLANG=" + compiler_language + L"\" && \"" + vcvars.value().wstring() +
                            L"\" >nul && cmake --preset " + preset + L" -B " + binary + L" && cmake --build " + binary + L"\"";
        return run_process( std::move( line ), info.folder, texts, options );
    }

    result<int> run( const project_info& info, configuration config, executable_kind kind, const messages& texts )
    {
        auto built = build( info, config, texts );
        if( !built || built.value() != 0 )
        {
            return built;
        }
        auto exe = executable_path( info, config, kind, texts );
        if( !exe )
        {
            return exe.error();
        }
        if( !std::filesystem::exists( exe.value() ) )
        {
            return make_error( texts.format( message_id::executable_missing, path_to_utf8( exe.value() ) ) );
        }
        return run_process( L"\"" + exe.value().wstring() + L"\"", exe.value().parent_path(), texts, {} );
    }

    result<void> launch( const std::filesystem::path& executable, const messages& texts )
    {
        std::wstring command_line = L"\"" + executable.wstring() + L"\"";
        STARTUPINFOW startup{};
        startup.cb = sizeof( startup );
        PROCESS_INFORMATION info{};
        // コンソールのアプリでもコンソールの画面を出さない(GUI のアプリには関係しない)
        if( !CreateProcessW( nullptr, command_line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, executable.parent_path().c_str(), &startup,
                             &info ) )
        {
            return make_error( texts.format( message_id::launch_failed, path_to_utf8( executable ), GetLastError() ) );
        }
        CloseHandle( info.hThread );
        CloseHandle( info.hProcess );
        return {};
    }
#else
    result<int> build( const project_info&, configuration, const messages& texts, const build_options& )
    {
        return make_error( texts.format( message_id::build_windows_only ) );
    }

    result<int> run( const project_info&, configuration, executable_kind, const messages& texts )
    {
        return make_error( texts.format( message_id::run_windows_only ) );
    }

    result<void> launch( const std::filesystem::path&, const messages& texts )
    {
        return make_error( texts.format( message_id::launch_windows_only ) );
    }
#endif
}
