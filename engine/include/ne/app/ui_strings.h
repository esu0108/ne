#pragma once

// app::ui_strings: ゲームの UI の文字の表。assets/strings/<言語>.ntxt(ゲームが対応する言語ごと)を読み、ui::string_table に入れる。
//
//   app::ui_strings strings( rt, languages, &m_fonts );   // languages の最初が頼りの言語(訳の無いキーはこの言語で)
//   auto screen = app::ui_screen::create( rt, "ui/main.nui", &m_fonts.library(), &strings.table() );   // "@キー" を訳す
//   strings.set_language( "ja" );                          // 文字とフォントの言語を一緒に切り替える
//   strings.text( "hud.stop" );                            // C++ で書く文字(無ければ "@hud.stop")
//   strings.format( "hud.score", { { "points", "120" } } ); // {points} を埋める(ui::format_string())
//   strings.update();                                      // 毎フレーム: 書き換えた .ntxt を読み直す(エディタからプレイするときだけ)
//
// - 表の無い言語はログに出す(その言語のときは頼りの言語で出す)。書き間違いの行もログに出して飛ばす
// ゲームスレッドで使う

#include "ne/app/asset_reloader.h"
#include "ne/core/types.h"
#include "ne/ui/string_table.h"

#include <initializer_list>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne::app
{
    class runtime;
    class ui_fonts;

    class ui_strings final : non_copyable
    {
    public:
        // fonts があれば set_language() でフォントの言語も替える
        ui_strings( const asset::asset_database& assets, asset_reloader* reloader, std::span<const std::string_view> languages, ui_fonts* fonts = nullptr );
        ui_strings( runtime& rt, std::span<const std::string_view> languages, ui_fonts* fonts = nullptr );
        ~ui_strings();
        ui_strings( ui_strings&& ) = delete;
        ui_strings& operator=( ui_strings&& ) = delete;

        const ui::string_table& table() const noexcept { return m_table; }
        void set_language( std::string_view tag );
        const std::string& language() const noexcept { return m_language; }   // 今の言語(set_language() に渡したもの)
        std::string text( std::string_view key ) const;                       // キーのテキスト(今の言語 → フォールバックの言語 → "@キー" の順に探す)
        std::string format( std::string_view key, std::initializer_list<ui::string_arg> args ) const;
        void update();   // 書き換えた表を読み直す

        static std::string source_of( std::string_view tag );   // 言語の .ntxt のファイルの名前("strings/<言語>.ntxt")

    private:
        struct file
        {
            std::string language;
            const asset::asset_entry* entry = nullptr;
            asset_watch watch;
            bool dirty = false;
        };
        void read( file& f );

        asset_reloader* m_reloader;
        ui_fonts* m_fonts;
        ui::string_table m_table;
        std::vector<std::unique_ptr<file>> m_files;   // 監視の関数が指すので動かさない
        std::string m_language;
    };
}
