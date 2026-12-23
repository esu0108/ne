#include "ui_layout_document.h"

#include "editor_theme.h"
#include "panel_helpers.h"
#include "strings_document.h"

#include "ne/asset/extensions.h"
#include "ne/core/utf8.h"

#include <algorithm>
#include <array>
#include <format>
#include <type_traits>
#include <utility>

namespace ne::editor
{
    namespace
    {
        constexpr u32 menu_first = 1;

        constexpr std::array<glm::uvec2, 6> resolutions = { glm::uvec2( 1920, 1080 ), glm::uvec2( 2560, 1440 ), glm::uvec2( 3840, 2160 ),
                                                            glm::uvec2( 1280, 720 ),  glm::uvec2( 2340, 1080 ), glm::uvec2( 1080, 1920 ) };
        constexpr std::array<float, 5> scales = { 0.75f, 1.0f, 1.25f, 1.5f, 2.0f };
        // ゲームの言語が分からないときの言語のメニュー("" はゲームの最初の言語か、フォントの今の言語)
        constexpr std::array<std::string_view, 5> default_languages = { "", "ja", "en", "zh-Hans", "ko" };
        // プレビューで選んだ要素に付けて見る状態
        constexpr std::array<std::pair<std::string_view, ui::state_flags>, 4> states = {
            std::pair{ std::string_view(), ui::state_flags( 0 ) }, std::pair{ std::string_view( ":hover" ), ui::state_bit::hover },
            std::pair{ std::string_view( ":pressed" ), ui::state_bit::hover | ui::state_bit::pressed },
            std::pair{ std::string_view( ":focus" ), ui::state_bit::focus | ui::state_bit::focus_visible } };
        // 右クリックのメニュー(要素)
        constexpr u32 menu_add = 100;   // + ウィジェットの番号
        constexpr u32 menu_duplicate = 120;
        constexpr u32 menu_remove = 121;

        constexpr std::string_view document_style = R"nss(
.ul-pane { padding: 4px 6px; gap: 1px; }
.ul-toolbar { height: 34px; gap: 6px; padding: 0 8px; border-bottom: 1px $border; background: $bar; flex-shrink: 0; }
.ul-group { height: 24px; gap: 2px; padding: 1px; border-radius: 6px; background: $field; border: 1px $border; }
.ul-separator { width: 1px; height: 16px; background: $border; }
.ul-button { height: 22px; gap: 5px; padding: 0 8px; border-radius: 5px; cursor: pointer; transition: background 0.12s; }
.ul-button:hover { background: $hover; }
.ul-button.ul-on { background: $accent-33; }
.ul-button-icon { width: 12px; height: 12px; color: $text-muted; }
.ul-button.ul-on .ul-button-icon { color: $accent-text; }
.ul-button-text { font-size: 11px; color: $text-label; white-space: nowrap; }
.ul-button.ul-on .ul-button-text { color: $accent-text; }
)nss";

