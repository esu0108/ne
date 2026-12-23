// 地形の見た目をためたページ(RVT): ページの番号と表の決まり(interop/terrain_virtual_texture.h)、窓といつも置くレベル・ためる値の決まりのハッシュ
// (engine/src/terrain/virtual_texture.h)、ne.terrain のパスと定数
#include "renderer_fixture.h"

#include "terrain/virtual_texture.h"

#include "ne/terrain/gpu_terrain.h"
#include "ne/terrain/height_field.h"
#include "ne/terrain/lod_tree.h"
#include "ne/terrain/render_features.h"

#include "interop/height_trace.h"
#include "interop/terrain.h"

#include <algorithm>
#include <cstring>
#include <format>
#include <random>
#include <vector>

using namespace ne;
using namespace ne::render;
using namespace ne::render::testing;
namespace vt = ne::shader::terrain_vt;

TEST_CASE( "shader::terrain_vt: ページの番号、窓、表の場所、表の値" )
{
    const float texel = 0.004f;
    CHECK( vt::page_size( texel, 0 ) == doctest::Approx( 0.512f ) );
    CHECK( vt::page_size( texel, 3 ) == doctest::Approx( 4.096f ) );
    // 負の座標もページの番号は続く
    CHECK( vt::page_of( { 0.0f, 0.0f }, texel, 0 ) == shader::uint2( vt::page_bias, vt::page_bias ) );
    CHECK( vt::page_of( { -0.1f, 0.6f }, texel, 0 ) == shader::uint2( vt::page_bias - 1u, vt::page_bias + 1u ) );
    CHECK( vt::page_of( { 5.0f, 5.0f }, texel, 3 ) == shader::uint2( vt::page_bias + 1u, vt::page_bias + 1u ) );

    // 窓はカメラのページを真ん中に table_size ページ
    const glm::vec2 camera( 123.4f, -56.7f );
    const shader::uint2 center = vt::page_of( camera, texel, 2 );
    const shader::uint2 window = vt::window_of( camera, texel, 2 );
    CHECK( center - window == shader::uint2( vt::table_size / 2u ) );
    CHECK( vt::in_window( window, window ) );
    CHECK( vt::in_window( window + shader::uint2( vt::table_size - 1u ), window ) );
    CHECK_FALSE( vt::in_window( window + shader::uint2( vt::table_size, 0u ), window ) );
    CHECK_FALSE( vt::in_window( window - shader::uint2( 1u, 0u ), window ) );

    // 親のページは、同じ場所の 1 つ粗いレベルのページ(負の座標も)。窓の中のページの親は、1 つ粗いレベルの窓の中
    for( u32 level = 0; level + 1 < vt::max_levels; ++level )
    {
        const shader::uint2 fine = vt::window_of( camera, texel, level );
        const shader::uint2 coarse = vt::window_of( camera, texel, level + 1 );
        const float size = vt::page_size( texel, level );
        for( const shader::uint2 offset : { shader::uint2( 0u, 0u ), shader::uint2( 63u, 63u ), shader::uint2( 0u, 63u ), shader::uint2( 31u, 32u ) } )
        {
            const shader::uint2 page = fine + offset;
            const glm::vec2 middle = ( glm::vec2( page ) - float( vt::page_bias ) + 0.5f ) * size;
            REQUIRE( vt::page_of( middle, texel, level ) == page );
            CHECK( vt::parent_page( page ) == vt::page_of( middle, texel, level + 1 ) );
            CHECK( vt::in_window( vt::parent_page( page ), coarse ) );
        }
    }

    // 窓の中のページは表の場所から戻せる(窓がずれても、残ったページの場所は同じ)
    const shader::uint2 moved = window + shader::uint2( 17u, 40u );
    for( const shader::uint2 page : { window, center, window + shader::uint2( 63u, 5u ), moved + shader::uint2( 50u, 23u ) } )
    {
        if( vt::in_window( page, window ) )
        {
            CHECK( vt::page_at( vt::table_place( page ), window ) == page );
        }
        if( vt::in_window( page, moved ) )
        {
            CHECK( vt::page_at( vt::table_place( page ), moved ) == page );
        }
    }

    // 表の値: 同じページなら枠の番号。table_size ずれた(同じ場所に入る別の窓の)ページとは見分ける
    const shader::uint2 page = center;
    const uint entry = vt::make_entry( 0u, page );
    CHECK( entry != 0u );   // 枠 0 でも空と見分ける
    CHECK( vt::entry_slot( entry, page ) == 0u );
    CHECK( vt::entry_slot( vt::make_entry( 1234u, page ), page ) == 1234u );
    CHECK( vt::entry_slot( entry, page + shader::uint2( vt::table_size, 0u ) ) == vt::max_slots );
    CHECK( vt::entry_slot( entry, page + shader::uint2( 0u, vt::table_size ) ) == vt::max_slots );
    CHECK( vt::entry_slot( 0u, page ) == vt::max_slots );
    CHECK( vt::table_place( page ) == vt::table_place( page + shader::uint2( vt::table_size ) ) );
}

