#include "pipeline_document.h"

#include "ne/app/pipeline_file.h"
#include "ne/core/log.h"
#include "ne/core/utf8.h"

#include "editor_pipeline.h"
#include "editor_theme.h"
#include "panel_helpers.h"

#include <algorithm>
#include <utility>

namespace ne::editor
{
    namespace
    {
        constexpr std::string_view style = R"nss(
.pl-bar { height: 30px; padding: 0 8px; gap: 8px; align-items: center; border-bottom: 1px $border; }
.pl-use { height: 22px; padding: 0 10px; border-radius: 4px; justify-content: center; align-items: center; cursor: pointer; color: $text-body; background: $hover-soft; font-size: 12px; white-space: nowrap; }
.pl-use:hover { background: $hover; }
.pl-use:disabled { cursor: default; color: $text-faint; background: transparent; }
.pl-note { font-size: 11px; color: $text-faint; white-space: nowrap; }
.pl-hidden { display: none; }
)nss";
    }

    pipeline_document::pipeline_document( pipeline_document_desc desc )
        : file_document( std::move( desc.file ) ),
          m_doc( desc.host.doc ),
          m_input( desc.host.input ),
          m_texts( desc.host.texts ),
          m_panels{ std::move( desc.panel ) },
          m_runtime( desc.runtime ),
          m_id( editor_runtime_settings::pipeline_id( file() ) ),
          m_preview( desc.preview.connect() ),
          m_history( [ this ] { return m_model.text(); }, [ this ]( std::string_view text ) { restore( text ); } ),
          m_split( desc.host.doc, desc.host.input, desc.host.view,
                   { .panes = { { .size = 250.0f, .min = 150.0f }, { .min = 200.0f, .grow = true } } } ),
          m_outline( desc.host.doc, desc.host.input, desc.host.root, m_split.pane( 0 ), desc.host.texts, desc.host.clipboard ),
          m_properties( desc.host.doc, desc.host.input, desc.host.root, desc.host.clipboard, m_split.pane( 1 ), desc.host.texts )
    {
        m_sheet = shared_style_sheet( m_doc, "editor_pipeline_document.nss", style );
        m_doc.edit_layout( desc.host.view ).direction = ui::flex_direction::column;
        m_bar = m_doc.create( desc.host.view, "pl-bar", row_layout() );
        m_doc.move( m_bar, desc.host.view, m_split.box() );   // 列の上
        m_use_button = m_doc.create( m_bar, "pl-use", row_layout() );
        m_use_label = m_doc.create_text( m_use_button, "" );
        m_use_note = m_doc.create_text( m_bar, m_texts( "pipeline.use_blocked" ) );
        m_doc.set_classes( m_use_note, "pl-note pl-hidden" );
        show_use();
        if( auto loaded = m_model.load( desc.text ); !loaded )
        {
            log_warning( "レンダーパイプラインの定義を読めません: {}", loaded.error().message );
        }
        m_history.reset();
        m_outline.rebuild( m_model, m_selected );
        m_outline.set_addable( addable_types() );
        m_properties.show( nullptr, nullptr, {} );
    }

    pipeline_document::~pipeline_document() = default;   // 券を返すとランタイム設定のパイプラインに戻る

    void pipeline_document::changed_profile() noexcept { ++m_profile_revision; }

    // --- editor_document ---

    std::string pipeline_document::title() const
    {
        const std::string name = path_to_utf8( file().filename() );
        return in_use() ? m_texts.format( "pipeline.title_in_use", name ) : name;
    }

    bool pipeline_document::in_use() const noexcept
    {
        return m_runtime != nullptr && m_id.has_value() && *m_id == m_runtime->settings().pipeline;
    }

    std::string pipeline_document::file_name() const { return m_texts.format( "document.pipeline", path_to_utf8( file().filename() ) ); }

    result<void> pipeline_document::save()
    {
        m_history.commit();
        const std::string text = m_model.text();
        if( auto written = app::write_pipeline_file( file(), text ); !written )
        {
            return written.error();
        }
        m_history.mark_saved();
        if( in_use() )
        {
            m_preview.set_base( text );   // ランタイム設定のもの: ほかのワークスペースのパネルもこれに
        }
        return {};
    }

    bool pipeline_document::can_revert() const
    {
        std::error_code ec;
        return std::filesystem::is_regular_file( file(), ec );
    }

    void pipeline_document::revert()
    {
        if( !can_revert() )
        {
            return;
        }
        auto text = app::read_pipeline_file( file() );
        if( !text )
        {
            log_error( "{}", text.error().message );
            show_message( text.error().message );
            return;
        }
        restore( text.value() );
        m_history.reset();
    }

    std::string pipeline_document::status() const
    {
        if( m_message_time > 0.0f )
        {
            return m_message;
        }
        return m_texts.format( modified() ? "pipeline.status_modified" : "pipeline.status", path_to_utf8( file().filename() ) );
    }

    void pipeline_document::set_active( bool active )
    {
        if( active )
        {
            m_preview.show( m_model.text() );   // パネルにこの定義を映す
            m_preview.measure();   // 選んだら GPU 時間を測る(レポートも一緒に届く)
            m_measure_delay = 0.0f;
        }
        else
        {
            m_preview.hide();   // ほかのタブ・ほかのワークスペース: ランタイム設定のパイプラインに戻る
        }
    }

    void pipeline_document::update( float delta_time )
    {
        m_message_time = std::max( m_message_time - delta_time, 0.0f );
        if( !m_preview.showing() )
        {
            return;
        }
        if( m_measure_delay > 0.0f )   // パラメータを変えてから止まったら測り直す
        {
            m_measure_delay -= delta_time;
            if( m_measure_delay <= 0.0f )
            {
                m_measure_delay = 0.0f;
                m_preview.measure();
            }
        }
        if( m_preview.revision() != m_report_revision && m_preview.report() )
        {
            m_report_revision = m_preview.revision();
            take_report();
        }
    }

    void pipeline_document::process( const editor_frame& )
    {
        if( m_runtime != nullptr && ( m_runtime->revision() != m_runtime_revision || m_runtime->unsaved() != m_use_blocked ) )
        {
            show_use();
        }
        if( m_input.clicked( m_use_button ) && !in_use() && !m_use_blocked )
        {
            use_for_game();
        }
        m_split.process();
        m_outline.process();
        for( const outline_request& r : m_outline.requests() )
        {
            apply( r );
        }
        m_properties.process();
        for( const properties_request& r : m_properties.requests() )
        {
            apply( r );
        }
        m_properties.show( m_model.find( m_selected ), described( m_selected ), m_types );
    }

    // --- ゲームで使う ---

    void pipeline_document::use_for_game()
    {
        if( m_runtime == nullptr )
        {
            return;
        }
        if( !m_id )
        {
            m_id = editor_runtime_settings::pipeline_id( file() );   // 保存して変換し終えた後に押した
        }
        if( auto used = m_runtime->use_pipeline( file() ); !used )
        {
            log_error( "{}", used.error().message );
            show_message( used.error().message );
        }
        show_use();
    }

    void pipeline_document::show_use()
    {
        m_runtime_revision = m_runtime != nullptr ? m_runtime->revision() : 0;
        m_use_blocked = m_runtime != nullptr && m_runtime->unsaved();
        const bool used = in_use();
        m_doc.set_text( m_use_label, m_texts( used ? "pipeline.in_use" : "pipeline.use" ) );
        m_doc.set_state( m_use_button, ui::state_bit::disabled, used || m_runtime == nullptr || m_use_blocked );
        m_doc.toggle_class( m_use_note, "pl-hidden", used || !m_use_blocked );
    }

    void pipeline_document::assets_cooked( std::span<const asset::asset_entry> cooked )
    {
        (void)cooked;
        if( !m_id )
        {
            m_id = editor_runtime_settings::pipeline_id( file() );   // 新しく作った .nrp のメタファイルは変換で後から
            show_use();
        }
    }

    // --- レポート ---

    void pipeline_document::take_report()
    {
        const app::pipeline_report& report = *m_preview.report();
        if( report.measured )
        {
            m_timings = report.timings;
        }
        const std::vector<render::rg_pass_timing>* timings = m_timings ? &*m_timings : nullptr;
        changed_profile();
        m_outline.set_times( timings );
        m_types = addable_types();
        m_outline.set_addable( m_types );
        // 機能の説明はレポートで置き換える。レポートを頼んだ後に書いた値は手元のまま
        const u64 answer = m_preview.report_packet();
        std::erase_if( m_written, [ & ]( const auto& item ) { return item.second <= answer; } );
        std::vector<render::feature_info> infos;
        for( const render::feature_info& f : report.features )
        {
            if( is_editor_feature_id( f.id ) )
            {
                continue;
            }
            render::feature_info local = f;
            for( render::feature_parameter_info& p : local.parameters )
            {
                if( m_written.contains( { local.id, p.name } ) )
                {
                    if( const std::optional<std::string> value = m_model.parameter( local.id, p.name ) )
                    {
                        p.value = *value;
                    }
                }
            }
            infos.push_back( std::move( local ) );
        }
        m_features = std::move( infos );
    }

    const render::feature_info* pipeline_document::described( std::string_view id ) const noexcept
    {
        const pipeline_model::entry* e = m_model.find( id );
        const auto it = std::ranges::find( m_features, id, &render::feature_info::id );
        return e && it != m_features.end() && it->type == e->type ? &*it : nullptr;   // 置き換えたばかりなら、まだ前の種類
    }

    std::vector<render::feature_type_info> pipeline_document::addable_types() const
    {
        std::vector<render::feature_type_info> types;
        if( const app::pipeline_report* report = m_preview.report() )
        {
            for( const render::feature_type_info& t : report->types )
            {
                if( !is_editor_feature_type( t.name ) )
                {
                    types.push_back( t );
                }
            }
        }
        for( const pipeline_model::entry& e : m_model.desc().entries )   // レポートが無くても、使っている種類は選べる(どのフェーズでも)
        {
            if( std::ranges::find( types, e.type, &render::feature_type_info::name ) == types.end() )
            {
                types.push_back( { e.type, render::render_phase_set::all() } );
            }
        }
        std::ranges::sort( types, {}, &render::feature_type_info::name );
        return types;
    }

    // --- 変更 ---

    void pipeline_document::show_message( std::string message )
    {
        m_message = std::move( message );
        m_message_time = 3.0f;
    }

    void pipeline_document::select( std::string_view id )
    {
        m_selected = m_model.find( id ) ? std::string( id ) : std::string();
        m_outline.set_selected( m_selected );

    }

    void pipeline_document::apply( const outline_request& request )
    {
        switch( request.kind )
        {
        case outline_request_kind::select: select( request.id ); break;
        case outline_request_kind::add:
            if( auto added = m_model.add( request.phase, request.type ); added )
            {
                m_selected = added.value();
                edit_structure( "undo.pipeline_add" );
            }
            else
            {
                show_message( added.error().message );
            }
            break;
        case outline_request_kind::move:
            if( m_model.move( request.id, request.phase, request.before ? std::optional<std::string_view>( *request.before ) : std::nullopt ) )
            {
                edit_structure( "undo.pipeline_move" );
            }
            break;
        case outline_request_kind::move_up:
            if( m_model.move_up( request.id ) )
            {
                edit_structure( "undo.pipeline_move" );
            }
            break;
        case outline_request_kind::move_down:
            if( m_model.move_down( request.id ) )
            {
                edit_structure( "undo.pipeline_move" );
            }
            break;
        case outline_request_kind::remove:
            if( m_model.remove( request.id ) )
            {
                edit_structure( "undo.pipeline_remove" );
            }
            break;
        }
    }

    void pipeline_document::apply( const properties_request& request )
    {
        switch( request.kind )
        {
        case properties_request_kind::rename:
            if( auto renamed = m_model.rename( request.id, request.value ); !renamed )
            {
                show_message( renamed.error().message );   // フィールドは次の show() で元の id に戻る
            }
            else
            {
                if( m_selected == request.id )
                {
                    m_selected = request.value;
                }
                edit_structure( "undo.pipeline_rename" );
            }
            break;
        case properties_request_kind::replace:
            if( m_model.replace( request.id, request.value ) )
            {
                edit_structure( "undo.pipeline_replace" );
            }
            break;
        case properties_request_kind::set_phase:
            if( m_model.move( request.id, request.phase ) )
            {
                edit_structure( "undo.pipeline_move" );
            }
            break;
        case properties_request_kind::set_parameter: edit_parameter( request.id, request.name, request.value ); break;
        case properties_request_kind::reset_parameter:
            if( m_model.reset_parameter( request.id, request.name ) )
            {
                edit_structure( "undo.pipeline_reset", request.name );   // 既定の値は作り直して知る
            }
            break;
        case properties_request_kind::remove:
            if( m_model.remove( request.id ) )
            {
                edit_structure( "undo.pipeline_remove" );
            }
            break;
        }
    }

    void pipeline_document::edit_structure( std::string_view undo_key, std::string_view argument )
    {
        m_history.changed( argument.empty() ? std::string( m_texts( undo_key ) ) : m_texts.format( undo_key, argument ) );
        restore( m_model.text() );
    }

    // 定義が変わった(変更・元に戻す・読み直し): 映し直し、左の列を作り直す(右の列は次の show() で)
    void pipeline_document::restore( std::string_view text )
    {
        if( text != m_model.text() )
        {
            if( auto loaded = m_model.load( text ); !loaded )
            {
                log_warning( "{}", loaded.error().message );
            }
        }
        m_written.clear();
        m_timings.reset();   // 並びが変わったかもしれない: 測り直すまで未計測
        changed_profile();
        if( !m_selected.empty() && !m_model.find( m_selected ) )
        {
            m_selected.clear();
        }
        if( m_preview.showing() )
        {
            m_preview.show( m_model.text() );
            m_preview.measure();   // 作り直したら測り直す
            m_measure_delay = 0.0f;
        }
        m_outline.rebuild( m_model, m_selected );
        m_outline.set_addable( addable_types() );

    }

    void pipeline_document::edit_parameter( std::string_view id, std::string_view name, const std::string& value )
    {
        if( !m_model.set_parameter( id, name, value ) )
        {
            return;
        }
        m_history.changed( m_texts.format( "undo.pipeline_parameter", name ) );
        m_preview.set_parameter( id, name, value );   // 作り直さずに渡す
        m_written[ { std::string( id ), std::string( name ) } ] = m_preview.next_packet();
        m_preview.request_report();                   // 範囲に収めた値などを機能から聞き直す(描かずに返る)
        m_measure_delay = measure_delay;              // 止まってから GPU 時間を測り直す
        // 手元の説明もすぐ書き換える
        const auto it = std::ranges::find( m_features, id, &render::feature_info::id );
        if( it != m_features.end() )
        {
            const auto p = std::ranges::find( it->parameters, name, &render::feature_parameter_info::name );
            if( p != it->parameters.end() )
            {
                p->value = value;
            }
        }
    }
}
