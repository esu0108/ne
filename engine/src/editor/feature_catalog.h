#pragma once

// レンダーパイプラインの機能の種類の見せ方(エディタ用): 表示名・一行の説明・アイコン・グループ。
//
//   const feature_look look = describe_feature( "ne.bloom", texts );   // 「ブルーム」「明るい所をにじませる」sparkles、camera
//
// - 表示名と説明はテキストの表(editor_texts の "feature.<種類>.title" / ".summary")。アイコンとグループはこのファイルの表
// - 表に無い種類(ゲームが足した機能など)は、表示名が種類の名前、説明なし、汎用のアイコン、グループ other
// - フェーズの表示名は phase_title()("phase.<フェーズ>")、フェーズの役目のグループは phase_group()
// - グループの色はテーマの変数 $group-<名前>(editor_theme.h)。feature_group_style() の規則をスタイルシートに足し、
//   group_class()(アイコンの下地と色)・group_line_class()(左の線の色)を要素に付ける

#include "ne/core/types.h"
#include "ne/editor/text_catalog.h"
#include "ne/render/render_feature.h"

#include <span>
#include <string>
#include <string_view>

namespace ne::editor
{
    // 足す機能を選ぶときの見出しの順
    enum class feature_group : u8
    {
        scene,      // シーンの転送・不透明物
        lighting,   // 光と影
        camera,     // カメラの効果(ポストプロセス)
        output,     // 画面への出力・UI
        tools,      // エディタの機能
        debug,      // デバッグの表示
        other,      // 表に無い種類
    };
    inline constexpr u32 feature_group_count = 7;

    struct feature_look
    {
        std::string type;
        std::string title;     // 表示名(無ければ種類の名前)
        std::string summary;   // 一行の説明(無ければ空)
        std::string_view icon = "layers";
        feature_group group = feature_group::other;
        bool known = false;    // 表にある種類
    };

    feature_look describe_feature( std::string_view type, const text_catalog& texts );
    std::string_view group_title( feature_group group, const text_catalog& texts ) noexcept;
    std::string_view group_name( feature_group group ) noexcept;   // スタイルのクラスの名前の後ろ(例: "lighting")
    std::string_view phase_title( render::render_phase phase, const text_catalog& texts ) noexcept;
    feature_group phase_group( render::render_phase phase ) noexcept;   // フェーズの役目(見出しの線の色)

    std::string group_class( feature_group group );        // "fg-<名前>"
    std::string group_line_class( feature_group group );   // "fg-line-<名前>"
    std::string_view feature_group_style() noexcept;       // 上の 2 つの規則(themed() に通して読む)

    std::span<const std::string_view> known_feature_types() noexcept;   // 表にある種類(テスト用)
}
