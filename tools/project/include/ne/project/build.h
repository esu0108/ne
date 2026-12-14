#pragma once

// プロジェクトのビルドと起動(Windows だけ)。
//
// build(): Visual Studio を探し(vswhere)、開発者の環境(vcvars64.bat)で cmake --preset <プリセット> -B <build_folder()> と
// cmake --build <build_folder()> を動かす。出力は行ごとに受け取るか、そのままコンソールへ流す。止められる。
// 起動する実行ファイルは、CMake が書き出したもの(雛形の CMakeLists.txt の ne_project_executable()。executable_path())。
// 実行ファイルはゲームとエディタの 2 つ(executable_kind)。background_build はビルド(と起動)を別のスレッドで動かす。

#include "ne/core/types.h"
#include "ne/project/messages.h"
#include "ne/project/project.h"

#include <atomic>
#include <functional>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace ne::project
{
    enum class configuration
    {
        debug,
        release,
    };
    std::string_view preset_name( configuration config ) noexcept;   // windows-debug / windows-release(雛形の CMakePresets.json)
    std::filesystem::path build_folder( const project_info& info, configuration config );   // ビルドのフォルダ(<プロジェクトのフォルダ>/out/build/<プリセット>)
    enum class executable_kind
    {
        game,     // ne_project_executable( <target> )
        editor,   // ne_project_executable( <target> EDITOR )
    };
    // ビルドした実行ファイル。構成のときに CMake が書き出した <build_folder()>/ne_project/<Debug|Release>/executable.txt
    // (エディタは editor_executable.txt)を読む
    result<std::filesystem::path> executable_path( const project_info& info, configuration config, executable_kind kind = executable_kind::game,
                                                   const messages& texts = {} );

    // ビルドの出力の 1 行(UTF-8。改行は含まない)を受け取る。build() を呼んだスレッドで呼ぶ
    using output_sink = std::function<void( std::string_view line )>;

    // 届いたバイト列を行に分けて sink に渡す(\n か \r\n で区切る。途中で切れて届いた行はつなぐ。最後の行は flush())
    class line_splitter
    {
    public:
        explicit line_splitter( output_sink sink ) : m_sink( std::move( sink ) ) {}
        void feed( std::string_view bytes );
        void flush();

    private:
        output_sink m_sink;
        std::string m_pending;
    };

    // ビルドの出力の 1 行の種類(ランチャーが色を分け、数える)。MSVC・clang・CMake・ninja の書き方を見る
    enum class line_kind
    {
        normal,
        note,      // background_build の区切り(--- で始まる)
        warning,   // 警告の行(「: warning」「CMake Warning」を含む)
        error,     // 「: error」「: fatal error」「CMake Error」「FAILED:」
    };
    line_kind classify_line( std::string_view line ) noexcept;

    // ninja の進み具合(行の先頭の [done/total])
    struct build_progress
    {
        u32 done = 0;
        u32 total = 0;
        float fraction() const noexcept { return total == 0 ? 0.0f : static_cast<float>( done ) / static_cast<float>( total ); }
        friend bool operator==( const build_progress&, const build_progress& ) = default;
    };
    std::optional<build_progress> parse_progress( std::string_view line ) noexcept;   // 「[n/m]」で始まる行から進み具合を読む(始まらなければ無し)

    struct build_options
    {
        output_sink output;     // 出力の行を受け取る関数(空なら、このプロセスのコンソールへそのまま流す)
        std::stop_token stop;   // 止めると cmake を終わらせ、build() は「止めました」のエラーを返す
    };

    // ビルドする。戻り値は cmake の終了コード(0 なら成功)。Visual Studio が無いなどで動かせなければエラー。
    // texts はエラーの文の言語。cl と link の出力の言語もこれに合わせる(VSLANG。Visual Studio にその言語が入っていなければ、入っている言語)
    result<int> build( const project_info& info, configuration config, const messages& texts, const build_options& options = {} );
    // ビルドしてから kind の実行ファイルを起動し、終わるまで待つ。戻り値はその終了コード(ビルドに失敗したらビルドの終了コード)
    result<int> run( const project_info& info, configuration config, executable_kind kind = executable_kind::game, const messages& texts = {} );
    // 実行ファイルを起動し、待たずに戻る(ランチャーがゲームとエディタを開く)。コンソールのアプリでもコンソールの画面は出さない
    result<void> launch( const std::filesystem::path& executable, const messages& texts = {} );

    // ビルド(と、成功したら起動)を別のスレッドで動かす(ランチャーとエディタ)。出力は行ごとにためて take_output() で引き取る。
    // 最後に結果の行(「ビルドしました」・失敗の理由など)を足してから finished() になる。壊すと止めて待つ
    class background_build final : non_copyable
    {
    public:
        // texts: 出力に足す行とエラーの文の言語。after: ビルドに成功したら起動する実行ファイル(launch()。待たない)。無ければビルドだけ
        background_build( project_info target, configuration config, const messages& texts, std::optional<executable_kind> after = std::nullopt );

        void stop() { m_thread.request_stop(); }   // 止める(finished() になるのは少し後)
        bool finished() const noexcept { return m_finished; }
        bool succeeded() const noexcept { return m_succeeded; }   // 成功した(finished() の後に意味がある)
        std::vector<std::string> take_output();   // 前に引き取った後に届いた出力の行

    private:
        void work( std::stop_token token );
        void push( std::string line );

        project_info m_project;
        configuration m_config;
        std::optional<executable_kind> m_after;
        messages m_texts;
        std::mutex m_mutex;
        std::vector<std::string> m_output;
        std::atomic<bool> m_succeeded = false;
        std::atomic<bool> m_finished = false;
        std::jthread m_thread;   // 最後に作り、最初に壊す(止めて待つ)
    };
}
