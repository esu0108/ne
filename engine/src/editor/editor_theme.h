#pragma once

// エディタの色(暗い見た目)。スタイルシート(.nss)は変数 $名前 で、C++ で作るウィジェット(入力フィールドの文字・カーソル)と C++ で描く絵(音の波形など)は theme:: の色で使う。
//
//   m_sheet = shared_style_sheet( m_doc, "editor_console.nss", style );   // themed() で変数を前に付けて登録する(shared_style_sheet.h)
//   ui::text_field_options options = editor_field_options( 12.0f, m_clipboard, m_texts( "console.search" ) );
//
// 文字: $text(強い)・$text-body・$text-field(入力フィールド)・$text-label(項目の名前)・$text-muted・$text-faint・$text-off(消した)
// 青: $accent・$accent-40 / $accent-33 / $accent-14(透かし)・$accent-text(青い文字)・$accent-light
// マーク: $warning・$error、軸: $axis-x・$axis-y・$axis-z
// 面: $field(入力フィールド)・$border・$bar(タイトルバーとステータスバー)・$hover・$hover-soft・$hover-faint(乗ったとき・下地)
// レンダーパイプラインの機能のグループ(feature_catalog.h): $group-<名前>(文字・線)・$group-<名前>-bg(下地)

#include "ne/ui/draw_list.h"
#include "ne/ui/text_field.h"

#include <string>
#include <string_view>

namespace ne::editor
{
    namespace theme
    {
        inline constexpr ui::color text = ui::color::rgb( 0xE6E8EB );
        inline constexpr ui::color text_body = ui::color::rgb( 0xC9CDD6 );
        inline constexpr ui::color text_field = ui::color::rgb( 0xD4D8E0 );
        inline constexpr ui::color text_muted = ui::color::rgb( 0x8D93A1 );
        inline constexpr ui::color text_off = ui::color::rgb( 0x5B6270 );
        inline constexpr ui::color accent = ui::color::rgb( 0x4C8DFF );
        inline constexpr ui::color accent_33 = ui::color::rgba( 0x4C8DFF33 );
        inline constexpr ui::color selection = ui::color::rgba( 0x4C8DFF66 );
        inline constexpr ui::color border = ui::color::rgb( 0x2A2E37 );

        inline constexpr std::string_view variables =
            "$text: #e6e8eb; $text-body: #c9cdd6; $text-field: #d4d8e0; $text-label: #a9afbb; $text-muted: #8d93a1; $text-faint: #6b7180; "
            "$text-off: #5b6270; $accent: #4c8dff; $accent-40: #4c8dff40; $accent-33: #4c8dff33; $accent-14: #4c8dff14; $accent-text: #8fb4ff; "
            "$accent-light: #6ea8ff; $warning: #e5c07b; $error: #ef6b73; $axis-x: #ef6b73; $axis-y: #7fd17f; $axis-z: #6ea8ff; $field: #0f1115; "
            "$border: #2a2e37; $bar: #15171c; $hover: #ffffff14; $hover-soft: #ffffff0a; $hover-faint: #ffffff0d; "
            "$group-scene: #5fd0a6; $group-scene-bg: #3fb68b26; $group-lighting: #e5c07b; $group-lighting-bg: #e5c07b26; "
            "$group-camera: #f09a76; $group-camera-bg: #e8845c26; $group-output: #b0a4ff; $group-output-bg: #9b8cff26; "
            "$group-tools: #8fb4ff; $group-tools-bg: #4c8dff26; $group-debug: #8d93a1; $group-debug-bg: #ffffff14; "
            "$group-other: #a9afbb; $group-other-bg: #ffffff14;";
    }

    // スタイルシートの前に色の変数を付ける(改行を足さないので、警告の行の番号は元の文のまま)
    inline std::string themed( std::string_view style ) { return std::string( theme::variables ) + std::string( style ); }

    // エディタの入力フィールド(文字・カーソル・選んだ所・空のときの文字の色)。board はコピー・貼り付け(nullptr ならしない)
    inline ui::text_field_options editor_field_options( float size, ui::clipboard* board, std::string_view placeholder = {} )
    {
        ui::text_field_options options{ .placeholder = std::string( placeholder ) };
        options.board = board;
        options.text.size = size;
        options.text.style.fill = theme::text_field;
        options.placeholder_color = theme::text_off;
        options.caret = theme::text;
        options.selection = theme::selection;
        return options;
    }
}
