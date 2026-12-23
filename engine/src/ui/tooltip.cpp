#include "ne/ui/tooltip.h"

#include "ne/ui/widgets.h"

#include "ui/stacking_order.h"

#include <algorithm>

namespace ne::ui
{
    namespace
    {
        // 論理ピクセル
        constexpr float cursor_height = 20.0f;   // ポインタの絵に隠れないように下げる
        constexpr float gap = 6.0f;              // 上に出すときのポインタとの間、選んだ要素との間
        constexpr float screen_margin = 4.0f;    // 画面の端との間
    }

    tooltip::tooltip( document& doc, interaction& input, const tooltip_options& options )
        : m_doc( doc ), m_input( input ), m_options( options ), m_hidden( options.linger )
    {
        m_doc.add_style_sheet( widgets_style(), style_layer::component );
        m_doc.add_component( *this );
    }

    tooltip::~tooltip()
    {
        hide();
        m_doc.remove_component( *this );
    }

    node tooltip::described( node from ) const noexcept
    {
        for( node n = from; n.valid(); n = m_doc.parent( n ) )
        {
            if( !m_doc.tooltip( n ).empty() )
            {
                return n;
            }
        }
        return {};
    }

    // ポインタとキーボード・ゲームパッドのうち、最後に動かした方の要素を選ぶ(無ければもう一方)
    void tooltip::choose_target()
    {
        const node hovered = described( m_input.hover_target() );
        const node focused = m_input.focus_visible() ? described( m_input.focus() ) : node{};
        if( focused != m_focused )
        {
            m_focused = focused;
            m_by_focus = true;
        }
        if( hovered != m_hovered )
        {
            m_hovered = hovered;
            m_by_focus = false;
        }
        const bool use_focus = m_focused.valid() && ( m_by_focus || !m_hovered.valid() );
        const node next = use_focus ? m_focused : m_hovered;
        m_by_focus = use_focus;
        if( next == m_target )
        {
            return;
        }
        hide();
        m_target = next;
        m_dismissed = false;
        m_waited = m_hidden < m_options.linger ? m_options.delay : 0.0f;
    }

    bool tooltip::pressed_now() const noexcept
    {
        return std::ranges::any_of( m_input.events(), []( const event& e ) { return e.type == event_type::press || e.type == event_type::click; } );
    }

    void tooltip::process()
    {
        const float elapsed = std::max( m_input.frame_delta(), 0.0f );
        if( !shown() )
        {
            m_hidden += elapsed;
        }
        const node before = m_target;
        choose_target();
        if( pressed_now() )
        {
            hide();
            m_hidden = m_options.linger;
            m_dismissed = true;
        }
        if( !m_target.valid() || m_dismissed )
        {
            return;
        }
        if( m_target == before )
        {
            m_waited += elapsed;
        }
        if( !shown() && m_waited >= m_options.delay )
        {
            show();
        }
        if( shown() && m_doc.text( m_text ) != m_doc.tooltip( m_target ) )
        {
            m_doc.set_text( m_text, m_doc.tooltip( m_target ) );
        }
    }

    // ルートの最後の子にする(ほかの要素の上に描く)。出すたびに作るので、出るときの動きは .nss の animation で書ける
    void tooltip::show()
    {
        m_cursor = m_input.frame_input().cursor;
        layout_style floating;
        floating.position = position::absolute;
        visual_style untouchable;
        untouchable.hit_testable = false;
        untouchable.z_index = tooltip_z_index;
        m_box = m_doc.create( m_doc.root(), "ne-tooltip", floating, untouchable );
        m_text = m_doc.create_text( m_box, m_doc.tooltip( m_target ) );
        m_doc.set_classes( m_text, "ne-tooltip-text" );
    }

    void tooltip::hide()
    {
        if( shown() )
        {
            m_doc.destroy( m_box );
            m_box = {};
            m_text = {};
            m_hidden = 0.0f;
        }
    }

    // 大きさが決まってから場所を決める
    bool tooltip::after_layout()
    {
        if( !shown() || !m_doc.alive( m_target ) )
        {
            return false;
        }
        const float scale = std::max( m_doc.scale(), 1e-6f );
        const rect screen = m_doc.bounds( m_doc.root() ).expanded( -screen_margin * scale );
        const glm::vec2 size = m_doc.bounds( m_box ).size();
        // 避ける四角: 選んだ要素か、ポインタの絵
        const rect avoid = m_by_focus ? m_doc.screen_transform( m_target ).apply( m_doc.bounds( m_target ) ).expanded( gap * scale )
                                      : rect{ m_cursor - glm::vec2( 0.0f, gap * scale ), m_cursor + glm::vec2( 0.0f, cursor_height * scale ) };
        const float left = m_by_focus ? avoid.min.x + gap * scale : m_cursor.x;
        const float below = avoid.max.y;
        const float above = avoid.min.y - size.y;
        const float top = below + size.y <= screen.max.y || above < screen.min.y ? below : above;
        // 画面より大きければ左上を見せる
        const glm::vec2 place = glm::max( glm::min( glm::vec2( left, top ), screen.max - size ), screen.min ) / scale;
        const offset_edges& now = m_doc.layout( m_box ).inset;
        const offset_length x = place.x;
        const offset_length y = place.y;
        if( now.left == x && now.top == y )
        {
            return false;
        }
        layout_style& style = m_doc.edit_layout( m_box );
        style.inset.left = x;
        style.inset.top = y;
        return true;
    }
}
