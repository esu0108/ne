#include "source_reloader.h"

#include "ne/app/runtime.h"
#include "ne/core/log.h"
#include "ne/core/utf8.h"

#include <algorithm>
#include <utility>

namespace ne::editor
{
    source_reloader::source_reloader( std::filesystem::path source_root ) : m_root( std::move( source_root ) ) {}

    source_reloader::~source_reloader() { detach(); }

    void source_reloader::attach( app::runtime& rt )
    {
        detach();
        m_runtime = &rt;
        rt.set_reloader( this );
    }

    void source_reloader::detach() noexcept
    {
        if( m_runtime != nullptr && m_runtime->reloader() == this )
        {
            m_runtime->set_reloader( nullptr );
        }
        m_runtime = nullptr;
    }

    std::filesystem::path source_reloader::file_of( const asset::asset_entry& entry ) const
    {
        if( !m_root.empty() && !entry.source.empty() )
        {
            std::error_code ec;
            std::filesystem::path source = m_root / utf8_to_path( entry.source );
            if( std::filesystem::is_regular_file( source, ec ) )
            {
                return source;
            }
        }
        return entry.path;
    }

    u64 source_reloader::watch( const asset::asset_entry& entry, changed_function changed )
    {
        entry_watch w{ .id = m_next++, .file = watched_file( file_of( entry ) ), .changed = std::move( changed ) };
        const u64 id = w.id;
        m_watches.push_back( std::move( w ) );
        return id;
    }

    void source_reloader::unwatch( u64 id ) noexcept
    {
        std::erase_if( m_watches, [ id ]( const entry_watch& w ) { return w.id == id; } );
    }

    void source_reloader::poll( float delta_time, float interval )
    {
        if( !m_poll.due( delta_time, interval ) )
        {
            return;
        }
        // 呼んだ関数が監視を足し外ししてもよいように、番号で引き直す
        std::vector<u64> ids;
        ids.reserve( m_watches.size() );
        for( const entry_watch& w : m_watches )
        {
            ids.push_back( w.id );
        }
        for( const u64 id : ids )
        {
            const auto it = std::ranges::find( m_watches, id, &entry_watch::id );
            if( it == m_watches.end() )
            {
                continue;
            }
            if( !it->file.refresh() )
            {
                continue;
            }
            log_info( "読み直します: {}", path_to_generic_utf8( it->file.path().filename() ) );
            const changed_function changed = it->changed;   // 呼んでいる間に外されても壊れないようにコピーする
            changed();
        }
    }
}
