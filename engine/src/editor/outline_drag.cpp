#include "outline_drag.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace ne::editor
{
    void outline_drag::set_layout( std::vector<phase_item> phases, std::vector<feature_item> items )
    {
        m_phases = std::move( phases );
        m_features = std::move( items );
        m_line = {};
        m_shown.reset();
    }

    std::optional<drop_position> outline_drag::drop_target( glm::vec2 point ) const
    {
        for( std::size_t n = 0; n < m_phases.size(); ++n )
        {
            const phase_item& p = m_phases[ n ];
            const ui::rect header = m_doc.bounds( p.header );
            const float end_x = n + 1 < m_phases.size() ? m_doc.bounds( m_phases[ n + 1 ].header ).min.y : std::numeric_limits<float>::max();
            if( point.y < header.min.y || point.y >= end_x )
            {
                continue;
            }
            const auto first = std::ranges::find( m_features, p.phase, &feature_item::phase );
            if( point.y < header.max.y )
            {
                return drop_position{ .phase = p.phase, .before = first != m_features.end() ? std::optional<std::string>( first->id ) : std::nullopt };
            }
            for( auto it = first; it != m_features.end() && it->phase == p.phase; ++it )
            {
                const ui::rect r = m_doc.bounds( it->box );
                if( point.y < ( r.min.y + r.max.y ) * 0.5f )
                {
                    return drop_position{ .phase = p.phase, .before = it->id };
                }
            }
            return drop_position{ .phase = p.phase };   // フェーズの最後
        }
        return std::nullopt;
    }

    std::optional<drop_position> outline_drag::allowed_target( glm::vec2 point ) const
    {
        const std::optional<drop_position> target = drop_target( point );
        return target && m_allowed.contains( target->phase ) ? target : std::nullopt;
    }

    void outline_drag::begin( std::string id, render::render_phase_set allowed, glm::vec2 point )
    {
        m_id = std::move( id );
        m_allowed = allowed;
        m_point = point;
    }

    void outline_drag::move( glm::vec2 point )
    {
        if( dragging() )
        {
            m_point = point;
            show( allowed_target( point ) );
        }
    }

    std::optional<drop_move> outline_drag::end( glm::vec2 point )
    {
        if( !dragging() )
        {
            return std::nullopt;
        }
        const std::optional<drop_position> target = allowed_target( point );
        show( std::nullopt );
        std::string id = std::exchange( m_id, {} );
        if( !target || target->before == id )
        {
            return std::nullopt;
        }
        return drop_move{ .id = std::move( id ), .to = *target };
    }

    // 落とす所に線(2px の要素を行の間へ動かす)。前に置く機能の前、フェーズの最後なら次のフェーズの見出しの前(最後のフェーズなら一番後ろ)
    void outline_drag::show( const std::optional<drop_position>& target )
    {
        if( target == m_shown )
        {
            return;
        }
        m_shown = target;
        if( !target )
        {
            if( m_line.valid() )
            {
                m_doc.destroy( m_line );
                m_line = {};
            }
            return;
        }
        if( !m_line.valid() )
        {
            ui::layout_style thin;
            thin.height = ui::length::px( 2.0f );
            thin.flex_shrink = 0.0f;
            m_line = m_doc.create( m_box, "pl-drop-line", thin );
        }
        ui::node before;
        if( target->before )
        {
            const auto it = std::ranges::find( m_features, *target->before, &feature_item::id );
            before = it != m_features.end() ? it->box : ui::node{};
        }
        else
        {
            const auto it = std::ranges::find( m_phases, target->phase, &phase_item::phase );
            if( it != m_phases.end() && it + 1 != m_phases.end() )
            {
                before = ( it + 1 )->header;
            }
        }
        m_doc.move( m_line, m_box, before );
    }

    // ドラッグしている間、列の上下の端に近ければその向きへずらす(入りきらないフェーズへも落とせる)
    void outline_drag::update()
    {
        if( !dragging() )
        {
            return;
        }
        constexpr float edge = 28.0f;   // 論理ピクセル
        constexpr float step = 8.0f;    // 1 フレームにずらす量(端に近いほど速い)
        const float scale = std::max( m_doc.scale(), 1e-6f );
        const ui::rect area = m_doc.bounds( m_box );
        const float top = ( m_point.y - area.min.y ) / scale;
        const float bottom = ( area.max.y - m_point.y ) / scale;
        float by = 0.0f;
        if( top < edge )
        {
            by = -step * std::clamp( 1.0f - top / edge, 0.25f, 1.0f );
        }
        else if( bottom < edge )
        {
            by = step * std::clamp( 1.0f - bottom / edge, 0.25f, 1.0f );
        }
        if( by != 0.0f )
        {
            m_doc.set_scroll( m_box, m_doc.scroll( m_box ) + glm::vec2( 0.0f, by ) );
        }
    }
}
