#include "strings_table_view.h"

#include "editor_theme.h"
#include "panel_helpers.h"

#include "ne/core/utf8.h"
#include "ne/ui/string_table.h"

#include <algorithm>
#include <format>
#include <utility>

namespace ne::editor
{
    namespace
    {
        constexpr std::string_view strings_style = R"nss(
.lz-bar { height: 36px; gap: 6px; padding: 6px 8px; border-bottom: 1px $border; }
.lz-field { height: 24px; border-radius: 4px; background: $field; border: 1px $border; padding: 0 6px; }
.lz-button { height: 24px; padding: 0 10px; border-radius: 4px; font-size: 11px; color: $text-label; background: $hover-soft; cursor: pointer;
             white-space: nowrap; justify-content: center; }
.lz-button:hover { background: $hover; }
.lz-button.lz-on { background: $accent-33; color: $accent-text; }
.lz-header { height: 28px; background: $hover-faint; border-bottom: 1px $border; }
.lz-head { padding: 0 8px; gap: 6px; }
.lz-head-text { font-size: 11px; color: $text-label; font-weight: 600; white-space: nowrap; }
.lz-head-count { font-size: 10px; color: $error; white-space: nowrap; }
.lz-row { height: 26px; border-bottom: 1px $hover-soft; }
.lz-row:hover { background: $hover-soft; }
.lz-key { padding: 0 8px; cursor: pointer; }
.lz-key-text { font-size: 12px; color: $text-label; white-space: nowrap; overflow: hidden; }
.lz-cell { padding: 0 8px; border-left: 1px $border; cursor: text; }
.lz-cell-text { font-size: 12px; color: $text-body; white-space: nowrap; overflow: hidden; }
.lz-cell.lz-missing { background: #ef6b7314; }
.lz-cell.lz-issue { border: 1px $warning; }
.lz-key { gap: 6px; }
.lz-uses { font-size: 10px; color: $text-faint; white-space: nowrap; }
.lz-unused-mark { font-size: 10px; color: $text-faint; padding: 0 5px; border-radius: 3px; background: $hover-soft; white-space: nowrap; }
.lz-unused .lz-key-text { color: $text-faint; }
.lz-unlisted .lz-key-text { color: $error; }
.lz-button-count { font-size: 10px; color: $text-faint; padding-left: 5px; }
.lz-head-issues { font-size: 10px; color: $warning; white-space: nowrap; }
.lz-pending .lz-key-text { color: $text-faint; }
.lz-selected { background: $accent-14; }
.lz-row .lz-selected { background: $accent-33; }
.lz-editing { padding: 1px 2px; }
.lz-editor { height: 22px; border-radius: 3px; background: $field; border: 1px $accent; padding: 0 5px; }
.lz-note { font-size: 11px; color: $text-faint; padding: 12px 8px; }
.lz-messages { padding: 4px 8px; gap: 2px; border-top: 1px $border; }
.lz-message { font-size: 10px; color: $warning; white-space: nowrap; overflow: hidden; }
)nss";

        constexpr std::size_t shown_messages = 4;
        constexpr std::array<std::string_view, strings_filter_count> filter_labels = { "localization.filter_untranslated", "localization.filter_unused",
                                                                                        "localization.filter_unlisted" };

        ui::layout_style key_layout()
        {
            ui::layout_style l = row_layout();
            l.width = ui::length::px( strings_table_view::key_width );
            l.align_self = ui::align::stretch;
            return l;
        }

        ui::layout_style cell_layout()
        {
            ui::layout_style l = grow_layout();
            l.direction = ui::flex_direction::row;
            l.align_items = ui::align::center;
            l.align_self = ui::align::stretch;
            return l;
        }

        std::string shown_value( std::optional<std::string_view> v ) { return v ? ui::escape_string( *v ) : std::string(); }
    }

    std::string_view strings_table_view::style_text() noexcept { return strings_style; }

    strings_table_view::strings_table_view( const strings_table_view_desc& desc )
        : m_doc( desc.doc ), m_texts( desc.texts ), m_table( desc.table ), m_usage( desc.usage )
    {
        m_sheet = shared_style_sheet( m_doc, "editor_strings_document.nss", strings_style );

        for( std::size_t i = 0; i < strings_filter_count; ++i )
        {
            button_nodes& b = m_buttons[ i ];
            b.box = m_doc.create( desc.bar, "lz-button", row_layout( 24.0f ) );
            m_doc.create_text( b.box, m_texts( filter_labels[ i ] ) );
            b.count = m_doc.create_text( b.box, "" );
            m_doc.set_classes( b.count, "lz-button-count" );
        }
        ui::layout_style header = row_layout( 28.0f );
        header.align_items = ui::align::stretch;
        header.overflow = ui::overflow::scroll;   // 下の行と同じくスクロールバーの分を空けて列を揃える
        header.scrollbar_gutter = true;
        m_header = m_doc.create( desc.box, "lz-header", header );
        ui::layout_style body = scroll_column();
        body.flex_grow = 1.0f;
        body.flex_basis = ui::length::px( 0.0f );
        m_body = m_doc.create( desc.box, "lz-body", body );
        m_messages = m_doc.create( desc.box, "lz-messages", column_layout() );
    }

