#include "asset_catalog.h"

#include "asset_path.h"

#include <algorithm>

namespace ne::editor
{
    namespace
    {
        char lower( char c ) noexcept
        {
            return c >= 'A' && c <= 'Z' ? static_cast<char>( c - 'A' + 'a' ) : c;
        }

        // 名前の順(英字は大文字と小文字を区別しない。同じなら元の字で)
        bool by_name( const asset::asset_entry* a, const asset::asset_entry* b ) noexcept
        {
            const std::string_view x = asset_path::name( a->source );
            const std::string_view y = asset_path::name( b->source );
            const bool less = std::ranges::lexicographical_compare( x, y, []( char l, char r ) { return lower( l ) < lower( r ); } );
            const bool greater = std::ranges::lexicographical_compare( y, x, []( char l, char r ) { return lower( l ) < lower( r ); } );
            return less || ( !greater && x < y );
        }
    }

    asset_catalog::asset_catalog()
    {
        m_folders.try_emplace( std::string() );
    }

    asset_catalog::asset_catalog( const asset::asset_database* database ) : asset_catalog()
    {
        if( database != nullptr )
        {
            for( const asset::asset_entry* entry : database->entries() )
            {
                (void)add( *entry );
            }
        }
    }

    const asset::asset_entry* asset_catalog::find( std::string_view source ) const
    {
        const auto it = m_entries.find( source );
        return it != m_entries.end() ? &it->second : nullptr;
    }

    const asset::asset_entry* asset_catalog::find_id( const guid& id ) const
    {
        const auto it = m_by_id.find( id );
        return it != m_by_id.end() ? it->second : nullptr;
    }

    std::vector<const asset::asset_entry*> asset_catalog::entries_of( std::string_view type ) const
    {
        std::vector<const asset::asset_entry*> out;
        for( const auto& item : m_entries )
        {
            if( item.second.type == type )
            {
                out.push_back( &item.second );
            }
        }
        return out;
    }

    asset_catalog::folder& asset_catalog::ensure_folder( std::string_view path )
    {
        const auto [ it, added ] = m_folders.try_emplace( std::string( path ) );
        if( added && !path.empty() )
        {
            ensure_folder( asset_path::parent( path ) ).children.emplace( path );
        }
        return it->second;
    }

    const asset::asset_entry& asset_catalog::add( asset::asset_entry entry )
    {
        ++m_revision;
        if( const auto it = m_entries.find( entry.source ); it != m_entries.end() )
        {
            if( const auto by_id = m_by_id.find( it->second.id ); by_id != m_by_id.end() && by_id->second == &it->second )
            {
                m_by_id.erase( by_id );   // GUID が変わるかもしれない
            }
            it->second = std::move( entry );   // 同じ名前: 置き場は変わらない
            m_by_id[ it->second.id ] = &it->second;
            return it->second;
        }
        const std::string source = entry.source;
        const asset::asset_entry& added = m_entries.emplace( source, std::move( entry ) ).first->second;
        m_by_id[ added.id ] = &added;
        std::vector<const asset::asset_entry*>& list = ensure_folder( asset_path::parent( source ) ).entries;
        list.insert( std::ranges::upper_bound( list, &added, by_name ), &added );
        return added;
    }

    void asset_catalog::unlink( const asset::asset_entry& entry )
    {
        if( const auto it = m_folders.find( asset_path::parent( entry.source ) ); it != m_folders.end() )
        {
            std::erase( it->second.entries, &entry );
        }
        if( const auto it = m_by_id.find( entry.id ); it != m_by_id.end() && it->second == &entry )
        {
            m_by_id.erase( it );
        }
    }

    bool asset_catalog::remove( std::string_view source )
    {
        const auto it = m_entries.find( source );
        if( it == m_entries.end() )
        {
            return false;
        }
        unlink( it->second );
        m_entries.erase( it );
        ++m_revision;
        return true;
    }

    void asset_catalog::apply( const asset_moves& moves )
    {
        for( const auto& [ from, to ] : moves )
        {
            const auto it = m_entries.find( from );
            if( it == m_entries.end() )
            {
                continue;
            }
            asset::asset_entry next = it->second;   // GUID と変換済みのファイルは同じ(次のビルドまで)
            next.source = to;
            (void)remove( from );
            (void)add( std::move( next ) );
        }
    }

    void asset_catalog::add_folder( std::string_view path )
    {
        (void)ensure_folder( path );
        ++m_revision;
    }

    void asset_catalog::remove_folder( std::string_view path )
    {
        if( path.empty() )
        {
            return;   // ルートは外さない
        }
        std::erase_if( m_entries, [ & ]( const auto& item ) {
            const bool inside = asset_path::is_inside( item.first, path );
            if( inside )
            {
                unlink( item.second );   // 外すフォルダの並びは下で消える。GUID の表から外す
            }
            return inside;
        } );
        std::erase_if( m_folders, [ & ]( const auto& item ) { return asset_path::is_inside( item.first, path ); } );
        if( const auto parent = m_folders.find( asset_path::parent( path ) ); parent != m_folders.end() )
        {
            parent->second.children.erase( std::string( path ) );
        }
        ++m_revision;
    }

    void asset_catalog::move_folder( std::string_view from, std::string_view to, const asset_moves& moves )
    {
        std::vector<std::string> folder_list;
        for( const auto& [ path, f ] : m_folders )
        {
            if( asset_path::is_inside( path, from ) )
            {
                folder_list.push_back( asset_path::rebase( path, from, to ) );
            }
        }
        apply( moves );
        remove_folder( from );   // 残っているもの(一覧に無かったもの)ごと
        for( const std::string& path : folder_list )
        {
            add_folder( path );
        }
    }

    bool asset_catalog::has_folder( std::string_view path ) const
    {
        return m_folders.contains( path );
    }

    const asset_catalog::folder* asset_catalog::find_folder( std::string_view path ) const
    {
        const auto it = m_folders.find( path );
        return it != m_folders.end() ? &it->second : nullptr;
    }

    bool asset_catalog::empty() const noexcept
    {
        const auto root = m_folders.find( std::string_view() );
        return m_entries.empty() && ( root == m_folders.end() || root->second.children.empty() );
    }

    std::vector<std::string> asset_catalog::types() const
    {
        std::vector<std::string> out;
        for( const auto& [ source, entry ] : m_entries )
        {
            if( const auto at = std::ranges::lower_bound( out, entry.type ); at == out.end() || *at != entry.type )
            {
                out.insert( at, entry.type );
            }
        }
        return out;
    }

    std::vector<const asset::asset_entry*> asset_catalog::entries_inside( std::string_view path ) const
    {
        std::vector<const asset::asset_entry*> out;
        for( const auto& [ source, entry ] : m_entries )
        {
            if( asset_path::is_inside( source, path ) )
            {
                out.push_back( &entry );
            }
        }
        return out;
    }
}
