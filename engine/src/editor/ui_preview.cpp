#include "ui_preview.h"

#include "panel_helpers.h"

#include "ne/asset/extensions.h"
#include "ne/asset/source_types.h"
#include "ne/core/file.h"
#include "ne/core/log.h"
#include "ne/core/utf8.h"
#include "ne/platform/platform.h"

#include <algorithm>
#include <format>
#include <iterator>
#include <utility>

namespace ne::editor
{
    std::filesystem::path resolve_stylesheet( const std::filesystem::path& nui, std::string_view src )
    {
        return ( nui.parent_path() / utf8_to_path( src ) ).lexically_normal();
    }

    std::vector<std::filesystem::path> stylesheets_of( const std::filesystem::path& nui )
    {
        const result<std::string> text = read_text_file( nui );
        if( !text )
        {
            return {};
        }
        const ui::markup_parse_result parsed = ui::parse_markup( *text, path_to_utf8( nui.filename() ) );
        std::vector<std::filesystem::path> out;
        for( const std::string& src : parsed.markup.stylesheets() )
        {
            out.push_back( resolve_stylesheet( nui, src ) );
        }
        return out;
    }

    namespace
    {
        constexpr ui::color outside = ui::color::rgba( 0x0B0C0FFF );       // 画面の外
        constexpr ui::color grid_line = ui::color::rgba( 0xFFFFFF08 );     // 画面の外の格子
        constexpr ui::color hover_edge = ui::color::rgba( 0x8FB4FF80 );    // 乗っている要素
        constexpr ui::color missing_edge = ui::color::rgba( 0xEF6B73FF );  // 訳の無い "@キー"
        constexpr ui::color padding_fill = ui::color::rgba( 0x7FD17F40 );  // 引いている間の padding
        constexpr ui::color margin_fill = ui::color::rgba( 0xF09A7640 );   // 引いている間の margin
        constexpr ui::color handle_fill = ui::color::rgba( 0xFFFFFFFF );
        constexpr float handle_size = 7.0f;                                 // つまみ(論理ピクセル)
        constexpr float grid_step = 24.0f;                                  // 格子の間(論理ピクセル)
        constexpr float margin = 16.0f;                                     // 画面の周り(論理ピクセル。下は札の分も)
        constexpr float info_height = 22.0f;

        constexpr std::string_view badge_style = R"nss(
.up-info { position: absolute; height: 18px; gap: 6px; padding: 0 8px; border-radius: 9px; background: $bar; border: 1px $border; pointer-events: none; }
.up-info-text { font-size: 10px; color: $text-muted; white-space: nowrap; }
.up-size { position: absolute; height: 16px; padding: 0 5px; border-radius: 3px; background: $accent; pointer-events: none; }
.up-size-text { font-size: 10px; color: #ffffff; white-space: nowrap; }
)nss";
        constexpr ui::color screen_edge = ui::color::rgba( 0xFFFFFF26 );   // 画面の縁
        constexpr ui::color selected_edge = ui::color::rgba( 0x4C8DFFFF );
        constexpr ui::color selected_fill = ui::color::rgba( 0x4C8DFF1F );
        constexpr ui::color slot_edge = ui::color::rgba( 0xE5C07BB0 );

    }