TEST_CASE( "shader::terrain_vt::mark_parents: どの順に呼んでも、要求のあるページの親が全部のレベルにそろい、ほかは要求しない" )
{
    struct marks
    {
        std::vector<bool>* bits;
        bool mark( u32 index )
        {
            const bool before = ( *bits )[ index ];
            ( *bits )[ index ] = true;
            return before;
        }
    };
    const float texel = 0.004f;
    const glm::vec2 camera( -43.7f, 912.3f );
    const terrain::detail::vt_windows windows = terrain::detail::vt_windows_at( camera, texel, vt::max_levels );
    shader::uint4 packed[ vt::max_levels / 2 ];
    std::ranges::copy( windows, packed );

    std::mt19937 random( 11 );
    for( int round = 0; round < 50; ++round )
    {
        std::vector<u32> asked;
        std::vector<bool> bits( vt::max_levels * vt::table_entries );
        std::vector<bool> expected = bits;
        for( int i = 0; i < 300; ++i )
        {
            const u32 level = static_cast<u32>( random() ) % 9u;
            const shader::uint2 page = vt::window_at( packed, level ) + shader::uint2( static_cast<u32>( random() ) % vt::table_size, static_cast<u32>( random() ) % vt::table_size );
            const u32 index = level * vt::table_entries + vt::table_place( page );
            bits[ index ] = true;
            const glm::vec2 middle = ( glm::vec2( page ) - float( vt::page_bias ) + 0.5f ) * vt::page_size( texel, level );
            for( u32 l = level; l < vt::max_levels; ++l )   // ページの真ん中の点が入るページ
            {
                expected[ l * vt::table_entries + vt::table_place( vt::page_of( middle, texel, l ) ) ] = true;
            }
        }
        for( u32 i = 0; i < bits.size(); ++i )
        {
            if( bits[ i ] )
            {
                asked.push_back( i );
            }
        }
        std::ranges::shuffle( asked, random );
        for( const u32 index : asked )
        {
            vt::mark_parents( marks{ &bits }, index, vt::max_levels, packed );
        }
        CHECK( bits == expected );
    }
}

