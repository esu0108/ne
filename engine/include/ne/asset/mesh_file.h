#pragma once

// .nmesh(メッシュ)をコピーせずに読むビュー。形式は ne/asset/mesh_format.h。

#include "ne/asset/chunk_file.h"
#include "ne/asset/mesh_format.h"
#include "ne/core/result.h"

#include <cstddef>
#include <optional>
#include <span>
#include <string_view>

namespace ne::asset
{
    // .nmesh ファイルの中身をコピーせずに参照するビュー。
    // open() でヘッダーと目次、チャンクの大きさを検証し、各チャンクを型付きの span として返す。
    class mesh_file_view
    {
    public:
        static result<mesh_file_view> open( std::span<const std::byte> data )
        {
            auto file = chunk_file::view::open( data, mesh_format::magic, mesh_format::version, "メッシュ" );
            if( !file )
            {
                return file.error();
            }
            mesh_file_view view;
            view.m_file = file.value();
            if( auto checked = view.read_info(); !checked )
            {
                return checked.error();
            }
            if( auto checked = view.check_lods(); !checked )
            {
                return checked.error();
            }
            if( auto checked = view.read_skin(); !checked )
            {
                return checked.error();
            }
            if( auto checked = view.read_morph(); !checked )
            {
                return checked.error();
            }
            if( auto checked = view.read_lightmap(); !checked )
            {
                return checked.error();
            }
            return view;
        }

        const mesh_format::file_header& header() const noexcept { return m_file.header(); }
        const mesh_format::mesh_info& info() const noexcept { return m_info; }
        guid asset_guid() const noexcept { return m_file.asset_guid(); }

        std::span<const float[ 3 ]> positions() const noexcept { return m_file.chunk<float[ 3 ]>( mesh_format::chunk_positions ); }
        std::span<const mesh_format::vertex_attributes> attributes() const noexcept
        {
            return m_file.chunk<mesh_format::vertex_attributes>( mesh_format::chunk_attributes );
        }
        std::span<const u32> indices() const noexcept { return m_file.chunk<u32>( mesh_format::chunk_indices ); }
        std::span<const mesh_format::submesh> submeshes() const noexcept { return m_file.chunk<mesh_format::submesh>( mesh_format::chunk_submeshes ); }
        // マテリアルのスロット(サブメッシュの material_index の番号)と名前
        std::span<const mesh_format::material_slot> material_slots() const noexcept
        {
            return m_file.chunk<mesh_format::material_slot>( mesh_format::chunk_material_slots );
        }
        guid material_slot_default( u32 slot ) const noexcept { return material_slots()[ slot ].material; }
        std::string_view material_slot_name( u32 slot ) const noexcept
        {
            const mesh_format::material_slot& s = material_slots()[ slot ];
            return std::string_view( m_file.chunk<char>( mesh_format::chunk_material_names ).data() + s.name_offset, s.name_length );
        }

        // LOD(無ければ lods は空。そのときは LOD 0 だけ)。lod_ranges は LOD 1 から、LOD ごとにサブメッシュの順
        std::span<const mesh_format::lod> lods() const noexcept { return m_file.chunk<mesh_format::lod>( mesh_format::chunk_lods ); }
        std::span<const mesh_format::lod_range> lod_ranges() const noexcept { return m_file.chunk<mesh_format::lod_range>( mesh_format::chunk_lod_ranges ); }

        // スキン(無ければ skin_info は無し、skin は空)
        const std::optional<mesh_format::skin_info>& skin_info() const noexcept { return m_skin; }
        std::span<const mesh_format::skin_vertex> skin() const noexcept { return m_file.chunk<mesh_format::skin_vertex>( mesh_format::chunk_skin ); }
        std::span<const mesh_format::joint_bounds> joint_bounds() const noexcept
        {
            return m_file.chunk<mesh_format::joint_bounds>( mesh_format::chunk_joint_bounds );
        }

        // ブレンドシェイプ(無ければ morph_info は無し、他は空)
        const std::optional<mesh_format::morph_info>& morph_info() const noexcept { return m_morph; }
        std::span<const mesh_format::morph_target> morph_targets() const noexcept
        {
            return m_file.chunk<mesh_format::morph_target>( mesh_format::chunk_morph_targets );
        }
        std::span<const char> morph_names() const noexcept { return m_file.chunk<char>( mesh_format::chunk_morph_names ); }
        std::string_view morph_name( const mesh_format::morph_target& t ) const noexcept
        {
            return std::string_view( morph_names().data() + t.name_offset, t.name_length );
        }
        std::span<const u32> morph_ranges() const noexcept { return m_file.chunk<u32>( mesh_format::chunk_morph_ranges ); }
        std::span<const mesh_format::morph_delta> morph_deltas() const noexcept
        {
            return m_file.chunk<mesh_format::morph_delta>( mesh_format::chunk_morph_deltas );
        }

        // ライトマップの UV(無ければ lightmap_info は無し、lightmap_uvs は空)
        const std::optional<mesh_format::lightmap_info>& lightmap_info() const noexcept { return m_lightmap; }
        std::span<const float[ 2 ]> lightmap_uvs() const noexcept { return m_file.chunk<float[ 2 ]>( mesh_format::chunk_lightmap_uvs ); }

        // id のチャンクの生データ(GPU へのアップロード用)
        std::span<const std::byte> chunk_bytes( u32 id ) const noexcept { return m_file.bytes( id ); }