    strings_table_view::~strings_table_view() = default;

    // --- 中身が変わった ---

    void strings_table_view::refresh()
    {
        rebuild_states();
        rebuild_header();
        if( !m_dirty && std::ranges::equal( m_shown, m_rows, {}, {}, &row_entry::key ) )
        {
            refresh_cells();   // 押している要素を消さない
        }
        else
        {
            m_dirty = true;
        }
    }

    void strings_table_view::reload()
    {
        m_dirty = true;
        refresh();
        rebuild_rows();
    }

    void strings_table_view::update()
    {
        if( m_dirty && !m_editing )
        {
            rebuild_rows();
        }
        if( m_scroll_pending )
        {
            scroll_to_selected();
        }
    }

    // --- 絞り込み ---

    void strings_table_view::set_text_filter( std::string_view text )
    {
        if( m_text_filter != text )
        {
            m_text_filter = std::string( text );
            rebuild_shown();
            m_dirty = true;
        }
    }

    void strings_table_view::set_filter_on( strings_filter f, bool on )
    {
        const std::size_t i = static_cast<std::size_t>( f );
        if( m_filters[ i ] != on )
        {
            m_filters[ i ] = on;
            m_doc.toggle_class( m_buttons[ i ].box, "lz-on", on );
            rebuild_shown();
            m_dirty = true;
        }
    }

    void strings_table_view::clear_filters()
    {
        set_text_filter( "" );
        for( std::size_t i = 0; i < strings_filter_count; ++i )
        {
            set_filter_on( static_cast<strings_filter>( i ), false );
        }
    }

    std::optional<strings_filter> strings_table_view::filter_button_at( ui::node target ) const
    {
        for( std::size_t i = 0; i < strings_filter_count; ++i )
        {
            if( m_doc.within( target, m_buttons[ i ].box ) )
            {
                return static_cast<strings_filter>( i );
            }
        }
        return std::nullopt;
    }

    bool strings_table_view::shows( std::string_view key ) const { return std::ranges::find( m_shown, key ) != m_shown.end(); }

    bool strings_table_view::inside( glm::vec2 position ) const
    {
        return m_doc.bounds( m_body ).contains( position ) || m_doc.bounds( m_header ).contains( position );
    }

    // --- 入力フィールドの置き場 ---

    ui::node strings_table_view::begin_editing( const strings_cell& at )
    {
        if( m_dirty )
        {
            rebuild_rows();
        }
        const ui::node n = cell( at );
        if( !n.valid() )
        {
            return {};
        }
        select( at );
        destroy_children( m_doc, n );
        m_doc.add_class( n, "lz-editing" );
        m_editing = at;
        return n;
    }

    void strings_table_view::end_editing()
    {
        const std::optional<strings_cell> at = std::exchange( m_editing, std::nullopt );
        if( const ui::node n = at ? cell( *at ) : ui::node{}; n.valid() )   // 所は残して文字に戻す(押している要素を消さない)
        {
            destroy_children( m_doc, n );
            m_doc.remove_class( n, "lz-editing" );
            fill_cell( n, *at );
        }
    }

    // --- 表 ---

    bool strings_table_view::key_state::in( strings_filter f ) const noexcept
    {
        switch( f )
        {
        case strings_filter::untranslated: return untranslated;
        case strings_filter::unused: return unused;
        case strings_filter::unlisted: return !listed;
        }
        return false;
    }