    ui_preview::ui_preview( ui::document& host, ui::node parent, const ui::layout_style& layout, const ui_preview_sources& sources )
        : m_host( host ),
          m_font_faces( sources.assets != nullptr && sources.jobs != nullptr ? std::make_unique<app::ui_font_faces>( *sources.assets, *sources.jobs, host.fonts() )
                                                                             : nullptr ),
          m_preview( std::make_unique<ui::document>( host.text_engine() ) ),
          m_idle_input( *m_preview ), m_idle_popups( host.text_engine() ), m_widgets( *m_preview, m_idle_input, m_idle_popups, { .texts = &m_strings } ),
          m_images( sources.assets != nullptr && sources.textures != nullptr ? std::make_unique<app::ui_images>( *sources.assets, *sources.textures ) : nullptr ),
          m_languages( sources.languages ), m_strings_folder( sources.strings_folder ), m_drafts( sources.drafts ), m_localizer( *m_preview, m_strings )
    {
        if( !m_languages.empty() )
        {
            m_strings.set_fallback( m_languages.front() );
        }
        load_strings();
        choose_language();
        if( m_font_faces )
        {
            m_font_faces->update();
            m_preview->set_fonts( m_font_faces->library() );
        }
        else if( const ui::font_library* fonts = host.fonts() )
        {
            m_preview->set_fonts( *fonts );
        }
        m_canvas = m_host.create_canvas( parent, [ this ]( ui::draw_list& list, const ui::canvas_context& context ) { paint( list, context ); },
                                         layout );
        ui::layout_style full;
        full.width = ui::length::percent( 100.0f );
        full.height = ui::length::percent( 100.0f );
        ui::visual_style none;
        none.hit_testable = false;
        m_root = m_preview->create( m_preview->root(), "", full, none );

        // 解像度の札(下の真ん中)と、選んだ要素の大きさの札(枠の上)。canvas の子(描いた絵の上に重なる)
        m_info = m_host.create( m_canvas, "up-info", row_layout() );
        m_info_text = m_host.create_text( m_info, "" );
        m_host.set_classes( m_info_text, "up-info-text" );
        m_size = m_host.create( m_canvas, "up-size status-hidden", row_layout() );
        m_size_text = m_host.create_text( m_size, "" );
        m_host.set_classes( m_size_text, "up-size-text" );
    }

    std::string_view ui_preview::style_text() noexcept { return badge_style; }

    ui_preview::~ui_preview()
    {
        for( const sheet_file& f : m_sheets )
        {
            m_preview->remove_style_sheet( *f.sheet );
        }
        if( m_host.alive( m_canvas ) )
        {
            m_host.destroy( m_canvas );
        }
    }

    bool ui_preview::load( const std::filesystem::path& file )
    {
        const result<std::string> text = read_text_file( file );
        if( !text )
        {
            log_warning( "UI のファイルを読めません: {}", path_to_utf8( file ) );
            return false;
        }
        m_file = file;
        m_text = m_saved = *text;
        // 読み直すので、書き換えたシートも捨てる
        for( const sheet_file& f : m_sheets )
        {
            m_preview->remove_style_sheet( *f.sheet );
        }
        m_sheets.clear();
        apply_markup();
        m_watched = watch_list();
        return true;
    }

    void ui_preview::set_markup_text( std::string text )
    {
        m_text = std::move( text );
        apply_markup();
    }

    void ui_preview::apply_markup()
    {
        ui::markup_parse_result parsed = ui::parse_markup( m_text, path_to_utf8( m_file.filename() ) );
        m_messages = std::move( parsed.messages );
        m_markup = std::move( parsed.markup );
        m_source = nui_source::parse( m_text );

        // <stylesheet src> の .nss(.nui からの相対パス)。同じ src のものは書き換えた文字ごと残す
        std::vector<sheet_file> kept = std::move( m_sheets );
        m_sheets.clear();
        for( const std::string& src : m_markup.stylesheets() )
        {
            const auto same = std::ranges::find_if( kept, [ & ]( const sheet_file& f ) { return f.sheet && f.src == src; } );
            if( same != kept.end() )
            {
                m_sheets.push_back( std::move( *same ) );
                continue;
            }
            sheet_file f{ .src = src, .path = resolve_stylesheet( m_file, src ), .sheet = std::make_unique<ui::style_sheet>() };
            if( const result<std::string> style = read_text_file( f.path ) )
            {
                f.text = f.saved = *style;
            }
            else
            {
                f.messages.push_back( std::format( "{}: スタイルシートを読めません", src ) );
            }
            m_preview->add_style_sheet( *f.sheet );
            m_sheets.push_back( std::move( f ) );
            read_sheet( m_sheets.back() );
        }
        for( const sheet_file& f : kept )
        {
            if( f.sheet )
            {
                m_preview->remove_style_sheet( *f.sheet );
            }
        }
        request_resources();
        rebuild();
    }

