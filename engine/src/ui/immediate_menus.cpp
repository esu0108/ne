// ui::immediate の右クリックのメニュー(ui::context_menu に項目を渡す)

#include "ui/immediate_parts.h"

namespace ne::ui
{
    // --- 右クリックのメニュー ---

    bool immediate::begin_context_menu( std::string_view id )
    {
        if( !m_in_frame || !m_menu_stack.empty() || !m_last.valid() )
        {
            return false;
        }
        // 所有者の ID: 直前のウィジェットの要素(フレームをまたいで同じ)と id
        const widget_id owner = detail::mix_id( detail::mix_id( make_id( id.empty() ? std::string_view( "##context-menu" ) : id ), static_cast<u64>( m_last.index ) ),
                                     static_cast<u64>( m_last.generation ) );
        // 開いている間と、選んで閉じたフレーム(menu_item() が選んだ項目で true を返すため)は中身を書かせる
        const bool mine = m_menu_owner == owner && ( m_menu->is_open() || m_menu_selected.has_value() );
        if( !mine )
        {
            // 内側のウィジェットから呼ばれるので、先に呼ばれた方が取る
            const auto request = m_ui.context_requested( m_last );   // 内側のウィジェットが先に取ったら(処理済み)見ない
            if( !request )
            {
                return false;
            }
            m_ui.handle( *request );
            m_menu_request = request;
            m_menu_owner = owner;
        }
        m_menu_frame = m_frame;
        m_menu_items.clear();
        m_menu_stack.assign( 1, &m_menu_items );
        m_menu_ids.assign( 1, owner );
        return true;
    }

    void immediate::end_context_menu()
    {
        if( m_menu_stack.empty() )
        {
            return;
        }
        if( m_menu_stack.size() > 1 )
        {
            log_warning( "ui::immediate: end_menu() が足りません" );
        }
        m_menu_stack.clear();
        m_menu_ids.clear();
        if( m_menu_request )
        {
            m_menu->open( std::move( m_menu_items ), *m_menu_request );
            m_menu_request.reset();
        }
        else
        {
            m_menu->set_items( std::move( m_menu_items ) );
        }
        m_menu_items.clear();
    }

    bool immediate::menu_item( std::string_view label, std::string_view shortcut, bool enabled )
    {
        if( m_menu_stack.empty() )
        {
            return false;
        }
        const u32 id = static_cast<u32>( detail::mix_id( m_menu_ids.back(), label ) ) | 1u;   // 0 にしない
        m_menu_stack.back()->push_back( ui::menu_item::action( id, std::string( display_label( label ) ), std::string( shortcut ), enabled ) );
        return m_menu_selected == id;
    }

    bool immediate::menu_item( std::string_view label, bool& checked, bool enabled )
    {
        if( m_menu_stack.empty() )
        {
            return false;
        }
        const u32 id = static_cast<u32>( detail::mix_id( m_menu_ids.back(), label ) ) | 1u;
        const bool chosen = m_menu_selected == id;
        if( chosen )
        {
            checked = !checked;
        }
        m_menu_stack.back()->push_back( ui::menu_item::check( id, std::string( display_label( label ) ), checked, enabled ) );
        return chosen;
    }

    bool immediate::begin_menu( std::string_view label, bool enabled )
    {
        if( m_menu_stack.empty() )
        {
            return false;
        }
        std::vector<ui::menu_item>& items = *m_menu_stack.back();
        items.push_back( ui::menu_item::submenu( std::string( display_label( label ) ), {}, enabled ) );
        m_menu_stack.push_back( &items.back().children );   // 親の並びは end_menu() まで足さないので、指す先は動かない
        m_menu_ids.push_back( detail::mix_id( m_menu_ids.back(), label ) );
        return true;
    }

    void immediate::end_menu()
    {
        if( m_menu_stack.size() > 1 )
        {
            m_menu_stack.pop_back();
            m_menu_ids.pop_back();
        }
    }

    void immediate::menu_separator()
    {
        if( !m_menu_stack.empty() )
        {
            m_menu_stack.back()->push_back( ui::menu_item::divider() );
        }
    }
}
