#include "strings_document.h"

#include "editor_theme.h"
#include "panel_helpers.h"
#include "ui_layout_document.h"

#include "ne/asset/extensions.h"
#include "ne/asset/source_types.h"
#include "ne/core/log.h"
#include "ne/core/utf8.h"
#include "ne/platform/file_dialog.h"
#include "ne/ui/string_table.h"

#include <algorithm>
#include <format>
#include <utility>

namespace ne::editor
{
    namespace
    {
        constexpr u32 menu_rename = 1;
        constexpr u32 menu_duplicate = 2;
        constexpr u32 menu_remove = 3;
        constexpr u32 menu_use = 100;   // + 使っている所の番号
        constexpr std::size_t menu_uses = 12;
        constexpr float usage_interval = 2.0f;   // プロジェクトの .nui とコードを見直す(秒)

        // タブの中身の箱(縦に: 上の帯、見出し、行、理由の帯)
        ui::node make_box( ui::document& doc, ui::node view )
        {
            doc.edit_layout( view ).direction = ui::flex_direction::column;
            ui::layout_style box = column_layout();
            box.flex_grow = 1.0f;
            box.flex_shrink = 1.0f;
            box.min_height = ui::length::px( 0.0f );
            return doc.create( view, "lz-box", box );
        }

        std::unique_ptr<ui::text_field> make_field( ui::document& doc, ui::interaction& input, ui::clipboard* board, ui::node parent, std::string_view placeholder,
                                                    const ui::layout_style& layout )
        {
            auto field = std::make_unique<ui::text_field>( doc, input, parent, editor_field_options( 12.0f, board, placeholder ), layout );
            doc.add_class( field->box(), "lz-field" );
            return field;
        }

        ui::layout_style new_key_layout()
        {
            ui::layout_style l = row_layout( 24.0f );
            l.width = ui::length::px( strings_table_view::key_width );
            return l;
        }
    }

    std::filesystem::path strings_folder_of( const std::filesystem::path& file )
    {
        return asset::lower_extension( file ) == asset::extensions::strings ? file.parent_path() : file;
    }

    strings_document::strings_document( strings_document_desc desc )
        : file_document( std::move( desc.folder ) ), m_doc( desc.host.doc ), m_input( desc.host.input ), m_texts( desc.host.texts ),
          m_clipboard( desc.host.clipboard ), m_drafts( desc.drafts ), m_usage( desc.usage ), m_panels{ desc.panel },
          m_game_languages( std::move( desc.languages ) ),
          m_history( [ this ] { return m_table.state(); },
                     [ this ]( std::string_view state ) {
                         finish_edit( false );
                         m_table.restore( state );
                         table_changed();
                     } ),
          m_box( make_box( m_doc, desc.host.view ) ), m_bar( m_doc.create( m_box, "lz-bar", row_layout( 36.0f ) ) ),
          m_filter( make_field( m_doc, m_input, m_clipboard, m_bar, m_texts( "localization.filter" ), grow_layout() ) ),
          m_view( { .doc = m_doc, .texts = m_texts, .box = m_box, .bar = m_bar, .table = m_table, .usage = m_usage } ),
          m_new_key( make_field( m_doc, m_input, m_clipboard, m_bar, m_texts( "localization.new_key" ), new_key_layout() ) ),
          m_cell_editor( m_doc, m_input, m_clipboard ), m_menu( desc.host.root )
    {
        if( m_usage != nullptr )
        {
            m_usage->request();   // 結果は update() で受け取る
            m_usage_version = m_usage->version();
        }
        load();
        m_history.reset();
    }

    strings_document::~strings_document() { forget_drafts(); }

    std::string strings_document::title() const { return std::string( m_texts( "localization.title" ) ); }

    std::string strings_document::file_name() const { return m_texts.format( "document.strings", path_to_utf8( file().filename() ) ); }

    std::string strings_document::status() const
    {
        return m_texts.format( "localization.status", m_table.keys().size(), m_table.files().size(), m_table.missing_total(), m_table.placeholder_issue_keys(),
                               m_table.problem_count() );
    }

    bool strings_document::typing() const
    {
        return m_cell_editor.focused() || m_filter->focused() || m_new_key->focused();
    }

    // --- 中身 ---

    std::vector<watched_file> strings_document::watch_list() const
    {
        std::vector<watched_file> out;
        std::error_code ec;
        for( const std::filesystem::directory_entry& e : std::filesystem::directory_iterator( file(), ec ) )
        {
            if( e.is_regular_file( ec ) && asset::lower_extension( e.path() ) == asset::extensions::strings )
            {
                out.emplace_back( e.path() );
            }
        }
        std::ranges::sort( out, {}, &watched_file::path );
        return out;
    }

