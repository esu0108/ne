#include "settings_page.h"
#include "launcher_view.h"

#include "ne/core/language_catalog.h"
#include "ne/core/utf8.h"
#include "ne/project/ide.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>

namespace launcher
{
    namespace ui = ne::ui;
    namespace editor = ne::editor;

    namespace
    {
        constexpr float mark_seconds = 1.2f;   // 保存したマークを出す長さ(その後 .nss の transition で消える)

        // IDE の選択肢の要素の id(launcher_view.cpp。状態の文は <id>-status)
        std::string_view element_id( ne::project::ide which ) noexcept
        {
            return which == ne::project::ide::vscode ? "ide-vscode" : "ide-visual-studio";
        }
    }

    settings_page::settings_page( const page_context& context, settings_store& settings, folder_chooser choose_folder )
        : m_doc( context.doc ), m_input( context.input ), m_texts( context.texts ), m_settings( settings ), m_choose_folder( std::move( choose_folder ) )
    {
        const ui::markup& markup = context.markup;
        const ui::markup_instance& view = context.view;
        // 言語: 自動と、翻訳のある言語(言語の表の順。名前はその言語で)
        std::vector<std::string> labels = { "@settings.automatic" };
        std::vector<std::string> languages = { "" };
        m_language_tags = { "" };
        for( const ne::catalog_language& language : ne::catalog_languages() )
        {
            const std::vector<std::string_view> translated = m_texts.languages();
            if( std::ranges::find( translated, language.tag ) != translated.end() )
            {
                m_language_tags.emplace_back( language.tag );
                labels.emplace_back( language.native_name );
                languages.emplace_back( language.tag );
            }
        }
        m_languages = std::make_unique<choice_group>( m_doc, markup, view.find( "language-choices" ), labels, languages );

        std::vector<std::string> scales;
        for( const float scale : editor::ui_scales )
        {
            scales.push_back( std::format( "{}%", static_cast<int>( std::lround( scale * 100.0f ) ) ) );
        }
        m_scales = std::make_unique<choice_group>( m_doc, markup, view.find( "scale-choices" ), scales );
        for( std::size_t i = 0; i < ide_choices.size(); ++i )
        {
            const std::string_view id = element_id( ide_choices[ i ].ide );
            m_ides[ i ] = { view.find( id ), view.find( std::string( id ) + "-status" ) };
        }
        m_finding = std::async( std::launch::async, [] {
            ide_paths found;
            for( std::size_t i = 0; i < ide_choices.size(); ++i )
            {
                if( auto path = ne::project::find_ide( ide_choices[ i ].ide ) )
                {
                    found[ i ] = std::move( path ).value();
                }
            }
            return found;
        } );
        m_marks = { saved_mark{ view.find( "saved-language" ) }, saved_mark{ view.find( "saved-scale" ) }, saved_mark{ view.find( "saved-folder" ) },
                    saved_mark{ view.find( "saved-ide" ) } };
        context.localizer.apply( view.find( "language-choices" ) );

        m_folder = std::make_unique<ui::text_field>( m_doc, m_input, view.find( "folder-slot" ), launcher_field_options( context.board ) );
        m_doc.add_class( m_folder->box(), "field" );
        m_folder->set_text( ne::path_to_utf8( m_settings.values.project_folder ) );
        m_folder_choose = view.find( "folder-choose" );
        refresh_texts();
        refresh();
    }

    settings_page::~settings_page()
    {
        if( m_folder_dirty )
        {
            save( row::folder );
        }
    }

    void settings_page::process()
    {
        m_language_changed = false;
        m_folder->process();

        if( const auto chosen = m_languages->clicked( m_input ); chosen && m_language_tags[ *chosen ] != m_settings.values.language )
        {
            m_settings.values.language = m_language_tags[ *chosen ];
            m_language_changed = true;
            save( row::language );
        }
        if( const auto chosen = m_scales->clicked( m_input ) )
        {
            m_settings.values.ui_scale = editor::ui_scales[ *chosen ];
            save( row::scale );
        }
        for( std::size_t i = 0; i < m_ides.size(); ++i )
        {
            if( m_input.clicked( m_ides[ i ].root ) )
            {
                m_settings.values.ide = ide_choices[ i ].setting;
                save( row::ide );
            }
        }
        if( m_input.clicked( m_folder_choose ) )
        {
            if( auto folder = m_choose_folder ? m_choose_folder( m_texts( "dialog.project_parent" ), m_settings.values.project_folder ) : std::nullopt )
            {
                m_folder->set_text( ne::path_to_utf8( *folder ) );
                m_settings.values.project_folder = *folder;
                m_folder_dirty = false;
                save( row::folder );
            }
        }
        if( m_folder->changed() )
        {
            m_settings.values.project_folder = ne::utf8_to_path( m_folder->text() );
            m_folder_dirty = true;
        }
        if( m_folder_dirty && ( !m_folder->focused() || m_folder->submitted() ) )   // 書き終えたら保存する
        {
            m_folder_dirty = false;
            save( row::folder );
        }
        if( m_finding.valid() && m_finding.wait_for( std::chrono::seconds( 0 ) ) == std::future_status::ready )
        {
            m_found = m_finding.get();
            refresh_ides();
        }
        update_marks( m_input.frame_delta() );
        refresh();
    }

    void settings_page::refresh_texts()
    {
        m_folder->set_placeholder( m_texts( "settings.project_folder_auto" ) );
        refresh_ides();
    }

    void settings_page::refresh()
    {
        const auto language = std::ranges::find( m_language_tags, m_settings.values.language );
        m_languages->select( static_cast<std::size_t>( language == m_language_tags.end() ? 0 : language - m_language_tags.begin() ) );
        const auto scale = std::ranges::find( editor::ui_scales, m_settings.values.ui_scale );
        m_scales->select( static_cast<std::size_t>( scale == editor::ui_scales.end() ? 1 : scale - editor::ui_scales.begin() ) );
        for( std::size_t i = 0; i < m_ides.size(); ++i )
        {
            m_doc.set_state( m_ides[ i ].root, ui::state_bit::selected, ide_choices[ i ].setting == m_settings.values.ide );
        }
    }

    void settings_page::refresh_ides()
    {
        for( std::size_t i = 0; i < m_ides.size(); ++i )
        {
            const ui::node status = m_ides[ i ].status;
            const std::optional<std::filesystem::path>* path = m_found ? &( *m_found )[ i ] : nullptr;
            if( !path )
            {
                m_doc.set_text( status, m_texts( "settings.ide_searching" ) );
            }
            else if( *path )
            {
                m_doc.set_text( status, m_texts.format( "settings.ide_found", ne::path_to_utf8( **path ) ) );
            }
            else
            {
                m_doc.set_text( status, m_texts( "settings.ide_missing" ) );
            }
            m_doc.toggle_class( status, "found", path && *path );
            m_doc.toggle_class( status, "missing", path && !*path );
        }
    }

    void settings_page::save( row changed )
    {
        if( !m_settings.save() )
        {
            return;   // 書けなかった(ログに出ている)
        }
        saved_mark& mark = m_marks[ static_cast<std::size_t>( changed ) ];
        mark.time = mark_seconds;
        m_doc.toggle_class( mark.node, "shown", true );
    }

    void settings_page::update_marks( float delta_time )
    {
        for( saved_mark& mark : m_marks )
        {
            if( mark.time > 0.0f )
            {
                mark.time = std::max( mark.time - delta_time, 0.0f );
                if( mark.time == 0.0f )
                {
                    m_doc.toggle_class( mark.node, "shown", false );   // .nss の transition で消える
                }
            }
        }
    }
}