TEST_CASE( "terrain::detail: RVT の窓の並び、いつも置くレベル、ためる値の決まりのハッシュ" )
{
    using namespace ne::terrain::detail;
    const glm::vec2 camera( 500.0f, 900.0f );
    const vt_windows windows = vt_windows_at( camera, 0.004f, 14 );
    shader::uint4 packed[ vt::max_levels / 2 ];
    std::ranges::copy( windows, packed );
    for( u32 level = 0; level < 14; ++level )
    {
        CHECK( vt::window_at( packed, level ) == vt::window_of( camera, 0.004f, level ) );
    }
    // ページの一辺が範囲の半分以上になる一番細かいレベル
    CHECK( vt_pin_level( { 10240.0f, 10240.0f }, 0.004f, 14 ) == 13 );   // 足りないので一番粗いレベル(4.2 km のページ)
    CHECK( vt_pin_level( { 1000.0f, 600.0f }, 0.004f, 14 ) == 10 );      // 524 m のページ
    CHECK( vt_pin_level( { 1000.0f, 600.0f }, 0.004f, 5 ) == 4 );
    // 枠の数: ピクセルの 3.5 倍のテクセル(8〜63)
    CHECK( vt_slots_for( 3840, 2160 ) == 43u );
    CHECK( vt_slots_for( 2560, 1440 ) == 29u );
    CHECK( vt_slots_for( 320, 180 ) == 8u );
    CHECK( vt_slots_for( 16384, 16384 ) == 63u );

    // 見る向き・時間・グリッドの線・色を変えるだけのデバッグは数えない。ためる値の決まり(切ったもの)は数える
    shader::terrain_frame a{};
    a.vt.table = shader::invalid_index;
    shader::terrain_frame b = a;
    b.lod_position = { 1.0f, 2.0f, 3.0f };
    b.grass.time = 12.0f;
    b.overlay.grid_opacity = 0.5f;
    b.debug = shader::terrain_debug_show_vt | shader::terrain_debug_show_lod;
    b.vt.jobs = 7u;
    CHECK( vt_settings_hash( a ) == vt_settings_hash( b ) );
    b.debug |= shader::terrain_debug_no_rock;
    CHECK( vt_settings_hash( a ) != vt_settings_hash( b ) );
    shader::terrain_frame c = a;
    c.grass.patch_size = 3.0f;
    CHECK( vt_settings_hash( a ) != vt_settings_hash( c ) );
}

TEST_CASE( "terrain::change_log: 読む側ごとの番号から後の書き換え。全部入れ替えた・古すぎるときは全部" )
{
    terrain::change_log log;
    std::vector<terrain::world_rect> out;
    u64 a = 0;
    CHECK_FALSE( log.since( a, out ) );   // 初めて読む: 全部
    CHECK( out.empty() );
    log.add( { .min = { 1.0f, 2.0f }, .max = { 3.0f, 4.0f } } );
    u64 b = a;
    CHECK( log.since( a, out ) );
    REQUIRE( out.size() == 1 );
    CHECK( out[ 0 ].max == glm::vec2( 3.0f, 4.0f ) );
    out.clear();
    CHECK( log.since( a, out ) );   // 新しいものは無い
    CHECK( out.empty() );
    log.add( { .min = { 5.0f, 5.0f }, .max = { 6.0f, 6.0f } } );
    CHECK( log.since( b, out ) );   // 別の読む側は、自分の番号から両方
    CHECK( out.size() == 2 );
    log.add_all();
    out.clear();
    CHECK_FALSE( log.since( a, out ) );
    CHECK( log.since( a, out ) );
    // 読まない間に max_entries を越えたら全部
    for( std::size_t i = 0; i <= terrain::change_log::max_entries; ++i )
    {
        log.add( {} );
    }
    CHECK_FALSE( log.since( a, out ) );
}

TEST_CASE( "terrain::gpu_terrain: 送った高さの書き換え・マスの行と、入れ替えを記録する" )
{
    auto device = rhi::device::create( {} ).value();
    terrain::height_field field( { .cells_x = 64, .cells_z = 64, .spacing = 2.0f, .origin = { 100.0f, 200.0f } } );
    auto tree = std::make_shared<terrain::lod_tree>();
    tree->rebuild( field );
    terrain::gpu_terrain gpu( *device );
    gpu.reset( field.desc(), field.heights(), field.surface(), tree );
    std::vector<terrain::world_rect> out;
    u64 cursor = 0;
    CHECK_FALSE( gpu.changes().since( cursor, out ) );   // 入れ替えた
    // 書き換えは送ったとき(import)に記録する
    field.modify( { 10, 20, 12, 21 }, []( u32, u32, float& h ) { h = 5.0f; } );
    (void)field.take_changes();
    gpu.update( { terrain::copy_patch( field, { 10, 20, 12, 21 } ) }, tree );
    CHECK( gpu.changes().since( cursor, out ) );
    CHECK( out.empty() );
    rg_resource_pool pool( *device );
    render_graph graph( *device, pool );
    (void)gpu.import( graph );
    CHECK( gpu.changes().since( cursor, out ) );
    REQUIRE( out.size() == 1 );
    CHECK( out[ 0 ].min == glm::vec2( 120.0f, 240.0f ) );   // サンプル (10, 20)
    CHECK( out[ 0 ].max == glm::vec2( 122.0f, 240.0f ) );   // サンプル (11, 20)
    // マスの行
    const terrain::cell_paint_desc cells{ .cells_x = 8, .cells_z = 8, .cell_size = 16.0f, .origin = { 100.0f, 200.0f } };
    gpu.set_cell_grid( cells );
    gpu.reset_cover( 0, cells, std::vector<u8>( 8 * 8, 0 ) );
    out.clear();
    CHECK_FALSE( gpu.changes().since( cursor, out ) );   // 覆いを入れ替えた
    gpu.update_cover( 0, { { .z = 3, .bytes = std::vector<u8>( 8, 255 ) } } );
    (void)gpu.import_cover( graph, 0 );
    CHECK( gpu.changes().since( cursor, out ) );
    REQUIRE( out.size() == 1 );
    CHECK( out[ 0 ].min == glm::vec2( 100.0f, 248.0f ) );
    CHECK( out[ 0 ].max == glm::vec2( 228.0f, 264.0f ) );
}

