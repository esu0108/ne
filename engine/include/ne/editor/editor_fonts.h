#pragma once

// エディタの UI のフォント: Noto Sans の系統だけを使う(ゲームのフォントとは別。OS のフォントにはよらない)。
// ファイルは CMake の ne_deploy_editor() が、エディタの実行ファイルの隣の editor/fonts/ に置く(言語とフォントの表
// ne/core/language_catalog.h のフォントを全部。エディタは自分のテキストと、ユーザーが書いた名前をどの言語でも出すので絞らない)。
// エディタは置いてあるものを読んで ui::font_library の 1 つの系統に足し、UI の言語(設定。既定は OS の言語)を選ぶ。並べる順は font_library の決まり
// (UI の言語の CJK のフォント → Noto Sans → ほかの CJK。漢字は同じ文字でも言語で字形が違うので、言語のものを先に)。
// 言語・フォントを足すのは cmake/ne_languages.cmake の表

#include "ne/core/language_catalog.h"
#include "ne/core/types.h"
#include "ne/ui/font_library.h"

#include <filesystem>
#include <memory>
#include <span>
#include <string_view>

namespace ne::job
{
    class scheduler;
}

namespace ne::editor
{
    // エディタのフォントのフォルダ(<実行ファイルのフォルダ>/editor/fonts)
    std::filesystem::path editor_font_directory();

    // ツール(エディタ・ランチャー)の UI のフォント: editor/fonts/ に置いてあるものをワーカーで読み、library() の系統 family に足す。
    // 言語は OS の UI の言語。UI には初めから library() を渡しておく(読み終わって足すと並べ直す)。無ければ字の無い UI(ログに出す)
    //
    //   editor::editor_fonts fonts( rt.jobs() );
    //   gui.set_fonts( fonts.library() );
    //   // 毎フレーム(ゲームスレッド)
    //   fonts.update();
    class editor_fonts final : non_copyable
    {
    public:
        // language: UI の言語(BCP 47。漢字の字形を選ぶ)。空なら OS の UI の言語
        explicit editor_fonts( job::scheduler& jobs, std::string_view family = "ne.editor", std::string_view language = {} );
        ~editor_fonts();   // 読んでいる途中なら待ってから壊す

        const ui::font_library& library() const noexcept { return m_library; }
        void update();   // 読み終わったフォントを系統に足す
        void set_language( std::string_view language );   // UI の言語を変える(空なら OS の言語。library() を使う UI は並べ直す)

    private:
        class loading;
        job::scheduler& m_jobs;
        std::string m_family;
        std::unique_ptr<loading> m_loading;
        ui::font_library m_library;   // m_loading のフォントを指す(先に壊れる)
        bool m_added = false;
    };
}
