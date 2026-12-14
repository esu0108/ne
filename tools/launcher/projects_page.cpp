#include "projects_page.h"

#include "ne/core/log.h"
#include "ne/core/utf8.h"
#include "ne/project/recent.h"

#include <algorithm>
#include <format>
#include <string>

namespace launcher
{
    namespace ui = ne::ui;
    namespace project = ne::project;

    namespace
    {
        // ASCII の大文字を小文字に(UTF-8 の 2 バイト目以降はそのまま)
        std::string folded( std::string_view text )
        {
            std::string out( text );
            for( char& c : out )
            {
                if( c >= 'A' && c <= 'Z' )
                {
                    c = static_cast<char>( c - 'A' + 'a' );
                }
            }
            return out;
        }

        std::string_view trimmed( std::string_view text )
        {
            const auto first = text.find_first_not_of( " \t" );
            return first == std::string_view::npos ? std::string_view() : text.substr( first, text.find_last_not_of( " \t" ) - first + 1 );
        }
    }

    bool matches_search( const project::project_info& info, std::string_view query )
    {
        const std::string wanted = folded( trimmed( query ) );
        return wanted.empty() || folded( info.name ).find( wanted ) != std::string::npos ||
               folded( ne::path_to_utf8( info.folder ) ).find( wanted ) != std::string::npos;
    }

    projects_page::projects_page( const page_context& context, settings_store& settings, icon_source& icons, std::filesystem::path recent_file )
        : m_context( context ), m_settings( settings ), m_icons( icons ), m_recent_file( std::move( recent_file ) )
    {
        m_list = context.view.find( "cards" );
        m_open_row = context.view.find( "open-row" );
        m_empty = context.view.find( "empty" );
        m_empty_create = context.view.find( "empty-create" );
        m_empty_open = context.view.find( "empty-open" );
        m_tools = context.view.find( "projects-tools" );
        m_no_match = context.view.find( "no-match" );
        m_search = std::make_unique<ui::text_field>( context.doc, context.input, context.view.find( "search-slot" ), launcher_field_options( context.board ) );
        context.doc.add_class( m_search->box(), "field" );
        m_order_choices = std::make_unique<choice_group>( context.doc, context.markup, context.view.find( "order-choices" ),
                                                          std::vector<std::string>{ "@projects.order_recent", "@projects.order_name" } );   // project_order の順
        context.localizer.apply( context.view.find( "order-choices" ) );
        m_order_choices->select( 0 );
        refresh_texts();
        m_recent = m_recent_file.empty() ? std::vector<std::filesystem::path>() : project::load_recent( m_recent_file );
        if( !m_recent.empty() )
        {
            m_selected = m_recent.front();
        }
        rebuild_cards();
    }

    projects_page::~projects_page()
    {
        for( card& c : m_cards )
        {
            c.view.destroy( m_context.doc );
        }
    }

    void projects_page::rebuild_cards()
    {
        ui::document& doc = m_context.doc;
        for( card& c : m_cards )
        {
            c.view.destroy( doc );
        }
        m_cards.clear();
        for( const std::filesystem::path& folder : m_recent )
        {
            auto opened = project::open( folder, project_messages( m_context.texts ) );   // 読めないものは並べない(文は使わない)
            if( !opened )
            {
                continue;
            }
            card& c = m_cards.emplace_back();
            c.info = std::move( opened ).value();
            c.view = m_context.markup.instantiate_template( "card", doc, m_list );
            doc.move( c.view.root(), m_list, m_open_row );   // 「既存のプロジェクトを開く」は最後に
            m_context.localizer.apply( c.view.root() );
            const auto find = [ &c ]( std::string_view id ) { return c.view.find( id ); };
            c.root = find( "card" );
            c.run = find( "run" );
            c.editor = find( "editor" );
            c.build = find( "build" );
            c.ide = find( "ide" );
            c.ide_label = find( "ide-label" );
            c.remove = find( "remove" );
            doc.set_image( find( "icon" ), m_icons.get( c.info.icon ) );   // 無いか読めなければ既定のアイコン
            doc.set_text( find( "name" ), c.info.name );
            doc.set_text( find( "path" ), ne::path_to_utf8( folder ) );
            doc.set_text( find( "version" ), std::format( "ne {}", c.info.engine_version ) );
            doc.toggle_class( find( "badge" ), "outdated", c.info.engine_version != project::engine_version() );
        }
        if( std::ranges::none_of( m_cards, [ this ]( const card& c ) { return c.info.folder == m_selected; } ) )
        {
            m_selected = m_cards.empty() ? std::filesystem::path() : m_cards.front().info.folder;
        }
        doc.toggle_class( m_list, "hidden", m_cards.empty() );
        doc.toggle_class( m_empty, "hidden", !m_cards.empty() );
        doc.toggle_class( m_tools, "hidden", m_cards.empty() );
        m_label_ide.reset();   // 新しいカードにも文字を入れる(refresh())
        m_icons_changed = true;
        arrange();
    }