TEST_CASE( "terrain::gpu_terrain: ノードの一番高い所は、木が変わったときに変わった所だけ送る" )
{
    auto device = rhi::device::create( {} ).value();
    terrain::height_field field( { .cells_x = 128, .cells_z = 64, .spacing = 2.0f } );   // タイル 4 × 2
    auto tree = std::make_shared<terrain::lod_tree>();
    tree->rebuild( field );
    REQUIRE( tree->level_count() == 3 );
    CHECK( tree->first_node( 1 ) == 8u );    // 4 × 2
    CHECK( tree->first_node( 2 ) == 10u );   // 2 × 1
    terrain::gpu_terrain gpu( *device );
    gpu.reset( field.desc(), field.heights(), field.surface(), tree );

    rg_resource_pool pool( *device );
    render_graph graph( *device, pool );
    const auto passes = [ & ] {
        graph.reset();
        (void)gpu.import_node_tops( graph );
        return graph.describe().passes.size();
    };
    CHECK( passes() == 0 );   // reset() で送ってある
    (void)field.take_changes();
    field.modify( { 100, 40, 101, 41 }, []( u32, u32, float& h ) { h = 50.0f; } );   // タイル (3, 1)
    auto next = std::make_shared<terrain::lod_tree>( *tree );
    next->update( field, field.take_changes().tiles );
    std::vector<float> tops;
    next->copy_tops( tops );
    REQUIRE( tops.size() == 11 );
    CHECK( tops[ 7 ] == 50.0f );
    CHECK( tops[ 9 ] == 50.0f );
    CHECK( tops[ 10 ] == 50.0f );
    CHECK( tops[ 0 ] < 50.0f );
    gpu.update( {}, next );
    CHECK( passes() == 1 );
    CHECK( passes() == 0 );
    gpu.update( {}, std::make_shared<terrain::lod_tree>( *next ) );   // 中身が同じ木
    CHECK( passes() == 0 );
    graph.reset();
}

namespace
{
    // 内側の細かい層(2 m)と、それを穴にした外側の粗い層(16 m)の山。どちらも LOD の木の一番高い所を使う
    struct test_heights
    {
        const terrain::height_field* fields;
        const std::vector<float>* tops;
        const terrain::lod_tree* trees;

        shader::height_trace::area layer( int id ) const
        {
            const terrain::height_field& f = fields[ id ];
            shader::height_trace::area a{ f.origin(), f.origin() + f.size(), {}, {}, f.spacing(), trees[ id ].level_count() };
            if( id == 1 )
            {
                a.hole_min = fields[ 0 ].origin();
                a.hole_max = fields[ 0 ].origin() + fields[ 0 ].size();
            }
            return a;
        }

        int layer_at( glm::vec2 xz ) const
        {
            for( int id = 0; id < 2; ++id )
            {
                const shader::height_trace::area a = layer( id );
                if( glm::all( glm::greaterThanEqual( xz, a.low ) ) && glm::all( glm::lessThanEqual( xz, a.high ) ) )
                {
                    return id;
                }
            }
            return -1;
        }

