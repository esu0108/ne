#include "pipeline_workspace.h"

namespace ne::editor
{
    pipeline_workspace::pipeline_workspace( ui::document& doc, ui::interaction& input, ui::node profiler_panel, const text_catalog& texts )
        : m_profiler( doc, input, profiler_panel, texts )
    {
        m_profiler.clear();
    }

    void pipeline_workspace::process( const platform::input_state& raw, float scale, float delta_time, editor_document* active )
    {
        profile_source* source = active != nullptr ? active->profile() : nullptr;
        // 出すもの: 対象が替わったか、レポートか時間が変わったとき
        const u64 shown = source ? source->profile_id() : 0;
        const u64 revision = source ? source->profile_revision() : 0;
        if( shown != m_shown || revision != m_revision )
        {
            m_shown = shown;
            m_revision = revision;
            if( source && source->profile_report() )
            {
                m_profiler.show( *source->profile_report(), source->profile_timings() );
            }
            else
            {
                m_profiler.clear();
            }
        }
        m_profiler.process( raw, scale, delta_time );
        if( !source )
        {
            m_profiler.set_measuring( false );
            m_profiler.set_feature( {} );
            return;
        }
        if( m_profiler.measure_requested() )
        {
            source->request_measure();
        }
        if( const std::optional<std::string>& id = m_profiler.feature_clicked() )
        {
            source->select_feature( *id );
        }
        m_profiler.set_measuring( source->profile_measuring() );
        m_profiler.set_feature( source->profile_feature() );
    }
}
