#pragma once

// app::ui_screen: UI のファイル(.nui)を 1 つ読み、画面に重ねて出す(ゲームの画面の UI)。
//
//   app::ui_fonts m_fonts{ rt };
//   auto screen = app::ui_screen::create( rt, "ui/main.nui", &m_fonts.library() );   // アセットの元のファイルの名前
//   screen->on_rebuild( [ this ] { m_title = m_screen->find( "title" ); } );   // 読み直して要素を作り直したら引き直す
//   … 毎フレーム(ゲームの update() の中)…
//   m_fonts.update();
//   screen->process( frame );                  // 1. 読み直し・入力(UI の上のポインタは UI が取る)
//   if( screen->clicked( "start" ) ) { … }     // 2. 押されたものを聞き、要素を変える
//   screen->draw( frame, rt.window().dpi_scale() );   // 3. 並べて描く(frame.packet に ui::ui_overlay を入れる)
//
// - 入力: ui::interaction を持つ。乗っている・押している要素に :hover・:pressed が付き(.nss で見た目を変える)、clicked() で押されたかを聞く。
//   id で聞けば、読み直して要素を作り直しても引き直さなくてよい。UI の上のポインタと、入力フィールドに打っている間のキーはゲームに渡らない
//   (input_focus。ゲームの操作は frame.focus.game_input() で読む)。何も無い所(ルート)はゲームに渡る
// - キーボード・ゲームパッドで選ぶ(set_navigation( true, "start" ) など。既定は切ってある): 矢印キー・十字キー・左スティックで
//   focusable の要素を移り(.nss の focusable: true。:focus で見た目を変える)、Enter・Space・A で押す(clicked() に届く)。
//   有効な間は、キーボードとゲームパッドを UI が取る(ゲームには渡らない)。Esc・B は cancelled() で知らせる(閉じるのはゲームが決める)。
//   マウスで何も無い所を押してフォーカスが外れたら、選ぶのをやめる(navigation() が false になり、キーとゲームパッドはゲームへ)
// - 閉じるまでほかを操作させない窓は ui::confirm_dialog( screen->doc(), screen->input() )(ne/ui/confirm_dialog.h)。開いている間は、
//   選ぶのを切っていてもキーボード・ゲームパッドで操作でき、どちらもゲームには渡らない
// - .nui の tooltip 属性(document::set_tooltip())の文字は、要素に乗るか、選んでしばらくすると出す(ui::tooltip。見た目は .ne-tooltip)
// - ほかの UI を同じ画面に重ねるなら、draw() の extra で同じ描く物に描き足す(ui::ui_overlay はパケットに 1 つ)
// - <stylesheet src> は .nui の元のファイルの名前からの相対で、アセットの一覧から引く(変換しても名前で見つかる)
// - <image src> と .nss の url() は assets/ からのパスで、テクスチャを読み終わったら process() で絵が付く(app::ui_images)
// - .nss の @font-face は、fonts の系統をコピーしたものに足して使う(app::ui_font_faces。読み終わったら process() で並べ直す)
// - strings(app::ui_strings::table())があれば、文字の "@キー" を訳す。言語を変えると process() で書き直す。後から作った要素は localize()
// - 読み直し(エディタからプレイするときだけ。app::asset_reloader):
//   .nss が変わったら見た目だけが変わる(要素はそのまま)。.nui が変わったら要素を作り直し、on_rebuild を呼ぶ。
//   書き間違いのある .nui は読まない(前のまま。ログに出す)。実行ファイルでは何もしない
// ゲームスレッドで使う。

