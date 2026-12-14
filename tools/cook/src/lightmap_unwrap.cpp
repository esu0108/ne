#include "lightmap_unwrap.h"

#include <xatlas.h>

#include <algorithm>
#include <memory>

namespace ne::cook
{
    namespace
    {
        constexpr u32 chart_padding = 1;   // チャートの間の隙間(テクセル。バイリニアの分は別に空ける)

        struct atlas_deleter
        {
            void operator()( xatlas::Atlas* atlas ) const noexcept { xatlas::Destroy( atlas ); }
        };
        using atlas_ptr = std::unique_ptr<xatlas::Atlas, atlas_deleter>;

        // 出力の頂点ごとに、元の頂点(xref)の値を集める
        template<typename value>
        std::vector<value> gather( const std::vector<value>& source, const xatlas::Mesh& output, std::size_t width )
        {
            std::vector<value> out( static_cast<std::size_t>( output.vertexCount ) * width );
            for( u32 v = 0; v < output.vertexCount; ++v )
            {
                const std::size_t from = static_cast<std::size_t>( output.vertexArray[ v ].xref ) * width;
                std::copy_n( source.begin() + static_cast<std::ptrdiff_t>( from ), width, out.begin() + static_cast<std::ptrdiff_t>( v * width ) );
            }
            return out;
        }

        void rebuild_vertices( mesh_data& mesh, const xatlas::Mesh& output )
        {
            mesh.positions = gather( mesh.positions, output, 3 );
            mesh.attributes = gather( mesh.attributes, output, 1 );
            if( !mesh.skin.empty() )
            {
                mesh.skin = gather( mesh.skin, output, 1 );
            }
            for( mesh_data::morph_target& target : mesh.morphs )
            {
                target.deltas = gather( target.deltas, output, 1 );
            }
            std::copy_n( output.indexArray, output.indexCount, mesh.indices.begin() );
        }

        xatlas::MeshDecl declare( const mesh_data& mesh )
        {
            xatlas::MeshDecl decl;
            decl.vertexPositionData = mesh.positions.data();
            decl.vertexPositionStride = sizeof( float ) * 3;
            decl.vertexNormalData = mesh.attributes.data()->normal;
            decl.vertexNormalStride = sizeof( asset::mesh_format::vertex_attributes );
            decl.vertexCount = mesh.vertex_count();
            decl.indexData = mesh.indices.data();
            decl.indexCount = static_cast<u32>( mesh.indices.size() );
            decl.indexFormat = xatlas::IndexFormat::UInt32;
            return decl;
        }
    }

    result<u32> unwrap_lightmap_uvs( mesh_data& mesh, u32 resolution )
    {
        const atlas_ptr atlas( xatlas::Create() );
        const xatlas::MeshDecl decl = declare( mesh );
        if( const xatlas::AddMeshError added = xatlas::AddMesh( atlas.get(), decl ); added != xatlas::AddMeshError::Success )
        {
            return make_error( std::string( "ライトマップの UV を作れません: " ) + xatlas::StringForEnum( added ) );
        }
        xatlas::PackOptions pack;
        pack.padding = chart_padding;
        pack.resolution = resolution;   // texelsPerUnit は 0(この解像度に収まるように決める。アトラスは 1 枚)
        pack.bilinear = true;
        pack.blockAlign = true;         // BC 圧縮の 4×4 のブロックをチャートどうしで共有しない
        xatlas::Generate( atlas.get(), xatlas::ChartOptions{}, pack );
        if( atlas->meshCount != 1 || atlas->width == 0 || atlas->height == 0 || atlas->atlasCount > 1 )
        {
            return make_error( "ライトマップの UV を並べられません" );
        }

        const xatlas::Mesh& output = atlas->meshes[ 0 ];
        rebuild_vertices( mesh, output );
        // テクセルを正方形のままにするため、長い方の辺で割る
        const u32 packed = std::max( atlas->width, atlas->height );
        const float scale = 1.0f / static_cast<float>( packed );
        mesh.lightmap_uvs.resize( static_cast<std::size_t>( output.vertexCount ) * 2 );
        for( u32 v = 0; v < output.vertexCount; ++v )
        {
            mesh.lightmap_uvs[ v * 2 ] = output.vertexArray[ v ].uv[ 0 ] * scale;
            mesh.lightmap_uvs[ v * 2 + 1 ] = output.vertexArray[ v ].uv[ 1 ] * scale;
        }
        return packed;
    }
}
