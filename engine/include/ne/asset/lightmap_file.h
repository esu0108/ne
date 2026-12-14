#pragma once

// .nlmap の読み書き。形式は ne/asset/lightmap_format.h

#include "ne/asset/chunk_file.h"
#include "ne/asset/lightmap_format.h"
#include "ne/core/result.h"

#include <cstddef>
#include <span>
#include <vector>

namespace ne::asset
{
    // ライトマップをコピーせずに参照するビュー。open() で大きさを確認する
    class lightmap_file_view
    {
    public:
        static result<lightmap_file_view> open( std::span<const std::byte> data )
        {
            using namespace lightmap_format;
            auto file = chunk_file::view::open( data, magic, version, "ライトマップ" );
            if( !file )
            {
                return file.error();
            }
            lightmap_file_view view;
            view.m_file = file.value();
            const std::span<const lightmap_info> infos = view.m_file.chunk<lightmap_info>( chunk_info );
            if( infos.size() != 1 )
            {
                return make_error( "ライトマップのファイルに INFO がありません" );
            }
            view.m_info = infos[ 0 ];
            const lightmap_info& i = view.m_info;
            if( i.resolution == 0 || i.resolution % 4 != 0 || i.resolution > max_resolution || i.page_count > max_pages ||
                ( i.direction != direction_encoding::rgba8 && i.direction != direction_encoding::bc7 ) )
            {
                return make_error( "ライトマップの大きさか向きの持ち方が不正です" );
            }
            if( view.m_file.bytes( chunk_color ).size() != color_page_bytes( i.resolution ) * i.page_count ||
                view.m_file.bytes( chunk_direction ).size() != direction_page_bytes( i.resolution, i.direction ) * i.page_count )
            {
                return make_error( "ライトマップのページの大きさが合いません" );
            }
            return view;
        }

        const lightmap_format::lightmap_info& info() const noexcept { return m_info; }
        guid asset_guid() const noexcept { return m_file.asset_guid(); }

        std::span<const std::byte> color( u32 page ) const noexcept
        {
            const u64 size = lightmap_format::color_page_bytes( m_info.resolution );
            return m_file.bytes( lightmap_format::chunk_color ).subspan( page * size, size );
        }
        std::span<const std::byte> direction( u32 page ) const noexcept
        {
            const u64 size = lightmap_format::direction_page_bytes( m_info.resolution, m_info.direction );
            return m_file.bytes( lightmap_format::chunk_direction ).subspan( page * size, size );
        }

    private:
        chunk_file::view m_file;
        lightmap_format::lightmap_info m_info = {};
    };

    // ページを順につなげた色と向きから、ファイルを作る(info.page_count・resolution・direction に大きさを合わせること)
    inline std::vector<std::byte> write_lightmap_file( const lightmap_format::lightmap_info& info, std::span<const std::byte> color,
                                                       std::span<const std::byte> direction, const guid& id )
    {
        chunk_file::writer writer;
        writer.add_value( lightmap_format::chunk_info, info );
        writer.add( lightmap_format::chunk_color, color );
        writer.add( lightmap_format::chunk_direction, direction );
        return writer.finish( lightmap_format::magic, lightmap_format::version, id );
    }
}
