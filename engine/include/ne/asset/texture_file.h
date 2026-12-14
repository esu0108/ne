#pragma once

// .ntex(テクスチャ)をコピーせずに読むビューと、用途だけを読む関数。形式は ne/asset/texture_format.h。

#include "ne/asset/texture_format.h"
#include "ne/core/result.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <span>

namespace ne::asset
{
    // .ntex ファイルの中身をコピーせずに参照するビュー。open() でヘッダーと mip の表を検証する
    class texture_file_view
    {
    public:
        static result<texture_file_view> open( std::span<const std::byte> data )
        {
            using namespace texture_format;

            if( data.size() < sizeof( file_header ) )
            {
                return make_error( "テクスチャファイルが短すぎます" );
            }
            texture_file_view view;
            view.m_data = data;
            std::memcpy( &view.m_header, data.data(), sizeof( file_header ) );
            const file_header& h = view.m_header;
            if( h.magic != magic )
            {
                return make_error( "テクスチャファイルではありません(マジックナンバーが違います)" );
            }
            if( h.version != version )
            {
                return make_error( std::format( "テクスチャファイルのバージョンが違います(ファイル {}、エンジン {})", h.version, version ) );
            }
            if( h.format != pixel_format::bc7_srgb && h.format != pixel_format::bc7 && h.format != pixel_format::bc5 )
            {
                return make_error( "テクスチャファイルの形式が不明です" );
            }
            if( h.width == 0 || h.height == 0 || h.width % 4 != 0 || h.height % 4 != 0 )
            {
                return make_error( "テクスチャの大きさが不正です(4 の倍数が必要)" );
            }
            if( h.mip_count == 0 || h.mip_count > max_mips )
            {
                return make_error( "テクスチャの mip の数が不正です" );
            }
            const u64 table_end = sizeof( file_header ) + static_cast<u64>( h.mip_count ) * sizeof( mip_entry );
            if( table_end > data.size() )
            {
                return make_error( "テクスチャファイルの mip の表が壊れています" );
            }
            for( u32 i = 0; i < h.mip_count; ++i )
            {
                mip_entry& m = view.m_mips[ i ];
                std::memcpy( &m, data.data() + sizeof( file_header ) + i * sizeof( mip_entry ), sizeof( mip_entry ) );
                const u32 width = std::max( h.width >> i, 1u );
                const u32 height = std::max( h.height >> i, 1u );
                const u32 blocks_x = ( width + 3 ) / 4;
                const u32 blocks_y = ( height + 3 ) / 4;
                if( m.width != width || m.height != height || m.row_pitch != blocks_x * block_bytes( h.format ) ||
                    m.rows != blocks_y || m.size != static_cast<u64>( m.row_pitch ) * m.rows || m.offset > data.size() ||
                    m.size > data.size() - m.offset )
                {
                    return make_error( std::format( "テクスチャファイルの mip {} が壊れています", i ) );
                }
            }
            return view;
        }

        const texture_format::file_header& header() const noexcept { return m_header; }
        guid asset_guid() const noexcept { return m_header.asset_guid; }
        u32 mip_count() const noexcept { return m_header.mip_count; }
        const texture_format::mip_entry& mip( u32 index ) const noexcept { return m_mips[ index ]; }
        std::span<const std::byte> mip_bytes( u32 index ) const noexcept
        {
            return m_data.subspan( static_cast<std::size_t>( m_mips[ index ].offset ), static_cast<std::size_t>( m_mips[ index ].size ) );
        }

    private:
        std::span<const std::byte> m_data;
        texture_format::file_header m_header = {};
        texture_format::mip_entry m_mips[ texture_format::max_mips ] = {};
    };

    // .ntex ファイルの用途(ヘッダーだけ読む。エディタがマテリアルの行に合うかを見る)。読めない・違うバージョンなら無し
    inline std::optional<texture_format::usage> read_texture_usage( const std::filesystem::path& path )
    {
        texture_format::file_header header{};
        std::ifstream file( path, std::ios::binary );
        if( !file.read( reinterpret_cast<char*>( &header ), sizeof( header ) ) || header.magic != texture_format::magic ||
            header.version != texture_format::version )
        {
            return std::nullopt;
        }
        return header.texture_usage;
    }
}
