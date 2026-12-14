#pragma once

// app::ui_fonts: 画面の UI のフォント。ne の言語とフォントの表(ne/core/language_catalog.h)のうち、アセットの fonts/ にあるものを
// 読み、読み終わったものから系統(既定 "body")に足す。
//
//   app::ui_fonts fonts( rt );
//   doc.set_fonts( fonts.library() );   // 系統と言語が変わると document が並べ直す
//   fonts.update();                     // 毎フレーム(ゲームスレッド)
//
// - 足す順は表の順。言語を付けたフォントは、その言語のときに先に使う(font_library::add())
// - 自分で選んだフォントを使うなら、library() に直接足す
// - 壊す順: このフォントを使う document を先に壊す(library() はフォントを参照する)

#include "ne/core/types.h"
#include "ne/ui/font.h"
#include "ne/ui/font_library.h"

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne::job
{
    class scheduler;
}

namespace ne::app
{
    class runtime;

    class ui_fonts final : non_copyable
    {
    public:
        ui_fonts( const asset::asset_database& assets, job::scheduler& jobs, std::string_view family = "body" );
        explicit ui_fonts( runtime& rt, std::string_view family = "body" );
        ~ui_fonts();
        ui_fonts( ui_fonts&& ) = delete;
        ui_fonts& operator=( ui_fonts&& ) = delete;

        void update();   // 読み終わったフォントを系統に足す
        ui::font_library& library() noexcept { return m_library; }
        void set_language( std::string_view tag ) { m_library.set_language( tag ); }   // 言語を変える(BCP 47。言語に合うフォントを先に使う)
        std::size_t count() const noexcept { return m_loading.size(); }   // 読むフォントの数(アセットにあったもの)
        bool ready() const noexcept;   // すべてのフォントを系統に足した

    private:
        struct loading
        {
            ui::font_asset font;
            std::span<const std::string_view> languages;
            bool added = false;
        };

        // 並びの逆の順に壊れる: 系統(フォントを参照する)→ 読んでいるもの → 置き場
        ui::font_assets m_fonts;
        std::vector<loading> m_loading;
        ui::font_library m_library;
        std::string m_family;
    };
}
