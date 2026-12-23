#pragma once

// .nirvol の読み書き。形式は ne/asset/irradiance_volume_format.h

#include "ne/asset/chunk_file.h"
#include "ne/asset/irradiance_volume_format.h"
#include "ne/core/result.h"

#include <cmath>
#include <cstddef>
#include <span>
#include <vector>

namespace ne::asset
{
    // ファイルの中身(書くときに渡す。読むときは irradiance_volume_file_view が同じ形で返す)
    struct irradiance_volume_file_contents
    {
        irradiance_volume_format::volume_info info = {};
        std::span<const u32> top;
        std::span<const u32> nodes;
        std::span<const irradiance_volume_format::brick_info> bricks;
        std::span<const irradiance_volume_format::probe> probes;
    };

    // 照度のボリュームをコピーせずに参照するビュー。open() で大きさと参照の範囲を確かめる
    class irradiance_volume_file_view
    {
    public:
        static result<irradiance_volume_file_view> open( std::span<const std::byte> data )
        {
            using namespace irradiance_volume_format;
            auto file = chunk_file::view::open( data, magic, version, "照度のボリューム" );
            if( !file )
            {
                return file.error();
            }
            irradiance_volume_file_view view;
            view.m_file = file.value();
            const std::span<const volume_info> infos = view.m_file.chunk<volume_info>( chunk_info );
            if( infos.size() != 1 )
            {
                return make_error( "照度のボリュームのファイルに VINF がありません" );
            }
            const volume_info& i = infos[ 0 ];
            view.m_contents.info = i;
            if( i.levels == 0 || i.levels > max_levels || !( i.coarse_spacing > 0.0f ) || !std::isfinite( i.coarse_spacing ) )
            {
                return make_error( "照度のボリュームのレベルの数か間隔が不正です" );
            }
            u64 top_count = 1;
            for( u32 axis = 0; axis < 3; ++axis )
            {
                if( i.top_counts[ axis ] == 0 || i.top_counts[ axis ] > max_top_axis || !( i.size[ axis ] > 0.0f ) || !std::isfinite( i.size[ axis ] ) )
                {
                    return make_error( "照度のボリュームの大きさが不正です" );
                }
                top_count *= i.top_counts[ axis ];
            }
            if( i.brick_count > max_bricks || i.node_count > max_nodes )
            {
                return make_error( "照度のボリュームのブリックが多すぎます" );
            }
            view.m_contents.top = view.m_file.chunk<u32>( chunk_top );
            view.m_contents.nodes = view.m_file.chunk<u32>( chunk_nodes );
            view.m_contents.bricks = view.m_file.chunk<brick_info>( chunk_bricks );
            view.m_contents.probes = view.m_file.chunk<probe>( chunk_probes );
            if( view.m_contents.top.size() != top_count || view.m_contents.nodes.size() != u64{ i.node_count } * 8 ||
                view.m_contents.bricks.size() != i.brick_count || view.m_contents.probes.size() != u64{ i.brick_count } * brick_probe_count )
            {
                return make_error( "照度のボリュームのチャンクの大きさが合いません" );
            }
            const auto valid = [ & ]( u32 entry ) {
                return entry == entry_empty || ( ( entry & entry_node ) != 0 ? ( entry & ~entry_node ) < i.node_count : entry < i.brick_count );
            };
            for( const u32 entry : view.m_contents.top )
            {
                if( !valid( entry ) )
                {
                    return make_error( "照度のボリュームの参照が範囲の外です" );
                }
            }
            for( const u32 entry : view.m_contents.nodes )
            {
                if( !valid( entry ) )
                {
                    return make_error( "照度のボリュームの参照が範囲の外です" );
                }
            }
            for( const brick_info& b : view.m_contents.bricks )
            {
                if( b.level >= i.levels )
                {
                    return make_error( "照度のボリュームのブリックのレベルが不正です" );
                }
                for( u32 axis = 0; axis < 3; ++axis )
                {
                    if( b.coord[ axis ] >= u64{ i.top_counts[ axis ] } << b.level )
                    {
                        return make_error( "照度のボリュームのブリックの位置が範囲の外です" );
                    }
                }
            }
            return view;
        }

        const irradiance_volume_file_contents& contents() const noexcept { return m_contents; }
        guid asset_guid() const noexcept { return m_file.asset_guid(); }

    private:
        chunk_file::view m_file;
        irradiance_volume_file_contents m_contents;
    };

    // 中身からファイルを作る(info の brick_count・node_count・top_counts に各並びの大きさを合わせること)
    inline std::vector<std::byte> write_irradiance_volume_file( const irradiance_volume_file_contents& contents, const guid& id )
    {
        namespace ivf = irradiance_volume_format;
        chunk_file::writer writer;
        writer.add_value( ivf::chunk_info, contents.info );
        writer.add( ivf::chunk_top, contents.top );
        writer.add( ivf::chunk_nodes, contents.nodes );
        writer.add( ivf::chunk_bricks, contents.bricks );
        writer.add( ivf::chunk_probes, contents.probes );
        return writer.finish( ivf::magic, ivf::version, id );
    }
}
