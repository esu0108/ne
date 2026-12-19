// 植物(ne/terrain/foliage.h): 塊ごとの書き換えの記録、GPU の形、ne.foliage・ne.foliage_shadows のカリングと間接描画

#include "renderer_fixture.h"

#include "ne/terrain/foliage.h"
#include "ne/terrain/render_features.h"

#include "interop/foliage.h"

#include <algorithm>
#include <cstring>
#include <numbers>
#include <string>

using namespace ne;
using namespace ne::render;
using namespace ne::render::testing;

TEST_CASE( "terrain::foliage_set: 塊ごとの書き換えを記録し、全部の入れ替えは 1 つにまとめる" )
{
    terrain::foliage_set set;
    CHECK( set.empty() );
    std::vector<terrain::foliage_instance> trees( 10 );
    for( u32 i = 0; i < trees.size(); ++i )
    {
        trees[ i ].position = glm::vec3( float( i ), 0.0f, 0.0f );
    }
    set.assign( trees, { 0, 4, 4, 10 } );   // 空の塊もある
    CHECK( set.chunk_count() == 3 );
    CHECK( set.chunk( 0 ).size() == 4 );
    CHECK( set.chunk( 1 ).empty() );
    CHECK( set.chunk( 2 ).size() == 6 );
    CHECK( set.chunk_first( 2 ) == 4 );

    set.modify_chunk( 2, []( std::span<terrain::foliage_instance> c ) { c[ 0 ].scale = 0.0f; } );
    terrain::foliage_changes changes = set.take_changes();
    CHECK( changes.reset );   // 入れ替えの後の書き換えは入れ替えに含まれる
    CHECK( changes.chunks.empty() );
    CHECK( set.instances()[ 4 ].scale == 0.0f );

    set.modify_chunk( 2, []( std::span<terrain::foliage_instance> c ) { c[ 1 ].scale = 2.0f; } );
    set.modify_chunk( 0, []( std::span<terrain::foliage_instance> ) {} );
    set.modify_chunk( 2, []( std::span<terrain::foliage_instance> ) {} );
    set.modify_chunk( 7, []( std::span<terrain::foliage_instance> ) { FAIL( "範囲の外の塊は呼ばない" ); } );
    changes = set.take_changes();
    CHECK_FALSE( changes.reset );
    CHECK( changes.chunks == std::vector<u32>{ 0, 2 } );
    CHECK( set.take_changes().chunks.empty() );

    // 先頭と最後の無い塊の並びも直す
    set.assign( trees, { 5 } );
    CHECK( set.chunk_count() == 2 );
    CHECK( set.chunk( 1 ).size() == 5 );
}

TEST_CASE( "terrain::pack_foliage: 向き 16 ビット・倍率 1/32・種類 8 ビット" )
{
    const terrain::gpu_foliage_instance a = terrain::pack_foliage( { .position = glm::vec3( 1, 2, 3 ), .yaw = std::numbers::pi_v<float>, .scale = 1.5f, .kind = 3 } );
    CHECK( a.position == glm::vec3( 1, 2, 3 ) );
    CHECK( ( a.packed & 0xFFFFu ) == 32768u );
    CHECK( ( ( a.packed >> 16 ) & 0xFFu ) == 48u );
    CHECK( ( a.packed >> 24 ) == 3u );
    // 負の向きは 1 周足す、倍率は 255 まで
    const terrain::gpu_foliage_instance b = terrain::pack_foliage( { .yaw = -std::numbers::pi_v<float> * 0.5f, .scale = 100.0f, .kind = 300 } );
    CHECK( ( b.packed & 0xFFFFu ) == 49152u );
    CHECK( ( ( b.packed >> 16 ) & 0xFFu ) == 255u );
    CHECK( ( b.packed >> 24 ) == 255u );
}

