#include "build_output.h"

#include "ne/ui/virtual_list.h"

#include <algorithm>
#include <format>

namespace launcher
{
    namespace ui = ne::ui;
    namespace project = ne::project;

    namespace
    {
        constexpr float copied_seconds = 1.5f;   // コピーした後「コピーしました」と出す間

        log_kind to_log_kind( project::line_kind kind ) noexcept
        {
            switch( kind )
            {
            case project::line_kind::note: return log_kind::note;
            case project::line_kind::warning: return log_kind::warning;
            case project::line_kind::error: return log_kind::error;
            case project::line_kind::normal: break;
            }
            return log_kind::normal;
        }

        std::string_view log_classes( log_kind kind ) noexcept
        {
            switch( kind )
            {
            case log_kind::note: return "log-line note";
            case log_kind::warning: return "log-line warning";
            case log_kind::error: return "log-line error";
            case log_kind::ok: return "log-line ok";
            case log_kind::normal: break;
            }
            return "log-line";
        }

        class background_job final : public build_job
        {
        public:
            background_job( const project::project_info& target, project::configuration config, std::optional<project::executable_kind> after,
                            const project::messages& texts )
                : m_build( target, config, texts, after )
            {
            }
            bool finished() const noexcept override { return m_build.finished(); }
            bool succeeded() const noexcept override { return m_build.succeeded(); }
            void stop() override { m_build.stop(); }
            std::vector<std::string> take_output() override { return m_build.take_output(); }

        private:
            project::background_build m_build;
        };
    }

    std::unique_ptr<build_job> start_background_build( const project::project_info& target, project::configuration config,
                                                       std::optional<project::executable_kind> after, const project::messages& texts )
    {
        return std::make_unique<background_job>( target, config, after, texts );
    }

    build_output::build_output( const page_context& context, std::function<bool( std::string_view )> copy_text )
        : m_context( context ), m_copy_text( std::move( copy_text ) )
    {
        const auto find = [ &context ]( std::string_view id ) { return context.view.find( id ); };
        m_output = find( "output" );
        m_divider = find( "output-divider" );
        m_nav_status = find( "nav-status" );
        m_status_dot = find( "status-dot" );
        m_status = find( "status" );
        m_progress = find( "progress" );
        m_progress_fill = find( "progress-fill" );
        m_progress_label = find( "progress-label" );
        m_warning_filter = find( "warning-filter" );
        m_warning_count = find( "warning-count" );
        m_error_filter = find( "error-filter" );
        m_error_count = find( "error-count" );
        m_copy = find( "copy-log" );
        m_copy_label = find( "copy-label" );
        m_stop = find( "stop" );
        m_clear = find( "clear-log" );
        m_empty = find( "log-empty" );
        m_list = std::make_unique<ui::virtual_list>(
            context.doc, find( "log" ), ui::virtual_list_options{ .estimated_height = 18.0f, .stick_to_bottom = true },
            []( ui::document& doc, ui::node item ) { doc.create_text( item, "", ui::text_content{ .size = 12.0f } ); },
            [ this ]( ui::document& doc, ui::node item, ne::u32 index ) {
                const log_line& line = m_log.visible( index );
                const ui::node label = doc.first_child( item );
                doc.set_text( label, line.text );
                doc.set_classes( label, log_classes( line.kind ) );
            },
            &context.input );
    }

    build_output::~build_output() = default;   // ビルドを止めて待つ(build_job が壊れるとき)

    void build_output::start( std::unique_ptr<build_job> build, std::string name )
    {
        m_job = std::move( build );
        m_name = std::move( name );
        m_progress_value.reset();
        m_warnings = 0;
        m_errors = 0;
        apply( m_log.begin_build() );
        m_stopping = false;
        m_reported = false;
    }

    void build_output::push( std::string text, log_kind kind ) { apply( m_log.push( std::move( text ), kind ) ); }

    // 出力の行の変化を一覧に伝える
    void build_output::apply( const list_change& change )
    {
        if( change.reset )
        {
            m_list->set_count( m_log.visible_count() );
            m_list->refresh_all();
            return;
        }
        if( change.removed_front > 0 )
        {
            m_list->remove_front( change.removed_front );
        }
        if( change.appended > 0 )
        {
            m_list->append( change.appended );
        }
        if( change.refreshed )
        {
            m_list->refresh( *change.refreshed );
        }
    }