        float top( int id, u32 level, glm::uvec2 node ) const
        {
            REQUIRE( node.x < trees[ id ].nodes_x( level ) );
            REQUIRE( node.y < trees[ id ].nodes_z( level ) );
            CHECK( trees[ id ].nodes_x( level ) == shader::height_trace::node_count( trees[ id ].nodes_x( 0 ), level ) );
            return tops[ id ][ trees[ id ].first_node( level ) + node.y * trees[ id ].nodes_x( level ) + node.x ];
        }

        float height( int id, glm::vec2 xz ) const { return fields[ id ].height_at( xz ); }
    };
}

TEST_CASE( "shader::height_trace: ノードを飛ばしても、細かく刻んで調べたときと同じ所に当たる" )
{
    // 外側は 5 × 5 タイル(LOD の木が範囲の外へはみ出す)、内側はその真ん中
    terrain::height_field fields[ 2 ] = { terrain::height_field( { .cells_x = 192, .cells_z = 192, .spacing = 2.0f, .origin = { 1000.0f, 1000.0f } } ),
                                          terrain::height_field( { .cells_x = 160, .cells_z = 160, .spacing = 16.0f, .origin = { -88.0f, -88.0f } } ) };
    terrain::lod_tree trees[ 2 ];
    std::vector<float> tops[ 2 ];
    for( int id = 0; id < 2; ++id )
    {
        const glm::vec2 origin = fields[ id ].origin();
        const float spacing = fields[ id ].spacing();
        fields[ id ].modify( fields[ id ].bounds(), [ & ]( u32 x, u32 z, float& h ) {
            const glm::vec2 p = origin + glm::vec2( x, z ) * spacing;
            h = 40.0f * std::sin( p.x * 0.011f ) * std::sin( p.y * 0.013f ) + 120.0f * std::max( std::sin( p.x * 0.0031f + p.y * 0.0017f ) - 0.4f, 0.0f );
        } );
        trees[ id ].rebuild( fields[ id ] );
        trees[ id ].copy_tops( tops[ id ] );
    }
    const test_heights heights{ fields, tops, trees };
    constexpr float distance = 3000.0f;
    constexpr float highest = 130.0f;

    u32 hits = 0;
    u32 different = 0;
    u32 rays = 0;
    for( u32 i = 0; i < 2000; ++i )
    {
        const glm::vec2 xz = glm::vec2( math::halton( i + 1, 2 ), math::halton( i + 1, 3 ) ) * 2500.0f - 80.0f;
        const float yaw = math::halton( i + 1, 5 ) * 6.2831853f;
        const float climb = i % 50 == 0 ? 1.5707963f : 0.02f + math::halton( i + 1, 7 ) * 0.5f;   // ときどき真上
        const glm::vec3 direction( std::cos( yaw ) * std::cos( climb ), std::sin( climb ), std::sin( yaw ) * std::cos( climb ) );
        const glm::vec3 origin( xz.x, heights.height( heights.layer_at( xz ), xz ) + 1.0f, xz.y );

        float expected = distance;   // 0.25 m 刻み
        for( float t = 0.5f; t < distance; t += 0.25f )
        {
            const glm::vec3 p = origin + direction * t;
            const int id = p.y > highest ? -1 : heights.layer_at( { p.x, p.z } );
            if( id < 0 )
            {
                break;
            }
            if( p.y < heights.height( id, { p.x, p.z } ) )
            {
                expected = t;
                break;
            }
        }
        const shader::height_trace::height_hit found = shader::height_trace::march( heights, origin, direction, distance, highest, 256u );
        ++rays;
        hits += found.hit ? 1 : 0;
        // 歩幅(距離の 4%)より薄い尾根は抜けることがある。当たった所は歩幅より近くに合う
        const bool same = found.hit == ( expected < distance ) && ( !found.hit || std::abs( found.t - expected ) < 2.0f + expected * 0.05f );
        different += same ? 0 : 1;
        if( found.hit )
        {
            const glm::vec3 p = origin + direction * found.t;
            CHECK( p.y <= heights.height( found.layer, { p.x, p.z } ) + 0.01f );
        }
    }
    MESSAGE( rays << " 本のうち当たり " << hits << "、違うもの " << different );
    CHECK( hits > rays / 5 );
    CHECK( hits < rays * 4 / 5 );
    CHECK( different <= rays / 50 );

    // 何も無い空へ抜けるレイは、数回で終わる
    const glm::vec2 corner( 0.0f, 0.0f );
    const glm::vec3 up = glm::normalize( glm::vec3( 0.6f, 0.5f, 0.6f ) );
    CHECK_FALSE( shader::height_trace::march( heights, glm::vec3( corner.x, 125.0f, corner.y ), up, distance, 1000.0f, 12u ).hit );
}