    bool ui_preview::files_moved( const std::filesystem::path& source_root, const asset_moves& moves )
    {
        const std::string before = asset_path::of_file( source_root, m_file );
        if( before.empty() )
        {
            return false;
        }
        const std::string after = asset_path::after( moves, before );
        std::string text = rewrite_stylesheet_sources( m_text, before, after, moves );
        m_file = source_root / utf8_to_path( after );
        // ファイルの文字は動いた先から読み直す(asset_files が書き換えた。書き換えたかどうかの比べ先)
        if( const result<std::string> saved = read_text_file( m_file ) )
        {
            m_saved = *saved;
        }
        const bool changed = text != m_text;
        // シートは同じ並び: 書き直した src と、動いた先の置き場にする(書き換えた文字は残す)
        const ui::markup_parse_result parsed = ui::parse_markup( text, after );
        for( std::size_t i = 0; i < m_sheets.size() && i < parsed.stylesheet_links.size(); ++i )
        {
            m_sheets[ i ].src = parsed.stylesheet_links[ i ].src;
            m_sheets[ i ].path = resolve_stylesheet( m_file, m_sheets[ i ].src );
        }
        m_text = std::move( text );
        apply_markup();
        m_watched = watch_list();
        return changed;
    }

    bool ui_preview::editable() const noexcept
    {
        if( !m_messages.empty() || m_source.elements.size() != m_markup.elements().size() )
        {
            return false;
        }
        for( std::size_t i = 0; i < m_source.elements.size(); ++i )
        {
            if( m_source.elements[ i ].tag != m_markup.elements()[ i ].tag )
            {
                return false;
            }
        }
        return true;
    }

    std::vector<watched_file> ui_preview::watch_list() const
    {
        std::vector<watched_file> out{ watched_file( m_file ) };
        for( const std::string& src : m_markup.stylesheets() )
        {
            const std::filesystem::path path = resolve_stylesheet( m_file, src );
            out.emplace_back( path );
        }
        return out;
    }

    bool ui_preview::poll( float delta_time, float interval )
    {
        if( m_drafts != nullptr && m_drafts->version() != m_drafts_version )   // ローカライズのタブで直した(すぐ)
        {
            load_strings();
        }
        if( !m_poll.due( delta_time, interval ) || m_file.empty() )
        {
            return false;
        }
        if( strings_watch_list() != m_strings_watched )   // 文字の表(このタブでは直さないので、いつでも読み直す)
        {
            load_strings();
        }
        if( modified() )
        {
            return false;   // 書き換えたシートがある間は読み直さない
        }
        const bool changed = std::ranges::any_of( m_watched, []( const watched_file& w ) { return w.changed(); } );
        if( !changed )
        {
            return false;
        }
        const std::optional<u32> kept = m_selected;
        if( !load( m_file ) )
        {
            m_watched = watch_list();   // 読めない間は何度も試さない
            return false;
        }
        m_selected = kept && *kept < m_markup.elements().size() ? kept : std::nullopt;
        return true;
    }

    void ui_preview::select( std::optional<u32> element )
    {
        m_selected = element;
        const nui_template* shown = element ? m_source.template_of( *element ) : nullptr;
        if( ( shown != nullptr ? shown->name : std::string() ) != m_template )
        {
            rebuild();
        }
        show_selected_page();
    }

    void ui_preview::show_selected_page()
    {
        const std::span<const ui::markup_element> elements = m_markup.elements();
        for( std::optional<u32> at = m_selected; at && *at < elements.size() && *at < m_source.elements.size(); )
        {
            const std::optional<u32> parent = m_source.elements[ *at ].parent;
            if( parent && *parent < elements.size() && elements[ *at ].kind == ui::markup_kind::page )
            {
                if( ui::tabs* pages = m_widgets.find<ui::tabs>( m_instance.node_of( *parent ) ) )
                {
                    pages->set_selected( m_source.index_in_parent( *at ) );
                }
            }
            at = parent;
        }
    }

    void ui_preview::rebuild()
    {
        m_forced_node = {};
        m_widgets.clear();
        m_instance.destroy( *m_preview );
        const nui_template* shown = m_selected ? m_source.template_of( *m_selected ) : nullptr;
        m_template = shown != nullptr && m_markup.has_template( shown->name ) ? shown->name : std::string();
        m_instance = m_template.empty() ? m_markup.instantiate( *m_preview, m_root, &m_widgets )
                                        : m_markup.instantiate_template( m_template, *m_preview, m_root, &m_widgets );
        m_localizer.apply( m_root );
        if( m_selected && !m_instance.node_of( *m_selected ).valid() )
        {
            m_selected.reset();
        }
        show_selected_page();
    }

    void ui_preview::set_settings( const ui_preview_settings& next )
    {
        if( next == m_settings )
        {
            return;
        }
        if( next.language != m_settings.language )
        {
            m_preview->set_language( m_preview->root(), next.language );
        }
        m_settings = next;
        choose_language();
    }