    void strings_table_view::rebuild_states()
    {
        m_states.clear();
        const auto add = [ this ]( std::string key, bool listed ) {
            const std::size_t uses = m_usage != nullptr ? m_usage->uses( key ).size() : 0;
            key_state s{ .key = std::move( key ), .listed = listed, .pending = false, .untranslated = !listed, .unused = false, .uses = uses };
            if( listed )
            {
                s.pending = m_table.pending( s.key );
                s.untranslated = m_table.missing_somewhere( s.key );
                s.unused = m_usage != nullptr && uses == 0;
            }
            m_states.push_back( std::move( s ) );
        };
        if( m_usage != nullptr )
        {
            for( std::string& k : m_usage->keys() )
            {
                if( !m_table.contains( k ) )
                {
                    add( std::move( k ), false );
                }
            }
        }
        for( const std::string& k : m_table.keys() )
        {
            add( k, true );
        }
        m_filter_counts = {};
        for( const key_state& s : m_states )
        {
            for( std::size_t i = 0; i < strings_filter_count; ++i )
            {
                if( s.in( static_cast<strings_filter>( i ) ) )
                {
                    ++m_filter_counts[ i ];
                }
            }
        }
        m_state_index.clear();
        for( std::size_t i = 0; i < m_states.size(); ++i )
        {
            m_state_index.try_emplace( m_states[ i ].key, i );
        }
        rebuild_shown();
    }

    const strings_table_view::key_state* strings_table_view::state_of( std::string_view key ) const
    {
        const auto found = m_state_index.find( key );
        return found == m_state_index.end() ? nullptr : &m_states[ found->second ];
    }

    // 押した切り替えのどれかに当たる(何も押していなければ全部)
    bool strings_table_view::passes_filters( const key_state& s ) const
    {
        bool any = false;
        for( std::size_t i = 0; i < strings_filter_count; ++i )
        {
            if( m_filters[ i ] )
            {
                any = true;
                if( s.in( static_cast<strings_filter>( i ) ) )
                {
                    return true;
                }
            }
        }
        return !any;
    }

    // 見えるキー(キーの状態・絞り込みが変わったとき)
    void strings_table_view::rebuild_shown()
    {
        const std::string needle = ascii_lower( m_text_filter );
        const auto contains = [ & ]( std::string_view text ) { return ascii_lower( text ).find( needle ) != std::string::npos; };
        std::vector<std::string>& out = m_shown;
        out.clear();
        for( const key_state& s : m_states )
        {
            bool matches = passes_filters( s ) && ( needle.empty() || contains( s.key ) );
            for( std::size_t i = 0; !matches && passes_filters( s ) && i < m_table.files().size(); ++i )
            {
                const std::optional<std::string_view> v = m_table.value( i, s.key );
                matches = v && contains( *v );
            }
            if( matches )
            {
                out.push_back( s.key );
            }
        }
    }

    // 行の書き間違い(エディタの言葉で)
    std::string strings_table_view::describe( const ntxt_line& line ) const
    {
        switch( line.problem )
        {
        case ntxt_problem::not_key_value: return std::string( m_texts( "localization.problem_not_key_value" ) );
        case ntxt_problem::duplicate: return m_texts.format( "localization.problem_duplicate", line.key );
        case ntxt_problem::none: break;
        }
        return {};
    }

    // 食い違いの理由(エディタの言葉で)
    std::string strings_table_view::describe( const strings_table::placeholder_issue& issue ) const
    {
        using kind = strings_table::placeholder_issue::kind;
        using error = ui::placeholder_error::kind;
        switch( issue.what )
        {
        case kind::missing: return m_texts.format( "localization.issue_missing", issue.name );
        case kind::extra: return m_texts.format( "localization.issue_extra", issue.name, m_table.files().front().language );
        case kind::error:
            switch( issue.error.what )
            {
            case error::unclosed: return std::string( m_texts( "localization.issue_unclosed" ) );
            case error::empty: return std::string( m_texts( "localization.issue_empty" ) );
            case error::bad_name: return m_texts.format( "localization.issue_bad_name", issue.name );
            case error::stray_close: return std::string( m_texts( "localization.issue_stray_close" ) );
            }
            break;
        }
        return {};
    }

    ui::node strings_table_view::cell( const strings_cell& at ) const noexcept
    {
        const auto row = std::ranges::find( m_rows, at.key, &row_entry::key );
        if( row == m_rows.end() )
        {
            return {};
        }
        return !at.language ? row->key_cell : *at.language < row->cells.size() ? row->cells[ *at.language ] : ui::node{};
    }

    std::optional<strings_cell> strings_table_view::cell_at( ui::node target ) const
    {
        for( const row_entry& r : m_rows )
        {
            if( !m_doc.within( target, r.box ) )
            {
                continue;
            }
            for( std::size_t i = 0; i < r.cells.size(); ++i )
            {
                if( m_doc.within( target, r.cells[ i ] ) )
                {
                    return strings_cell{ r.key, i };
                }
            }
            return strings_cell{ r.key, std::nullopt };
        }
        return std::nullopt;
    }

