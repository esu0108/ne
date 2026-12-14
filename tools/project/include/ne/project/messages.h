#pragma once

// ne_project が人に見せる文(ビルドの状態の行とエラー)。言語ごとの表(英語と日本語)を持ち、言語を選んで引く。
// ランチャーは今の言語で作り、ライブラリの関数に渡す。表の無い言語は英語(ランチャーの text_catalog と同じ選び方)。
//
//   const project::messages texts( "ja" );
//   texts.format( project::message_id::build_started, name, preset );   // "--- my_game: ビルドします(windows-release)"

#include "ne/core/types.h"

#include <array>
#include <cstddef>
#include <format>
#include <string>
#include <string_view>

namespace ne::project
{
    // 文の種類。コメントの「引数」は format() に渡す値の順
    enum class message_id : u16
    {
        build_started,               // ビルドを始めた行(引数: 名前、プリセット。先頭は "---" で、classify_line() が区切りの行とみなす)
        build_succeeded,             // ビルドに成功した
        build_failed,                // ビルドに失敗した(引数: 終了コード)
        build_stopped,               // ビルドを止めた
        launched,                    // 実行ファイルを起動した(引数: 実行ファイルの名前)
        executable_record_missing,   // 実行ファイルの記録が無い(引数: 記録のファイル)
        executable_record_empty,     // 実行ファイルの記録が空(引数: 記録のファイル)
        executable_missing,          // 実行ファイルが無い(引数: 実行ファイル)
        launch_failed,               // 起動できない(引数: 実行ファイル、エラーコード)
        vcvars_missing,              // vcvars64.bat が無い(引数: そのパス)
        job_failed,                  // ジョブを作れない(引数: エラーコード)
        pipe_failed,                 // 出力のパイプを作れない(引数: エラーコード)
        process_failed,              // プロセスを起動できない(引数: エラーコード)
        build_windows_only,          // ビルドは Windows だけ
        run_windows_only,            // 実行は Windows だけ
        launch_windows_only,         // 起動は Windows だけ
        program_files_missing,       // 環境変数 ProgramFiles(x86) が無い
        vswhere_missing,             // vswhere.exe が無い(Visual Studio が入っていない)
        vswhere_failed,              // vswhere.exe を動かせない
        visual_studio_missing,       // C++ のツールのある Visual Studio が無い
        visual_studio_windows_only,  // Visual Studio を探すのは Windows だけ(引数: 探した値)
        vscode_missing,              // VS Code が無い
        visual_studio_hint,          // Visual Studio が無いときに、VS Code も選べると添える(引数: 無い理由)
        devenv_missing,              // devenv.exe が無い(引数: そのパス)
        ide_launch_failed,           // IDE を起動できない(引数: IDE の名前、実行ファイル、エラーコード)
        ide_windows_only,            // IDE で開くのは Windows だけ(引数: IDE の名前)
        list_separator,              // 知らない値のエラーに添える一覧の区切り(「・」か ", ")
        font_missing,                // フォントが無い(引数: フォントのファイル)
        unknown_module,              // 知らない追加モジュール(引数: id、使える id の一覧)
        unknown_language,            // 知らない言語(引数: タグ、使えるタグの一覧)
        no_language,                 // ゲームの言語を 1 つも選んでいない
        invalid_name,                // プロジェクトの名前に使えない字がある(引数: 名前)
        not_folder,                  // フォルダではない(引数: パス)
        folder_not_empty,            // フォルダが空ではない(引数: フォルダ)
        folder_create_failed,        // フォルダを作れない(引数: フォルダ、理由)
        file_write_failed,           // ファイルを書けない(引数: ファイル)
        font_copy_failed,            // フォントをコピーできない(引数: ファイル、理由)
        not_project,                 // ne のプロジェクトではない(引数: project.nproj の名前、フォルダ)
        invalid_project_name,        // project.nproj の name が正しくない(引数: project.nproj のパス、name の値)
        image_unreadable,            // 画像として読めない
        image_too_large,             // 画像が大きすぎる(引数: 幅、高さ、上限)
        image_decode_failed,         // 画像を展開できない
        image_open_failed,           // 画像のファイルを開けない(引数: ファイル)
        image_error_in_file,         // 画像のエラーにファイルを添える(引数: 理由、ファイル)
        ico_header_broken,           // .ico の画像の見出しが壊れている
        ico_format_unsupported,      // .ico の画像の形式に対応していない(引数: ビット数)
        ico_data_short,              // .ico の画像のデータが足りない
        ico_directory_broken,        // .ico の目次が壊れている
        ico_no_image,                // .ico に読める画像が無い
        icon_image_empty,            // アイコンにする画像が空
        icon_png_failed,             // アイコンの PNG を作れない
        count,                       // 種類の数(番兵)
    };

    class messages
    {
    public:
        static constexpr std::array<std::string_view, 2> languages = { "en", "ja" };   // 表のある言語(表の列の順。先頭が既定)
        using localized = std::array<std::string_view, languages.size()>;            // 言語ごとの 1 つの文(languages の順)

        messages() = default;   // 英語
        // language_tag は BCP 47 のタグ。詳しいタグから順に短くして(ne::language_fallbacks())表のある言語を探し、無ければ英語
        explicit messages( std::string_view language_tag );

        std::string_view language() const noexcept { return languages[ m_column ]; }   // 選んだ表の言語("en" か "ja")
        std::size_t column() const noexcept { return m_column; }                       // 選んだ表の列(languages の番号)
        std::string_view text( message_id id ) const noexcept;
        std::string_view choose( const localized& per_language ) const noexcept { return per_language[ m_column ]; }   // 選んだ言語の文

        // テキストを std::format の書き方として使う({} を埋める)
        template <class... Args>
        std::string format( message_id id, const Args&... args ) const
        {
            return std::vformat( text( id ), std::make_format_args( args... ) );
        }

    private:
        std::size_t m_column = 0;
    };
}