    private:
        // open() の段。前の段で読んだもの(m_info など)を使う
        result<void> read_info()
        {
            const auto infos = m_file.chunk<mesh_format::mesh_info>( mesh_format::chunk_info );
            if( infos.size() != 1 )
            {
                return make_error( "メッシュファイルに INFO チャンクがありません" );
            }
            m_info = infos[ 0 ];
            if( positions().size() != m_info.vertex_count || attributes().size() != m_info.vertex_count || indices().size() != m_info.index_count ||
                submeshes().size() != m_info.submesh_count || material_slots().size() != m_info.material_count )
            {
                return make_error( "メッシュファイルのチャンクの大きさが INFO と一致しません" );
            }
            const std::size_t names = m_file.chunk<char>( mesh_format::chunk_material_names ).size();
            for( const mesh_format::material_slot& slot : material_slots() )
            {
                if( static_cast<u64>( slot.name_offset ) + slot.name_length > names )
                {
                    return make_error( "メッシュファイルのマテリアルのスロットの名前が範囲の外です" );
                }
            }
            for( const mesh_format::submesh& submesh : submeshes() )
            {
                if( submesh.material_index >= m_info.material_count )
                {
                    return make_error( "メッシュファイルのサブメッシュが無いマテリアルのスロットを指しています" );
                }
                if( static_cast<u64>( submesh.index_offset ) + submesh.index_count > indices().size() )
                {
                    return make_error( "メッシュファイルのサブメッシュのインデックスが範囲の外です" );
                }
            }
            return {};
        }

        result<void> check_lods() const
        {
            const std::size_t lod_count = lods().size();
            if( ( lod_count == 0 && !lod_ranges().empty() ) || ( lod_count > 0 && lod_ranges().size() != ( lod_count - 1 ) * m_info.submesh_count ) )
            {
                return make_error( "メッシュファイルの LOD のチャンクが壊れています" );
            }
            for( const mesh_format::lod_range& r : lod_ranges() )
            {
                if( static_cast<u64>( r.index_offset ) + r.index_count > m_info.index_count )
                {
                    return make_error( "メッシュファイルの LOD のインデックスの範囲が INDX の外です" );
                }
            }
            return {};
        }

        result<void> read_skin()
        {
            const auto skin_chunk = m_file.chunk<mesh_format::skin_info>( mesh_format::chunk_skin_info );
            if( skin_chunk.size() > 1 || ( skin_chunk.size() == 1 ) != !skin().empty() || ( !skin().empty() && skin().size() != m_info.vertex_count ) )
            {
                return make_error( "メッシュファイルのスキンのチャンクが壊れています" );
            }
            if( skin_chunk.size() == 1 )
            {
                m_skin = skin_chunk[ 0 ];
                if( joint_bounds().size() != m_skin->joint_count )
                {
                    return make_error( "メッシュファイルのジョイントごとの境界の数がスキンのジョイントの数と一致しません" );
                }
            }
            return {};
        }

        result<void> read_morph()
        {
            const auto morph = m_file.chunk<mesh_format::morph_info>( mesh_format::chunk_morph_info );
            if( morph.size() > 1 )
            {
                return make_error( "メッシュファイルのブレンドシェイプのチャンクが壊れています" );
            }
            if( morph.empty() )
            {
                if( !morph_ranges().empty() || !morph_deltas().empty() || !morph_targets().empty() )
                {
                    return make_error( "メッシュファイルにブレンドシェイプの MRPI チャンクがありません" );
                }
                return {};
            }
            m_morph = morph[ 0 ];
            if( morph_targets().size() != m_morph->target_count || morph_deltas().size() != m_morph->delta_count ||
                morph_ranges().size() != static_cast<std::size_t>( m_info.vertex_count ) + 1 || morph_ranges().back() != m_morph->delta_count )
            {
                return make_error( "メッシュファイルのブレンドシェイプのチャンクの大きさが合いません" );
            }
            for( const mesh_format::morph_target& t : morph_targets() )
            {
                if( static_cast<u64>( t.name_offset ) + t.name_length > morph_names().size() )
                {
                    return make_error( "メッシュファイルのブレンドシェイプの名前が範囲の外です" );
                }
            }
            for( const mesh_format::morph_delta& d : morph_deltas() )
            {
                if( d.target >= m_morph->target_count )
                {
                    return make_error( "メッシュファイルのブレンドシェイプの差分が無いターゲットを指しています" );
                }
            }
            return {};
        }

        result<void> read_lightmap()
        {
            const auto lightmap = m_file.chunk<mesh_format::lightmap_info>( mesh_format::chunk_lightmap_info );
            if( lightmap.size() > 1 || ( lightmap.size() == 1 ) != !lightmap_uvs().empty() ||
                ( !lightmap_uvs().empty() && lightmap_uvs().size() != m_info.vertex_count ) )
            {
                return make_error( "メッシュファイルのライトマップのチャンクが壊れています" );
            }
            if( lightmap.size() == 1 )
            {
                m_lightmap = lightmap[ 0 ];
            }
            return {};
        }

        chunk_file::view m_file;
        mesh_format::mesh_info m_info = {};
        std::optional<mesh_format::skin_info> m_skin;
        std::optional<mesh_format::morph_info> m_morph;
        std::optional<mesh_format::lightmap_info> m_lightmap;
    };
}