    void ui_preview::update( float delta_time )
    {
        if( m_images )
        {
            m_images->update( *m_preview, m_markup, m_instance );
        }
        if( m_font_faces )
        {
            m_font_faces->update();   // 系統が変わるとプレビューが並べ直す
        }
        m_localizer.refresh();   // 言語・表が変わったら "@キー" を書き直す
        m_widgets.process();     // dropdown の選択肢の "@キー" も(入力は流していないので、値は変わらない)
        // 選んだ要素に付けて見る状態
        constexpr ui::state_flags forceable = ui::state_bit::hover | ui::state_bit::pressed | ui::state_bit::focus | ui::state_bit::focus_visible;
        const ui::node target = m_selected && m_forced != 0 ? m_instance.node_of( *m_selected ) : ui::node{};
        if( m_forced_node.valid() && m_preview->alive( m_forced_node ) && m_forced_node != target )
        {
            m_preview->set_state( m_forced_node, forceable, false );
        }
        if( target.valid() && ( m_preview->state( target ) & forceable ) != m_forced )   // 変わったときだけ(スタイルの計算と transition)
        {
            m_preview->set_state( target, forceable, false );
            m_preview->set_state( target, m_forced, true );
        }
        m_forced_node = target;
        m_preview->update( glm::vec2( m_settings.resolution ), m_settings.scale, delta_time );
        place_badges();
    }

    std::optional<ui::rect> ui_preview::selected_frame() const
    {
        const ui::node n = m_selected ? m_instance.node_of( *m_selected ) : ui::node{};
        if( !n.valid() )
        {
            return std::nullopt;
        }
        const ui::transform_2d t = to_host();
        const ui::rect r = m_preview->bounds( n );
        return ui::rect{ t.apply( r.min ), t.apply( r.max ) };
    }

    float ui_preview::host_pixels_per_unit() const noexcept { return to_host().x_axis.x * m_settings.scale; }

    void ui_preview::set_hover( std::optional<glm::vec2> point )
    {
        m_hover = point && m_host.bounds( m_canvas ).contains( *point ) ? pick( *point ) : std::nullopt;
    }

    // 札を置く(前のフレームの canvas の大きさで。論理ピクセルで canvas の内側から)
    void ui_preview::place_badges()
    {
        const float host_scale = std::max( m_host.scale(), 1e-6f );
        const ui::rect area = m_host.bounds( m_canvas );
        const auto set_text = [ & ]( ui::node n, const std::string& text ) {
            if( m_host.text( n ) != text )
            {
                m_host.set_text( n, text );
            }
        };
        const auto place = [ & ]( ui::node n, glm::vec2 host_point ) {
            ui::layout_style& layout = m_host.edit_layout( n );
            const glm::vec2 at = glm::max( ( host_point - area.min ) / host_scale, glm::vec2( 0.0f ) );
            if( layout.inset.left != at.x || layout.inset.top != at.y )
            {
                layout.inset.left = at.x;
                layout.inset.top = at.y;
            }
        };
        const ui::transform_2d t = to_host();
        set_text( m_info_text, std::format( "{} × {}  ·  ×{:.2f}{}{}", m_settings.resolution.x, m_settings.resolution.y, m_settings.scale,
                                            m_settings.language.empty() ? "" : "  ·  ", m_settings.language ) );
        const ui::rect info = m_host.bounds( m_info );
        const float screen_bottom = t.offset.y + static_cast<float>( m_settings.resolution.y ) * t.x_axis.x;
        place( m_info, glm::vec2( area.min.x + ( area.width() - info.width() ) * 0.5f, screen_bottom + 6.0f * host_scale ) );

        const ui::node n = m_selected ? m_instance.node_of( *m_selected ) : ui::node{};
        m_host.toggle_class( m_size, "status-hidden", !n.valid() );
        if( !n.valid() )
        {
            return;
        }
        const ui::rect r = m_preview->bounds( n );
        const float preview_scale = std::max( m_settings.scale, 1e-6f );
        set_text( m_size_text, std::format( "{:.0f} × {:.0f}{}{}", r.width() / preview_scale, r.height() / preview_scale,
                                            m_badge_note.empty() ? "" : "  →  ", m_badge_note ) );
        const glm::vec2 corner = t.apply( r.min );
        const float above = m_host.bounds( m_size ).height() + 2.0f * host_scale;
        place( m_size, glm::vec2( corner.x, corner.y - above >= area.min.y ? corner.y - above : t.apply( r.max ).y + 2.0f * host_scale ) );
    }