        std::string scale_text( float scale ) { return std::format( "×{:.2f}", scale ); }
    }

    std::string_view ui_layout_document::style_text() noexcept { return document_style; }

    ui_layout_document::ui_layout_document( ui_layout_document_desc desc )
        : file_document( std::move( desc.file ) ), m_doc( desc.host.doc ), m_input( desc.host.input ), m_texts( desc.host.texts ), m_clipboard( desc.host.clipboard ),
          m_panels{ desc.panel },
          m_history( [ this ] { return capture(); }, [ this ]( std::string_view state ) { restore( state ); } ),
          m_split( desc.host.doc, desc.host.input, desc.host.view,
                   { .panes = { { .size = 320.0f, .min = 220.0f }, { .min = 200.0f, .grow = true }, { .size = 320.0f, .min = 220.0f } } } ),
          m_preview( desc.host.doc, m_split.pane( 1 ), grow_layout(), desc.sources ),
          m_tree( desc.host.doc, desc.host.texts, m_split.pane( 0 ), m_preview ),
          m_inspector( desc.host.doc, desc.host.input, desc.host.root, desc.host.texts, desc.host.clipboard, m_split.pane( 2 ), m_preview ), m_menu( desc.host.root )
    {
        m_sheet = shared_style_sheet( m_doc, "editor_ui_layout.nss", document_style );
        m_tree_sheet = shared_style_sheet( m_doc, "editor_nui_tree.nss", nui_tree_view::style_text() );
        m_preview_sheet = shared_style_sheet( m_doc, "editor_ui_preview.nss", ui_preview::style_text() );

        // 左: ウィジェットの帯・要素の木・書き間違い(nui_tree_view)
        ui::layout_style& left = m_doc.edit_layout( m_split.pane( 0 ) );
        left.direction = ui::flex_direction::column;

        // 右: ツールの列(プレビューの前に置く)とプレビュー
        ui::layout_style& right = m_doc.edit_layout( m_split.pane( 1 ) );
        right.direction = ui::flex_direction::column;
        const ui::node toolbar = m_doc.create( m_split.pane( 1 ), "ul-toolbar", row_layout( 34.0f ) );
        m_doc.move( toolbar, m_split.pane( 1 ), m_preview.canvas() );
        // 画面(解像度・倍率) | 言語・状態
        const std::array<std::array<std::pair<ui::node*, std::string_view>, 2>, 2> groups = { {
            { { { &m_resolution, "monitor" }, { &m_scale, "search" } } },
            { { { &m_language, "font" }, { &m_state, "target" } } },
        } };
        for( std::size_t g = 0; g < groups.size(); ++g )
        {
            if( g > 0 )
            {
                m_doc.create( toolbar, "ul-separator" );
            }
            const ui::node group = m_doc.create( toolbar, "ul-group", row_layout() );
            for( const auto& [ button, icon ] : groups[ g ] )
            {
                *button = m_doc.create( group, "ul-button", row_layout( 22.0f ) );
                m_doc.set_classes( m_doc.create_icon( *button, icon ), "ul-button-icon" );
                m_doc.set_classes( m_doc.create_text( *button, "" ), "ul-button-text" );
            }
        }

        // 右: インスペクタ(nui_inspector)
        m_doc.edit_layout( m_split.pane( 2 ) ).direction = ui::flex_direction::column;

        (void)m_preview.load( file() );
        rebuild_tree();
        refresh_toolbar();
        m_history.reset();
    }

    ui_layout_document::~ui_layout_document() = default;

    result<void> ui_layout_document::save()
    {
        if( auto saved = m_preview.save(); !saved )
        {
            return saved;
        }
        m_history.mark_saved();
        return {};
    }

    // 元に戻す: .nui と <stylesheet> の .nss の文字を並べたもの(区切りは 0x1e)
    // 元に戻すの状態: .nui の文字、<stylesheet> の .nss の文字(順に)
    std::string ui_layout_document::capture() const
    {
        std::vector<std::string_view> parts{ m_preview.markup_text() };
        for( const ui_preview::sheet_file& f : m_preview.sheets() )
        {
            parts.push_back( f.text );
        }
        return join_states( parts );
    }

    void ui_layout_document::restore( std::string_view state )
    {
        const std::vector<std::string_view> parts = split_states( state );
        const std::optional<u32> kept = m_preview.selected();
        if( parts.front() != m_preview.markup_text() )
        {
            m_preview.set_markup_text( std::string( parts.front() ) );   // <stylesheet> の並びも戻る
            m_preview.select( kept && *kept < m_preview.markup().elements().size() ? kept : std::nullopt );
            rebuild_tree();
        }
        for( std::size_t i = 1; i < parts.size() && i - 1 < m_preview.sheets().size(); ++i )
        {
            m_preview.set_sheet_text( i - 1, std::string( parts[ i ] ) );
        }
        m_inspector.invalidate();
    }

    std::string ui_layout_document::title() const { return path_to_utf8( file().filename() ); }

    std::string ui_layout_document::file_name() const { return m_texts.format( "document.ui_layout", title() ); }

    std::string ui_layout_document::status() const
    {
        return m_texts.format( "ui_layout.status", m_preview.markup().elements().size(), m_preview.messages().size() );
    }

    void ui_layout_document::revert()
    {
        const std::optional<u32> kept = m_preview.selected();
        if( m_preview.load( file() ) )
        {
            select( kept && *kept < m_preview.markup().elements().size() ? kept : std::nullopt );
            rebuild_tree();
            m_history.reset();
        }
    }

    bool ui_layout_document::interacting() const
    {
        return m_resize.has_value() || m_inspector.dragging();
    }

    bool ui_layout_document::typing() const
    {
        return m_inspector.typing();
    }

    void ui_layout_document::update( float delta_time )
    {
        if( m_preview.poll( delta_time ) )
        {
            rebuild_tree();
            m_history.reset();
        }
        m_preview.update( delta_time );
        if( m_preview.strings().version() != m_strings_version )   // 訳が変わった(ローカライズのタブ・ファイル)
        {
            m_strings_version = m_preview.strings().version();
            m_inspector.invalidate();
        }
        m_tree.show_missing( m_preview.missing_keys() );
        m_inspector.update();
    }

    // --- 要素の木 ---

    void ui_layout_document::rebuild_tree()
    {
        m_tree.rebuild();
        select( m_preview.selected() );
    }

    void ui_layout_document::select( std::optional<u32> element )
    {
        if( element != m_preview.selected() )
        {
            m_inspector.invalidate();
        }
        m_preview.select( element );
        m_tree.show_selected( element );
    }

    // --- ツールの列 ---

    void ui_layout_document::refresh_toolbar()
    {
        const ui_preview_settings& s = m_preview.settings();
        const auto set = [ & ]( ui::node button, const std::string& text ) {
            const ui::node label = m_doc.next_sibling( m_doc.first_child( button ) );   // アイコンの次
            if( m_doc.text( label ) != text )
            {
                m_doc.set_text( label, text );
            }
        };
        set( m_resolution, std::format( "{} × {}", s.resolution.x, s.resolution.y ) );
        set( m_scale, scale_text( s.scale ) );
        set( m_language, s.language.empty() ? std::string( m_texts( "ui_layout.default_language" ) ) : s.language );
        std::string state( m_texts( "ui_layout.state" ) );
        for( const auto& [ label, flags ] : states )
        {
            if( flags != 0 && flags == m_preview.forced_state() )
            {
                state = std::string( label );
            }
        }
        set( m_state, state );
        m_doc.toggle_class( m_state, "ul-on", m_preview.forced_state() != 0 );
    }

    // 言語のメニュー: "" と、ゲームが対応する言語(分からなければ既定の並び)
    std::vector<std::string> ui_layout_document::language_choices() const
    {
        std::vector<std::string> out{ std::string() };
        if( m_preview.languages().empty() )
        {
            out.assign( default_languages.begin(), default_languages.end() );
        }
        else
        {
            out.insert( out.end(), m_preview.languages().begin(), m_preview.languages().end() );
        }
        return out;
    }

    void ui_layout_document::open_menu( menu_kind kind, ui::node button )
    {
        const ui_preview_settings& s = m_preview.settings();
        std::vector<ui::menu_item> items;
        if( kind == menu_kind::resolution )
        {
            for( u32 i = 0; i < resolutions.size(); ++i )
            {
                items.push_back( ui::menu_item::check( menu_first + i, std::format( "{} × {}", resolutions[ i ].x, resolutions[ i ].y ),
                                                       resolutions[ i ] == s.resolution ) );
            }
        }
        else if( kind == menu_kind::scale )
        {
            for( u32 i = 0; i < scales.size(); ++i )
            {
                items.push_back( ui::menu_item::check( menu_first + i, scale_text( scales[ i ] ), scales[ i ] == s.scale ) );
            }
        }
        else if( kind == menu_kind::state )
        {
            for( u32 i = 0; i < states.size(); ++i )
            {
                const std::string label = states[ i ].second == 0 ? std::string( m_texts( "ui_layout.state_none" ) ) : std::string( states[ i ].first );
                items.push_back( ui::menu_item::check( menu_first + i, label, states[ i ].second == m_preview.forced_state() ) );
            }
        }
        else
        {
            const std::vector<std::string> languages = language_choices();
            for( u32 i = 0; i < languages.size(); ++i )
            {
                const std::string label = languages[ i ].empty() ? std::string( m_texts( "ui_layout.default_language" ) ) : languages[ i ];
                items.push_back( ui::menu_item::check( menu_first + i, label, languages[ i ] == s.language ) );
            }
        }
        m_menu_kind = kind;
        const ui::rect r = m_doc.bounds( button );
        m_menu.open( std::move( items ), glm::vec2( r.min.x, r.max.y ) );
    }

    void ui_layout_document::open_element_menu( u32 element, glm::vec2 position )
    {
        const nui_element& e = m_preview.markup_source().elements[ element ];
        std::vector<ui::menu_item> items;
        for( u32 i = 0; i < nui_parts.size(); ++i )
        {
            items.push_back( ui::menu_item::action( menu_add + i, m_texts.format( "ui_layout.add_child", nui_parts[ i ].name ), {}, e.container() ) );
        }
        items.push_back( ui::menu_item::divider() );
        items.push_back( ui::menu_item::action( menu_duplicate, std::string( m_texts( "ui_layout.duplicate" ) ) ) );
        items.push_back( ui::menu_item::action( menu_remove, std::string( m_texts( "ui_layout.remove" ) ) ) );
        m_menu_kind = menu_kind::element;
        m_menu_element = element;
        m_menu.open( std::move( items ), position );
    }

    void ui_layout_document::handle_menu()
    {
        const std::optional<u32> chosen = m_menu.selected();
        if( !chosen || *chosen < menu_first )
        {
            return;
        }
        if( m_menu_kind == menu_kind::element )
        {
            m_menu_kind = menu_kind::none;
            if( *chosen >= menu_add && *chosen < menu_add + nui_parts.size() )
            {
                add_child( m_menu_element, nui_parts[ *chosen - menu_add ].name );
            }
            else if( *chosen == menu_duplicate )
            {
                duplicate( m_menu_element );
            }
            else if( *chosen == menu_remove )
            {
                remove( m_menu_element );
            }
            return;
        }
        if( m_menu_kind == menu_kind::state )
        {
            m_menu_kind = menu_kind::none;
            const u32 at = *chosen - menu_first;
            m_preview.force_state( at < states.size() ? states[ at ].second : 0 );
            refresh_toolbar();
            m_inspector.invalidate();   // 合う規則が変わる
            return;
        }
        const u32 index = *chosen - menu_first;
        ui_preview_settings s = m_preview.settings();
        switch( std::exchange( m_menu_kind, menu_kind::none ) )
        {
        case menu_kind::resolution:
            if( index < resolutions.size() )
            {
                s.resolution = resolutions[ index ];
            }
            break;
        case menu_kind::scale:
            if( index < scales.size() )
            {
                s.scale = scales[ index ];
            }
            break;
        case menu_kind::language:
            if( const std::vector<std::string> languages = language_choices(); index < languages.size() )
            {
                s.language = languages[ index ];
            }
            break;
        case menu_kind::state:
        case menu_kind::element:
        case menu_kind::none: break;
        }
        m_preview.set_settings( s );
        refresh_toolbar();
    }

    void ui_layout_document::process( const editor_frame& frame )
    {
        m_split.process();   // 列の境目のドラッグ
        m_tree.note_press( frame.raw );   // 早く戻る前に(最後に押したのが左の列かプレビューか)
        m_preview.set_hover( frame.raw.cursor );
        m_menu.process();
        handle_menu();
        m_inspector.process_picker();
        if( const std::optional<nui_field_edit> edit = m_inspector.process_fields() )
        {
            commit_field( *edit );
            return;   // 木とインスペクタを作り直した(このフレームのイベントの要素は消えている)
        }
        if( const std::optional<nui_tree_action> action = m_tree.process( m_input, frame, !typing() && !m_menu.is_open() ) )
        {
            if( apply_tree( *action ) )
            {
                return;   // 木を作り直した(このフレームのイベントの要素は消えている)
            }
        }
        const bool resizing = process_resize( frame );   // 押した・離したのは選ぶクリックにしない
        if( const std::optional<nui_rule_edit> r = m_inspector.process_rules() )
        {
            apply( r->target, r->edit );
            if( !r->edit.live )   // ドラッグの途中はプレビューにだけ効かせ、離したときに作り直す
            {
                m_inspector.rebuild_keeping_focus();
            }
        }
        if( const std::optional<nui_translation_pick> pick = m_inspector.process_translations() )
        {
            open_translation( pick->key, pick->language );
        }
        for( const ui::event& e : m_input.events() )
        {
            if( e.type != ui::event_type::click )
            {
                continue;
            }
            for( const auto& [ kind, button ] : { std::pair{ menu_kind::resolution, m_resolution }, std::pair{ menu_kind::scale, m_scale },
                                                  std::pair{ menu_kind::language, m_language }, std::pair{ menu_kind::state, m_state } } )
            {
                if( m_doc.within( e.target, button ) )
                {
                    open_menu( kind, button );
                }
            }
            if( e.target == m_preview.canvas() && !resizing )
            {
                select( m_preview.pick( e.position ) );
            }
        }
    }

    // --- プレビューのつまみで大きさ・位置・余白を変える ---

    namespace
    {
        // padding-right → padding、left → inset(短く書いた項目)。width・height は無し
        std::string_view shorthand_of( std::string_view property ) noexcept
        {
            if( property.starts_with( "padding-" ) )
            {
                return "padding";
            }
            if( property.starts_with( "margin-" ) )
            {
                return "margin";
            }
            return property == "left" || property == "top" || property == "right" || property == "bottom" ? "inset" : std::string_view();
        }

        bool declares( std::string_view name, std::string_view property ) noexcept
        {
            return name == property || ( !shorthand_of( property ).empty() && name == shorthand_of( property ) );
        }

        constexpr float grip_size = 5.0f;        // つまみの当たりの半分の幅(論理ピクセル)
        constexpr float move_threshold = 4.0f;   // 枠の中を押して、動かし始めるまで(論理ピクセル)
    }

    // property を今決めているもの: style 属性に書いてあればそれ、無ければ一番強い規則(無ければ style 属性に足す)
    resize_target ui_layout_document::resize_target_of( u32 element, std::string_view property )
    {
        const nui_element& e = m_preview.markup_source().elements[ element ];
        if( const nui_attribute* style = e.attribute( "style" ) )
        {
            const std::vector<nss_declaration> declarations = nss_style_declarations( style->value );
            if( std::ranges::any_of( declarations, [ & ]( const nss_declaration& d ) { return declares( d.name, property ); } ) )
            {
                return {};
            }
        }
        for( const matched_rule& m : m_inspector.matched() )   // 選んだ要素(= element)に合う規則
        {
            const nss_rule& rule = m_preview.sheets()[ m.sheet ].source.rules[ m.rule ];
            for( const matched_declaration& d : m.declarations )
            {
                if( !d.overridden && !d.invalid && declares( rule.declarations[ d.index ].name, property ) )
                {
                    return { .sheet = m.sheet, .rule = m.rule };
                }
            }
        }
        return {};
    }

    // 押した・引いている・離したフレームなら true(プレビューの選ぶクリックにしない)
    bool ui_layout_document::process_resize( const editor_frame& frame )
    {
        if( m_resize )
        {
            return drag_resize( frame );
        }
        const std::optional<ui::rect> selected_rect = m_preview.selected_frame();
        const bool usable = m_preview.editable() && selected_rect.has_value();
        const bool absolute = usable && m_preview.preview().layout( m_preview.node_of( *m_preview.selected() ) ).position == ui::position::absolute;
        m_preview.show_handles( !usable ? ui_preview::handles::none : absolute ? ui_preview::handles::all_sides : ui_preview::handles::right_bottom );
        const float grip = grip_size * std::max( m_doc.scale(), 1e-6f );
        const std::optional<resize_edge> over = usable ? ui_resize_handles::hit( *selected_rect, frame.raw.cursor, grip, absolute ) : std::nullopt;
        const std::optional<platform::cursor_shape> shape = over ? std::optional( ui_resize_handles::cursor( *over ) ) : std::nullopt;
        if( m_doc.visual( m_preview.canvas() ).cursor != shape )
        {
            m_doc.edit_visual( m_preview.canvas() ).cursor = shape;
        }
        return usable && press_resize( frame, *selected_rect, absolute, grip );
    }

    bool ui_layout_document::press_resize( const editor_frame& frame, const ui::rect& selected_rect, bool absolute, float grip )
    {
        const std::span<const platform::pointer_event> events = frame.raw.pointer_events;
        const auto press = std::ranges::find_if( events, []( const platform::pointer_event& p ) { return p.down && p.button == platform::mouse_button::left; } );
        if( press == events.end() )
        {
            return false;
        }
        const std::optional<resize_edge> edge = ui_resize_handles::hit( selected_rect, press->position, grip, absolute );
        if( !edge )
        {
            return false;
        }
        const resize_part part = *edge == resize_edge::move
                                     ? resize_part::size
                                     : ui_resize_handles::part_of( frame.raw.down( platform::key::alt ), frame.raw.down( platform::key::control ) );
        begin_resize( *edge, part, press->position );
        // 同じフレームで離した(動いていない): 何も変えずに終える
        if( std::any_of( press + 1, events.end(), []( const platform::pointer_event& q ) { return !q.down && q.button == platform::mouse_button::left; } ) )
        {
            end_resize( false );
        }
        return *edge != resize_edge::move;   // 動かすのは、動き出すまでクリックにもなる
    }

    bool ui_layout_document::drag_resize( const editor_frame& frame )
    {
        for( const platform::text_event& t : frame.raw.text_events )
        {
            if( t.type == platform::text_event::kind::key && t.pressed_key == platform::key::escape )
            {
                end_resize( false );
                return true;
            }
        }
        const auto release = std::ranges::find_if( frame.raw.pointer_events,
                                                   []( const platform::pointer_event& p ) { return !p.down && p.button == platform::mouse_button::left; } );
        const bool released = release != frame.raw.pointer_events.end() || !frame.raw.down( platform::mouse_button::left );   // 離したのを取りこぼしても終える
        const glm::vec2 pointer = release != frame.raw.pointer_events.end() ? release->position : frame.raw.cursor;
        if( !m_resize->started( pointer, move_threshold * std::max( m_doc.scale(), 1e-6f ) ) )
        {
            if( released )
            {
                end_resize( false );   // 動かさずに離した: 選ぶクリック
            }
            return false;
        }
        show_texts( m_resize->at( pointer, frame.raw.down( platform::key::shift ) ) );
        if( released )
        {
            end_resize( true );
        }
        return true;
    }

    void ui_layout_document::begin_resize( resize_edge edge, resize_part part, glm::vec2 pointer )
    {
        const u32 element = *m_preview.selected();
        const ui::node n = m_preview.node_of( element );
        const ui::layout_style& l = m_preview.preview().layout( n );
        const ui::rect r = m_preview.preview().bounds( n );
        const float scale = std::max( m_preview.settings().scale, 1e-6f );
        // 幅・高さは px ならその値、ほか(% や auto)は今の大きさから px にする
        const auto current = []( const ui::length& v, float computed ) { return v.kind == ui::length::unit::pixels ? v.value : computed; };
        // 位置の割合も、親の枠線の内側の大きさから今の px にする
        const auto inset = [ & ] {
            const ui::node parent = m_preview.preview().parent( n );
            const ui::border_style& border = m_preview.preview().visual( parent ).background.border;
            const glm::vec2 room = m_preview.preview().bounds( parent ).size() / scale -
                                   glm::vec2( border.left.width + border.right.width, border.top.width + border.bottom.width );
            return ui::edges{ l.inset.left.resolve( room.x, 1.0f ), l.inset.top.resolve( room.y, 1.0f ), l.inset.right.resolve( room.x, 1.0f ),
                              l.inset.bottom.resolve( room.y, 1.0f ) };
        }();
        const resize_start start{ .edge = edge, .part = part, .pointer = pointer, .pixels_per_unit = m_preview.host_pixels_per_unit(),
                                  .size = glm::vec2( current( l.width, r.width() / scale ), current( l.height, r.height() / scale ) ),
                                  .padding = l.padding, .margin = l.margin, .absolute = l.position == ui::position::absolute,
                                  .inset = inset,
                                  .inset_right = l.inset_specified.right && !l.inset_specified.left,
                                  .inset_bottom = l.inset_specified.bottom && !l.inset_specified.top };
        std::vector<resize_target> targets;
        std::string note;   // 大きさの札に添える書く先
        bool converted = false;
        for( const std::string_view property : ui_resize_handles::properties( start ) )
        {
            const resize_target target = resize_target_of( element, property );
            targets.push_back( target );
            const std::string where = target.sheet ? m_preview.sheets()[ *target.sheet ].source.rules[ target.rule ].selector : std::string( "style" );
            if( note.find( where ) == std::string::npos )
            {
                note += ( note.empty() ? "" : ", " ) + where;
            }
            converted = converted || ( property == "width" && l.width.kind != ui::length::unit::pixels ) ||
                        ( property == "height" && l.height.kind != ui::length::unit::pixels ) ||
                        ( property == "left" && l.inset.left.ratio != 0.0f ) || ( property == "top" && l.inset.top.ratio != 0.0f ) ||
                        ( property == "right" && l.inset.right.ratio != 0.0f ) || ( property == "bottom" && l.inset.bottom.ratio != 0.0f );
        }
        if( converted )
        {
            note += std::format( " ({})", m_texts( "ui_layout.resize_to_px" ) );
        }
        m_resize.emplace( start, element, current_texts(), std::move( targets ) );
        m_preview.set_badge_note( std::move( note ) );
        m_preview.show_box_model( part != resize_part::size );
    }

    ui_resize_session::texts ui_layout_document::current_texts() const
    {
        ui_resize_session::texts out{ .markup = m_preview.markup_text(), .sheets = {} };
        for( const ui_preview::sheet_file& f : m_preview.sheets() )
        {
            out.sheets.push_back( f.text );
        }
        return out;
    }

    // プレビューにだけ効かせる(変わったものだけ)
    void ui_layout_document::show_texts( const ui_resize_session::texts& next )
    {
        if( next.markup != m_preview.markup_text() )
        {
            m_preview.set_markup_text( next.markup );
        }
        for( std::size_t i = 0; i < next.sheets.size() && i < m_preview.sheets().size(); ++i )
        {
            if( next.sheets[ i ] != m_preview.sheets()[ i ].text )
            {
                m_preview.set_sheet_text( i, next.sheets[ i ] );
            }
        }
    }

    // 離した(commit)なら元に戻すを 1 つ足して作り直す。Esc・動かさずに離したなら引く前の文字に戻す
    void ui_layout_document::end_resize( bool commit )
    {
        const bool changed = current_texts() != m_resize->original();
        if( !commit && changed )
        {
            show_texts( m_resize->original() );
        }
        m_resize.reset();
        m_preview.show_box_model( false );
        m_preview.set_badge_note( {} );
        if( commit && changed )
        {
            m_history.changed( m_texts( "undo.ui_resize" ) );
            rebuild_tree();
        }
        m_inspector.invalidate();
    }

    // 規則を直す: その .nss の文字の、変えた所だけを書き換える
    void ui_layout_document::apply( const matched_rule& target, const nss_rule_edit& edit )
    {
        const ui_preview::sheet_file& f = m_preview.sheets()[ target.sheet ];
        const nss_rule& rule = f.source.rules[ target.rule ];
        std::string text;
        std::string name;
        switch( edit.what )
        {
        case nss_rule_edit::kind::set_value:
            text = nss_set_value( f.text, rule.declarations[ edit.declaration ], edit.value );
            name = m_texts.format( "undo.nss_value", rule.declarations[ edit.declaration ].name );
            break;
        case nss_rule_edit::kind::remove:
            text = nss_remove_declaration( f.text, rule.declarations[ edit.declaration ] );
            name = m_texts.format( "undo.nss_remove", rule.declarations[ edit.declaration ].name );
            break;
        case nss_rule_edit::kind::add:
            text = nss_add_declaration( f.text, rule, edit.name, edit.value );
            name = m_texts.format( "undo.nss_add", edit.name );
            break;
        }
        m_preview.set_sheet_text( target.sheet, std::move( text ) );
        m_history.changed( name );
        m_inspector.invalidate();
    }

    // --- 要素の木を直す ---

    // .nui の文字を替えて作り直し、chosen を選ぶ
    void ui_layout_document::edit_markup( std::string text, std::string_view undo_name, std::optional<u32> chosen )
    {
        m_preview.set_markup_text( std::move( text ) );
        m_history.changed( undo_name );
        m_preview.select( chosen && *chosen < m_preview.markup().elements().size() ? chosen : std::nullopt );
        rebuild_tree();
        m_inspector.invalidate();
    }

    // 置いた後の木(text)で at の所にある要素
    std::optional<u32> ui_layout_document::element_at( std::string_view text, const nui_place& at )
    {
        const nui_source after = nui_source::parse( text );
        const std::span<const u32> list = after.siblings( at );
        return at.index < list.size() ? std::optional<u32>( list[ at.index ] ) : std::nullopt;
    }

    // at に snippet(1 つの要素)を足して選ぶ
    bool ui_layout_document::insert( std::string_view snippet, nui_place at, std::string_view undo_name )
    {
        const nui_source& source = m_preview.markup_source();
        if( !m_preview.editable() || ( at.parent && ( *at.parent >= source.elements.size() || !source.elements[ *at.parent ].container() ) ) )
        {
            return false;
        }
        at.index = std::min( at.index, static_cast<u32>( source.siblings( at ).size() ) );
        std::string text = nui_insert( m_preview.markup_text(), source, at, snippet );
        const std::optional<u32> chosen = element_at( text, at );   // 親は足した要素より前なので、番号は変わらない
        edit_markup( std::move( text ), undo_name, chosen );
        return true;
    }

    bool ui_layout_document::add_child( u32 parent, std::string_view part )
    {
        const nui_source& source = m_preview.markup_source();
        const nui_part* p = find_nui_part( part );
        if( parent >= source.elements.size() || p == nullptr )
        {
            return false;
        }
        return insert( nui_part_snippet( *p, m_texts ), { .parent = parent, .index = static_cast<u32>( source.elements[ parent ].children.size() ) },
                       m_texts.format( "undo.ui_add", part ) );
    }

    bool ui_layout_document::add_part( std::string_view part )
    {
        const nui_part* p = find_nui_part( part );
        return p != nullptr &&
               insert( nui_part_snippet( *p, m_texts ), nui_place_for_new( m_preview.markup_source(), m_preview.selected() ), m_texts.format( "undo.ui_add", part ) );
    }

    // 木で決めた直し。.nui を書き換えたら true
    bool ui_layout_document::apply_tree( const nui_tree_action& action )
    {
        return std::visit(
            [ this ]<typename A>( const A& a ) -> bool {
                if constexpr( std::is_same_v<A, nui_tree_select> )
                {
                    select( a.element );
                    return false;
                }
                else if constexpr( std::is_same_v<A, nui_tree_menu> )
                {
                    select( a.element );
                    open_element_menu( a.element, a.position );
                    return false;
                }
                else if constexpr( std::is_same_v<A, nui_tree_rename> )
                {
                    focus_id_field( a.element );
                    return false;
                }
                else if constexpr( std::is_same_v<A, nui_tree_insert> ) { return insert( a.snippet, a.place, m_texts.format( "undo.ui_add", a.name ) ); }
                else if constexpr( std::is_same_v<A, nui_tree_move> ) { return move( a.element, a.place ); }
                else if constexpr( std::is_same_v<A, nui_tree_set_source> ) { return set_image_source( a.element, a.source ); }
                else if constexpr( std::is_same_v<A, nui_tree_remove> ) { return remove( a.element ); }
                else if constexpr( std::is_same_v<A, nui_tree_duplicate> ) { return duplicate( a.element ); }
                else if constexpr( std::is_same_v<A, nui_tree_copy> ) { return copy( a.element, a.cut ); }
                else if constexpr( std::is_same_v<A, nui_tree_translate> )
                {
                    open_translation( a.key, {} );
                    return false;
                }
                else
                {
                    static_assert( std::is_same_v<A, nui_tree_paste> );
                    return paste( a.place );
                }
            },
            action );
    }

    void ui_layout_document::open_translation( std::string_view key, std::string_view language )
    {
        std::string chosen( language );
        if( chosen.empty() )
        {
            chosen = !m_preview.strings().language().empty() ? m_preview.strings().language()
                     : !m_preview.languages().empty()        ? m_preview.languages().front()
                                                             : std::string();
        }
        const std::filesystem::path& folder = m_preview.strings_folder();
        if( folder.empty() )
        {
            return;
        }
        m_link = document_link{ .asset_type = std::string( strings_asset_type ),
                                .file = chosen.empty() ? folder : folder / utf8_to_path( chosen + std::string( asset::extensions::strings ) ),
                                .anchor = std::string( key ) };
    }

    // F2: 選んで id のフィールドへ(全部を選ぶ)
    void ui_layout_document::focus_id_field( u32 element )
    {
        select( element );
        m_inspector.focus_field( "id" );
    }

    bool ui_layout_document::copy( u32 element, bool cut )
    {
        const nui_source& source = m_preview.markup_source();
        if( m_clipboard == nullptr || element >= source.elements.size() )
        {
            return false;
        }
        m_clipboard->set_text( nui_snippet( m_preview.markup_text(), source.elements[ element ] ) );
        return cut && remove( element );
    }

    bool ui_layout_document::paste( nui_place at )
    {
        if( m_clipboard == nullptr )
        {
            return false;
        }
        const std::optional<std::string> snippet = nui_paste_snippet( m_clipboard->text(), m_preview.markup_source() );
        return snippet && insert( *snippet, at, m_texts( "undo.ui_paste" ) );
    }

    bool ui_layout_document::set_image_source( u32 element, std::string_view src )
    {
        const nui_source& source = m_preview.markup_source();
        if( !m_preview.editable() || element >= source.elements.size() || source.elements[ element ].tag != "image" )
        {
            return false;
        }
        edit_markup( nui_set_attribute( m_preview.markup_text(), source.elements[ element ], "src", src ), m_texts.format( "undo.ui_attribute", "src" ),
                     element );
        return true;
    }

    bool ui_layout_document::duplicate( u32 element )
    {
        const nui_source& source = m_preview.markup_source();
        if( !m_preview.editable() || element >= source.elements.size() )
        {
            return false;
        }
        const u32 copy_index = element + source.subtree_size( element );
        edit_markup( nui_duplicate( m_preview.markup_text(), source, element ), m_texts( "undo.ui_duplicate" ), copy_index );
        return true;
    }

    bool ui_layout_document::remove( u32 element )
    {
        const nui_source& source = m_preview.markup_source();
        if( !m_preview.editable() || element >= source.elements.size() )
        {
            return false;
        }
        const std::optional<u32> parent = source.elements[ element ].parent;
        edit_markup( nui_remove( m_preview.markup_text(), source.elements[ element ] ), m_texts.format( "undo.ui_remove", source.elements[ element ].tag ),
                     parent );
        return true;
    }

    bool ui_layout_document::move( u32 element, const nui_place& to )
    {
        const nui_source& source = m_preview.markup_source();
        if( !m_preview.editable() || element >= source.elements.size() ||
            ( to.parent && ( *to.parent >= source.elements.size() || source.contains( element, *to.parent ) || !source.elements[ *to.parent ].container() ) ) )
        {
            return false;
        }
        std::string text = nui_move( m_preview.markup_text(), source, element, to );
        if( text == m_preview.markup_text() )
        {
            return false;
        }
        const std::optional<u32> chosen = element_at( text, nui_move_target( source, element, to ) );
        edit_markup( std::move( text ), m_texts( "undo.ui_move" ), chosen );
        return true;
    }

    // インスペクタのフィールドを決めた: 選んだ要素の属性か中身を書き換える
    void ui_layout_document::commit_field( const nui_field_edit& edit )
    {
        const std::optional<u32> chosen = m_preview.selected();
        if( !chosen || !m_preview.editable() )
        {
            return;
        }
        const nui_element& e = m_preview.markup_source().elements[ *chosen ];
        std::string text = edit.what == "text" ? nui_set_text( m_preview.markup_text(), e, edit.value )
                                               : nui_set_attribute( m_preview.markup_text(), e, edit.what, edit.value );
        edit_markup( std::move( text ), m_texts.format( "undo.ui_attribute", edit.what ), chosen );
        m_inspector.rebuild();
    }

    // 元ファイルが動いた(file() はまだ前の名前): プレビューの置き場と <stylesheet src> を直し、元に戻すの状態も同じように直す
    // (戻すと古い名前に戻らないように)。file() は後で file_moved() が替える
    void ui_layout_document::references_moved( const std::filesystem::path& source_root, const asset_moves& moves )
    {
        const std::string before = asset_path::of_file( source_root, file() );
        if( before.empty() || !m_preview.files_moved( source_root, moves ) )
        {
            return;
        }
        const std::string after = asset_path::after( moves, before );
        m_history.rewrite_states( [ & ]( std::string_view state ) {
            std::vector<std::string_view> parts = split_states( state );
            const std::string markup = rewrite_stylesheet_sources( parts.front(), before, after, moves );
            parts.front() = markup;
            return join_states( parts );
        } );
        rebuild_tree();
        m_inspector.invalidate();
    }

}
