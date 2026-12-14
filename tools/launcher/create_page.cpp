#include "create_page.h"

#include "ne/core/language_catalog.h"
#include "ne/core/utf8.h"
#include "ne/editor/editor_fonts.h"
#include "ne/project/project.h"

#include <algorithm>
#include <format>
#include <system_error>

namespace launcher
{
    namespace ui = ne::ui;
    namespace project = ne::project;

    create_page::create_page( const page_context& context, ui::ui_root& root, ne::ui::document_localizer& popup_localizer, icon_source& icons,
                              std::vector<std::string> initial_languages )
        : m_context( context ), m_icons( icons )
    {
        const auto find = [ &context ]( std::string_view id ) { return context.view.find( id ); };
        ui::document& doc = context.doc;
        m_name_error = find( "name-error" );
        m_choose = find( "choose" );
        m_preview = find( "preview" );
        m_create = find( "create" );
        m_message = find( "create-message" );
        m_fonts = find( "fonts-summary" );
        m_language_error = find( "language-error" );
        m_icon_preview = find( "icon-preview" );
        m_icon_name = find( "icon-name" );
        m_icon_choose = find( "icon-choose" );
        m_icon_reset = find( "icon-reset" );
        m_icon_error = find( "icon-error" );
        m_languages = std::make_unique<language_picker>( doc, context.input, root, context.markup, find( "languages" ), popup_localizer,
                                                         std::move( initial_languages ), context.texts( "picker.search" ), context.board );
        m_name = std::make_unique<ui::text_field>( doc, context.input, find( "name-slot" ), launcher_field_options( context.board, "my_game" ) );
        doc.add_class( m_name->box(), "field" );
        m_name->set_text( "my_game" );
        m_parent = std::make_unique<ui::text_field>( doc, context.input, find( "parent-slot" ), launcher_field_options( context.board, "C:\\Users\\you\\games" ) );
        doc.add_class( m_parent->box(), "field" );
        for( const project::module_option& option : project::module_options() )
        {
            m_module_nodes.push_back( find( std::format( "module-{}", option.id ) ) );
        }
        refresh_icon();
        refresh_modules();
    }

    create_page::~create_page() = default;

    void create_page::process()
    {
        m_requests.clear();
        m_icon_changed = false;
        const ui::interaction& clicks = m_context.input;
        m_name->process();
        m_parent->process();
        m_languages->process();
        if( m_languages->changed() )
        {
            validate();
        }
        if( clicks.clicked( m_choose ) )
        {
            m_requests.push_back( { .action = create_action::choose_parent, .folder = ne::utf8_to_path( m_parent->text() ) } );
        }
        if( clicks.clicked( m_icon_choose ) )
        {
            m_requests.push_back( { .action = create_action::choose_icon, .folder = m_icon.empty() ? std::filesystem::path() : m_icon.parent_path() } );
        }
        if( clicks.clicked( m_icon_reset ) && !m_icon.empty() )
        {
            set_icon( {} );
        }
        for( std::size_t i = 0; i < m_module_nodes.size(); ++i )
        {
            if( clicks.clicked( m_module_nodes[ i ] ) )
            {
                toggle_module( project::module_options()[ i ].id );
            }
        }
        if( m_name->changed() || m_parent->changed() )
        {
            m_parent_edited = m_parent_edited || m_parent->changed();
            validate();
            m_context.doc.set_text( m_message, "" );
        }
        if( clicks.clicked( m_create ) || m_name->submitted() || m_parent->submitted() )
        {
            create();
        }
    }

    void create_page::use_default_parent( const std::filesystem::path& default_parent )
    {
        if( !m_parent_edited )   // 設定の「置く場所」を変えたかもしれない
        {
            m_parent->set_text( ne::path_to_utf8( default_parent ) );
            validate();
        }
    }

    void create_page::shown( const std::filesystem::path& default_parent )
    {
        use_default_parent( default_parent );
        m_context.input.set_focus( m_name->box() );
    }

    void create_page::set_parent( const std::filesystem::path& folder )
    {
        m_parent->set_text( ne::path_to_utf8( folder ) );
        m_parent_edited = true;
        validate();
    }

    void create_page::set_icon( const std::filesystem::path& image_path )
    {
        m_icon = image_path;
        refresh_icon();
        validate();
    }

    void create_page::refresh_texts()
    {
        m_languages->set_search_placeholder( m_context.texts( "picker.search" ) );
        refresh_icon();
        validate();
    }

    std::filesystem::path create_page::new_folder() const { return ne::utf8_to_path( m_parent->text() ) / ne::utf8_to_path( m_name->text() ); }

