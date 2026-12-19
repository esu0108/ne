// メッシュの変換(mesh_builder): LOD を作る(LOD ごとに三角形が減り、誤差が増える。頂点は共有する)。ライトマップの UV

#include "mesh_builder.h"
#include "uv_transform.h"

#include "ne/asset/mesh_file.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace ne;
namespace mf = asset::mesh_format;

namespace
{
    // 波打った n × n の格子(サブメッシュ 2 つ: 左半分と右半分。マテリアルも 2 つ)
    cook::mesh_data wavy_grid( u32 n )
    {
        cook::mesh_data mesh;
        for( u32 y = 0; y <= n; ++y )
        {
            for( u32 x = 0; x <= n; ++x )
            {
                const float u = static_cast<float>( x ) / static_cast<float>( n );
                const float v = static_cast<float>( y ) / static_cast<float>( n );
                mesh.positions.insert( mesh.positions.end(), { u, 0.05f * std::sin( u * 12.0f ) * std::cos( v * 9.0f ), v } );
                mf::vertex_attributes a = {};
                a.normal[ 1 ] = 1.0f;
                a.tangent[ 0 ] = 1.0f;
                a.tangent[ 3 ] = 1.0f;
                a.uv[ 0 ] = u;
                a.uv[ 1 ] = v;
                mesh.attributes.push_back( a );
            }
        }
        const auto vertex = [ & ]( u32 x, u32 y ) { return y * ( n + 1 ) + x; };
        for( u32 half = 0; half < 2; ++half )
        {
            const u32 offset = static_cast<u32>( mesh.indices.size() );
            for( u32 y = 0; y < n; ++y )
            {
                for( u32 x = half * n / 2; x < ( half + 1 ) * n / 2; ++x )
                {
                    mesh.indices.insert( mesh.indices.end(), { vertex( x, y ), vertex( x, y + 1 ), vertex( x + 1, y ) } );
                    mesh.indices.insert( mesh.indices.end(), { vertex( x + 1, y ), vertex( x, y + 1 ), vertex( x + 1, y + 1 ) } );
                }
            }
            mesh.parts.push_back( { .index_offset = offset, .index_count = static_cast<u32>( mesh.indices.size() ) - offset, .material_index = half } );
            mesh.material_sources.push_back( -1 );
        }
        return mesh;
    }

    // 1 辺 1 m の立方体(面ごとに 4 頂点)
    cook::mesh_data box()
    {
        cook::mesh_data mesh;
        const float normals[ 6 ][ 3 ] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
        for( const auto& n : normals )
        {
            // 面の 2 つの軸(n × u = w で表が外を向く)
            const float u[ 3 ] = { n[ 1 ] + n[ 2 ] != 0.0f ? 1.0f : 0.0f, n[ 0 ] != 0.0f ? 1.0f : 0.0f, 0.0f };
            const float w[ 3 ] = { n[ 1 ] * u[ 2 ] - n[ 2 ] * u[ 1 ], n[ 2 ] * u[ 0 ] - n[ 0 ] * u[ 2 ], n[ 0 ] * u[ 1 ] - n[ 1 ] * u[ 0 ] };
            const u32 first = mesh.vertex_count();
            for( const auto& [ su, sw ] : { std::pair( -1.0f, -1.0f ), std::pair( 1.0f, -1.0f ), std::pair( 1.0f, 1.0f ), std::pair( -1.0f, 1.0f ) } )
            {
                for( int k = 0; k < 3; ++k )
                {
                    mesh.positions.push_back( 0.5f * ( n[ k ] + su * u[ k ] + sw * w[ k ] ) );
                }
                mf::vertex_attributes a = {};
                std::copy_n( n, 3, a.normal );
                std::copy_n( u, 3, a.tangent );
                a.tangent[ 3 ] = 1.0f;
                mesh.attributes.push_back( a );
            }
            mesh.indices.insert( mesh.indices.end(), { first, first + 1, first + 2, first, first + 2, first + 3 } );
        }
        mesh.parts.push_back( { .index_offset = 0, .index_count = static_cast<u32>( mesh.indices.size() ), .material_index = 0 } );
        mesh.material_sources.push_back( -1 );
        return mesh;
    }