    std::optional<strings_cell> strings_table_view::neighbor( const strings_cell& from, strings_move direction ) const
    {
        const std::vector<std::string>& shown = m_shown;
        const auto row = std::ranges::find( shown, from.key );
        if( row == shown.end() )
        {
            return std::nullopt;
        }
        const std::size_t languages = m_table.files().size();
        switch( direction )
        {
        case strings_move::down:
            if( row + 1 != shown.end() )
            {
                return strings_cell{ *( row + 1 ), from.language };
            }
            break;
        case strings_move::next:
            if( const std::size_t next = from.language ? *from.language + 1 : 0; next < languages )
            {
                return strings_cell{ from.key, next };
            }
            break;
        case strings_move::previous:
            if( from.language )
            {
                return strings_cell{ from.key, *from.language > 0 ? std::optional<std::size_t>( *from.language - 1 ) : std::nullopt };
            }
            break;
        }
        return std::nullopt;
    }

    void strings_table_view::rebuild_header()
    {
        destroy_children( m_doc, m_header );
        const ui::node key_head = m_doc.create( m_header, "lz-head", key_layout() );
        m_doc.set_classes( m_doc.create_text( key_head, m_texts( "localization.key" ) ), "lz-head-text" );
        const std::span<const strings_table::language_file> files = m_table.files();
        for( std::size_t i = 0; i < files.size(); ++i )
        {
            const ui::node head = m_doc.create( m_header, "lz-head", cell_layout() );
            m_doc.set_classes( m_doc.create_text( head, files[ i ].modified() ? files[ i ].language + " ●" : files[ i ].language ), "lz-head-text" );
            if( const std::size_t missing = m_table.missing_count( i ); missing > 0 )
            {
                m_doc.set_classes( m_doc.create_text( head, m_texts.format( "localization.missing_count", missing ) ), "lz-head-count" );
            }
            if( const std::size_t issues = m_table.placeholder_issue_keys( i ); issues > 0 )
            {
                m_doc.set_classes( m_doc.create_text( head, m_texts.format( "localization.issue_count", issues ) ), "lz-head-issues" );
            }
        }

        for( std::size_t i = 0; i < strings_filter_count; ++i )   // 切り替えの数
        {
            m_doc.set_text( m_buttons[ i ].count, m_filter_counts[ i ] > 0 ? std::to_string( m_filter_counts[ i ] ) : std::string() );
        }

        destroy_children( m_doc, m_messages );
        std::size_t count = 0;
        for( const strings_table::language_file& f : files )
        {
            for( const ntxt_line& l : f.source.lines )
            {
                if( l.problem != ntxt_problem::none && count++ < shown_messages )
                {
                    m_doc.set_classes( m_doc.create_text( m_messages, std::format( "{}:{}: {}", path_to_utf8( f.path.filename() ), l.number, describe( l ) ) ), "lz-message" );
                }
            }
        }
        for( const strings_table::placeholder_issue& issue : m_table.placeholder_issues() )
        {
            if( count++ < shown_messages )
            {
                m_doc.set_classes( m_doc.create_text( m_messages, std::format( "{}: {}: {}", files[ issue.language ].language, issue.key, describe( issue ) ) ), "lz-message" );
            }
        }
        if( count > shown_messages )
        {
            m_doc.set_classes( m_doc.create_text( m_messages, m_texts.format( "localization.more_messages", count - shown_messages ) ), "lz-message" );
        }
        m_doc.edit_layout( m_messages ).display = count == 0 ? ui::display::none : ui::display::flex;
    }

    void strings_table_view::rebuild_rows()
    {
        m_dirty = false;
        m_editing.reset();   // 入力フィールドの要素は消える(入力フィールドは strings_document が先に壊す)
        destroy_children( m_doc, m_body );
        m_rows.clear();
        const std::vector<std::string>& shown = m_shown;
        if( shown.empty() )
        {
            m_doc.set_classes( m_doc.create_text( m_body, m_texts( m_states.empty() ? "localization.empty" : "localization.no_match" ) ), "lz-note" );
            return;
        }
        for( const std::string& key : shown )
        {
            row_entry r{ .key = key, .box = {}, .key_cell = {}, .cells = {} };
            const key_state* s = state_of( key );
            const char* classes = s != nullptr && !s->listed ? "lz-row lz-unlisted" : s != nullptr && s->pending ? "lz-row lz-pending" : "lz-row";
            r.box = m_doc.create( m_body, classes, row_layout( 26.0f ) );
            r.key_cell = m_doc.create( r.box, "lz-key", key_layout() );
            fill_cell( r.key_cell, strings_cell{ key, std::nullopt } );
            for( std::size_t i = 0; i < m_table.files().size(); ++i )
            {
                r.cells.push_back( m_doc.create( r.box, "lz-cell", cell_layout() ) );
                fill_cell( r.cells.back(), strings_cell{ key, i } );
            }
            m_rows.push_back( std::move( r ) );
        }
        mark( m_selected, true );
    }