    void strings_document::load()
    {
        finish_edit( false );
        forget_drafts();   // ファイルの並びが変わることがある
        m_table.load( file(), m_game_languages );
        m_watched = watch_list();
        publish_drafts();
        m_view.reload();
    }

    result<void> strings_document::save()
    {
        finish_edit( true );
        if( auto saved = m_table.save(); !saved )
        {
            return saved;
        }
        m_watched = watch_list();   // 自分で書いたものは読み直さない
        m_history.mark_saved();
        table_changed();   // 見出しの ● を消す
        return {};
    }

    void strings_document::revert()
    {
        load();
        m_history.reset();
    }

    void strings_document::changed( std::string_view undo_name )
    {
        m_history.changed( undo_name );
        table_changed();
    }

    void strings_document::table_changed()
    {
        publish_drafts();
        m_view.refresh();
    }

    void strings_document::publish_drafts()
    {
        if( m_drafts == nullptr )
        {
            return;
        }
        for( const strings_table::language_file& f : m_table.files() )
        {
            if( f.modified() )
            {
                m_drafts->set( f.path, f.text );
            }
            else
            {
                m_drafts->erase( f.path );
            }
        }
    }

    void strings_document::forget_drafts()
    {
        if( m_drafts != nullptr )
        {
            for( const strings_table::language_file& f : m_table.files() )
            {
                m_drafts->erase( f.path );
            }
        }
    }

    // --- 直す ---

    void strings_document::set_value( std::size_t language, std::string_view entry_key, std::string_view value )
    {
        if( m_table.set_value( language, entry_key, value ) )
        {
            changed( m_texts.format( value.empty() ? "undo.strings_clear" : "undo.strings_set", entry_key ) );
        }
    }

    bool strings_document::add_key( std::string_view entry_key )
    {
        if( m_table.add_key( entry_key ) )
        {
            changed( m_texts.format( "undo.strings_add", entry_key ) );
        }
        if( !m_table.contains( entry_key ) )
        {
            return false;   // 使えない名前
        }
        show_key( entry_key );
        m_view.select( strings_cell{ std::string( entry_key ), m_table.files().empty() ? std::nullopt : std::optional<std::size_t>( 0 ) } );
        return true;
    }

    bool strings_document::rename_key( std::string_view from, std::string_view to )
    {
        if( !m_table.rename_key( from, to ) )
        {
            return false;
        }
        if( const std::optional<strings_cell>& s = m_view.selected(); s && s->key == from )
        {
            m_view.select( strings_cell{ std::string( to ), s->language } );
        }
        changed( m_texts.format( "undo.strings_rename", from ) );
        return true;
    }

    void strings_document::duplicate_key( std::string_view entry_key )
    {
        if( const std::optional<std::string> copy = m_table.duplicate_key( entry_key ) )
        {
            changed( m_texts.format( "undo.strings_duplicate", entry_key ) );
            m_view.select( strings_cell{ *copy, std::nullopt } );
        }
    }

    void strings_document::remove_key( std::string_view entry_key )
    {
        if( !m_table.remove_key( entry_key ) )
        {
            return;
        }
        if( const std::optional<strings_cell>& s = m_view.selected(); s && s->key == entry_key )
        {
            m_view.select( std::nullopt );
        }
        changed( m_texts.format( "undo.strings_remove", entry_key ) );
    }

    void strings_document::set_filter( std::string_view text )
    {
        if( m_filter->text() != text )
        {
            m_filter->set_text( text );
        }
        m_view.set_text_filter( text );
    }

    void strings_document::show_key( std::string_view entry_key )
    {
        if( !m_view.shows( entry_key ) )
        {
            m_filter->set_text( "" );
            m_view.clear_filters();
        }
    }

    // --- 入力フィールド ---

    // その所を入力フィールドにする(表を作り直すまで)
    void strings_document::begin_edit( const strings_cell& at )
    {
        finish_edit( true );
        if( const ui::node place = m_view.begin_editing( at ); place.valid() )
        {
            m_cell_editor.open( place, at, at.language ? ui::escape_string( m_table.value( *at.language, at.key ).value_or( std::string_view() ) ) : at.key );
        }
    }

    void strings_document::finish_edit( bool commit )
    {
        if( const std::optional<strings_cell_editor::finished> done = m_cell_editor.close( commit ) )
        {
            apply( *done );
        }
    }

