#include "ne/project/messages.h"

#include "ne/core/language.h"

#include <algorithm>
#include <array>
#include <string>

namespace ne::project
{
    namespace
    {
        // 1 つの文(言語ごとの文は messages::languages の順: 英語、日本語)
        struct entry
        {
            message_id id;
            messages::localized texts;
        };

        // message_id の順に並べる(順は static_assert で確認する)
        constexpr std::array table = {
            entry{ message_id::build_started, { "--- {}: Building ({})", "--- {}: ビルドします({})" } },
            entry{ message_id::build_succeeded, { "Build succeeded", "ビルドしました" } },
            entry{ message_id::build_failed, { "Build failed (exit code {})", "ビルドに失敗しました(終了コード {})" } },
            entry{ message_id::build_stopped, { "Build stopped", "ビルドを止めました" } },
            entry{ message_id::launched, { "Launched: {}", "起動しました: {}" } },
            entry{ message_id::executable_record_missing,
                   { "The executable record is missing: {} (call ne_project_executable() in CMakeLists.txt; add EDITOR for the editor)",
                   "実行ファイルの記録がありません: {}(CMakeLists.txt で ne_project_executable() を呼んでください。エディタは EDITOR を付ける)" } },
            entry{ message_id::executable_record_empty, { "The executable record is empty: {}", "実行ファイルの記録が空です: {}" } },
            entry{ message_id::executable_missing, { "The executable does not exist: {}", "実行ファイルがありません: {}" } },
            entry{ message_id::launch_failed, { "Cannot launch: {} (error {})", "起動できません: {}(エラー {})" } },
            entry{ message_id::vcvars_missing, { "vcvars64.bat does not exist: {}", "vcvars64.bat がありません: {}" } },
            entry{ message_id::job_failed, { "Cannot create a job object (error {})", "ジョブを作れません(エラー {})" } },
            entry{ message_id::pipe_failed, { "Cannot create the output pipe (error {})", "出力のパイプを作れません(エラー {})" } },
            entry{ message_id::process_failed, { "Cannot start the process (error {})", "プロセスを起動できません(エラー {})" } },
            entry{ message_id::build_windows_only, { "Building is available only on Windows", "ビルドは Windows だけです" } },
            entry{ message_id::run_windows_only, { "Running is available only on Windows", "実行は Windows だけです" } },
            entry{ message_id::launch_windows_only, { "Launching is available only on Windows", "起動は Windows だけです" } },
            entry{ message_id::program_files_missing, { "ProgramFiles(x86) is not set", "ProgramFiles(x86) がありません" } },
            entry{ message_id::vswhere_missing, { "Visual Studio was not found (vswhere.exe is missing). Install Visual Studio 2022 or later",
                   "Visual Studio が見つかりません(vswhere.exe がありません)。Visual Studio 2022 以降を入れてください" } },
            entry{ message_id::vswhere_failed, { "Cannot run vswhere.exe", "vswhere.exe を動かせません" } },
            entry{ message_id::visual_studio_missing, { "No Visual Studio with the C++ tools (\"Desktop development with C++\") was found",
                   "C++ のツール(「C++ によるデスクトップ開発」)のある Visual Studio が見つかりません" } },
            entry{ message_id::visual_studio_windows_only, { "Visual Studio can be found only on Windows ({})",
                   "Visual Studio を探すのは Windows だけです({})" } },
            entry{ message_id::vscode_missing, { "VS Code was not found. Install VS Code, or choose Visual Studio as the code editor in Settings",
                   "VS Code が見つかりません。VS Code を入れるか、設定のコードエディタで Visual Studio を選んでください" } },
            entry{ message_id::visual_studio_hint, { "{}. You can also choose VS Code as the code editor in Settings", "{}。設定のコードエディタで VS Code も選べます" } },
            entry{ message_id::devenv_missing, { "devenv.exe does not exist: {}", "devenv.exe がありません: {}" } },
            entry{ message_id::ide_launch_failed, { "Cannot start {}: {} (error {})", "{} を起動できません: {}(エラー {})" } },
            entry{ message_id::ide_windows_only, { "Opening in {} is available only on Windows", "{} で開くのは Windows だけです" } },
            entry{ message_id::list_separator, { ", ", "・" } },
            entry{ message_id::font_missing, { "The font does not exist: {}", "フォントがありません: {}" } },
            entry{ message_id::unknown_module, { "Unknown module: {} ({})", "知らない追加モジュールです: {}({})" } },
            entry{ message_id::unknown_language, { "Unknown language: {} ({})", "知らない言語です: {}({})" } },
            entry{ message_id::no_language, { "Choose at least one language for the game", "ゲームが対応する言語を 1 つ以上選んでください" } },
            entry{ message_id::invalid_name, { "The project name has characters that cannot be used: {} (start with a letter; use only letters, digits, _ and -)",
                   "プロジェクトの名前に使えない字があります: {}(英字で始まり、英数字・_・- だけ)" } },
            entry{ message_id::not_folder, { "Not a folder: {}", "フォルダではありません: {}" } },
            entry{ message_id::folder_not_empty, { "The folder is not empty: {}", "フォルダが空ではありません: {}" } },
            entry{ message_id::folder_create_failed, { "Cannot create the folder: {} ({})", "フォルダを作れません: {} ({})" } },
            entry{ message_id::file_write_failed, { "Cannot write the file: {}", "ファイルを書けません: {}" } },
            entry{ message_id::font_copy_failed, { "Cannot copy the font: {} ({})", "フォントをコピーできません: {} ({})" } },
            entry{ message_id::not_project, { "Not an ne project ({} is missing): {}", "ne のプロジェクトではありません({} がありません): {}" } },
            entry{ message_id::invalid_project_name, { "The name in {} is not valid: \"{}\"", "{} の name が正しくありません: \"{}\"" } },
            entry{ message_id::image_unreadable, { "Cannot read it as an image (PNG, JPEG, BMP, TGA, GIF and ICO can be used)",
                   "画像として読めません(PNG・JPEG・BMP・TGA・GIF・ICO が使えます)" } },
            entry{ message_id::image_too_large, { "The image is too large: {}x{} (width and height up to {})", "画像が大きすぎます: {}x{}(幅と高さは {} まで)" } },
            entry{ message_id::image_decode_failed, { "Cannot decode the image", "画像を展開できません" } },
            entry{ message_id::image_open_failed, { "Cannot open the image: {}", "画像を開けません: {}" } },
            entry{ message_id::image_error_in_file, { "{}: {}", "{}: {}" } },
            entry{ message_id::ico_header_broken, { "The image header in the .ico is broken", ".ico の画像の見出しが壊れています" } },
            entry{ message_id::ico_format_unsupported, { "The image format in the .ico is not supported ({}-bit; use a 32-bit or 24-bit BMP, or PNG)",
                   ".ico の画像の形式に対応していません({}bit。32bit か 24bit の BMP、または PNG)" } },
            entry{ message_id::ico_data_short, { "The image data in the .ico is too short", ".ico の画像のデータが足りません" } },
            entry{ message_id::ico_directory_broken, { "The .ico directory is broken", ".ico の目次が壊れています" } },
            entry{ message_id::ico_no_image, { "The .ico has no readable image", ".ico に読める画像がありません" } },
            entry{ message_id::icon_image_empty, { "The icon image is empty", "アイコンの画像が空です" } },
            entry{ message_id::icon_png_failed, { "Cannot create the icon PNG", "アイコンの PNG を作れません" } },
        };

        constexpr bool in_order()
        {
            for( std::size_t i = 0; i < table.size(); ++i )
            {
                if( static_cast<std::size_t>( table[ i ].id ) != i )
                {
                    return false;
                }
            }
            return table.size() == static_cast<std::size_t>( message_id::count );
        }
        static_assert( in_order(), "表は message_id の順に、すべてを並べる" );
    }

    messages::messages( std::string_view language_tag )
    {
        for( const std::string& tag : language_fallbacks( language_tag ) )
        {
            if( const auto found = std::ranges::find( languages, tag ); found != languages.end() )
            {
                m_column = static_cast<std::size_t>( found - languages.begin() );
                return;
            }
        }
    }

    std::string_view messages::text( message_id id ) const noexcept
    {
        return choose( table[ static_cast<std::size_t>( id ) ].texts );
    }
}
