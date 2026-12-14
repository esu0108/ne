#pragma once

// .nibl(環境光)をコピーせずに読むビュー。形式は ne/asset/environment_format.h。

#include "ne/asset/chunk_file.h"
#include "ne/asset/environment_format.h"
#include "ne/core/result.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <span>

namespace ne::asset
{
    // .nibl ファイルの中身をコピーせずに参照するビュー。open() でチャンクの大きさを確認する
    class environment_file_view
    {
    public:
        static result<environment_file_view> open( std::span<const std::byte> data )
        {
            using namespace environment_format;

            auto file = chunk_file::view::open( data, magic, version, "環境" );
            if( !file )
            {
                return file.error();
            }
            environment_file_view view;
            view.m_file = file.value();
            const std::span<const environment_info> infos = view.m_file.chunk<environment_info>( chunk_info );
            if( infos.size() != 1 )
            {
                return make_error( "環境のファイルに EINF がありません" );
            }
            view.m_info = infos[ 0 ];
            const environment_info& i = view.m_info;
            if( i.format != pixel_format::bc6h )
            {
                return make_error( "環境のファイルのキューブマップの形式が BC6H ではありません" );
            }
            if( i.face_size == 0 || i.face_size % 4 != 0 )
            {
                return make_error( "環境のキューブマップの大きさが不正です(4 の倍数)" );
            }
            if( i.mip_count == 0 || i.mip_count > max_mips || ( i.face_size >> ( i.mip_count - 1 ) ) == 0 )
            {
                return make_error( "環境のキューブマップの mip の数が不正です" );
            }
            if( view.m_file.chunk<sh_coefficient>( chunk_sh ).size() != sh_count )
            {
                return make_error( "環境のファイルの SH の係数が 9 個ではありません" );
            }
            if( view.m_file.bytes( chunk_cube ).size() != cube_size( i.face_size, i.mip_count ) )
            {
                return make_error( "環境のファイルのキューブマップの大きさが合いません" );
            }
            return view;
        }

        guid asset_guid() const noexcept { return m_file.asset_guid(); }
        const environment_format::environment_info& info() const noexcept { return m_info; }

        std::array<environment_format::sh_coefficient, environment_format::sh_count> irradiance() const noexcept
        {
            std::array<environment_format::sh_coefficient, environment_format::sh_count> out = {};
            const auto sh = m_file.chunk<environment_format::sh_coefficient>( environment_format::chunk_sh );
            std::copy( sh.begin(), sh.end(), out.begin() );
            return out;
        }

        // 面 face の mip の中身(並びは environment_format::layout_of())
        std::span<const std::byte> cube_bytes( u32 face, u32 mip ) const noexcept
        {
            using namespace environment_format;
            u64 face_bytes = 0;
            u64 offset = 0;
            for( u32 m = 0; m < m_info.mip_count; ++m )
            {
                const u64 size = layout_of( m_info.face_size, m ).size();
                if( m < mip )
                {
                    offset += size;
                }
                face_bytes += size;
            }
            return m_file.bytes( chunk_cube ).subspan( static_cast<std::size_t>( face * face_bytes + offset ),
                                                       static_cast<std::size_t>( layout_of( m_info.face_size, mip ).size() ) );
        }

    private:
        chunk_file::view m_file;
        environment_format::environment_info m_info = {};
    };
}