    void strings_document::apply( const strings_cell_editor::finished& done )
    {
        m_view.end_editing();
        const std::optional<strings_cell> next = done.then ? m_view.neighbor( done.at, *done.then ) : std::nullopt;   // 直す前の並びで
        strings_cell shown = done.at;
        if( done.typed && done.at.language )
        {
            set_value( *done.at.language, done.at.key, ui::unescape_string( *done.typed ) );
        }
        else if( done.typed && rename_key( done.at.key, *done.typed ) )
        {
            shown.key = *done.typed;
        }
        if( next )
        {
            begin_edit( *next );
        }
        else
        {
            m_view.select( shown );
        }
    }

    // --- 開く ---

    // ファイルの名前の言語の列。キーがあればその所を直し始める(無いキーは足す)
    void strings_document::reveal( const std::filesystem::path& file_path, std::string_view anchor )
    {
        const std::optional<std::size_t> language =
            asset::lower_extension( file_path ) == asset::extensions::strings ? m_table.find_language( path_to_utf8( file_path.stem() ) ) : std::nullopt;
        if( !anchor.empty() )
        {
            const std::optional<std::size_t> column = language ? language : m_table.files().empty() ? std::nullopt : std::optional<std::size_t>( 0 );
            if( add_key( anchor ) )
            {
                begin_edit( strings_cell{ std::string( anchor ), column } );
            }
            return;
        }
        const std::vector<std::string> shown = m_view.shown_keys();
        if( shown.empty() )
        {
            return;
        }
        finish_edit( true );
        m_view.select( strings_cell{ m_view.selected() ? m_view.selected()->key : shown.front(), language } );
    }

    // --- 毎フレーム ---

    void strings_document::update( float delta_time )
    {
        if( m_poll.due( delta_time ) && !modified() && !m_view.editing() && watch_list() != m_watched )
        {
            load();
            m_history.reset();
        }
        m_usage_timer += delta_time;
        if( m_usage != nullptr && m_usage_timer >= usage_interval && m_doc.bounds( m_box ).height() > 0.0f )   // 表が見えている間だけ
        {
            m_usage_timer = 0.0f;
            m_usage->request();   // ジョブで調べる(調べている途中なら何もしない)
        }
        if( m_usage != nullptr )
        {
            (void)m_usage->receive();   // 調べ終えていれば取り込む(ほかのタブが頼んだものも)
        }
        if( m_usage != nullptr && m_usage->version() != m_usage_version )   // 使っている所が変わった: キーのマークと表に無い行
        {
            m_usage_version = m_usage->version();
            m_view.refresh();
        }
        m_view.update();
    }

    void strings_document::process( const editor_frame& frame )
    {
        if( const auto press = std::ranges::find_if( frame.raw.pointer_events, []( const platform::pointer_event& p ) { return p.down; } );
            press != frame.raw.pointer_events.end() )
        {
            m_active = m_view.inside( press->position );
        }
        m_menu.process();
        handle_menu();

        const auto run = [ & ]( ui::text_field& f ) { f.process(); };
        run( *m_filter );
        if( m_filter->changed() )
        {
            m_view.set_text_filter( m_filter->text() );
        }
        run( *m_new_key );
        if( m_new_key->submitted() && add_key( m_new_key->text() ) )
        {
            m_new_key->set_text( "" );
            begin_edit( *m_view.selected() );
            return;
        }
        if( const std::optional<strings_cell_editor::finished> done = m_cell_editor.process( frame ) )
        {
            apply( *done );
            if( !done->outside )
            {
                return;   // Enter・Tab・Esc(このフレームのイベントは見ない)。外を押したなら押した所も続けて見る
            }
        }
        process_events();
        if( m_active && !typing() && !m_menu.is_open() )
        {
            for( const platform::text_event& t : frame.input.text_events )
            {
                if( t.type == platform::text_event::kind::key && !t.control && !t.alt )
                {
                    key( t );
                }
                if( m_view.editing() )
                {
                    return;
                }
            }
        }
    }

    // 押す: 切り替え、言語の所は直し始める、キーの所は選ぶ(ダブルクリックで名前を変える)、右クリックでメニュー
    void strings_document::process_events()
    {
        for( const ui::event& e : m_input.events() )
        {
            if( e.type == ui::event_type::click )
            {
                if( const std::optional<strings_filter> f = m_view.filter_button_at( e.target ) )
                {
                    m_view.set_filter_on( *f, !m_view.filter_on( *f ) );
                    continue;
                }
            }
            const std::optional<strings_cell> at = m_view.cell_at( e.target );
            if( !at || m_view.editing() == at )
            {
                continue;
            }
            if( e.type == ui::event_type::click && at->language )
            {
                begin_edit( *at );
                return;
            }
            if( e.type == ui::event_type::click )
            {
                finish_edit( true );
                m_view.select( at );
            }
            else if( e.type == ui::event_type::double_click && !at->language )
            {
                begin_edit( *at );
                return;
            }
            else if( e.type == ui::event_type::context_menu )
            {
                finish_edit( true );
                m_view.select( at );
                open_menu( at->key, e.position );
                return;
            }
        }
    }

