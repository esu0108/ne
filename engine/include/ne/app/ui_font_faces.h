#pragma once

// app::ui_font_faces: .nss の @font-face { font-family: 系統; src: "fonts/Title.ttf"; } のフォントを読み、系統に足す
// (ui_screen とエディタのプレビューが使う)。
//
//   app::ui_font_faces faces( rt.assets(), rt.jobs(), &m_fonts.library() );   // base: コピーして使う系統(無ければ nullptr)
//   doc.set_fonts( faces.library() );
//   faces.request( sheets, "ui/main.nui" );   // スタイルシートを読み直したら、そのつど
//   faces.update();                           // 毎フレーム: 読み終わったフォントを足す(base が変わったらコピー直す)
//
// - library() は base の系統をコピーしたものに、@font-face の系統を足したもの(既定の系統は base の既定。無い字はそのフォントで出る)
// - src は assets/ からのパス(アセットの元のファイルの名前)。アセットに無ければログに出す
// - 一度読んだフォントは、@font-face を消しても持っておく(系統からは外す)
// ゲームスレッドで使う。壊す順: library() を使う document を先に壊す

#include "ne/core/types.h"
#include "ne/ui/font.h"
#include "ne/ui/font_library.h"
#include "ne/ui/style_sheet.h"

#include <span>
#include <string_view>
#include <vector>

namespace ne::asset
{
    class asset_database;
}

namespace ne::job
{
    class scheduler;
}

namespace ne::app
{
    class ui_font_faces final : non_copyable
    {
    public:
        ui_font_faces( const asset::asset_database& assets, job::scheduler& jobs, const ui::font_library* base );
        ~ui_font_faces();
        ui_font_faces( ui_font_faces&& ) = delete;
        ui_font_faces& operator=( ui_font_faces&& ) = delete;

        const ui::font_library& library() const noexcept { return m_library; }
        // sheets の @font-face を使う(新しいものは読み始める。owner はログに出す名前)
        void request( std::span<const ui::style_sheet* const> sheets, std::string_view owner );
        bool update();   // フォントの系統を更新する(作り直したら true)

    private:
        struct loaded
        {
            std::string source;
            ui::font_asset font;
        };
        void rebuild();

        // 並びの逆の順に壊れる: 系統(フォントを参照する)→ 読んだもの → 置き場
        const asset::asset_database& m_assets;
        ui::font_assets m_fonts;
        std::vector<loaded> m_loaded;
        std::vector<ui::font_face> m_faces;   // 今使う @font-face
        const ui::font_library* m_base;
        u64 m_base_version = 0;
        std::size_t m_ready = 0;   // 系統に足した時点の、読み終わった数
        bool m_dirty = true;
        ui::font_library m_library;
    };
}