    // 画面(解像度)を canvas の内側に縦横比を保って入れ、真ん中に置く
    ui::transform_2d ui_preview::to_host() const noexcept
    {
        const ui::rect area = m_host.bounds( m_canvas );
        const glm::vec2 screen( m_settings.resolution );
        if( area.width() <= 0.0f || area.height() <= 0.0f || screen.x <= 0.0f || screen.y <= 0.0f )
        {
            return ui::transform_2d::scaling( glm::vec2( 0.0f ), area.min );
        }
        // 周りに余白、下は解像度の札の分も空ける
        const float s = std::max( m_host.scale(), 1e-6f );
        const glm::vec2 room = glm::max( area.size() - glm::vec2( margin * 2.0f, margin * 2.0f + info_height ) * s, glm::vec2( 1.0f ) );
        const float fit = std::min( room.x / screen.x, room.y / screen.y );
        const glm::vec2 offset = area.min + glm::vec2( ( area.width() - screen.x * fit ) * 0.5f, margin * s + ( room.y - screen.y * fit ) * 0.5f );
        return ui::transform_2d::scaling( glm::vec2( fit ), offset );
    }

    std::optional<u32> ui_preview::pick( glm::vec2 point ) const
    {
        const ui::transform_2d t = to_host();
        if( t.x_axis.x <= 0.0f )
        {
            return std::nullopt;
        }
        const glm::vec2 local = ( point - t.offset ) / t.x_axis.x;
        for( ui::node n = m_preview->hit_test( local ); n.valid(); n = m_preview->parent( n ) )
        {
            if( const std::optional<u32> element = m_instance.element_of( n ) )
            {
                return element;
            }
        }
        return std::nullopt;
    }