    void strings_document::key( const platform::text_event& t )
    {
        const std::vector<std::string>& shown = m_view.shown_keys();
        if( shown.empty() )
        {
            return;
        }
        if( !m_view.selected() )
        {
            if( t.pressed_key == platform::key::down || t.pressed_key == platform::key::up )
            {
                m_view.select( strings_cell{ shown.front(), std::nullopt } );
            }
            return;
        }
        const strings_cell at = *m_view.selected();
        const auto row = std::ranges::find( shown, at.key );
        const std::size_t index = row == shown.end() ? 0 : static_cast<std::size_t>( row - shown.begin() );
        switch( t.pressed_key )
        {
        case platform::key::up: m_view.select( strings_cell{ shown[ index > 0 ? index - 1 : 0 ], at.language } ); break;
        case platform::key::down: m_view.select( strings_cell{ shown[ std::min( index + 1, shown.size() - 1 ) ], at.language } ); break;
        case platform::key::left:
            if( const std::optional<strings_cell> previous = m_view.neighbor( at, strings_move::previous ) )
            {
                m_view.select( previous );
            }
            break;
        case platform::key::right:
            if( const std::optional<strings_cell> next = m_view.neighbor( at, strings_move::next ) )
            {
                m_view.select( next );
            }
            break;
        case platform::key::enter:
        case platform::key::f2: begin_edit( at ); break;
        case platform::key::delete_key:
            if( at.language )
            {
                set_value( *at.language, at.key, {} );
            }
            else
            {
                remove_key( at.key );
            }
            break;
        default: break;
        }
    }

    void strings_document::open_menu( std::string_view entry_key, glm::vec2 position )
    {
        m_menu_key = std::string( entry_key );
        const std::span<const string_key_use> uses = m_usage != nullptr ? m_usage->uses( entry_key ) : std::span<const string_key_use>();
        m_menu_uses.assign( uses.begin(), uses.begin() + static_cast<std::ptrdiff_t>( std::min( uses.size(), menu_uses ) ) );
        std::vector<ui::menu_item> places;
        for( std::size_t i = 0; i < m_menu_uses.size(); ++i )
        {
            places.push_back( ui::menu_item::action( menu_use + static_cast<u32>( i ),
                                                     std::format( "{}:{}", path_to_utf8( m_menu_uses[ i ].file.filename() ), m_menu_uses[ i ].line ) ) );
        }
        const bool listed = m_table.contains( entry_key );
        std::vector<ui::menu_item> items;
        items.push_back( places.empty() ? ui::menu_item::action( menu_use, std::string( m_texts( "localization.uses" ) ), {}, false )
                                        : ui::menu_item::submenu( std::string( m_texts( "localization.uses" ) ), std::move( places ) ) );
        items.push_back( ui::menu_item::divider() );
        items.push_back( ui::menu_item::action( menu_rename, std::string( m_texts( "localization.rename" ) ), {}, listed ) );
        items.push_back( ui::menu_item::action( menu_duplicate, std::string( m_texts( "localization.duplicate" ) ), {}, listed ) );
        items.push_back( ui::menu_item::action( menu_remove, std::string( m_texts( "localization.remove" ) ), {}, listed ) );
        m_menu.open( std::move( items ), position );
    }

    void strings_document::handle_menu()
    {
        const std::optional<u32> chosen = m_menu.selected();
        if( !chosen )
        {
            return;
        }
        const std::string entry_key = std::exchange( m_menu_key, std::string() );
        switch( *chosen )
        {
        case menu_rename: begin_edit( strings_cell{ entry_key, std::nullopt } ); break;
        case menu_duplicate: duplicate_key( entry_key ); break;
        case menu_remove: remove_key( entry_key ); break;
        default:
            if( *chosen >= menu_use && *chosen - menu_use < m_menu_uses.size() )
            {
                open_use( m_menu_uses[ *chosen - menu_use ] );
            }
            break;
        }
    }

    void strings_document::open_use( const string_key_use& use )
    {
        if( asset::lower_extension( use.file ) == asset::extensions::ui )
        {
            m_link = document_link{ .asset_type = std::string( ui_asset_type ), .file = use.file, .anchor = {} };
        }
        else if( !platform::reveal_in_explorer( use.file ) )
        {
            log_info( "{}:{}", path_to_utf8( use.file ), use.line );
        }
    }
}