    void projects_page::arrange()
    {
        ui::document& doc = m_context.doc;
        m_shown.clear();
        for( std::size_t i = 0; i < m_cards.size(); ++i )
        {
            const bool shown = matches_search( m_cards[ i ].info, m_search->text() );
            doc.toggle_class( m_cards[ i ].view.root(), "hidden", !shown );
            if( shown )
            {
                m_shown.push_back( i );
            }
        }
        if( m_order == ne::editor::project_order::name )
        {
            // 名前が同じなら最近使った順(m_cards の順)
            std::ranges::stable_sort( m_shown, [ this ]( std::size_t a, std::size_t b ) {
                return folded( m_cards[ a ].info.name ) < folded( m_cards[ b ].info.name );
            } );
        }
        for( const std::size_t i : m_shown )
        {
            doc.move( m_cards[ i ].view.root(), m_list, m_open_row );   // この順に、「既存のプロジェクトを開く」の前へ
        }
        const bool none = !m_cards.empty() && m_shown.empty();
        doc.toggle_class( m_no_match, "hidden", !none );
        if( none )
        {
            doc.set_text( m_no_match, m_context.texts.format( "projects.no_match", trimmed( m_search->text() ) ) );
        }
    }

    std::vector<std::string> projects_page::shown_names() const
    {
        std::vector<std::string> names;
        for( const std::size_t i : m_shown )
        {
            names.push_back( m_cards[ i ].info.name );
        }
        return names;
    }

    void projects_page::process( bool building )
    {
        m_requests.clear();
        m_icons_changed = false;
        const ui::interaction& input = m_context.input;
        m_search->process();
        if( m_search->changed() )
        {
            arrange();
        }
        if( const auto chosen = m_order_choices->clicked( input ) )
        {
            m_settings.values.order = *chosen == 1 ? ne::editor::project_order::name : ne::editor::project_order::recent;
            m_settings.save();   // 次に開いたときも同じ並べ方(見た目は refresh() で合わせる)
        }
        if( input.clicked( m_open_row ) || input.clicked( m_empty_open ) )
        {
            m_requests.push_back( { .action = projects_action::open_existing } );
        }
        if( input.clicked( m_empty_create ) )
        {
            m_requests.push_back( { .action = projects_action::create } );
        }
        for( const card& c : m_cards )
        {
            if( input.clicked( c.remove ) )
            {
                std::erase( m_recent, c.info.folder );   // save_recent() がカードを作り直す
                save_recent();
                return;
            }
            if( input.clicked( c.ide ) )
            {
                m_requests.push_back( { .action = projects_action::open_in_ide, .project = &c.info } );
                return;
            }
            if( !building )
            {
                const auto start = [ & ]( std::optional<project::executable_kind> after ) {
                    m_requests.push_back( { .action = projects_action::start, .project = &c.info, .after = after } );
                };
                if( input.clicked( c.run ) )
                {
                    start( project::executable_kind::game );
                    return;
                }
                if( input.clicked( c.editor ) )
                {
                    start( project::executable_kind::editor );
                    return;
                }
                if( input.clicked( c.build ) )
                {
                    start( std::nullopt );
                    return;
                }
            }
            if( input.clicked( c.root ) )
            {
                m_selected = c.info.folder;
            }
        }
    }

    void projects_page::refresh( bool building )
    {
        ui::document& doc = m_context.doc;
        const ne::editor::user_settings& settings = m_settings.values;
        if( settings.order != m_order )
        {
            m_order = settings.order;
            m_order_choices->select( m_order == ne::editor::project_order::name ? 1 : 0 );
            arrange();
        }
        // 設定のコードエディタ・言語が変わったときと、カードを作り直したときだけ書き換える
        if( m_label_ide != settings.ide || m_label_language != m_context.texts.language() )
        {
            m_label_ide = settings.ide;
            m_label_language = m_context.texts.language();
            const std::string label = m_context.texts.format( "card.ide", project::ide_name( to_ide( settings.ide ) ) );
            for( const card& c : m_cards )
            {
                doc.set_text( c.ide_label, label );
            }
        }
        for( const card& c : m_cards )
        {
            doc.set_state( c.root, ui::state_bit::selected, c.info.folder == m_selected );
            for( const ui::node button : { c.run, c.editor, c.build } )
            {
                doc.set_state( button, ui::state_bit::disabled, building );
            }
        }
    }

    void projects_page::refresh_texts()
    {
        m_search->set_placeholder( m_context.texts( "projects.search" ) );
        arrange();   // 当たらないときの文
    }

    void projects_page::remember( const std::filesystem::path& folder )
    {
        m_recent = project::add_recent( m_recent, folder );
        m_selected = folder;
        save_recent();
    }

    void projects_page::save_recent()
    {
        if( !m_recent_file.empty() )
        {
            if( auto saved = project::save_recent( m_recent_file, m_recent ); !saved )
            {
                ne::log_warning( "{}", saved.error().message );
            }
        }
        rebuild_cards();
    }

    std::vector<std::filesystem::path> projects_page::icons_in_use() const
    {
        std::vector<std::filesystem::path> used;
        for( const card& c : m_cards )
        {
            used.push_back( c.info.icon );
        }
        return used;
    }

    ui::node projects_page::card_button( std::size_t index, std::string_view id ) const
    {
        if( index >= m_cards.size() )
        {
            return {};
        }
        const card& c = m_cards[ index ];
        if( id == "card" )
        {
            return c.root;
        }
        return c.view.find( id );
    }
}
