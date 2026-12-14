#pragma once

// チャンクで構成する変換済みファイル(.nmesh / .nskel / .nanim)の共通の形と、その読み書き。
//
// ファイルの構成:
//   file_header
//   chunk_entry × chunk_count        (目次)
//   各チャンクのデータ                (16 バイト境界に揃える)
//
// リトルエンディアン。チャンクの中身は、そのまま型付きの配列として読める並びで置く(読み込み時に変換しない)。
// 書き出し(writer)は ne_cook とテストが使う。

#include "ne/core/guid.h"
#include "ne/core/result.h"
#include "ne/core/types.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <span>
#include <string_view>
#include <type_traits>
#include <vector>

namespace ne::asset::chunk_file
{
    constexpr u32 make_fourcc( char a, char b, char c, char d ) noexcept
    {
        return static_cast<u32>( static_cast<unsigned char>( a ) ) | ( static_cast<u32>( static_cast<unsigned char>( b ) ) << 8 ) |
               ( static_cast<u32>( static_cast<unsigned char>( c ) ) << 16 ) | ( static_cast<u32>( static_cast<unsigned char>( d ) ) << 24 );
    }

    inline constexpr u32 alignment = 16;

    struct file_header
    {
        u32 magic;
        u32 version;
        u32 chunk_count;
        u32 flags;
        guid asset_guid;   // 元ファイルのメタファイルにある GUID(サブアセットは元の GUID から求めたもの)
    };
    static_assert( sizeof( file_header ) == 32 );

    struct chunk_entry
    {
        u32 id;
        u32 reserved;
        u64 offset;   // ファイルの先頭からの位置(バイト)
        u64 size;     // 大きさ(バイト)
    };
    static_assert( sizeof( chunk_entry ) == 24 );

    // ファイルの中身をコピーせずに参照するビュー。open() でヘッダーと目次を検証する
    class view
    {
    public:
        // バイト列を検証してビューを作る(kind はエラーの文に使う名前。「メッシュ」など)
        static result<view> open( std::span<const std::byte> data, u32 magic, u32 version, std::string_view kind )
        {
            if( data.size() < sizeof( file_header ) )
            {
                return make_error( std::format( "{}のファイルが短すぎます", kind ) );
            }
            view v;
            v.m_data = data;
            std::memcpy( &v.m_header, data.data(), sizeof( file_header ) );
            if( v.m_header.magic != magic )
            {
                return make_error( std::format( "{}のファイルではありません(マジックナンバーが違います)", kind ) );
            }
            if( v.m_header.version != version )
            {
                return make_error( std::format( "{}のファイルのバージョンが違います(ファイル {}、エンジン {})", kind, v.m_header.version, version ) );
            }
            const u64 table_end = sizeof( file_header ) + static_cast<u64>( v.m_header.chunk_count ) * sizeof( chunk_entry );
            if( table_end > data.size() )
            {
                return make_error( std::format( "{}のファイルの目次が壊れています", kind ) );
            }
            for( u32 i = 0; i < v.m_header.chunk_count; ++i )
            {
                const chunk_entry found = v.entry( i );
                if( found.offset > data.size() || found.size > data.size() - found.offset )
                {
                    return make_error( std::format( "{}のファイルのチャンクが範囲外です", kind ) );
                }
            }
            return v;
        }

        const file_header& header() const noexcept { return m_header; }
        guid asset_guid() const noexcept { return m_header.asset_guid; }

        // id のチャンクの生データ(無ければ空)
        std::span<const std::byte> bytes( u32 id ) const noexcept
        {
            for( u32 i = 0; i < m_header.chunk_count; ++i )
            {
                const chunk_entry e = entry( i );
                if( e.id == id )
                {
                    return m_data.subspan( static_cast<std::size_t>( e.offset ), static_cast<std::size_t>( e.size ) );
                }
            }
            return {};
        }

        // チャンクを T の配列として読む(無い、大きさが割り切れない、境界が合わないなら空)
        template <class T>
        std::span<const T> chunk( u32 id ) const noexcept
        {
            static_assert( std::is_trivially_copyable_v<T> );
            const std::span<const std::byte> b = bytes( id );
            if( b.empty() || b.size() % sizeof( T ) != 0 || reinterpret_cast<std::uintptr_t>( b.data() ) % alignof( T ) != 0 )
            {
                return {};
            }
            return { reinterpret_cast<const T*>( b.data() ), b.size() / sizeof( T ) };
        }

    private:
        chunk_entry entry( u32 index ) const noexcept
        {
            chunk_entry e;
            std::memcpy( &e, m_data.data() + sizeof( file_header ) + index * sizeof( chunk_entry ), sizeof( e ) );
            return e;
        }

        std::span<const std::byte> m_data;
        file_header m_header = {};
    };

    // チャンクを並べてファイルにする。add() に渡したデータは finish() まで生きている必要がある
    class writer
    {
    public:
        template <class T>
        void add( u32 id, std::span<const T> items )
        {
            static_assert( std::is_trivially_copyable_v<T> );
            m_chunks.push_back( { id, std::as_bytes( items ) } );
        }

        template <class T>
        void add( u32 id, const std::vector<T>& items )
        {
            add( id, std::span<const T>( items ) );
        }

        template <class T>
        void add_value( u32 id, const T& item )
        {
            add( id, std::span<const T>( &item, 1 ) );
        }

        std::vector<std::byte> finish( u32 magic, u32 version, const guid& id ) const
        {
            const auto align = []( u64 value ) { return ( value + alignment - 1 ) / alignment * alignment; };
            const file_header header{ magic, version, static_cast<u32>( m_chunks.size() ), 0, id };
            std::vector<chunk_entry> table( m_chunks.size() );
            u64 offset = align( sizeof( header ) + sizeof( chunk_entry ) * m_chunks.size() );
            for( std::size_t i = 0; i < m_chunks.size(); ++i )
            {
                table[ i ] = { m_chunks[ i ].id, 0, offset, m_chunks[ i ].data.size() };
                offset = align( offset + m_chunks[ i ].data.size() );
            }
            std::vector<std::byte> out( static_cast<std::size_t>( offset ) );
            std::memcpy( out.data(), &header, sizeof( header ) );
            if( !table.empty() )
            {
                std::memcpy( out.data() + sizeof( header ), table.data(), sizeof( chunk_entry ) * table.size() );
            }
            for( std::size_t i = 0; i < m_chunks.size(); ++i )
            {
                if( !m_chunks[ i ].data.empty() )
                {
                    std::memcpy( out.data() + table[ i ].offset, m_chunks[ i ].data.data(), m_chunks[ i ].data.size() );
                }
            }
            return out;
        }

    private:
        struct pending
        {
            u32 id;
            std::span<const std::byte> data;
        };
        std::vector<pending> m_chunks;
    };
}
