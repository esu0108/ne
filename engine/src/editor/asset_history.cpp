#include "asset_history.h"

#include <utility>

namespace ne::editor
{
    asset_history::asset_history( apply_function apply, discard_function discard, std::size_t limit )
        : m_apply( std::move( apply ) ), m_discard( std::move( discard ) ), m_limit( limit == 0 ? 1 : limit )
    {
    }

    asset_history::~asset_history()
    {
        clear();
    }

    void asset_history::record( asset_record next )
    {
        while( m_records.size() > m_position )   // やり直しの分
        {
            m_discard( m_records.back() );
            m_records.pop_back();
        }
        m_records.push_back( std::move( next ) );
        m_position = m_records.size();
        while( m_records.size() > m_limit )
        {
            m_discard( m_records.front() );
            m_records.pop_front();
            --m_position;
        }
    }

    void asset_history::clear()
    {
        for( const asset_record& r : m_records )
        {
            m_discard( r );
        }
        m_records.clear();
        m_position = 0;
    }

    void asset_history::undo()
    {
        if( can_undo() && m_apply( m_records[ m_position - 1 ], true ) )
        {
            --m_position;
        }
    }

    void asset_history::redo()
    {
        if( can_redo() && m_apply( m_records[ m_position ], false ) )
        {
            ++m_position;
        }
    }
}