#include "ne/app/asset_reloader.h"
#include "ne/app/frame_pipeline.h"
#include "ne/app/ui_font_faces.h"
#include "ne/app/ui_images.h"
#include "ne/core/result.h"
#include "ne/core/types.h"
#include "ne/ui/document.h"
#include "ne/core/function_ref.h"
#include "ne/ui/draw_list.h"
#include "ne/ui/interaction.h"
#include "ne/ui/localization.h"
#include "ne/ui/markup.h"
#include "ne/ui/style_sheet.h"
#include "ne/ui/text.h"
#include "ne/ui/tooltip.h"

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne::app
{
    class runtime;
    struct frame_context;

    struct ui_screen_desc
    {
        const asset::asset_database& assets;
        std::string source;                   // .nui の元のファイルの名前("ui/main.nui")
        asset_reloader* reloader = nullptr;   // 監視に使う asset_reloader(runtime::reloader()。無ければ読み直さない)
        const ui::font_library* fonts = nullptr;
        render::texture_assets* textures = nullptr;   // <image src> を読む(runtime::textures()。無ければ src の画像は出ない)
        job::scheduler* jobs = nullptr;               // .nss の @font-face を読む(runtime::jobs()。無ければ fonts をそのまま使う)
        const ui::text_lookup* strings = nullptr;     // "@キー" の文字を訳す(app::ui_strings::table()。無ければ書いたまま)
        bool navigation = false;              // キーボード・ゲームパッドで選ぶ(set_navigation())
    };

    class ui_screen final : non_copyable
    {
    public:
        static result<std::unique_ptr<ui_screen>> create( ui_screen_desc desc );
        static result<std::unique_ptr<ui_screen>> create( runtime& rt, std::string_view source, const ui::font_library* fonts = nullptr,
                                                          const ui::text_lookup* strings = nullptr );
        ~ui_screen();
        ui_screen( ui_screen&& ) = delete;
        ui_screen& operator=( ui_screen&& ) = delete;

        ui::document& doc() noexcept { return m_doc; }
        ui::interaction& input() noexcept { return m_input; }
        ui::node find( std::string_view id ) const noexcept { return m_instance.find( id ); }
        bool clicked( std::string_view id ) const noexcept { return clicked( find( id ) ); }
        bool clicked( ui::node n ) const noexcept { return n.valid() && m_input.clicked( n ); }
        bool hovered( std::string_view id ) const noexcept { return hovered( find( id ) ); }
        bool hovered( ui::node n ) const noexcept { return n.valid() && m_input.hovered( n ); }
        const ui::markup& markup() const noexcept { return m_markup; }
        const ui::markup_instance& instance() const noexcept { return m_instance; }
        void on_rebuild( std::function<void()> fn ) { m_on_rebuild = std::move( fn ); }
        // 後から作った要素(テンプレートなど)の "@キー" を訳す(strings があるとき。言語が変わると書き直す)
        void localize( ui::node root );

        // キーボード・ゲームパッドで選ぶ。有効にするとき first の id があれば、そこにフォーカスを置く。切るとフォーカスを外す
        void set_navigation( bool on, std::string_view first = {} );
        bool navigation() const noexcept { return m_navigation; }
        bool cancelled() const noexcept { return m_input.cancelled(); }   // このフレームに戻る操作をした(Esc・B ボタン)
        ui::node focus() const noexcept { return m_input.focus(); }
        bool focused( std::string_view id ) const noexcept { return find( id ).valid() && find( id ) == m_input.focus(); }

        // 1 フレーム: process() → (ゲームが聞く・変える)→ draw()
        void process( frame_context& frame );   // apply_reloads() と入力(当たり判定は前のフレームの並び)。frame.focus に足す
        // layout() → paint()(→ extra で描き足す)して、frame.packet に ui::ui_overlay を入れる
        void draw( frame_context& frame, float scale );
        void draw( frame_context& frame, float scale, function_ref<void( ui::draw_list& )> extra );

        // ウィジェットごと(テスト・自分で描くとき)
        bool apply_reloads();   // 変わったファイルを読み直す。要素を作り直したら true
        void layout( glm::vec2 viewport, float scale, float delta_time ) { m_doc.update( viewport, scale, delta_time ); }
        ui::draw_list& paint( u32 packet_index );   // packet_index のパケットの描く物(描き終わるまで書き換えない)

    private:
        // app::input_focus に渡すレイヤー: 選んでいる間はキーボードとゲームパッドも取る
        struct focus_layer
        {
            const ui_screen* screen = nullptr;
            bool wants_pointer() const noexcept { return screen->m_input.wants_pointer(); }
            bool wants_keyboard() const noexcept { return screen->m_navigation || screen->m_input.wants_keyboard(); }
            bool wants_gamepad() const noexcept { return screen->m_navigation || screen->m_input.focus_scope().valid(); }
            platform::cursor_shape cursor() const noexcept { return screen->m_input.cursor(); }
            std::optional<ui::rect> text_input_area() const { return screen->m_input.text_input_area(); }
            bool committed_composition() const { return screen->m_input.committed_composition(); }
        };

        struct sheet
        {
            std::string source;
            const asset::asset_entry* entry = nullptr;
            std::unique_ptr<ui::style_sheet> rules;
            asset_watch watch;
            bool dirty = false;
        };

        explicit ui_screen( ui_screen_desc desc, const asset::asset_entry& entry );
        bool read_markup();   // 書き間違いがあれば false(前のまま)
        void load_sheets();
        void read_sheet( sheet& s );
        void unload_sheets();
        void request_resources();   // .nui と .nss が使う画像と @font-face を読み始める

        const asset::asset_database& m_assets;
        asset_reloader* m_reloader;
        std::string m_source;
        const asset::asset_entry& m_entry;
        std::unique_ptr<ui_font_faces> m_font_faces;   // document が参照する系統(document より後に壊れるように前に置く)
        ui::text_system m_text;
        ui::document m_doc;
        ui::interaction m_input;
        ui::tooltip m_tooltip;
        bool m_navigation = false;
        bool m_navigation_focused = false;   // 選んでいる間にフォーカスがあった(外れたら選ぶのをやめる)
        focus_layer m_layer{ this };
        ui::markup m_markup;
        ui::markup_instance m_instance;
        std::vector<std::unique_ptr<sheet>> m_sheets;   // 監視の関数が指すので動かさない
        asset_watch m_watch;
        bool m_markup_dirty = false;
        std::function<void()> m_on_rebuild;
        std::optional<ui_images> m_images;
        std::optional<ui::document_localizer> m_localizer;
        std::array<ui::draw_list, frame_packet_count> m_lists;
    };
}