    void ui_preview::paint( ui::draw_list& list, const ui::canvas_context& context ) const
    {
        list.add_box( context.content, { .fill = outside } );
        // 画面の外の格子
        const float step = grid_step * context.scale;
        for( float x = context.content.min.x + step; x < context.content.max.x; x += step )
        {
            list.add_box( ui::rect{ glm::vec2( x, context.content.min.y ), glm::vec2( x + 1.0f, context.content.max.y ) }, { .fill = grid_line } );
        }
        for( float y = context.content.min.y + step; y < context.content.max.y; y += step )
        {
            list.add_box( ui::rect{ glm::vec2( context.content.min.x, y ), glm::vec2( context.content.max.x, y + 1.0f ) }, { .fill = grid_line } );
        }
        const ui::transform_2d t = to_host();
        const float fit = t.x_axis.x;
        if( fit <= 0.0f )
        {
            return;
        }
        const ui::rect screen = ui::rect::from_size( t.offset, glm::vec2( m_settings.resolution ) * fit );
        list.add_shadow( screen, { .offset = glm::vec2( 0.0f, 4.0f * context.scale ), .blur = 24.0f * context.scale } );
        list.add_box( screen, { .fill = outside } );
        list.push_clip( screen );
        list.push_transform( t );
        m_preview->paint( list );
        list.pop_transform();
        list.pop_clip();
        list.add_box( screen.expanded( 1.0f ), { .border = ui::border_style::all( 1.0f, screen_edge ) } );

        const auto on_host = [ & ]( const ui::rect& r ) { return ui::rect{ t.apply( r.min ), t.apply( r.max ) }; };
        // <slot>: アプリがウィジェットを置く所
        const std::span<const ui::markup_element> elements = m_markup.elements();
        for( u32 i = 0; i < elements.size(); ++i )
        {
            if( elements[ i ].kind == ui::markup_kind::slot )
            {
                if( const ui::node n = m_instance.node_of( i ); n.valid() )
                {
                    const ui::rect r = on_host( m_preview->bounds( n ) );
                    const glm::vec2 corners[] = { r.min, { r.max.x, r.min.y }, r.max, { r.min.x, r.max.y }, r.min };
                    list.add_polyline( corners, { .stroke = slot_edge, .width = 1.0f, .dash = 4.0f, .gap = 3.0f } );
                }
            }
        }
        for( const auto& [ n, key ] : m_localizer.missing() )   // 訳の無い "@キー"(赤い点線)
        {
            const ui::rect r = on_host( m_preview->bounds( n ) );
            const glm::vec2 corners[] = { r.min, { r.max.x, r.min.y }, r.max, { r.min.x, r.max.y }, r.min };
            list.add_polyline( corners, { .stroke = missing_edge, .width = 1.0f, .dash = 3.0f, .gap = 2.0f } );
        }
        if( m_hover && m_hover != m_selected )   // 乗っている要素(細い枠)
        {
            if( const ui::node n = m_instance.node_of( *m_hover ); n.valid() )
            {
                list.add_box( on_host( m_preview->bounds( n ) ), { .border = ui::border_style::all( 1.0f, hover_edge ) } );
            }
        }
        if( m_selected )
        {
            if( const ui::node n = m_instance.node_of( *m_selected ); n.valid() )
            {
                const ui::rect r = on_host( m_preview->bounds( n ) );
                if( m_box_model )   // padding は内側、margin は外側(プレビューの論理ピクセル → エディタ)
                {
                    const ui::layout_style& l = m_preview->layout( n );
                    const float k = fit * m_settings.scale;
                    const ui::rect inner{ r.min + glm::vec2( l.padding.left, l.padding.top ) * k, r.max - glm::vec2( l.padding.right, l.padding.bottom ) * k };
                    const ui::rect outer{ r.min - glm::vec2( l.margin.left, l.margin.top ) * k, r.max + glm::vec2( l.margin.right, l.margin.bottom ) * k };
                    const auto band = [ & ]( const ui::rect& big, const ui::rect& small, ui::color c ) {
                        list.add_box( ui::rect{ big.min, glm::vec2( big.max.x, small.min.y ) }, { .fill = c } );
                        list.add_box( ui::rect{ glm::vec2( big.min.x, small.max.y ), big.max }, { .fill = c } );
                        list.add_box( ui::rect{ glm::vec2( big.min.x, small.min.y ), glm::vec2( small.min.x, small.max.y ) }, { .fill = c } );
                        list.add_box( ui::rect{ glm::vec2( small.max.x, small.min.y ), glm::vec2( big.max.x, small.max.y ) }, { .fill = c } );
                    };
                    band( outer, r, margin_fill );
                    band( r, inner, padding_fill );
                }
                list.add_box( r, { .fill = selected_fill, .border = ui::border_style::all( std::max( 1.5f * context.scale, 1.0f ), selected_edge ) } );
                if( m_handles != handles::none )   // 右・下・右下(absolute なら 4 つの辺と角)のつまみ
                {
                    const float h = handle_size * context.scale * 0.5f;
                    const glm::vec2 mid = ( r.min + r.max ) * 0.5f;
                    std::vector<glm::vec2> points = { glm::vec2( r.max.x, mid.y ), glm::vec2( mid.x, r.max.y ), r.max };
                    if( m_handles == handles::all_sides )
                    {
                        points.insert( points.end(), { glm::vec2( r.min.x, mid.y ), glm::vec2( mid.x, r.min.y ), r.min, glm::vec2( r.max.x, r.min.y ),
                                                       glm::vec2( r.min.x, r.max.y ) } );
                    }
                    for( const glm::vec2 c : points )
                    {
                        list.add_box( ui::rect{ c - h, c + h }, { .fill = handle_fill, .border = ui::border_style::all( 1.0f, selected_edge ) } );
                    }
                }
            }
        }
    }

    void ui_preview::set_sheet_text( std::size_t index, std::string text )
    {
        m_sheets[ index ].text = std::move( text );
        read_sheet( m_sheets[ index ] );
        request_resources();
    }

    void ui_preview::read_sheet( sheet_file& f )
    {
        const bool missing = !f.messages.empty() && f.text.empty() && f.saved.empty();   // ファイルを読めなかった(その知らせを残す)
        f.source = nss_source::parse( f.text );
        f.sheet->clear();
        ui::style_parse_result parsed = ui::parse_style_sheet( f.text, *f.sheet, f.src );
        if( !missing )
        {
            f.messages = std::move( parsed.messages );
        }
    }