TEST_CASE( "terrain::detail::vt_dirty_tiles: 長方形を広げた範囲のタイルにフラグを足し、囲む範囲を広げる" )
{
    terrain::detail::vt_dirty_tiles dirty;
    dirty.reset( { 0.0f, 0.0f }, { 100.0f, 50.0f }, 10.0f );
    CHECK( dirty.tiles_x == 10u );
    CHECK( dirty.tiles_z == 5u );
    CHECK( dirty.tiles.size() == 12u * 5u );   // 行は 4 の倍数
    CHECK( dirty.empty() );
    dirty.mark( { .min = { 25.0f, 25.0f }, .max = { 26.0f, 26.0f } }, 6.0f, vt::stale_now );   // 19〜32 m
    CHECK_FALSE( dirty.empty() );
    CHECK( dirty.bounds == glm::uvec4( 1u, 1u, 4u, 4u ) );
    CHECK( dirty.tiles[ 1 * 12 + 1 ] == vt::stale_now );
    CHECK( dirty.tiles[ 3 * 12 + 3 ] == vt::stale_now );
    CHECK( dirty.tiles[ 0 ] == 0u );
    dirty.mark( { .min = { 95.0f, 45.0f }, .max = { 120.0f, 60.0f } }, 0.0f, vt::stale_slow );   // 外へはみ出した分は切る
    CHECK( dirty.bounds == glm::uvec4( 1u, 1u, 10u, 5u ) );
    CHECK( dirty.tiles[ 4 * 12 + 9 ] == vt::stale_slow );
    dirty.mark( { .min = { 25.0f, 25.0f }, .max = { 26.0f, 26.0f } }, 0.0f, vt::stale_slow );
    CHECK( dirty.tiles[ 2 * 12 + 2 ] == ( vt::stale_now | vt::stale_slow ) );
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.terrain: 見た目をためたページ(RVT)。プリパスの後の GBuffer が読んで要求し、表と枠を管理してページを作る" )
{
    terrain::register_features( registry );
    terrain::height_field field( { .cells_x = 512, .cells_z = 512, .spacing = 2.0f } );   // 1 km 四方
    (void)field.take_changes();
    auto tree = std::make_shared<terrain::lod_tree>();
    tree->rebuild( field );
    terrain::gpu_terrain terrain_gpu( *device );
    terrain_gpu.reset( field.desc(), field.heights(), field.surface(), tree );
    REQUIRE_FALSE( terrain_gpu.empty() );
    struct terrain_parameter final : render_feature
    {
        terrain::terrain_view source;
        void prepare_view( render_view& view ) override { view.parameters.set( source ); }
        void build( render_graph&, rg_blackboard&, const render_view& ) override {}
    };
    registry.add( "test.terrain_view", [ & ]( const feature_context& ) -> result<std::unique_ptr<render_feature>> {
        auto feature = std::make_unique<terrain_parameter>();
        feature->source = { .terrain = &terrain_gpu };
        return std::unique_ptr<render_feature>( std::move( feature ) );
    } );
    const auto pipeline = create_pipeline( R"(
prepare      terrain_view    test.terrain_view
prepare      scene_upload    ne.scene_upload
opaque       opaque          ne.gbuffer
opaque       terrain         ne.terrain
lighting     lighting        ne.lighting
output       tonemap         ne.tonemap
output       output          ne.output
)" );
    const glm::vec3 camera( 500.0f, 300.0f, 900.0f );
    const auto frame_of = [ & ]( std::string_view name ) {
        shader::terrain_frame frame{};
        const auto found = fake.last_constant_buffers.find( name );
        REQUIRE( found != fake.last_constant_buffers.end() );
        REQUIRE( found->second.size() == sizeof( frame ) );
        std::memcpy( &frame, found->second.data(), sizeof( frame ) );
        return frame;
    };
    const auto used = [ & ]( std::string_view name ) { return fake.last_constant_buffers.contains( name ); };
    const std::string bake_dispatch = std::format( "dispatch {0} {0} 64", rhi::group_count( vt::slot_texels, vt::group ) );

    // 初めてのフレーム: 表・枠・要求を消してから使う
    render( *pipeline, camera );
    INFO( fake.dump() );
    CHECK( used( "ne.terrain_vt_clear.cs" ) );
    for( const std::string_view name : { "ne.terrain_vt_begin.cs", "ne.terrain_vt_parents.cs", "ne.terrain_vt_mark.cs", "ne.terrain_vt_victims.cs",
                                         "ne.terrain_vt_assign.cs", "ne.terrain_vt_bake.cs" } )
    {
        CHECK( used( name ) );
    }
    CHECK( fake.has( bake_dispatch ) );
    // 表と枠を管理するパスは GBuffer の後(要求を読む)、ページを作るのは最後
    CHECK( fake.find( bake_dispatch ) > fake.find_prefix( std::format( "draw {}", terrain::patch_quads * terrain::patch_quads * 6 ) ) );
    {
        const shader::terrain_frame frame = frame_of( "ne.terrain_equal" );
        CHECK( frame.vt.table != shader::invalid_index );
        CHECK( frame.vt.color != shader::invalid_index );
        CHECK( frame.vt.vary != shader::invalid_index );
        CHECK( frame.vt.jobs == shader::invalid_index );
        CHECK( frame.vt.levels == vt::max_levels );
        CHECK( frame.vt.slots_x == terrain::detail::vt_slots_for( 320, 180 ) );   // 画面の大きさから
        CHECK( frame.vt.texel == doctest::Approx( 0.004f ) );
        CHECK( frame.vt.atlas_inverse == doctest::Approx( 1.0f / ( float( frame.vt.slots_x ) * vt::slot_texels ) ) );
        CHECK( frame.vt.far_covers == 0xFFFFu );   // 遠くの森の色は無い
        for( u32 level = 0; level < vt::max_levels; ++level )
        {
            CHECK( vt::window_at( frame.vt.windows, level ) == vt::window_of( { camera.x, camera.z }, 0.004f, level ) );
        }
        const shader::terrain_frame bake = frame_of( "ne.terrain_vt_bake.cs" );
        CHECK( bake.vt.table == shader::invalid_index );   // 作るパスは表を読まない
        CHECK( bake.vt.jobs != shader::invalid_index );
    }
    // 次のフレームからは消さない。見た目の色だけのデバッグ(show_vt)でも消さない
    render( *pipeline, camera );
    CHECK_FALSE( used( "ne.terrain_vt_clear.cs" ) );
    CHECK( used( "ne.terrain_vt_mark.cs" ) );
    REQUIRE( pipeline->set_parameter( "terrain", "show_vt", "true" ) );
    render( *pipeline, camera );
    CHECK_FALSE( used( "ne.terrain_vt_clear.cs" ) );
    CHECK( ( frame_of( "ne.terrain_equal" ).debug & shader::terrain_debug_show_vt ) != 0u );
    // ためる値の決まりが変わったら全部作り直す
    REQUIRE( pipeline->set_parameter( "terrain", "rock", "false" ) );
    render( *pipeline, camera );
    CHECK( used( "ne.terrain_vt_clear.cs" ) );
    render( *pipeline, camera );
    CHECK_FALSE( used( "ne.terrain_vt_clear.cs" ) );
    // 1 フレームに作るページの数
    REQUIRE( pipeline->set_parameter( "terrain", "vt_budget", "8" ) );
    render( *pipeline, camera );
    CHECK( fake.has( std::format( "dispatch {0} {0} 8", rhi::group_count( vt::slot_texels, vt::group ) ) ) );

    // 地形を書き換えると、次のフレームはかかるページに作り直しのフラグを付ける(全部は消さない)。書き換えが無ければ付けない
    CHECK_FALSE( used( "ne.terrain_vt_invalidate.cs" ) );
    {
        auto changed_tree = std::make_shared<terrain::lod_tree>( *tree );
        field.modify( { 100, 100, 110, 110 }, []( u32, u32, float& h ) { h = 30.0f; } );
        const terrain::height_field_changes changes = field.take_changes();
        std::vector<terrain::height_patch> patches;
        for( const u32 tile : changes.tiles )
        {
            patches.push_back( terrain::copy_patch( field, field.tile_samples( tile ) ) );
        }
        changed_tree->update( field, changes.tiles );
        terrain_gpu.update( std::move( patches ), changed_tree );
    }
    render( *pipeline, camera );
    CHECK( used( "ne.terrain_vt_invalidate.cs" ) );
    CHECK_FALSE( used( "ne.terrain_vt_clear.cs" ) );
    {
        const auto found = fake.last_constant_buffers.find( "ne.terrain_vt_invalidate.cs" );
        REQUIRE( found != fake.last_constant_buffers.end() );
        vt::update u{};
        REQUIRE( found->second.size() == sizeof( u ) );
        std::memcpy( &u, found->second.data(), sizeof( u ) );
        CHECK( u.dirty != shader::invalid_index );
        CHECK( u.dirty_tile == doctest::Approx( 32.0f ) );
        CHECK( u.dirty_tiles_x == 32u );   // 1024 m ÷ 32 m
        // 書き換えたタイル(サンプル 96〜128 = 192〜256 m)を 16 m 広げた 176〜272 m のタイル(32 m ごと)
        CHECK( u.dirty_bounds == glm::uvec4( 5u, 5u, 9u, 9u ) );
    }
    render( *pipeline, camera );
    CHECK_FALSE( used( "ne.terrain_vt_invalidate.cs" ) );
    // 高さを全部入れ替えると全部消す
    terrain_gpu.reset( field.desc(), field.heights(), field.surface(), tree );
    render( *pipeline, camera );
    CHECK( used( "ne.terrain_vt_clear.cs" ) );

    // 枠の数を変えると、アトラスを作り直して全部消す
    REQUIRE( pipeline->set_parameter( "terrain", "vt_slots", "48" ) );
    render( *pipeline, camera );
    CHECK( used( "ne.terrain_vt_clear.cs" ) );
    CHECK( frame_of( "ne.terrain_equal" ).vt.slots_x == 48u );
    CHECK( frame_of( "ne.terrain_equal" ).vt.atlas_inverse == doctest::Approx( 1.0f / ( 48.0f * vt::slot_texels ) ) );

    // 切れば読まない・作らない(GBuffer は毎ピクセル求める)
    REQUIRE( pipeline->set_parameter( "terrain", "virtual_texture", "false" ) );
    render( *pipeline, camera );
    CHECK_FALSE( used( "ne.terrain_vt_mark.cs" ) );
    CHECK_FALSE( used( "ne.terrain_vt_bake.cs" ) );
    CHECK( frame_of( "ne.terrain_equal" ).vt.table == shader::invalid_index );
    // プリパスが無ければ使わない(隠れたピクセルの分まで要求しないため)
    REQUIRE( pipeline->set_parameter( "terrain", "virtual_texture", "true" ) );
    REQUIRE( pipeline->set_parameter( "terrain", "depth_prepass", "false" ) );
    render( *pipeline, camera );
    CHECK_FALSE( used( "ne.terrain_vt_mark.cs" ) );
    CHECK( frame_of( "ne.terrain" ).vt.table == shader::invalid_index );
    // 戻すとまた使う
    REQUIRE( pipeline->set_parameter( "terrain", "depth_prepass", "true" ) );
    render( *pipeline, camera );
    CHECK( used( "ne.terrain_vt_mark.cs" ) );
}
