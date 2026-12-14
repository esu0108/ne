#include "edit_history.h"

#include <utility>

namespace ne::editor
{
    std::string join_states( std::span<const std::string_view> parts )
    {
        std::string out;
        for( std::size_t i = 0; i < parts.size(); ++i )
        {
            if( i > 0 )
            {
                out += state_separator;
            }
            out += parts[ i ];
        }
        return out;
    }

    std::vector<std::string_view> split_states( std::string_view state )
    {
        std::vector<std::string_view> out;
        for( std::size_t at = state.find( state_separator ); at != std::string_view::npos; at = state.find( state_separator ) )
        {
            out.push_back( state.substr( 0, at ) );
            state.remove_prefix( at + 1 );
        }
        out.push_back( state );
        return out;
    }

    snapshot_history::snapshot_history( capture_function capture, restore_function restore, std::size_t limit )
        : m_capture( std::move( capture ) ),
          m_restore( std::move( restore ) ),
          m_limit( limit > 0 ? limit : 1 )
    {
    }

    void snapshot_history::reset()
    {
        m_state = m_capture();
        m_operations.clear();
        m_position = 0;
        m_saved = 0;
        m_pending = false;
        m_pending_name.clear();
    }

    void snapshot_history::rewrite_states( const std::function<std::string( std::string_view )>& fix )
    {
        m_state = fix( m_state );
        for( operation& o : m_operations )
        {
            o.before = fix( o.before );
            o.after = fix( o.after );
        }
    }

    void snapshot_history::changed( std::string_view name )
    {
        if( m_restoring )
        {
            return;
        }
        if( !m_pending )
        {
            m_pending_name = std::string( name );
        }
        m_pending = true;
    }

    void snapshot_history::update( bool interacting )
    {
        if( m_pending && !interacting )
        {
            commit();
        }
    }

    void snapshot_history::commit()
    {
        if( !m_pending )
        {
            return;
        }
        m_pending = false;
        std::string after = m_capture();
        if( after == m_state )
        {
            return;   // 変えて戻した
        }
        m_operations.erase( m_operations.begin() + static_cast<std::ptrdiff_t>( m_position ), m_operations.end() );
        if( m_saved && *m_saved > m_position )
        {
            m_saved.reset();   // 保存した状態はやり直しの側にあった(もう戻れない)
        }
        m_operations.push_back( { .name = std::move( m_pending_name ), .before = std::move( m_state ), .after = after } );
        m_state = std::move( after );
        m_pending_name.clear();
        ++m_position;
        if( m_operations.size() > m_limit )
        {
            m_operations.pop_front();
            --m_position;
            if( m_saved )
            {
                m_saved = *m_saved > 0 ? std::optional<std::size_t>( *m_saved - 1 ) : std::nullopt;
            }
        }
    }

    void snapshot_history::undo()
    {
        commit();
        if( !can_undo() )
        {
            return;
        }
        --m_position;
        apply( m_operations[ m_position ].before );
    }

    void snapshot_history::redo()
    {
        commit();
        if( !can_redo() )
        {
            return;
        }
        apply( m_operations[ m_position ].after );
        ++m_position;
    }

    void snapshot_history::apply( const std::string& text )
    {
        m_restoring = true;
        m_restore( text );
        m_restoring = false;
        m_state = text;
    }
}
