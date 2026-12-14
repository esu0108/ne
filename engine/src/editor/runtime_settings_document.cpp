#include "runtime_settings_document.h"

#include "editor_theme.h"
#include "panel_helpers.h"

#include "ne/app/game_input.h"
#include "ne/app/pipeline_file.h"
#include "ne/core/utf8.h"

#include <array>
#include <utility>

namespace ne::editor
{
    namespace
    {
        constexpr std::string_view style = R"nss(
.rs-column { padding: 8px 10px; gap: 6px; }
.rs-row { gap: 6px; min-height: 24px; align-items: center; }
.rs-label { font-size: 12px; color: $text-label; white-space: nowrap; }
.rs-button { height: 24px; padding: 0 10px; border-radius: 4px; font-size: 12px; color: $text-body; background: $hover-soft; cursor: pointer;
             white-space: nowrap; justify-content: center; align-items: center; }
.rs-button:hover { background: $hover; }
.rs-button:disabled { cursor: default; color: $text-faint; background: transparent; }
.rs-problem { font-size: 12px; color: $warning; padding: 4px 2px; }
.rs-hidden { display: none; }
)nss";
    }

    runtime_settings_document::runtime_settings_document( runtime_settings_document_desc desc )
        : text_file_document( std::move( desc.file ), std::move( desc.saved ) ),
          m_doc( desc.host.doc ),
          m_input( desc.host.input ),
          m_texts( desc.host.texts ),
          m_runtime( desc.runtime ),
          m_assets( desc.assets ),
          m_panels{ std::move( desc.panel ) }
    {
        m_sheet = shared_style_sheet( m_doc, "editor_runtime_settings_document.nss", style );
        m_doc.edit_layout( desc.host.view ).direction = ui::flex_direction::column;
        ui::layout_style column = scroll_column();
        column.flex_grow = 1.0f;
        column.flex_basis = ui::length::px( 0.0f );
        m_column = m_doc.create( desc.host.view, "rs-column", column );

        // 項目ごとに: ラベル・フィールド・開く
        struct item_desc
        {
            std::string_view label;
            std::string_view empty;
        };
        const std::array<item_desc, 2> items = { { { "runtime.pipeline", "runtime.standard" }, { "runtime.input", "runtime.none" } } };
        m_rows[ 0 ] = { .asset_type = app::pipeline_asset_type, .member = &asset::runtime_settings::pipeline, .undo_name = "runtime.undo_pipeline" };
        m_rows[ 1 ] = { .asset_type = app::input_asset_type, .member = &asset::runtime_settings::input, .undo_name = "runtime.undo_input" };
        ui::layout_style label = row_layout();
        label.width = ui::length::percent( 30.0f );
        for( std::size_t i = 0; i < m_rows.size(); ++i )
        {
            row& r = m_rows[ i ];
            const ui::node line = m_doc.create( m_column, "rs-row", row_layout() );
            m_doc.set_classes( m_doc.create_text( m_doc.create( line, label ), m_texts( items[ i ].label ) ), "rs-label" );
            r.slot = std::make_unique<asset_slot>( asset_slot_desc{ .doc = m_doc,
                                                                    .input = m_input,
                                                                    .root = desc.host.root,
                                                                    .parent = line,
                                                                    .type = std::string( r.asset_type ),
                                                                    .empty_text = std::string( m_texts( items[ i ].empty ) ),
                                                                    .missing_text = std::string( m_texts( "runtime.missing" ) ),
                                                                    .assets = m_assets } );
            r.open = m_doc.create( line, "rs-button", row_layout() );
            m_doc.create_text( r.open, m_texts( "runtime.open" ) );
        }
        m_problem_text = m_doc.create_text( m_column, "" );
        m_doc.set_classes( m_problem_text, "rs-problem rs-hidden" );

        open();
    }

    runtime_settings_document::~runtime_settings_document()
    {
        m_runtime.set_unsaved( false );
        for( row& r : m_rows )
        {
            r.slot.reset();
        }
    }

    std::string runtime_settings_document::file_name() const { return m_texts.format( "document.runtime", title() ); }

    std::string runtime_settings_document::status() const
    {
        return m_problem.empty() ? m_texts.format( "runtime.status", title() ) : m_texts.format( "runtime.invalid", m_problem );
    }

    bool runtime_settings_document::read_failed( std::string_view reason )
    {
        (void)reason;
        clear_text();   // 無ければ空で開き、保存で作る
        return true;
    }

    void runtime_settings_document::after_save()
    {
        m_runtime.reload();   // ほかのワークスペースのパネルのパイプライン(変換し直すのはこの後)
    }

    void runtime_settings_document::text_changed()
    {
        auto parsed = asset::parse_runtime_settings( text() );
        m_problem = parsed ? std::string() : parsed.error().message;
        if( parsed )
        {
            m_settings = parsed.value();
        }
        refresh_names();
        m_doc.set_text( m_problem_text, m_problem.empty() ? std::string() : m_texts.format( "runtime.invalid", m_problem ) );
        m_doc.toggle_class( m_problem_text, "rs-hidden", m_problem.empty() );
    }

    void runtime_settings_document::refresh_names()
    {
        for( row& r : m_rows )
        {
            const guid& id = m_settings.*( r.member );
            r.slot->show( id );
            m_doc.set_state( r.open, ui::state_bit::disabled, m_assets == nullptr || m_assets->find_or_null( id ) == nullptr );
        }
    }

    void runtime_settings_document::set( item i, const guid& id )
    {
        const row& r = m_rows[ static_cast<std::size_t>( i ) ];
        asset::runtime_settings next = m_settings;
        next.*( r.member ) = id;
        change( asset::serialize_runtime_settings( next ), m_texts( r.undo_name ) );   // 読めなかったファイルも書き直す
    }

    void runtime_settings_document::update( float delta_time )
    {
        text_file_document::update( delta_time );   // 外で書き換えた(「ゲームで使う」など)
        if( m_names_poll.due( delta_time ) )
        {
            refresh_names();   // 一覧が変わった(.nrp を作った・名前を変えた)
        }
        m_runtime.set_unsaved( modified() );
    }

    void runtime_settings_document::process( const editor_frame& frame )
    {
        for( std::size_t i = 0; i < m_rows.size(); ++i )
        {
            row& r = m_rows[ i ];
            r.slot->process( frame );
            if( const std::optional<guid> next = r.slot->changed() )
            {
                set( static_cast<item>( i ), *next );
            }
            if( m_input.clicked( r.open ) )
            {
                if( const asset::asset_entry* entry = m_assets != nullptr ? m_assets->find_or_null( m_settings.*( r.member ) ) : nullptr )
                {
                    m_link = document_link{ .asset_type = std::string( r.asset_type ), .file = file().parent_path() / utf8_to_path( entry->source ) };
                }
            }
        }
    }
}