    void build_output::update( float delta_time )
    {
        m_copied_left = std::max( m_copied_left - delta_time, 0.0f );
        if( !m_job )
        {
            return;
        }
        const bool finished = m_job->finished();   // 先に見る(終わっていれば、結果の行はもう出力にある)
        for( std::string& text : m_job->take_output() )
        {
            const project::line_kind kind = project::classify_line( text );
            if( kind == project::line_kind::warning )
            {
                ++m_warnings;
            }
            if( kind == project::line_kind::error )
            {
                ++m_errors;
            }
            if( const auto progress = project::parse_progress( text ) )
            {
                m_progress_value = progress;
            }
            push( std::move( text ), to_log_kind( kind ) );
        }
        if( finished && !m_reported && !m_log.empty() )
        {
            m_reported = true;
            m_result_unseen = !m_visible;   // ほかのページにいる間に終わった(左の帯に結果の点を残す)
            m_result = m_stopping ? std::string( m_context.texts( "status.stopped_result" ) ) : m_log.last()->text;
            apply( m_log.set_last_kind( m_job->succeeded() ? log_kind::ok : log_kind::error ) );
        }
    }

    void build_output::process()
    {
        const ui::interaction& input = m_context.input;
        if( input.clicked( m_stop ) && building() )
        {
            m_job->stop();
            m_stopping = true;
        }
        if( input.clicked( m_clear ) )
        {
            apply( m_log.clear() );
            m_warnings = 0;
            m_errors = 0;
        }
        // 件数を押すとそれだけを出す。もう一度押すと全部
        const auto toggle = [ this ]( log_filter filter ) { apply( m_log.set_filter( m_log.filter() == filter ? log_filter::all : filter ) ); };
        if( input.clicked( m_warning_filter ) )
        {
            toggle( log_filter::warnings );
        }
        if( input.clicked( m_error_filter ) )
        {
            toggle( log_filter::errors );
        }
        if( input.clicked( m_copy ) && m_log.visible_count() > 0 && m_copy_text && m_copy_text( m_log.visible_text() ) )
        {
            m_copied_left = copied_seconds;
        }
    }

    void build_output::set_visible( bool visible )
    {
        m_visible = visible;
        m_context.doc.toggle_class( m_output, "hidden", !visible );
        m_context.doc.toggle_class( m_divider, "hidden", !visible );
        if( visible )
        {
            m_result_unseen = false;   // 結果は出力で見える
        }
    }

    void build_output::update_list( ui::node focus ) { m_list->update( focus ); }

    // 下の帯を今の状態にする(変わらなければ document は何もしない)
    void build_output::refresh()
    {
        ui::document& doc = m_context.doc;
        const ne::editor::text_catalog& texts = m_context.texts;
        const bool busy = building();
        std::string_view dot = "dot";
        std::string status( texts( "status.idle" ) );
        if( busy )
        {
            dot = "dot running";
            status = texts.format( m_stopping ? "status.stopping" : "status.building", m_name );
        }
        else if( m_job )
        {
            const bool ok = m_job->succeeded();
            dot = ok ? "dot ok" : "dot failed";
            status = texts.format( ok ? "status.done" : ( m_stopping ? "status.stopped" : "status.failed" ), m_result );
        }
        doc.set_classes( m_status_dot, dot );
        // 左の帯の点: ほかのページにいる間のビルド中と、まだ見ていない結果
        const bool show_nav_status = !m_visible && ( busy || ( m_job && m_result_unseen ) );
        doc.set_classes( m_nav_status, std::format( "{} nav-dot{}", dot, show_nav_status ? "" : " hidden" ) );
        doc.set_text( m_status, status );

        const bool show_progress = busy && m_progress_value.has_value();
        doc.toggle_class( m_progress, "hidden", !show_progress );
        doc.toggle_class( m_progress_label, "hidden", !show_progress );
        if( show_progress )
        {
            const ui::length width = ui::length::percent( m_progress_value->fraction() * 100.0f );
            if( doc.layout( m_progress_fill ).width != width )
            {
                doc.edit_layout( m_progress_fill ).width = width;
            }
            doc.set_text( m_progress_label, std::format( "{} / {}", m_progress_value->done, m_progress_value->total ) );
        }

        // 件数(押すとそれだけを出す)。絞り込み中は数が 0 でも出す(押して戻せる)
        const auto count_button = [ & ]( ui::node button, ui::node label, ne::u32 count, std::string_view key, log_filter filter ) {
            const bool active = m_log.filter() == filter;
            doc.toggle_class( button, "hidden", count == 0 && !active );
            doc.set_state( button, ui::state_bit::checked, active );
            doc.set_text( label, texts.format( key, count ) );
        };
        count_button( m_warning_filter, m_warning_count, m_warnings, "status.warnings", log_filter::warnings );
        count_button( m_error_filter, m_error_count, m_errors, "status.errors", log_filter::errors );
        doc.set_text( m_copy_label, texts( m_copied_left > 0.0f ? "output.copied" : "output.copy" ) );
        doc.set_state( m_copy, ui::state_bit::disabled, m_log.visible_count() == 0 );
        doc.toggle_class( m_stop, "hidden", !busy );
        doc.toggle_class( m_empty, "hidden", !m_log.empty() );
    }
}