    float uv_area( const float* a, const float* b, const float* c )
    {
        return 0.5f * ( ( b[ 0 ] - a[ 0 ] ) * ( c[ 1 ] - a[ 1 ] ) - ( c[ 0 ] - a[ 0 ] ) * ( b[ 1 ] - a[ 1 ] ) );
    }

    // ライトマップの UV の決まり: [0, 1] の中、三角形はつぶれていない、テクセルの中心を 2 つの三角形が覆わない(チャートが重ならない)
    void check_lightmap_uvs( const asset::mesh_file_view& mesh )
    {
        REQUIRE( mesh.lightmap_info().has_value() );
        const u32 resolution = mesh.lightmap_info()->resolution;
        REQUIRE( resolution > 0 );
        const auto uvs = mesh.lightmap_uvs();
        REQUIRE( uvs.size() == mesh.info().vertex_count );
        int outside = 0;
        for( const auto& uv : uvs )
        {
            outside += uv[ 0 ] < 0.0f || uv[ 0 ] > 1.0f || uv[ 1 ] < 0.0f || uv[ 1 ] > 1.0f;
        }
        CHECK( outside == 0 );

        std::vector<u8> covered( static_cast<std::size_t>( resolution ) * resolution, 0 );
        int degenerate = 0, overlapped = 0;
        const auto indices = mesh.indices().first( mesh.lods().empty() ? mesh.info().index_count : mesh.lods()[ 0 ].index_count );
        for( std::size_t i = 0; i + 2 < indices.size(); i += 3 )
        {
            const float* a = uvs[ indices[ i ] ];
            const float* b = uvs[ indices[ i + 1 ] ];
            const float* c = uvs[ indices[ i + 2 ] ];
            const float area = uv_area( a, b, c );
            if( std::fabs( area ) < 1e-9f )
            {
                ++degenerate;
                continue;
            }
            const float scale = static_cast<float>( resolution );
            const u32 x0 = static_cast<u32>( std::max( 0.0f, std::min( { a[ 0 ], b[ 0 ], c[ 0 ] } ) * scale - 1.0f ) );
            const u32 y0 = static_cast<u32>( std::max( 0.0f, std::min( { a[ 1 ], b[ 1 ], c[ 1 ] } ) * scale - 1.0f ) );
            const u32 x1 = std::min( resolution - 1, static_cast<u32>( std::max( { a[ 0 ], b[ 0 ], c[ 0 ] } ) * scale + 1.0f ) );
            const u32 y1 = std::min( resolution - 1, static_cast<u32>( std::max( { a[ 1 ], b[ 1 ], c[ 1 ] } ) * scale + 1.0f ) );
            for( u32 y = y0; y <= y1; ++y )
            {
                for( u32 x = x0; x <= x1; ++x )
                {
                    const float p[ 2 ] = { ( static_cast<float>( x ) + 0.5f ) / scale, ( static_cast<float>( y ) + 0.5f ) / scale };
                    const float wa = uv_area( b, c, p ) / area;
                    const float wb = uv_area( c, a, p ) / area;
                    const float wc = 1.0f - wa - wb;
                    if( wa > 1e-4f && wb > 1e-4f && wc > 1e-4f )
                    {
                        u8& cell = covered[ y * resolution + x ];
                        overlapped += cell != 0;
                        cell = 1;
                    }
                }
            }
        }
        CHECK( degenerate == 0 );
        CHECK( overlapped == 0 );
    }
}

