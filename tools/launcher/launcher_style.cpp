// ランチャーの見た目(.nss)。要素の木(.nui)とページが共有するものは launcher_view.cpp
#include "launcher_view.h"

namespace launcher
{
    // 見た目。字の色は文字の要素にだけ書く(先祖に書くと受け継がれ、入力フィールドの薄い字の色を上書きするため)。
    // 線は 1px の要素(.divider)で引く(枠線は四辺まとめてしか書けない)
    constexpr std::string_view style_text = R"nss(
$bg: #16181d;
$sidebar: #101216;
$output: #1b1e25;   /* 出力フィールド(左の帯・本体と分けるため、本体より少し明るく) */
$surface: #1d2027;
$surface-hover: #232731;
$field: #0f1115;
$line: #ffffff14;
$line-strong: #ffffff29;
$line-hover: #ffffff40;
$text: #e6e8eb;
$text-2: #a3a9b3;
$text-3: #6b7280;
$accent: #4c8dff;
$accent-hover: #6aa0ff;
$accent-pressed: #3a74d9;
$accent-tint: #4c8dff26;
$ok: #5ccf8f;
$warn: #f0b44c;
$bad: #f07070;
$fade: 0.12s ease-out;

.app { width: 100%; height: 100%; background: $bg; }
.spacer { flex-grow: 1; }
.row { flex-direction: row; align-items: center; gap: 8px; }
.grow { flex-grow: 1; }
.divider { height: 1px; flex-shrink: 0; background: $line; }
.hidden { display: none; }

.sidebar { width: 208px; flex-shrink: 0; flex-direction: column; gap: 2px; padding: 17px 12px 16px; background: $sidebar; }
.nav { flex-direction: row; align-items: center; gap: 8px; padding: 8px 12px; border-radius: 6px; cursor: pointer; focusable: true; transition: background $fade; }
.nav-dot { margin-left: auto; }
.nav:hover { background: #ffffff0d; }
.nav:selected { background: #ffffff17; }
.nav:pressed { background: #ffffff21; transition: none; }
.nav-label { font-size: 14px; color: $text-2; white-space: nowrap; }
.nav:selected .nav-label { color: $text; }
.sidebar-foot { font-size: 12px; color: $text-3; padding: 0 12px; }

.main { flex-grow: 1; min-width: 0; flex-direction: column; }
.view { flex-grow: 1; min-height: 0; flex-direction: column; animation: page-in 0.22s ease-out; }   /* ページを切り替えたら C++ がやり直す */
.header { height: 68px; flex-shrink: 0; flex-direction: row; align-items: center; gap: 8px; padding: 0 150px 0 24px; }
.heading { font-size: 18px; font-weight: 600; color: $text; }

.button { flex-direction: row; align-items: center; gap: 6px; padding: 7px 14px; border-radius: 6px; border: 1px $line-strong; cursor: pointer; focusable: true; transition: all $fade; }
.button:hover { background: #ffffff10; border-color: $line-hover; }
.button:pressed { background: #ffffff1a; transition: none; }
.button:focus-visible { border-color: $accent; }
.button-label { font-size: 13px; color: $text; white-space: nowrap; }
.primary { background: $accent; border-color: $accent; }
.primary:hover { background: $accent-hover; border-color: $accent-hover; }
.primary:pressed { background: $accent-pressed; border-color: $accent-pressed; }
.primary .button-label { color: #ffffff; }
.ghost { border-color: transparent; }
.ghost .button-label { color: $text-2; }
.ghost:hover .button-label { color: $text; }
.small { padding: 4px 10px; }

/* 線のアイコン(<icon>)。色は要素の color(文字の色と合わせる) */
.icon { width: 16px; height: 16px; flex-shrink: 0; color: $text-2; transition: color $fade; }
.button .icon { width: 15px; height: 15px; color: $text; }
.small .icon { width: 13px; height: 13px; }
.primary .icon { color: #ffffff; }
.ghost .icon { color: $text-2; }
.ghost:hover .icon { color: $text; }
.nav .icon { color: $text-3; }
.nav:hover .icon { color: $text-2; }
.nav:selected .icon { color: $text; }
.open-row .icon { color: $text-2; }
.open-row:hover .icon { color: $text; }
.add-chip .icon { width: 14px; height: 14px; color: $text-2; }
.add-chip:hover .icon { color: $text; }
.button:disabled { opacity: 0.4; cursor: not-allowed; }
.button:disabled:hover { background: transparent; border-color: $line-strong; }
.primary:disabled:hover { background: $accent; border-color: $accent; }

.toolbar { flex-shrink: 0; flex-direction: row; align-items: center; gap: 12px; padding: 16px 24px 0; }
.toolbar .segmented { align-self: stretch; }   /* 検索フィールドと同じ高さ */
.toolbar .segment { justify-content: center; }
.no-match { align-self: center; padding: 24px; font-size: 13px; color: $text-3; }
.cards { flex-grow: 1; min-height: 0; overflow: scroll; flex-direction: column; gap: 8px; padding: 16px 24px; }
.open-row { flex-shrink: 0; flex-direction: row; justify-content: center; align-items: center; gap: 8px; padding: 12px 14px; border: 1px $line; border-radius: 10px; cursor: pointer; focusable: true; transition: all $fade; }
.open-row:hover { background: #ffffff08; border-color: $line-strong; }
.open-row:pressed { background: #ffffff10; transition: none; }
.open-row:focus-visible { border-color: $accent; }
.open-row-label { font-size: 13px; color: $text-2; }
.open-row:hover .open-row-label { color: $text; }
.card { flex-shrink: 0; flex-direction: column; gap: 12px; padding: 12px 14px; background: $surface; border: 1px $line; border-radius: 10px; cursor: pointer; transition: all $fade; }
.card:hover { background: $surface-hover; border-color: $line-strong; }
.card:selected { background: $surface-hover; border-color: $accent; }
.card-row { flex-direction: row; align-items: center; gap: 12px; }
.card-icon { width: 40px; height: 40px; flex-shrink: 0; }
.card-text { flex-grow: 1; min-width: 0; flex-direction: column; gap: 2px; overflow: hidden; }
.card-name { font-size: 15px; font-weight: 500; color: $text; white-space: nowrap; }
.card-path { font-size: 12px; color: $text-3; white-space: nowrap; }
.badge { flex-shrink: 0; padding: 3px 8px; border-radius: 6px; background: #ffffff0f; }
.badge-label { font-size: 11px; color: $text-2; white-space: nowrap; }
.badge.outdated { background: #f0b44c22; }
.badge.outdated .badge-label { color: $warn; }
.actions { display: none; flex-direction: row; flex-wrap: wrap; align-items: center; gap: 8px; padding-left: 52px; }   /* 狭ければ折り返す */
.actions .button { flex-shrink: 0; }   /* 縮めて文字をはみ出させない */
.card:selected .actions { display: flex; }

.segmented { flex-shrink: 0; flex-direction: row; border: 1px $line-strong; border-radius: 6px; padding: 2px; gap: 2px; margin-left: 4px; }   /* 縮めて文字を折り返させない */
.choices { align-self: start; margin-left: 0; }
.segment { padding: 4px 10px; border-radius: 4px; cursor: pointer; transition: background $fade; }
.segment:hover { background: #ffffff0d; }
.segment:selected { background: #ffffff1f; }
.segment:pressed { background: #ffffff29; transition: none; }
.segment-label { font-size: 12px; color: $text-3; white-space: nowrap; }
.segment:selected .segment-label { color: $text; }

.empty { flex-grow: 1; flex-direction: column; align-items: center; justify-content: center; gap: 8px; padding: 24px; }
.empty-title { font-size: 17px; font-weight: 600; color: $text; }
.empty-body { font-size: 13px; color: $text-2; padding-bottom: 8px; }

.form-scroll { flex-grow: 1; min-height: 0; overflow: scroll; flex-direction: column; }
.form { flex-shrink: 0; flex-direction: column; gap: 22px; padding: 20px 24px; max-width: 640px; }
.field-group { flex-direction: column; gap: 6px; }
.label { font-size: 13px; font-weight: 500; color: $text; }
.section { font-size: 15px; font-weight: 600; color: $text; }
.hint { font-size: 12px; color: $text-3; }
.header-note-icon { width: 14px; height: 14px; flex-shrink: 0; color: $text-3; }
.header-note { font-size: 12px; color: $text-3; white-space: nowrap; }

/* 設定: カードと行 */
.settings { flex-shrink: 0; flex-direction: column; gap: 16px; padding: 20px 24px; max-width: 760px; }
.settings-card { flex-shrink: 0; flex-direction: column; gap: 12px; padding: 16px 18px; background: $surface; border: 1px $line; border-radius: 10px; }
.settings-card-head { flex-direction: row; align-items: center; gap: 8px; }
.settings-card-head .icon { color: $accent; }
.setting-row { flex-direction: row; align-items: center; gap: 16px; }
.setting-text { flex-grow: 1; min-width: 0; flex-direction: column; gap: 3px; }
.setting-divider { height: 1px; flex-shrink: 0; background: $line; }
.saved-mark { width: 14px; height: 14px; flex-shrink: 0; color: $ok; opacity: 0; transition: opacity 0.3s ease-out; }
.saved-mark.shown { opacity: 1; transition: none; }

/* コードエディタ: 見つかったかを添えた大きめの選択肢 */
.ide-options { flex-direction: row; gap: 12px; }
.ide-option { flex-grow: 1; flex-basis: 0; min-width: 0; flex-direction: row; align-items: center; gap: 12px; padding: 12px 14px; border: 1px $line-strong; border-radius: 8px; cursor: pointer; focusable: true; transition: all $fade; }
.ide-option:hover { background: #ffffff08; border-color: $line-hover; }
.ide-option:selected { background: $accent-tint; border-color: $accent; }
.ide-option:focus-visible { border-color: $accent; }
.ide-icon { width: 22px; height: 22px; flex-shrink: 0; color: $text-2; }
.ide-option:selected .ide-icon { color: $accent; }
.ide-text { flex-grow: 1; min-width: 0; flex-direction: column; gap: 2px; overflow: hidden; }
.ide-name { font-size: 14px; font-weight: 500; color: $text; white-space: nowrap; }
.ide-status { font-size: 11px; color: $text-3; white-space: nowrap; }
.ide-status.found { color: $ok; }
.ide-status.missing { color: $warn; }
.ide-check { width: 16px; height: 16px; flex-shrink: 0; color: $accent; opacity: 0; }
.ide-option:selected .ide-check { opacity: 1; }

/* 新しいプロジェクトの追加モジュール: 押すたびに選ぶ・外す(選んだものはマークと色) */
.module-options { flex-direction: row; flex-wrap: wrap; gap: 10px; }
.module-option { flex-grow: 1; flex-basis: 0; min-width: 180px; flex-direction: row; align-items: flex-start; gap: 10px; padding: 10px 12px; border: 1px $line-strong; border-radius: 8px; cursor: pointer; focusable: true; transition: all $fade; }
.module-option:hover { background: #ffffff08; border-color: $line-hover; }
.module-option:selected { background: $accent-tint; border-color: $accent; }
.module-option:focus-visible { border-color: $accent; }
.module-icon { width: 20px; height: 20px; flex-shrink: 0; margin-top: 2px; color: $text-2; }
.module-option:selected .module-icon { color: $accent; }
.module-text { flex-grow: 1; min-width: 0; flex-direction: column; gap: 2px; }
.module-name { font-size: 14px; font-weight: 500; color: $text; white-space: nowrap; }
.module-hint { font-size: 11px; color: $text-3; }   /* カードが狭ければ折り返す(途中で切らない) */
.module-check { width: 16px; height: 16px; flex-shrink: 0; margin-top: 3px; color: $accent; opacity: 0; }
.module-option:selected .module-check { opacity: 1; }
.error { font-size: 12px; color: $bad; }
.slot { min-width: 0; flex-direction: row; }   /* 入力フィールドは中の字(薄い字)より狭くできる(親からはみ出さない) */
.field { flex-grow: 1; min-width: 0; height: 34px; padding: 0 10px; background: $field; border: 1px $line-strong; border-radius: 6px; transition: border-color $fade; }
.field:hover { border-color: $line-hover; }
.field:focus { border-color: $accent; }
.field:invalid { border-color: $bad; }
.icon-row { flex-direction: row; align-items: center; gap: 14px; }
.icon-preview { width: 64px; height: 64px; flex-shrink: 0; }
.icon-side { flex-direction: column; gap: 8px; min-width: 0; }
.icon-name { font-size: 13px; color: $text-2; white-space: nowrap; }
.chips { flex-direction: row; flex-wrap: wrap; gap: 8px; padding-top: 4px; }
.chip { padding: 6px 14px; border-radius: 999px; border: 1px $line-strong; cursor: pointer; focusable: true; transition: all $fade; }
.chip:hover { border-color: $line-hover; }
.chip:pressed { background: #ffffff14; transition: none; }
.chip:focus-visible { border-color: $accent-hover; }
.chip-label { font-size: 13px; color: $text; white-space: nowrap; }
.language-chip { flex-direction: row; align-items: center; gap: 8px; padding: 6px 10px 6px 14px; background: $accent-tint; border-color: $accent; }
.language-chip:hover { border-color: $bad; }
.language-chip:pressed { background: #f0707033; transition: none; }
.chip-remove { font-size: 13px; color: $text-2; }
.language-chip:hover .chip-remove { color: $bad; }
.add-chip { flex-direction: row; align-items: center; gap: 6px; padding: 6px 14px 6px 10px; }
.add-chip .chip-label { color: $text-2; }
.add-chip:hover .chip-label { color: $text; }
.add-chip:checked { border-color: $accent; }
.picker { position: absolute; flex-direction: column; gap: 8px; padding: 10px; overflow: hidden; background: $surface; border: 1px $line-strong; border-radius: 10px; box-shadow: 0 12px 32px #000000a0; }
.picker .slot { flex-shrink: 0; }
.picker-list { flex-shrink: 1; min-height: 0; flex-direction: column; max-height: 240px; overflow: scroll; padding-right: 16px; }   /* 右はスクロールバー(隙間 3px + 乗ったときの太さ 10px)の分を空ける */
.picker-row { flex-shrink: 0; flex-direction: row; align-items: center; gap: 10px; padding: 7px 10px; border-radius: 6px; cursor: pointer; transition: background $fade; }
.picker-row:hover { background: #ffffff10; }
.picker-row:pressed { background: $accent-tint; transition: none; }
.row-name { font-size: 14px; color: $text; white-space: nowrap; }
.row-detail { font-size: 12px; color: $text-3; white-space: nowrap; }

.drawer { height: 232px; flex-shrink: 0; flex-direction: column; background: $output; }
.status-bar { flex-direction: row; align-items: center; gap: 10px; padding: 8px 16px 8px 24px; }
.dot { width: 8px; height: 8px; flex-shrink: 0; border-radius: 4px; background: $text-3; }
.dot.running { background: $accent; animation: pulse 0.8s ease-in-out infinite alternate; }
.dot.ok { background: $ok; }
.dot.failed { background: $bad; }
@keyframes pulse { from { opacity: 1; } to { opacity: 0.3; } }
/* ページの切り替え: 少し下から浮かび上がる */
@keyframes page-in { from { opacity: 0; transform: translateY(10px); } to { opacity: 1; transform: translateY(0px); } }
.status { font-size: 13px; color: $text; white-space: nowrap; }
.progress { width: 180px; height: 4px; flex-shrink: 0; border-radius: 2px; background: #ffffff14; }
.progress-fill { height: 4px; border-radius: 2px; background: $accent; }
.counter { font-size: 12px; color: $text-2; white-space: nowrap; }
.filter { padding: 3px 10px; border-radius: 999px; border: 1px transparent; cursor: pointer; focusable: true; transition: all $fade; }
.filter:hover { background: #ffffff10; }
.filter:pressed { background: #ffffff1a; transition: none; }
.filter:focus-visible { border-color: $line-hover; }
.filter-label { font-size: 12px; white-space: nowrap; }
.filter.warning .filter-label { color: $warn; }
.filter.error .filter-label { color: $bad; }
.filter.warning:checked { border-color: $warn; background: #ffffff0a; }
.filter.error:checked { border-color: $bad; background: #ffffff0a; }
.log { flex-grow: 1; min-height: 0; overflow: scroll; flex-direction: column; padding: 6px 24px 10px; }
.log-empty { font-size: 12px; color: $text-3; padding-top: 6px; }
.log-line { font-size: 12px; line-height: 1.5; color: $text-2; }
.log-line.note { color: $text; font-weight: 500; }
.log-line.warning { color: $warn; }
.log-line.error { color: $bad; }
.log-line.ok { color: $ok; }
)nss";

    // 右上のボタン(ui::title_bar)の見た目。帯の背景と題名は消し、帯は押せない(ボタンだけが UI。下の本体に届く)
    constexpr std::string_view window_buttons_text = R"nss(
.title-bar { background: transparent; color: #a3a9b3; pointer-events: none; }
.title-bar.inactive { color: #6b7280; }
.title-bar-text { display: none; }
.title-bar-button:hover { background: #ffffff14; }
.title-bar-button:pressed { background: #ffffff0a; }
.title-bar-close:hover { background: #c42b1c; }
)nss";

    std::string_view launcher_style() noexcept { return style_text; }
    std::string_view window_buttons_style() noexcept { return window_buttons_text; }
}
