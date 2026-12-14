#include "ne/asset/asset_database.h"
#include "ne/core/utf8.h"

#include <algorithm>
#include <deque>
#include <format>
#include <fstream>
#include <initializer_list>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>

namespace ne::asset
{
    // 項目は deque に足していくだけ(差し替えても前の項目は残る。返したポインタが壊れない)。引く表は今の項目を指す
    struct asset_database::table
    {
        mutable std::shared_mutex mutex;
        std::deque<asset_entry> entries;
        std::vector<const asset_entry*> current;   // 足した順(差し替えたら同じ場所を新しい項目に)
        std::unordered_map<guid, const asset_entry*> by_guid;
        std::unordered_map<std::string, const asset_entry*> by_source;
    };

    asset_database::asset_database() : m_table( std::make_unique<table>() ) {}
    asset_database::~asset_database() = default;
    asset_database::asset_database( asset_database&& ) noexcept = default;
    asset_database& asset_database::operator=( asset_database&& ) noexcept = default;

    result<asset_database> asset_database::load( const std::filesystem::path& assets_directory )
    {
        const std::filesystem::path manifest_path = assets_directory / manifest_file_name;
        std::ifstream file( manifest_path, std::ios::binary );
        if( !file )
        {
            return make_error( std::format( "アセットのマニフェストがありません: {}", path_to_generic_utf8( manifest_path ) ) );
        }

        asset_database database;
        database.m_directory = assets_directory;

        std::string line;
        u32 line_number = 0;
        while( std::getline( file, line ) )
        {
            ++line_number;
            if( !line.empty() && line.back() == '\r' )
            {
                line.pop_back();
            }
            if( line.empty() || line.front() == '#' )
            {
                continue;
            }

            // guid \t type \t file \t source
            std::string_view rest = line;
            std::string_view fields[ 4 ];
            for( int i = 0; i < 4; ++i )
            {
                const std::size_t tab = rest.find( '\t' );
                if( i < 3 && tab == std::string_view::npos )
                {
                    return make_error( std::format( "マニフェストの {} 行目の形式が不正です", line_number ) );
                }
                fields[ i ] = rest.substr( 0, tab );
                rest = tab == std::string_view::npos ? std::string_view{} : rest.substr( tab + 1 );
            }

            const auto id = guid::parse( fields[ 0 ] );
            if( !id )
            {
                return make_error( std::format( "マニフェストの {} 行目の GUID が不正です", line_number ) );
            }

            asset_entry entry;
            entry.id = *id;
            entry.type = std::string( fields[ 1 ] );
            entry.path = assets_directory / utf8_to_path( fields[ 2 ] );
            entry.source = std::string( fields[ 3 ] );

            (void)database.add_or_replace( std::move( entry ) );
        }
        return database;
    }

    const asset_entry* asset_database::find( guid id ) const noexcept
    {
        const std::shared_lock lock( m_table->mutex );
        const auto it = m_table->by_guid.find( id );
        return it == m_table->by_guid.end() ? nullptr : it->second;
    }

    const asset_entry* asset_database::find_by_source( std::string_view source ) const noexcept
    {
        const std::shared_lock lock( m_table->mutex );
        const auto it = m_table->by_source.find( std::string( source ) );
        return it == m_table->by_source.end() ? nullptr : it->second;
    }

    std::vector<const asset_entry*> asset_database::entries() const
    {
        const std::shared_lock lock( m_table->mutex );
        return m_table->current;
    }

    const asset_entry& asset_database::add_or_replace( asset_entry entry )
    {
        const std::unique_lock lock( m_table->mutex );
        table& t = *m_table;
        const asset_entry& added = t.entries.emplace_back( std::move( entry ) );
        // 前の項目(同じ GUID か同じ元ファイル)を外し、その場所を新しい項目にする
        const asset_entry* replaced = nullptr;
        const auto lookup = []( const auto& map, const auto& key ) -> const asset_entry* {
            const auto it = map.find( key );
            return it != map.end() ? it->second : nullptr;
        };
        for( const asset_entry* old : { lookup( t.by_guid, added.id ), lookup( t.by_source, added.source ) } )
        {
            if( old == nullptr )
            {
                continue;
            }
            t.by_guid.erase( old->id );
            t.by_source.erase( old->source );
            const auto at = std::ranges::find( t.current, old );
            if( replaced == nullptr && at != t.current.end() )
            {
                *at = &added;
                replaced = old;
            }
            else if( at != t.current.end() )
            {
                t.current.erase( at );   // GUID と元ファイルで違う 2 つを差し替えた
            }
        }
        if( replaced == nullptr )
        {
            t.current.push_back( &added );
        }
        t.by_guid[ added.id ] = &added;
        t.by_source[ added.source ] = &added;
        return added;
    }

    std::string manifest_text( const std::filesystem::path& directory, std::span<const asset_entry* const> entries )
    {
        std::string text = "# ne asset manifest: guid\ttype\tfile\tsource\n";
        for( const asset_entry* entry : entries )
        {
            text += std::format( "{}\t{}\t{}\t{}\n", entry->id.to_string(), entry->type, path_to_generic_utf8( entry->path.lexically_relative( directory ) ),
                                 entry->source );
        }
        return text;
    }
}
