#pragma once

// .nskel(スケルトン)の書き出しと、コピーせずに読むビュー(skeleton_file_view)。

#include "ne/asset/chunk_file.h"
#include "ne/asset/skeleton_format.h"
#include "ne/core/result.h"

#include <cstddef>
#include <span>
#include <vector>

namespace ne::asset
{
    // .nskel を書き出す中身(ne_cook とテストが使う)
    struct skeleton_file_contents
    {
        guid id;
        std::vector<skeleton_format::joint> joints;
        std::vector<skeleton_format::joint_name> names;       // ジョイントの名前(joints と同じ数)
        std::vector<u32> skin_joints;
        std::vector<skeleton_format::matrix> inverse_bind;    // バインドポーズの逆行列(skin_joints と同じ数)
    };

    inline std::vector<std::byte> build_skeleton_file( const skeleton_file_contents& contents )
    {
        using namespace skeleton_format;
        const skeleton_info info{ static_cast<u32>( contents.joints.size() ), static_cast<u32>( contents.skin_joints.size() ), {} };
        chunk_file::writer writer;
        writer.add_value( chunk_info, info );
        writer.add( chunk_joints, contents.joints );
        writer.add( chunk_names, contents.names );
        writer.add( chunk_skin_joints, contents.skin_joints );
        writer.add( chunk_inverse_bind, contents.inverse_bind );
        return writer.finish( magic, version, contents.id );
    }

    // .nskel の中身をコピーせずに参照するビュー。open() でジョイントの並び(親が先)と番号の範囲を検証する
    class skeleton_file_view
    {
    public:
        static result<skeleton_file_view> open( std::span<const std::byte> data )
        {
            using namespace skeleton_format;
            auto file = chunk_file::view::open( data, magic, version, "スケルトン" );
            if( !file )
            {
                return file.error();
            }
            skeleton_file_view view;
            view.m_file = file.value();
            const auto infos = view.m_file.chunk<skeleton_info>( chunk_info );
            if( infos.size() != 1 )
            {
                return make_error( "スケルトンのファイルに INFO チャンクがありません" );
            }
            view.m_info = infos[ 0 ];
            if( view.m_info.joint_count == 0 || view.joints().size() != view.m_info.joint_count || view.names().size() != view.m_info.joint_count ||
                view.skin_joints().size() != view.m_info.skin_joint_count || view.inverse_bind().size() != view.m_info.skin_joint_count )
            {
                return make_error( "スケルトンのファイルのチャンクの大きさが INFO と一致しません" );
            }
            for( std::size_t i = 0; i < view.joints().size(); ++i )
            {
                const i32 parent = view.joints()[ i ].parent;
                if( parent != no_parent && ( parent < 0 || static_cast<std::size_t>( parent ) >= i ) )
                {
                    return make_error( "スケルトンのファイルのジョイントの親が自分より後ろにあります" );
                }
            }
            for( const u32 j : view.skin_joints() )
            {
                if( j >= view.m_info.joint_count )
                {
                    return make_error( "スケルトンのファイルのスキンのジョイントが範囲外です" );
                }
            }
            return view;
        }

        guid asset_guid() const noexcept { return m_file.asset_guid(); }
        const skeleton_format::skeleton_info& info() const noexcept { return m_info; }
        std::span<const skeleton_format::joint> joints() const noexcept { return m_file.chunk<skeleton_format::joint>( skeleton_format::chunk_joints ); }
        std::span<const skeleton_format::joint_name> names() const noexcept
        {
            return m_file.chunk<skeleton_format::joint_name>( skeleton_format::chunk_names );
        }
        std::span<const u32> skin_joints() const noexcept { return m_file.chunk<u32>( skeleton_format::chunk_skin_joints ); }
        std::span<const skeleton_format::matrix> inverse_bind() const noexcept
        {
            return m_file.chunk<skeleton_format::matrix>( skeleton_format::chunk_inverse_bind );
        }

    private:
        chunk_file::view m_file;
        skeleton_format::skeleton_info m_info = {};
    };
}