    // 所の文字(言語の所は訳の無いマークも)
    void strings_table_view::fill_cell( ui::node n, const strings_cell& at )
    {
        if( !at.language )
        {
            m_doc.set_classes( m_doc.create_text( n, at.key, {}, grow_layout() ), "lz-key-text" );
            m_doc.create_text( n, "" );   // 使われ方のマーク(refresh_key_mark())
            refresh_key_mark( n, at.key );
            return;
        }
        const std::optional<std::string_view> v = m_table.value( *at.language, at.key );
        m_doc.toggle_class( n, "lz-missing", !v );
        m_doc.toggle_class( n, "lz-issue", m_table.has_placeholder_issue( *at.language, at.key ) );
        m_doc.set_classes( m_doc.create_text( n, shown_value( v ), {}, grow_layout() ), "lz-cell-text" );
    }

    // キーの所の使われ方: 未使用のマークか、使っている数(2 つめの子)
    void strings_table_view::refresh_key_mark( ui::node key_cell, std::string_view key )
    {
        const key_state* s = state_of( key );
        const bool unused = s != nullptr && s->unused;
        m_doc.toggle_class( key_cell, "lz-unused", unused );
        const ui::node badge = m_doc.next_sibling( m_doc.first_child( key_cell ) );
        if( !badge.valid() )
        {
            return;
        }
        m_doc.set_text( badge, unused ? std::string( m_texts( "localization.unused" ) ) : s != nullptr && s->uses > 0 ? std::to_string( s->uses ) : std::string() );
        m_doc.set_classes( badge, unused ? "lz-unused-mark" : "lz-uses" );
    }

    void strings_table_view::refresh_cells()
    {
        for( const row_entry& r : m_rows )
        {
            const key_state* s = state_of( r.key );
            m_doc.toggle_class( r.box, "lz-pending", s != nullptr && s->pending );
            m_doc.toggle_class( r.box, "lz-unlisted", s != nullptr && !s->listed );
            if( m_editing != strings_cell{ r.key, std::nullopt } )
            {
                refresh_key_mark( r.key_cell, r.key );
            }
            for( std::size_t i = 0; i < r.cells.size(); ++i )
            {
                if( m_editing && *m_editing == strings_cell{ r.key, i } )
                {
                    continue;
                }
                const std::optional<std::string_view> v = m_table.value( i, r.key );
                m_doc.toggle_class( r.cells[ i ], "lz-missing", !v );
                m_doc.toggle_class( r.cells[ i ], "lz-issue", m_table.has_placeholder_issue( i, r.key ) );
                const std::string shown = shown_value( v );
                if( const ui::node t = m_doc.first_child( r.cells[ i ] ); t.valid() && m_doc.text( t ) != shown )
                {
                    m_doc.set_text( t, shown );
                }
            }
        }
    }

    void strings_table_view::mark( const std::optional<strings_cell>& at, bool on )
    {
        if( const ui::node n = at ? cell( *at ) : ui::node{}; n.valid() )
        {
            m_doc.toggle_class( n, "lz-selected", on );
        }
    }

    void strings_table_view::select( std::optional<strings_cell> at )
    {
        if( at && at->language && *at->language >= m_table.files().size() )
        {
            at->language.reset();
        }
        if( m_selected == at )
        {
            return;
        }
        mark( m_selected, false );
        m_selected = std::move( at );
        mark( m_selected, true );
        m_scroll_pending = m_selected.has_value();
    }

    // 選んだ行が見えるようにずらす(並べた後。作ったばかりの行はまだ大きさが無いので次のフレームに)
    void strings_table_view::scroll_to_selected()
    {
        const ui::node n = m_selected ? cell( *m_selected ) : ui::node{};
        if( !n.valid() )
        {
            m_scroll_pending = false;
            return;
        }
        const ui::rect r = m_doc.bounds( n );
        const ui::rect view = m_doc.bounds( m_body );
        if( r.height() <= 0.0f || view.height() <= 0.0f )
        {
            return;
        }
        m_scroll_pending = false;
        const float scale = std::max( m_doc.scale(), 1e-6f );
        glm::vec2 offset = m_doc.scroll( m_body );
        if( r.min.y < view.min.y )
        {
            offset.y -= ( view.min.y - r.min.y ) / scale;
        }
        else if( r.max.y > view.max.y )
        {
            offset.y += ( r.max.y - view.max.y ) / scale;
        }
        m_doc.set_scroll( m_body, offset );
    }
}
