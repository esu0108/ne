#pragma once

// .nsound(音)をコピーせずに読むビュー。形式は ne/asset/sound_format.h。

#include "ne/asset/chunk_file.h"
#include "ne/asset/sound_format.h"
#include "ne/core/result.h"

#include <cstddef>
#include <cstring>
#include <span>

namespace ne::asset
{
    // .nsound ファイルの中身をコピーせずに参照するビュー。open() で形式・長さ・ループの範囲・データの大きさを検証する
    class sound_file_view
    {
    public:
        static result<sound_file_view> open( std::span<const std::byte> data )
        {
            using namespace sound_format;
            auto file = chunk_file::view::open( data, magic, version, "音" );
            if( !file )
            {
                return file.error();
            }
            sound_file_view view;
            view.m_file = file.value();
            const std::span<const std::byte> infos = view.m_file.bytes( chunk_info );
            if( infos.size() != sizeof( sound_info ) )
            {
                return make_error( "音のファイルに INFO がありません" );
            }
            std::memcpy( &view.m_info, infos.data(), sizeof( sound_info ) );
            const sound_info& i = view.m_info;
            if( ( i.format != codec::pcm_s16 && i.format != codec::vorbis ) || i.channels == 0 || i.channels > max_channels || i.sample_rate == 0 ||
                i.frame_count == 0 )
            {
                return make_error( "音のファイルの形式が不明です" );
            }
            if( i.loop_start >= i.loop_end || i.loop_end > i.frame_count )
            {
                return make_error( "音のファイルのループの範囲が正しくありません" );
            }
            const std::span<const std::byte> bytes = view.m_file.bytes( chunk_data );
            if( i.format == codec::pcm_s16 ? view.samples().size() != i.frame_count * i.channels : bytes.empty() )
            {
                return make_error( "音のファイルのデータが足りません" );
            }
            return view;
        }

        const sound_format::sound_info& info() const noexcept { return m_info; }
        guid asset_guid() const noexcept { return m_file.asset_guid(); }

        // pcm_s16: チャンネルを交互に並べたサンプル(16 バイト境界にあるので i16 として読める)
        std::span<const i16> samples() const noexcept { return m_file.chunk<i16>( sound_format::chunk_data ); }
        // Ogg Vorbis のストリーム(codec が vorbis のとき)
        std::span<const std::byte> encoded() const noexcept { return m_file.bytes( sound_format::chunk_data ); }

    private:
        chunk_file::view m_file;
        sound_format::sound_info m_info = {};
    };
}
