// クラスタードライティングの分け方(ne/interop/light_clusters.h。C++ とシェーダーが同じ式を使う)

#include "ne/interop/light_clusters.h"

#include <doctest/doctest.h>

#include <cmath>

using namespace ne;

TEST_SUITE( "light_clusters" )
{
    TEST_CASE( "段: 近い面で 0、遠い面で最後の段の終わり。指数で分ける(どの段も遠さの比が同じ)" )
    {
        const glm::vec2 p = shader::light_cluster_slice_params( 0.1f, 500.0f );
        CHECK( shader::light_cluster_slice( 0.1f, p.x, p.y ) == 0 );
        CHECK( shader::light_cluster_slice( 0.05f, p.x, p.y ) == 0 );   // 近い面より手前も 0
        CHECK( shader::light_cluster_slice( 499.0f, p.x, p.y ) == shader::light_cluster_slices - 1 );
        CHECK( shader::light_cluster_slice( 1e6f, p.x, p.y ) == shader::light_cluster_slices - 1 );   // 遠い面より先は最後の段

        // 段 k の始まり = near × ( far / near )^( k / 段の数 )
        const float ratio = std::pow( 500.0f / 0.1f, 1.0f / static_cast<float>( shader::light_cluster_slices ) );
        float begin = 0.1f;
        for( u32 k = 0; k < shader::light_cluster_slices; ++k )
        {
            CHECK( shader::light_cluster_slice( begin * 1.01f, p.x, p.y ) == k );
            CHECK( shader::light_cluster_slice( begin * ratio * 0.99f, p.x, p.y ) == k );
            begin *= ratio;
        }
    }

    TEST_CASE( "クラスタの番号: x が一番速く、次に y、段の順。画面の端は最後のタイル" )
    {
        CHECK( shader::light_cluster_index( 0, 0, 1600, 900, 0 ) == 0 );
        CHECK( shader::light_cluster_index( 1599, 0, 1600, 900, 0 ) == shader::light_cluster_tiles_x - 1 );
        CHECK( shader::light_cluster_index( 0, 899, 1600, 900, 0 ) == ( shader::light_cluster_tiles_y - 1 ) * shader::light_cluster_tiles_x );
        CHECK( shader::light_cluster_index( 1600, 900, 1600, 900, shader::light_cluster_slices - 1 ) == shader::light_cluster_count - 1 );
        CHECK( shader::light_cluster_index( 100, 100, 1600, 900, 2 ) ==
               ( 2 * shader::light_cluster_tiles_y + 1 ) * shader::light_cluster_tiles_x + 1 );   // 100 px は 1600 / 16 = 100 の境目
    }

    TEST_CASE( "バッファの並び: 見出し、光、数、番号の順で重ならない" )
    {
        CHECK( shader::light_clusters_lights_offset == sizeof( shader::light_cluster_header ) );
        CHECK( shader::light_clusters_counts_offset == shader::light_clusters_lights_offset + shader::max_local_lights * sizeof( shader::local_light ) );
        CHECK( shader::light_clusters_indices_offset == shader::light_clusters_counts_offset + shader::light_cluster_count * 4 );
        CHECK( shader::light_clusters_size % 4 == 0 );
    }
}