    void ui_preview::request_resources()
    {
        std::vector<const ui::style_sheet*> sheet_list;
        for( const sheet_file& f : m_sheets )
        {
            if( f.sheet )
            {
                sheet_list.push_back( f.sheet.get() );
            }
        }
        if( m_images )
        {
            m_images->request( m_markup, sheet_list, path_to_utf8( m_file.filename() ) );
        }
        if( m_font_faces )
        {
            m_font_faces->request( sheet_list, path_to_utf8( m_file.filename() ) );
        }
    }

    std::vector<std::string> ui_preview::messages() const
    {
        std::vector<std::string> out = m_messages;
        out.insert( out.end(), m_strings_messages.begin(), m_strings_messages.end() );
        for( const sheet_file& f : m_sheets )
        {
            out.insert( out.end(), f.messages.begin(), f.messages.end() );
        }
        return out;
    }

    bool ui_preview::modified() const noexcept
    {
        return m_text != m_saved || std::ranges::any_of( m_sheets, []( const sheet_file& f ) { return f.modified(); } );
    }

    result<void> ui_preview::save()
    {
        if( m_text != m_saved )
        {
            if( auto written = write_file_atomically( m_file, m_text ); !written )
            {
                return written;
            }
            m_saved = m_text;
        }
        for( sheet_file& f : m_sheets )
        {
            if( !f.modified() )
            {
                continue;
            }
            if( auto written = write_file_atomically( f.path, f.text ); !written )
            {
                return written;
            }
            f.saved = f.text;
        }
        m_watched = watch_list();   // 自分で書いたものは読み直さない
        return {};
    }

    // --- 文字の表(.ntxt) ---

    std::vector<watched_file> ui_preview::strings_watch_list() const
    {
        std::vector<watched_file> out;
        std::error_code ec;
        if( m_strings_folder.empty() || !std::filesystem::is_directory( m_strings_folder, ec ) )
        {
            return out;
        }
        for( const std::filesystem::directory_entry& e : std::filesystem::directory_iterator( m_strings_folder, ec ) )
        {
            if( e.is_regular_file( ec ) && asset::lower_extension( e.path() ) == asset::extensions::strings )
            {
                out.emplace_back( e.path() );
            }
        }
        if( m_drafts != nullptr )   // 保存していない、まだ無いファイル
        {
            for( const std::filesystem::path& draft : m_drafts->files_in( m_strings_folder ) )
            {
                if( std::ranges::none_of( out, [ & ]( const watched_file& w ) { return w.path().lexically_normal() == draft; } ) )
                {
                    out.emplace_back( draft );   // 無いファイル(時刻は {})
                }
            }
        }
        std::ranges::sort( out, {}, &watched_file::path );
        return out;
    }

    // <言語>.ntxt を全部読み直す(ファイルの名前が言語)
    void ui_preview::load_strings()
    {
        m_strings_watched = strings_watch_list();
        m_drafts_version = m_drafts != nullptr ? m_drafts->version() : 0;
        m_strings.clear();
        m_strings_messages.clear();
        for( const watched_file& w : m_strings_watched )
        {
            const std::string* draft = m_drafts != nullptr ? m_drafts->find( w.path() ) : nullptr;
            if( const result<std::string> text = draft != nullptr ? result<std::string>( *draft ) : read_text_file( w.path() ) )
            {
                const std::vector<std::string> lines = m_strings.load( path_to_utf8( w.path().stem() ), *text, path_to_utf8( w.path().filename() ) );
                m_strings_messages.insert( m_strings_messages.end(), lines.begin(), lines.end() );
            }
        }
    }

    // プレビューの言語(空ならゲームの最初の言語)の表で訳す
    void ui_preview::choose_language()
    {
        m_strings.set_language( !m_settings.language.empty() ? m_settings.language : m_languages.empty() ? std::string() : m_languages.front() );
    }

    std::optional<std::string_view> ui_preview::key_of( u32 element ) const noexcept
    {
        const ui::node n = m_instance.node_of( element );
        return n.valid() ? m_localizer.key_of( n ) : std::nullopt;
    }

    std::vector<std::pair<u32, std::string>> ui_preview::missing_keys() const
    {
        std::vector<std::pair<u32, std::string>> out;
        for( auto& [ n, key ] : m_localizer.missing() )
        {
            if( const std::optional<u32> element = m_instance.element_of( n ) )
            {
                out.emplace_back( *element, std::move( key ) );
            }
        }
        return out;
    }
}