    bool create_page::validate()
    {
        ui::document& doc = m_context.doc;
        const ne::editor::text_catalog& texts = m_context.texts;
        const std::string& name = m_name->text();
        const bool parent_missing = m_parent->text().empty();
        std::string_view name_error;
        if( name.empty() )
        {
            name_error = texts( "create.error_name_empty" );
        }
        else if( !project::valid_name( name ) )
        {
            name_error = texts( "create.error_name_chars" );
        }
        else if( !parent_missing )
        {
            std::error_code ec;
            const std::filesystem::path folder = new_folder();
            if( std::filesystem::exists( folder, ec ) && !std::filesystem::is_empty( folder, ec ) )
            {
                name_error = texts( "create.error_not_empty" );
            }
        }
        doc.set_text( m_name_error, name_error );
        doc.toggle_class( m_name_error, "hidden", name_error.empty() );
        doc.set_state( m_name->box(), ui::state_bit::invalid, !name_error.empty() );
        doc.set_state( m_parent->box(), ui::state_bit::invalid, parent_missing );
        doc.set_text( m_preview, parent_missing ? std::string( texts( "create.choose_location" ) ) : texts.format( "create.preview", ne::path_to_utf8( new_folder() ) ) );

        // 言語: 入るフォント(Noto Sans と要る CJK)と大きさ
        const std::vector<std::string>& chosen = m_languages->languages();
        std::string fonts;
        ne::u64 bytes = 0;
        for( const ne::catalog_font* font : ne::fonts_for_languages( chosen ) )
        {
            fonts += fonts.empty() ? "" : ", ";
            fonts += font->name;
            bytes += font->bytes;
        }
        doc.set_text( m_fonts, texts.format( "create.fonts", fonts, ( bytes + 512 * 1024 ) / ( 1024 * 1024 ) ) );
        doc.set_text( m_language_error, chosen.empty() ? texts( "create.error_no_language" ) : std::string_view() );
        doc.toggle_class( m_language_error, "hidden", !chosen.empty() );
        return name_error.empty() && !parent_missing && !chosen.empty() && m_icon_readable;
    }

    void create_page::create()
    {
        if( !validate() )
        {
            return;
        }
        const project::project_desc desc{ .name = m_name->text(),
                                          .engine = project::default_engine(),
                                          .languages = m_languages->languages(),
                                          .modules = m_modules,
                                          .icon = m_icon };
        const std::filesystem::path folder = new_folder();
        // フォントはランチャーの隣の editor/fonts/ から写す(ne_deploy_editor() が表のフォントを全部置く。配った先でも同じ所にある)
        if( auto created = project::create( folder, desc, project::engine_version(), ne::editor::editor_font_directory(),
                                            project_messages( m_context.texts ) );
            !created )
        {
            m_context.doc.set_text( m_message, created.error().message );
            return;
        }
        m_requests.push_back( { .action = create_action::created, .folder = folder } );
    }

    // アイコン(選んだ画像か既定のもの)を見せる。画像を選び直したときと、言語を変えたときに
    void create_page::refresh_icon()
    {
        ui::document& doc = m_context.doc;
        doc.set_image( m_icon_preview, m_icons.get( m_icon, &m_icon_readable ) );
        doc.set_text( m_icon_name, m_icon.empty() ? std::string( m_context.texts( "create.icon_default" ) ) : ne::path_to_utf8( m_icon.filename() ) );
        doc.set_state( m_icon_reset, ui::state_bit::disabled, m_icon.empty() );
        doc.set_text( m_icon_error, m_icon_readable ? std::string_view() : m_context.texts( "create.icon_error" ) );
        doc.toggle_class( m_icon_error, "hidden", m_icon_readable );
        m_icon_changed = true;
    }

    // 選ぶなら一緒に要るものも選び(project::normalize_modules())、外すならそれを要るものも外す
    void create_page::toggle_module( std::string_view id )
    {
        if( project::find_module_option( id ) == nullptr )
        {
            return;
        }
        std::vector<std::string> next = m_modules;
        if( std::ranges::find( next, id ) == next.end() )
        {
            next.emplace_back( id );
        }
        else
        {
            std::vector<std::string> removed{ std::string( id ) };
            while( !removed.empty() )
            {
                const std::string gone = std::move( removed.back() );
                removed.pop_back();
                std::erase( next, gone );
                for( const project::module_option& option : project::module_options() )
                {
                    if( option.requires_module == gone && std::ranges::find( next, option.id ) != next.end() )
                    {
                        removed.emplace_back( option.id );
                    }
                }
            }
        }
        m_modules = project::normalize_modules( next ).value_or( std::vector<std::string>() );
        refresh_modules();
    }

    void create_page::refresh_modules()
    {
        for( std::size_t i = 0; i < m_module_nodes.size(); ++i )
        {
            const bool chosen = std::ranges::find( m_modules, project::module_options()[ i ].id ) != m_modules.end();
            m_context.doc.set_state( m_module_nodes[ i ], ui::state_bit::selected, chosen );
        }
    }
}