TEST_CASE( "mesh_builder: LOD は三角形が減り誤差が増え、LOD 1 からの範囲は元のインデックスの続き。lod_count = 1 なら作らない" )
{
    const auto bytes = cook::build_mesh_file( wavy_grid( 64 ), guid{ 1, 2 }, { .lod_count = 4, .lod_reduction = 0.5f } );
    REQUIRE( bytes );
    const auto mesh = asset::mesh_file_view::open( bytes.value() );
    REQUIRE( mesh );
    const auto lods = mesh->lods();
    const auto ranges = mesh->lod_ranges();
    REQUIRE( lods.size() >= 3 );
    CHECK( lods[ 0 ].error == 0.0f );
    u32 base = 0;
    for( const mf::submesh& s : mesh->submeshes() )
    {
        base += s.index_count;
    }
    CHECK( lods[ 0 ].index_count == base );
    REQUIRE( ranges.size() == ( lods.size() - 1 ) * 2 );
    u32 end = base;
    for( std::size_t l = 1; l < lods.size(); ++l )
    {
        CAPTURE( l );
        CHECK( lods[ l ].error >= lods[ l - 1 ].error );
        CHECK( lods[ l ].error > 0.0f );
        CHECK( lods[ l ].index_count <= lods[ l - 1 ].index_count * 0.85f );
        u32 sum = 0;
        for( u32 s = 0; s < 2; ++s )
        {
            const mf::lod_range& r = ranges[ ( l - 1 ) * 2 + s ];
            CHECK( r.index_offset == end );   // LOD ごとにサブメッシュの順に続く
            CHECK( r.index_count % 3 == 0 );
            CHECK( r.index_count > 0 );
            end += r.index_count;
            sum += r.index_count;
            for( u32 i = 0; i < r.index_count; ++i )
            {
                REQUIRE( mesh->indices()[ r.index_offset + i ] < mesh->info().vertex_count );   // 頂点は共有する
            }
        }
        CHECK( sum == lods[ l ].index_count );
    }
    CHECK( end == mesh->info().index_count );
    CHECK( lods[ 1 ].error < 0.05f );   // 波の高さより小さい(形を保って減らす)

    // 作らない
    const auto single = cook::build_mesh_file( wavy_grid( 16 ), guid{ 1, 3 }, { .lod_count = 1 } );
    REQUIRE( single );
    const auto plain = asset::mesh_file_view::open( single.value() );
    REQUIRE( plain );
    CHECK( plain->lods().empty() );
    CHECK( plain->lod_ranges().empty() );

    // 2 枚の三角形の四角: 減らすと形が大きく崩れるので、誤差が大きい(遠くでしか使われない)
    cook::mesh_data quad;
    quad.positions = { 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 1 };
    quad.attributes.resize( 4 );
    for( auto& a : quad.attributes )
    {
        a.normal[ 1 ] = 1.0f;
        a.tangent[ 0 ] = 1.0f;
        a.tangent[ 3 ] = 1.0f;
    }
    quad.indices = { 0, 2, 1, 1, 2, 3 };
    quad.parts.push_back( { .index_offset = 0, .index_count = 6, .material_index = 0 } );
    quad.material_sources.push_back( -1 );
    const auto small = cook::build_mesh_file( quad, guid{ 1, 4 }, {} );
    REQUIRE( small );
    const auto small_mesh = asset::mesh_file_view::open( small.value() );
    REQUIRE( small_mesh );
    if( small_mesh->lods().size() > 1 )
    {
        CHECK( small_mesh->lods()[ 1 ].error > 0.3f );
    }
}

TEST_CASE( "mesh_builder: ライトマップの UV(auto)は xatlas で重ならないチャートを [0, 1] に並べ、解像度と表面積を書く。位置と LOD はそのまま" )
{
    const cook::mesh_build_options options{ .lightmap_uv = cook::lightmap_uv_mode::automatic, .lightmap_resolution = 64 };
    const auto bytes = cook::build_mesh_file( box(), guid{ 2, 1 }, options );
    REQUIRE( bytes );
    const auto mesh = asset::mesh_file_view::open( bytes.value() );
    REQUIRE( mesh );
    check_lightmap_uvs( mesh.value() );
    CHECK( mesh->lightmap_info()->surface_area == doctest::Approx( 6.0f ) );
    CHECK( mesh->lightmap_info()->resolution <= 96 );   // 64 くらい
    CHECK( mesh->info().index_count == 36 );
    for( const auto& p : mesh->positions() )
    {
        CHECK( std::fabs( p[ 0 ] ) == doctest::Approx( 0.5f ) );   // 角だけ
    }

    // 曲がった面と LOD: UV はすべての LOD で共有する
    const auto grid_bytes = cook::build_mesh_file( wavy_grid( 32 ), guid{ 2, 2 }, { .lod_count = 3, .lightmap_uv = cook::lightmap_uv_mode::automatic } );
    REQUIRE( grid_bytes );
    const auto grid = asset::mesh_file_view::open( grid_bytes.value() );
    REQUIRE( grid );
    check_lightmap_uvs( grid.value() );
    CHECK( grid->lods().size() >= 2 );
    CHECK( grid->lightmap_info()->surface_area > 1.0f );   // 波打つ分だけ 1 m² より広い
    CHECK( grid->lightmap_info()->surface_area < 1.5f );
}

