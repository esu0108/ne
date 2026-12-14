#include "status_display.h"

#include <algorithm>

namespace ne::editor
{
    void status_display::update( float delta_time, std::span<const app::render_result> rendered, const status_values& values )
    {
        for( const app::render_result& r : rendered )
        {
            if( r.frame_ms < 100.0 )
            {
                m_frame_time = m_frame_time * 0.9f + std::max( static_cast<float>( r.frame_ms / 1000.0 ), 1e-4f ) * 0.1f;
            }
        }
        m_fps_timer += delta_time;
        if( m_fps_timer >= 0.5f )
        {
            m_fps_timer = 0.0f;
            m_fps_shown = 1.0f / m_frame_time;
        }
        m_shell.set_status( values.selected > 1 ? m_texts.format( "status.multiple", values.selected ) : values.primary,
                            values.running ? std::optional<float>( m_fps_shown ) : std::nullopt );
        m_shell.set_gizmo( values.mode, values.space );
        m_shell.set_edit_state( values.can_copy );
        m_shell.set_log_counts( values.warnings, values.errors );
        m_shell.set_scene_hint( values.camera_speed    ? m_texts.format( "status.camera_speed", *values.camera_speed )
                                : values.lightmap_bake ? m_texts.format( "status.lightmap_baking", *values.lightmap_bake * 100.0f )
                                                       : std::string() );
    }
}