TEST_CASE( "shader::foliage_far_scale: grow_start まで 1、grow_end で 1 + far_grow、その間はなめらか" )
{
    CHECK( shader::foliage_far_scale( 100.0f, 0.3f, 300.0f, 1500.0f ) == 1.0f );
    CHECK( shader::foliage_far_scale( 900.0f, 0.3f, 300.0f, 1500.0f ) == doctest::Approx( 1.15f ) );
    CHECK( shader::foliage_far_scale( 5000.0f, 0.3f, 300.0f, 1500.0f ) == doctest::Approx( 1.3f ) );
    CHECK( shader::foliage_far_scale( 5000.0f, 0.0f, 300.0f, 1500.0f ) == 1.0f );   // 大きくしない
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.foliage・ne.foliage_shadows: GPU でカリングし、種類ごとに間接描画する" )
{
    terrain::register_features( registry );
    mesh_asset mesh = meshes.load( guid{ 0, 4 } );   // LOD 3 つ(誤差 0、0.1、0.2)
    test::pump_until( [ & ] { return mesh.ready(); }, [ & ] { meshes.update(); } );
    const gpu_mesh& m = *mesh.get();
    u32 draws_per_kind = 0;
    for( const gpu_lod& level : m.lods )
    {
        draws_per_kind += static_cast<u32>( level.submeshes.size() );
    }

    terrain::gpu_foliage foliage( *device );
    std::vector<terrain::foliage_instance> trees;
    for( u32 i = 0; i < 100; ++i )
    {
        trees.push_back( { .position = glm::vec3( float( i % 10 ) * 3.0f, 0.0f, float( i / 10 ) * 3.0f ), .yaw = float( i ), .scale = 1.0f, .kind = i % 2 } );
    }
    foliage.reset( trees );
    REQUIRE( foliage.count() == 100 );

    std::vector<terrain::foliage_kind> kinds = { { .lods = { { .mesh = mesh } }, .max_distance = 500.0f, .fade = 0.2f, .shadows = true },
                                                      { .lods = { { .mesh = {} } }, .max_distance = 500.0f, .fade = 0.2f, .shadows = true } };   // 読めていない種類
    u64 kinds_revision = 1;   // 種類を変えたら進める(表を作り直す)
    terrain::foliage_look look;
    struct foliage_parameter final : render_feature
    {
        terrain::foliage_view source;
        const terrain::foliage_look* look = nullptr;
        const std::vector<terrain::foliage_kind>* kinds = nullptr;
        const u64* revision = nullptr;
        void prepare_view( render_view& view ) override
        {
            terrain::foliage_view v = source;
            v.look = *look;
            v.kinds = *kinds;
            v.kinds_revision = *revision;
            view.parameters.set( v );
        }
        void build( render_graph&, rg_blackboard&, const render_view& ) override {}
    };
    registry.add( "test.foliage_view", [ & ]( const feature_context& ) -> result<std::unique_ptr<render_feature>> {
        auto feature = std::make_unique<foliage_parameter>();
        feature->source = { .foliage = &foliage, .kinds = {}, .look = {} };
        feature->look = &look;
        feature->kinds = &kinds;
        feature->revision = &kinds_revision;
        return std::unique_ptr<render_feature>( std::move( feature ) );
    } );
    const auto pipeline = create_pipeline( R"(
prepare      foliage_view    test.foliage_view
prepare      scene_upload    ne.scene_upload
opaque       opaque          ne.gbuffer
opaque       foliage         ne.foliage
after_opaque shadows         ne.directional_shadows
after_opaque foliage_shadows ne.foliage_shadows
lighting     lighting        ne.lighting
output       tonemap         ne.tonemap
output       output          ne.output
)" );
    render( *pipeline, glm::vec3( 15.0f, 20.0f, 60.0f ) );
    INFO( fake.dump() );

    const auto count_lines = [ & ]( std::string_view prefix ) {
        return std::ranges::count_if( fake.log, [ & ]( const std::string& line ) { return line.starts_with( prefix ); } );
    };
    // メイン: 数える(100 本 → 2 グループ)・先頭・書く。影: 4 つのカスケードをまとめて
    CHECK( count_lines( "dispatch 2 1 1" ) == 2 );
    CHECK( count_lines( "dispatch 2 4 1" ) == 2 );
    CHECK( count_lines( "dispatch 1 1 1" ) >= 2 );
    // 描けるのは 1 つ目の種類だけ: メインで 1 回、カスケードごとに 1 回。コマンドは LOD とサブメッシュの数
    const std::string indirect_line = std::format( "execute_indirect {} ", draws_per_kind );
    CHECK( count_lines( indirect_line ) == 5 );

    // 種類の表: LOD を使い始める距離は誤差 × 倍率(LOD 0 は 0)、組は種類ごとに LOD の数
    bool found_kinds = false;
    for( const auto& [ handle, buffer ] : fake.buffers )
    {
        if( buffer.name.find( "foliage.kinds" ) != std::string::npos && buffer.data.size() >= 2 * sizeof( shader::foliage_kind ) )
        {
            shader::foliage_kind k[ 2 ];
            std::memcpy( k, buffer.data.data(), sizeof( k ) );
            found_kinds = k[ 0 ].lod_count == 3 && k[ 0 ].first_bucket == 0 && k[ 0 ].lod_distance[ 0 ].x == 0.0f && k[ 0 ].lod_distance[ 0 ].y > 0.0f &&
                          k[ 0 ].lod_distance[ 0 ].z == doctest::Approx( k[ 0 ].lod_distance[ 0 ].y * 2.0f ) && k[ 0 ].max_distance == 500.0f &&
                          k[ 0 ].fade_start == doctest::Approx( 400.0f ) && k[ 1 ].lod_count == 0;
        }
    }
    CHECK( found_kinds );

    // 種類が変わらなければ表を作り直さない(同じバッファを使い続ける)
    const auto kinds_buffers = [ & ] {
        std::vector<std::string> names;
        for( const auto& [ handle, buffer ] : fake.buffers )
        {
            if( buffer.name.ends_with( ".kinds" ) )
            {
                names.push_back( std::format( "{}:{}", buffer.name, handle ) );
            }
        }
        std::ranges::sort( names );
        return names;
    };
    const std::vector<std::string> before = kinds_buffers();
    CHECK( before.size() == 2 );   // ne.foliage・ne.foliage_shadows
    render( *pipeline, glm::vec3( 15.0f, 20.0f, 60.0f ) );
    CHECK( kinds_buffers() == before );

    // b1: 地形が無ければ覆いは使わない(番号は invalid_index)
    look.shade_cover = 0;
    look.moss_cover = 1;
    render( *pipeline, glm::vec3( 15.0f, 20.0f, 60.0f ) );
    bool found_frame = false;
    for( const auto& [ name, bytes ] : fake.last_constant_buffers )
    {
        if( bytes.size() == sizeof( shader::foliage_frame ) )
        {
            shader::foliage_frame frame{};
            std::memcpy( &frame, bytes.data(), sizeof( frame ) );
            found_frame = found_frame || ( frame.shade_cover == shader::invalid_index && frame.moss_cover == shader::invalid_index );
        }
    }
    CHECK( found_frame );
    look.shade_cover = -1;
    look.moss_cover = -1;

    // 影を切ると影のパスは無い
    look.shadows = false;
    render( *pipeline, glm::vec3( 15.0f, 20.0f, 60.0f ) );
    CHECK( count_lines( "dispatch 2 4 1" ) == 0 );
    CHECK( count_lines( indirect_line ) == 1 );
    look.shadows = true;

    // LOD ごとに別のメッシュ(使い始める距離はそのまま)と、葉の板(透かし・両面のスロット)の種類
    mesh_asset small = meshes.load( guid{ 0, 1 } );        // サブメッシュ 2 つ
    mesh_asset leaves = meshes.load( guid{ 0, 8 } );       // スロット opaque・masked・double_sided
    test::pump_until( [ & ] { return small.ready() && leaves.ready(); }, [ & ] { meshes.update(); } );
    kinds.push_back( { .lods = { { .mesh = small, .distance = 0.0f }, { .mesh = mesh, .distance = 50.0f } }, .max_distance = 500.0f } );
    kinds.push_back( { .lods = { { .mesh = leaves, .distance = 0.0f, .materials = slot_materials() } }, .max_distance = 500.0f, .shadows = false,
                       .ground_follow = 1.5f } );   // 地面に沿わせる(地形が無いのでシェーダーは沿わせない)
    ++kinds_revision;
    render( *pipeline, glm::vec3( 15.0f, 20.0f, 60.0f ) );
    // メイン: 1 つ目の種類 1 回、LOD ごとのメッシュの種類は LOD ごとに 1 回(2 つ)、葉の板の種類は不透明 1 回と葉の板 1 回。
    // 影: 葉の板の種類は影を落とさないので、カスケードごとに 3 回
    const auto foliage_indirect = [ & ] {   // ne.gbuffer の間接描画はカウントのバッファを使う(植物は使わない)
        return std::ranges::count_if( fake.log, []( const std::string& line ) { return line.starts_with( "execute_indirect " ) && line.find( "count" ) == std::string::npos; } );
    };
    CHECK( foliage_indirect() == 5 + 4 * 3 );
    CHECK( count_lines( "execute_indirect 2 " ) >= 2 * 5 );   // LOD ごとのメッシュ: LOD 0 のサブメッシュ 2 つずつ
    bool found_lods = false;
    for( const auto& [ handle, buffer ] : fake.buffers )
    {
        if( buffer.name.find( "foliage.kinds" ) != std::string::npos && buffer.data.size() >= 4 * sizeof( shader::foliage_kind ) )
        {
            shader::foliage_kind k[ 4 ];
            std::memcpy( k, buffer.data.data(), sizeof( k ) );
            found_lods = found_lods || ( k[ 2 ].lod_count == 2 && k[ 2 ].first_bucket == 3 && k[ 2 ].lod_distance[ 0 ].x == 0.0f &&
                                         k[ 2 ].lod_distance[ 0 ].y == 50.0f && k[ 3 ].lod_count == 1 && k[ 3 ].shadows == 0u &&
                                         k[ 2 ].ground_follow == 0.0f && k[ 3 ].ground_follow == 1.5f );
        }
    }
    CHECK( found_lods );
    // 最後の種類は、不透明のサブメッシュ(描くものの 11 番目)と葉の板の 2 つ(12・13 番目)を別のパイプラインで描く
    CHECK( count_lines( std::format( "execute_indirect 1 {}", 10 * sizeof( shader::foliage_arguments ) ) ) >= 1 );
    CHECK( count_lines( std::format( "execute_indirect 2 {}", 11 * sizeof( shader::foliage_arguments ) ) ) >= 1 );
    kinds.resize( 2 );
    ++kinds_revision;

    // 書き換え: 次のフレームの最初に送る
    terrain::foliage_patch patch{ .first = 10, .instances = { terrain::pack_foliage( { .position = glm::vec3( 7.0f ), .scale = 0.0f } ) } };
    foliage.update( patch );
    foliage.update( { .first = 100, .instances = { {} } } );   // 範囲の外は捨てる
    CHECK( foliage.pending_patches() == 1 );
    render( *pipeline, glm::vec3( 15.0f, 20.0f, 60.0f ) );
    CHECK( foliage.pending_patches() == 0 );
    bool updated = false;
    for( const auto& [ handle, buffer ] : fake.buffers )
    {
        if( buffer.name == "ne.foliage.instances" )
        {
            terrain::gpu_foliage_instance t{};
            std::memcpy( &t, buffer.data.data() + 10 * sizeof( t ), sizeof( t ) );
            updated = t.position == glm::vec3( 7.0f ) && ( ( t.packed >> 16 ) & 0xFFu ) == 0u;
        }
    }
    CHECK( updated );

    // 植物が無ければ何もしない
    foliage.clear();
    render( *pipeline, glm::vec3( 15.0f, 20.0f, 60.0f ) );
    CHECK( count_lines( indirect_line ) == 0 );
    CHECK( count_lines( "dispatch 2 1 1" ) == 0 );
}
