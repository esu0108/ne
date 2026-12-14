#pragma once

// .nanim(アニメーションのクリップ)の書き出し(build_animation_file())と、コピーせずに読むビュー(animation_file_view)。

#include "ne/asset/animation_format.h"
#include "ne/asset/chunk_file.h"
#include "ne/core/result.h"

#include <cstddef>
#include <span>
#include <vector>

namespace ne::asset
{
    // .nanim を書き出す中身(ne_cook とテストが使う)。info の数は中身から決める
    struct animation_file_contents
    {
        guid id;
        guid skeleton;
        float duration = 0.0f;
        u32 frame_count = 0;
        u32 frame_stride = 0;
        std::vector<animation_format::track> tracks;
        std::vector<float> frames;      // フレームの値(frame_count × frame_stride 個。フレームの順)
        std::vector<float> constants;
    };

    inline std::vector<std::byte> build_animation_file( const animation_file_contents& contents )
    {
        using namespace animation_format;
        const clip_info info{ contents.skeleton,
                              contents.duration,
                              contents.frame_count,
                              contents.frame_stride,
                              static_cast<u32>( contents.tracks.size() ),
                              static_cast<u32>( contents.constants.size() ),
                              {} };
        chunk_file::writer writer;
        writer.add_value( chunk_info, info );
        writer.add( chunk_tracks, contents.tracks );
        writer.add( chunk_frames, contents.frames );
        writer.add( chunk_constants, contents.constants );
        return writer.finish( magic, version, contents.id );
    }

    // .nanim の中身をコピーせずに参照するビュー。open() でフレームの数とトラックの位置の範囲を検証する
    class animation_file_view
    {
    public:
        static result<animation_file_view> open( std::span<const std::byte> data )
        {
            using namespace animation_format;
            auto file = chunk_file::view::open( data, magic, version, "アニメーション" );
            if( !file )
            {
                return file.error();
            }
            animation_file_view view;
            view.m_file = file.value();
            const auto infos = view.m_file.chunk<clip_info>( chunk_info );
            if( infos.size() != 1 )
            {
                return make_error( "アニメーションのファイルに INFO チャンクがありません" );
            }
            const clip_info& i = view.m_info = infos[ 0 ];
            if( i.frame_count < 2 || !( i.duration >= 0.0f ) || view.tracks().size() != i.track_count ||
                view.frames().size() != static_cast<std::size_t>( i.frame_count ) * i.frame_stride || view.constants().size() != i.constant_count )
            {
                return make_error( "アニメーションのファイルのチャンクの大きさが INFO と一致しません" );
            }
            for( const track& t : view.tracks() )
            {
                const u32 limit = ( t.flags & track_flag_constant ) != 0 ? i.constant_count : i.frame_stride;
                if( static_cast<u8>( t.target ) > static_cast<u8>( property::morph_weight ) || t.offset + component_count( t.target ) > limit )
                {
                    return make_error( "アニメーションのファイルのトラックが範囲外です" );
                }
            }
            return view;
        }

        guid asset_guid() const noexcept { return m_file.asset_guid(); }
        const animation_format::clip_info& info() const noexcept { return m_info; }
        std::span<const animation_format::track> tracks() const noexcept
        {
            return m_file.chunk<animation_format::track>( animation_format::chunk_tracks );
        }
        std::span<const float> frames() const noexcept { return m_file.chunk<float>( animation_format::chunk_frames ); }
        std::span<const float> constants() const noexcept { return m_file.chunk<float>( animation_format::chunk_constants ); }

    private:
        chunk_file::view m_file;
        animation_format::clip_info m_info = {};
    };
}
