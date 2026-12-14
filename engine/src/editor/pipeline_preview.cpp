#include "pipeline_preview.h"

#include "ne/core/log.h"

#include <utility>

namespace ne::editor
{
    // --- client ---

    pipeline_preview::client::client( client&& other ) noexcept
        : m_preview( std::exchange( other.m_preview, nullptr ) ), m_id( std::exchange( other.m_id, 0u ) )
    {
    }

    pipeline_preview::client& pipeline_preview::client::operator=( client&& other ) noexcept
    {
        if( this != &other )
        {
            release();
            m_preview = std::exchange( other.m_preview, nullptr );
            m_id = std::exchange( other.m_id, 0u );
        }
        return *this;
    }

    pipeline_preview::client::~client() { release(); }

    void pipeline_preview::client::release() noexcept
    {
        if( m_preview )
        {
            m_preview->stop( m_id );
            m_preview = nullptr;
        }
    }

    void pipeline_preview::client::show( std::string_view text )
    {
        if( m_preview )
        {
            m_preview->show( m_id, text );
        }
    }

    void pipeline_preview::client::set_parameter( std::string_view id, std::string_view name, std::string_view value )
    {
        if( m_preview )
        {
            m_preview->set_parameter( m_id, id, name, value );
        }
    }

    bool pipeline_preview::client::showing() const noexcept { return m_preview && m_preview->m_owner == m_id; }

    void pipeline_preview::client::request_report()
    {
        if( showing() )
        {
            m_preview->request_report();
        }
    }

    void pipeline_preview::client::set_base( std::string_view text )
    {
        if( m_preview )
        {
            m_preview->set_base( text );
        }
    }

    void pipeline_preview::client::hide()
    {
        if( m_preview )
        {
            m_preview->stop( m_id );
        }
    }

    void pipeline_preview::client::measure()
    {
        if( showing() )
        {
            m_preview->measure();
        }
    }

    bool pipeline_preview::client::measuring() const noexcept { return showing() && m_preview->measuring(); }

    const app::pipeline_report* pipeline_preview::client::report() const noexcept { return showing() ? m_preview->report() : nullptr; }
    u64 pipeline_preview::client::revision() const noexcept { return m_preview ? m_preview->revision() : 0; }
    u64 pipeline_preview::client::report_packet() const noexcept { return m_preview ? m_preview->report_packet() : 0; }
    u64 pipeline_preview::client::next_packet() const noexcept { return m_preview ? m_preview->next_packet() : 0; }

    // --- pipeline_preview ---

    pipeline_preview::pipeline_preview( pipeline_preview_desc desc )
        : m_scene_pipeline( std::move( desc.scene_pipeline ) ),
          m_scene_index( desc.scene_index ),
          m_game_index( desc.game_index ),
          m_report_index( desc.report_index ),
          m_base( std::move( desc.base ) ),
          m_shown( m_base )
    {
    }

    void pipeline_preview::show( u32 owner, std::string_view text )
    {
        const bool taken = owner != m_owner;
        m_owner = owner;
        if( text != m_shown )
        {
            apply( text );   // 作り直してレポートを頼む
        }
        else if( taken )
        {
            // 同じ定義でも、映す券が替わったらレポートを頼む(測る頼みはパネルを描くまで返らないので、それだけではレポートが届かない)
            m_report_wanted = true;
        }
    }

    void pipeline_preview::set_parameter( u32 owner, std::string_view id, std::string_view name, std::string_view value )
    {
        if( owner != m_owner )
        {
            return;   // 映していない券の値は、映すときに作り直す
        }
        for( const u32 index : { m_scene_index, m_game_index } )
        {
            m_parameters.push_back( { .id = std::string( id ), .name = std::string( name ), .value = std::string( value ), .pipeline = index } );
        }
    }

    void pipeline_preview::stop( u32 owner )
    {
        if( owner != m_owner )
        {
            return;
        }
        m_owner = 0;
        if( m_shown != m_base )
        {
            apply( m_base );
        }
    }

    void pipeline_preview::set_base( std::string_view text )
    {
        m_base = std::string( text );
        if( m_owner == 0 && m_shown != m_base )
        {
            apply( m_base );
        }
    }

    void pipeline_preview::apply( std::string_view text )
    {
        std::string scene_text( text );
        if( m_scene_pipeline )
        {
            auto made = m_scene_pipeline( text );
            if( !made )
            {
                log_warning( "シーンのパネルのパイプラインを作れません: {}", made.error().message );
                return;
            }
            scene_text = std::move( made ).value();
        }
        m_shown = std::string( text );
        m_parameters.clear();   // 作り直すので、待っている値は定義に入っている
        m_rebuilds.clear();
        m_rebuilds.push_back( { .pipeline = m_scene_index, .desc = std::move( scene_text ) } );
        m_rebuilds.push_back( { .pipeline = m_game_index, .desc = m_shown } );
        m_report_wanted = true;
    }

    void pipeline_preview::exchange( app::frame_packet& packet, std::span<const app::pipeline_report> reports )
    {
        for( const app::pipeline_report& r : reports )
        {
            if( r.pipeline != m_report_index )
            {
                continue;
            }
            if( m_report && r.tag < m_report_packet )
            {
                // 古い頼みのレポート(測る頼みは後から届く): 測った時間だけ取り、定義とレポートは新しいもののまま(手元の値を戻さない)
                if( r.measured )
                {
                    m_report->timings = r.timings;
                    m_report->measured = true;
                }
            }
            else
            {
                m_report = r;
                m_report_packet = r.tag;
            }
            if( m_measure_tag && r.tag == *m_measure_tag )   // 測れなかった(measured が false)ときも終わり
            {
                m_measure_tag.reset();
            }
            ++m_revision;
        }
        ++m_packet;
        for( app::pipeline_rebuild& r : m_rebuilds )
        {
            packet.pipeline_rebuilds.push_back( std::move( r ) );
        }
        m_rebuilds.clear();
        for( app::pipeline_parameter& p : m_parameters )
        {
            packet.pipeline_parameters.push_back( std::move( p ) );
        }
        m_parameters.clear();
        // 1 つのパケットに頼めるのは 1 つ: 測る頼みを先に(測ったレポートは今のレポートも兼ねる)
        if( m_measure_wanted )
        {
            packet.pipeline_query = app::pipeline_request{ .pipeline = m_report_index, .tag = m_packet, .measure = true };
            m_measure_tag = m_packet;
            m_measure_wanted = false;
        }
        else if( m_report_wanted )
        {
            packet.pipeline_query = app::pipeline_request{ .pipeline = m_report_index, .tag = m_packet };
            m_report_wanted = false;
        }
    }
}