TEST_CASE( "mesh_builder: ライトマップの UV の source は元の 2 つ目の UV をそのまま使い、none は書かない。無い UV とスキンは失敗" )
{
    cook::mesh_data quad = box();
    for( u32 v = 0; v < quad.vertex_count(); ++v )
    {
        // 頂点の位置から決まる値(並べ替えても位置と一緒に動く)
        quad.lightmap_uvs.push_back( quad.positions[ v * 3 ] + 0.5f );
        quad.lightmap_uvs.push_back( quad.positions[ v * 3 + 2 ] + 0.5f );
    }
    const auto source_bytes = cook::build_mesh_file( quad, guid{ 3, 1 }, { .lightmap_uv = cook::lightmap_uv_mode::source, .lightmap_resolution = 128 } );
    REQUIRE( source_bytes );
    const auto source = asset::mesh_file_view::open( source_bytes.value() );
    REQUIRE( source );
    REQUIRE( source->lightmap_info().has_value() );
    CHECK( source->lightmap_info()->resolution == 128 );
    REQUIRE( source->lightmap_uvs().size() == source->info().vertex_count );
    for( u32 v = 0; v < source->info().vertex_count; ++v )
    {
        CHECK( source->lightmap_uvs()[ v ][ 0 ] == doctest::Approx( source->positions()[ v ][ 0 ] + 0.5f ) );
        CHECK( source->lightmap_uvs()[ v ][ 1 ] == doctest::Approx( source->positions()[ v ][ 2 ] + 0.5f ) );
    }

    const auto none_bytes = cook::build_mesh_file( quad, guid{ 3, 2 }, {} );
    REQUIRE( none_bytes );
    const auto none = asset::mesh_file_view::open( none_bytes.value() );
    REQUIRE( none );
    CHECK_FALSE( none->lightmap_info().has_value() );
    CHECK( none->lightmap_uvs().empty() );

    CHECK_FALSE( cook::build_mesh_file( box(), guid{ 3, 3 }, { .lightmap_uv = cook::lightmap_uv_mode::source } ) );
    cook::mesh_data skinned = box();
    skinned.skin.resize( skinned.vertex_count() );
    skinned.skin_info = mf::skin_info{};
    CHECK_FALSE( cook::build_mesh_file( skinned, guid{ 3, 4 }, { .lightmap_uv = cook::lightmap_uv_mode::automatic } ) );
}

TEST_CASE( "uv_transform: KHR_texture_transform の式(拡大 → 回転 → 平行移動)。回転と負の拡大は UV の向きを変える" )
{
    const cook::uv_transform atlas{ .offset = glm::vec2( 0.0f, 2.0f / 3.0f ), .scale = glm::vec2( 1.0f / 3.0f ) };
    CHECK( atlas.apply( glm::vec2( 1.0f, 1.0f ) ).x == doctest::Approx( 1.0f / 3.0f ) );
    CHECK( atlas.apply( glm::vec2( 1.0f, 1.0f ) ).y == doctest::Approx( 1.0f ) );
    CHECK_FALSE( atlas.changes_tangents() );
    const cook::uv_transform turned{ .rotation = 1.5707963f };
    const glm::vec2 r = turned.apply( glm::vec2( 1.0f, 0.0f ) );   // (cos, −sin)
    CHECK( r.x == doctest::Approx( 0.0f ).epsilon( 1e-5 ) );
    CHECK( r.y == doctest::Approx( -1.0f ) );
    CHECK( turned.changes_tangents() );
    CHECK( cook::uv_transform{ .scale = glm::vec2( -1.0f, 1.0f ) }.changes_tangents() );
    CHECK( cook::uv_transform{}.identity() );
}
