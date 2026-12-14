// GPU パーティクル: ne.particles と render::particle_system(更新は 1 フレームに 1 回・描画はビューごと・区画の割り当て・
// 止めている間)、app::particle_module の出す数、scene::particle_emitter の保存、C++ とシェーダーが共有する式
#include "renderer_fixture.h"

#include "ne/app/particle_module.h"
#include "ne/scene/component_registry.h"
#include "ne/scene/scene_file.h"

#include "interop/particles.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <bit>
#include <array>
#include <cmath>
#include <cstring>
#include <format>
#include <string>
#include <vector>

using namespace ne;
using namespace ne::render;
using namespace ne::render::testing;

namespace
{
    constexpr std::string_view particles_pipeline = R"(
prepare      scene_upload ne.scene_upload
opaque       opaque       ne.gbuffer
lighting     lighting     ne.lighting
transparent  particles    ne.particles
output       output       ne.output
)";

    particle_emitter_frame emitter( u64 id, u32 capacity, u32 spawn, particle_blend blend = particle_blend::additive )
    {
        particle_emitter_frame e;
        e.id = id;
        e.spawn = spawn;
        e.settings.capacity = capacity;
        e.settings.blend = blend;
        return e;
    }

    struct particles_fixture : renderer_fixture
    {
        particle_system system{ *device };
        std::vector<particle_emitter_frame> emitters;

        // frame 番目のフレームとして描く
        void draw( render_pipeline& pipeline, u64 frame, float delta_time = 1.0f / 60.0f, u64 generation = 0, float time = 0.0f )
        {
            particles = particle_frame{
                .system = &system, .frame = frame, .generation = generation, .delta_time = delta_time, .time = time, .emitters = emitters };
            render( pipeline );
        }

        bool simulated() const { return fake.last_constants.contains( "ne.particles_simulate.cs" ); }

        // 最後に送ったエミッターの表の行
        shader::particle_emitter table_row( u32 row ) const
        {
            for( const auto& [ handle, buffer ] : fake.buffers )
            {
                if( buffer.name == "ne.particles.emitters" )
                {
                    shader::particle_emitter read{};
                    std::memcpy( &read, buffer.data.data() + row * sizeof( shader::particle_emitter ), sizeof( read ) );
                    return read;
                }
            }
            FAIL( "エミッターの表がありません" );
            return {};
        }
    };
}

TEST_CASE_FIXTURE( particles_fixture, "ne.particles: particle_frame が無ければ何もしない" )
{
    const auto pipeline = create_pipeline( particles_pipeline );
    REQUIRE( pipeline );
    render( *pipeline );
    CHECK_FALSE( fake.last_constants.contains( "ne.particles_begin.cs" ) );
    CHECK_FALSE( fake.last_constants.contains( "ne.particles.vs" ) );
    CHECK( fake.errors.empty() );
}

TEST_CASE_FIXTURE( particles_fixture, "ne.particles: 更新は 1 フレームに 1 回、描くのはビューごと(加算が先、アルファが後)" )
{
    const auto pipeline = create_pipeline( particles_pipeline );
    REQUIRE( pipeline );
    emitters = { emitter( 1, 1000, 100, particle_blend::alpha ), emitter( 2, 500, 0 ) };
    draw( *pipeline, 1 );
    CHECK( fake.last_constants.contains( "ne.particles_begin.cs" ) );
    CHECK( simulated() );
    CHECK( fake.last_constants.contains( "ne.particles_emit.cs" ) );
    CHECK( fake.last_constants.contains( "ne.particles_args.cs" ) );
    CHECK( fake.has( "dispatch 16 1 1" ) );   // simulate: 1000 個(64 ずつ)
    CHECK( fake.has( "dispatch 8 1 1" ) );    // simulate: 500 個
    CHECK( fake.has( "dispatch 2 1 1" ) );    // emit: 100 個
    CHECK( fake.count( "execute_indirect 1 0" ) == 2 );   // 加算(表の 0 番 = id 2)と、並べたアルファ(1 コマンド)
    CHECK( fake.last_constants.contains( "ne.particles_sort_keys.cs" ) );
    CHECK( system.statistics().emitters == 2 );
    CHECK( system.statistics().capacity == 1500 );
    CHECK( system.statistics().pool >= 1500 );
    CHECK( system.statistics().spawned == 100 );
    CHECK( system.statistics().resets == 2 );
    CHECK( fake.errors.empty() );

    CHECK( fake.last_constants.contains( "ne.particles_compose.cs" ) );   // レイヤーを scene_color に重ねる

    // 同じフレームの 2 つ目のビュー: 描くだけ
    draw( *pipeline, 1 );
    CHECK_FALSE( fake.last_constants.contains( "ne.particles_begin.cs" ) );
    CHECK_FALSE( simulated() );
    CHECK( fake.count( "execute_indirect 1 0" ) == 2 );

    // 次のフレーム: 区画はそのまま
    draw( *pipeline, 2 );
    CHECK( simulated() );
    CHECK( system.statistics().resets == 0 );
    CHECK( fake.errors.empty() );
}

TEST_CASE_FIXTURE( particles_fixture, "ne.particles: TAA の後でも描ける(履歴のテクスチャには描かず、レイヤーを重ねた新しい scene_color にする)" )
{
    const auto pipeline = create_pipeline( R"(
prepare        scene_upload ne.scene_upload
opaque         opaque       ne.gbuffer
lighting       lighting     ne.lighting
after_lighting taa          ne.taa
transparent    particles    ne.particles
output         output       ne.output
)" );
    REQUIRE( pipeline );
    emitters = { emitter( 1, 100, 10 ) };
    draw( *pipeline, 1 );
    CHECK( fake.has( "execute_indirect 1 0" ) );
    CHECK( fake.last_constants.contains( "ne.particles_compose.cs" ) );
    CHECK( fake.errors.empty() );
    draw( *pipeline, 2 );
    CHECK( fake.errors.empty() );
}

TEST_CASE_FIXTURE( particles_fixture, "ne.particles: 衝突を使うエミッターがあれば、更新は scene_depth と時計を読む" )
{
    const auto pipeline = create_pipeline( particles_pipeline );
    REQUIRE( pipeline );
    emitters = { emitter( 1, 100, 10 ) };
    draw( *pipeline, 1, 1.0f / 60.0f, 0, 2.5f );
    REQUIRE( simulated() );
    const std::vector<u32>& without = fake.last_constants[ "ne.particles_simulate.cs" ];
    REQUIRE( without.size() >= 6 );
    CHECK( std::bit_cast<float>( without[ 4 ] ) == doctest::Approx( 2.5f ) );
    CHECK( without[ 5 ] == shader::invalid_index );   // 衝突なし: 深度を読まない

    emitters[ 0 ].settings.collision = particle_collision::bounce;
    draw( *pipeline, 2 );
    const std::vector<u32>& with = fake.last_constants[ "ne.particles_simulate.cs" ];
    CHECK( with[ 5 ] != shader::invalid_index );
    CHECK( ( table_row( 0 ).flags & shader::particle_flag_collide ) != 0u );
    CHECK( ( table_row( 0 ).flags & shader::particle_flag_collision_kill ) == 0u );
    CHECK( fake.errors.empty() );

    emitters[ 0 ].settings.collision = particle_collision::kill;
    draw( *pipeline, 3 );
    CHECK( ( table_row( 0 ).flags & shader::particle_flag_collision_kill ) != 0u );
    CHECK( fake.errors.empty() );
}

TEST_CASE_FIXTURE( particles_fixture, "particle_system: ローカル空間は加速度をエミッターの空間へコピー、逆行列を送る" )
{
    const auto pipeline = create_pipeline( particles_pipeline );
    REQUIRE( pipeline );
    emitters = { emitter( 1, 100, 10 ) };
    emitters[ 0 ].world = glm::rotate( glm::scale( glm::mat4( 1.0f ), glm::vec3( 2.0f ) ), glm::half_pi<float>(), glm::vec3( 0.0f, 0.0f, 1.0f ) );
    emitters[ 0 ].settings.acceleration = glm::vec3( 0.0f, -10.0f, 0.0f );
    draw( *pipeline, 1 );
    const shader::particle_emitter world_row = table_row( 0 );
    CHECK( ( world_row.flags & shader::particle_flag_local ) == 0u );
    CHECK( world_row.acceleration.y == doctest::Approx( -10.0f ) );

    emitters[ 0 ].settings.space = particle_space::local;
    draw( *pipeline, 2 );
    const shader::particle_emitter local_row = table_row( 0 );
    CHECK( ( local_row.flags & shader::particle_flag_local ) != 0u );
    // ワールドの下向き −10 は、Z の周りに 90 度回して 2 倍した空間では −X 向きの 5
    CHECK( local_row.acceleration.x == doctest::Approx( -5.0f ).epsilon( 1e-4 ) );
    CHECK( local_row.acceleration.y == doctest::Approx( 0.0f ).epsilon( 1e-4 ) );
    const glm::vec4 moved = emitters[ 0 ].world * glm::vec4( 1.0f, 2.0f, 3.0f, 1.0f );
    for( int r = 0; r < 3; ++r )   // 逆行列で元の点へ戻る
    {
        const float* row = local_row.inverse_world.rows[ r ];
        CHECK( row[ 0 ] * moved.x + row[ 1 ] * moved.y + row[ 2 ] * moved.z + row[ 3 ] == doctest::Approx( float( r + 1 ) ) );
    }
    CHECK( fake.errors.empty() );
}

TEST_CASE_FIXTURE( particles_fixture, "ne.particles: アルファは 1 つの列にまとめて奥から並べ、1 コマンドで描く。加算だけなら並べない" )
{
    const auto pipeline = create_pipeline( particles_pipeline );
    REQUIRE( pipeline );
    emitters = { emitter( 1, 100, 10 ) };
    draw( *pipeline, 1 );
    CHECK_FALSE( fake.last_constants.contains( "ne.particles_sort_init.cs" ) );

    // 加算 1 つ・アルファ 2 つ(区間 1000 + 2000 = 3000 → 列の長さ 4096)
    emitters = { emitter( 1, 100, 10 ), emitter( 2, 1000, 10, particle_blend::alpha ), emitter( 3, 2000, 10, particle_blend::alpha ) };
    draw( *pipeline, 2 );
    CHECK( table_row( 1 ).sort_offset == 0 );
    CHECK( table_row( 2 ).sort_offset == 1000 );
    const std::vector<u32>& sort = fake.last_constants[ "ne.particles_sort_local_merge.cs" ];
    REQUIRE( sort.size() >= 7 );
    CHECK( sort[ 1 ] == 1 );      // アルファの最初の行
    CHECK( sort[ 2 ] == 3 );      // 行の数
    CHECK( sort[ 3 ] == 4096 );   // 列の長さ
    CHECK( sort[ 4 ] == 3000 );   // 区間の合計
    CHECK( sort[ 5 ] == 4096 );   // 最後の k
    CHECK( fake.has( "dispatch 64 1 1" ) );   // init: 4096 / 64
    CHECK( fake.has( "dispatch 47 1 1" ) );   // keys: 3000 / 64
    CHECK( fake.count( "dispatch 2 1 1" ) >= 3 );   // local・merge(k 4096、j 2048)・local_merge
    CHECK( fake.count( "execute_indirect 1 0" ) == 2 );   // 加算 1 つ + 並べたアルファ 1 つ
    const std::vector<u32>& alpha = fake.last_constants[ "ne.particles.alpha" ];
    REQUIRE( alpha.size() >= 6 );
    CHECK( alpha[ 5 ] != shader::invalid_index );   // 並べた列
    CHECK( fake.errors.empty() );
}

TEST_CASE_FIXTURE( particles_fixture, "ne.particles: アルファのエミッターが多すぎれば並べず、エミッターごとのコマンドで描く" )
{
    const auto pipeline = create_pipeline( particles_pipeline );
    REQUIRE( pipeline );
    for( u64 id = 1; id <= shader::particle_sort_max_rows + 1; ++id )
    {
        emitters.push_back( emitter( id, 1, 0, particle_blend::alpha ) );
    }
    draw( *pipeline, 1 );
    CHECK_FALSE( fake.last_constants.contains( "ne.particles_sort_init.cs" ) );
    CHECK( fake.has( std::format( "execute_indirect {} 0", shader::particle_sort_max_rows + 1 ) ) );
    CHECK( fake.errors.empty() );
}

TEST_CASE_FIXTURE( particles_fixture, "particle_system: 設定を整えて送る(カーブは time を 0〜1 に収めて並べ、min > max は max = min)" )
{
    const auto pipeline = create_pipeline( particles_pipeline );
    REQUIRE( pipeline );
    emitters = { emitter( 1, 100, 10 ) };
    particle_settings& s = emitters[ 0 ].settings;
    s.size = { .count = 3, .times = { 0.8f, 1.5f, -0.2f, 0.0f }, .values = { 2.0f, 3.0f, 1.0f, 0.0f } };
    s.color.count = 0;
    s.speed_min = 3.0f;
    s.speed_max = 1.0f;
    s.flipbook_columns = 0;
    draw( *pipeline, 1 );
    const shader::particle_emitter row = table_row( 0 );
    CHECK( row.size_keys == 3 );
    CHECK( row.size_times.x == 0.0f );
    CHECK( row.size_times.y == doctest::Approx( 0.8f ) );
    CHECK( row.size_times.z == 1.0f );
    CHECK( row.size_values.x == 1.0f );
    CHECK( row.size_values.y == 2.0f );
    CHECK( row.size_values.z == 3.0f );
    CHECK( row.color_keys == 1 );
    CHECK( row.speed_max == doctest::Approx( 3.0f ) );
    CHECK( row.flipbook_columns == 1 );
    CHECK( fake.errors.empty() );
}

TEST_CASE_FIXTURE( particles_fixture, "ne.particles: 止めている間(経過時間 0)は、エミッターが替わったときだけ動かす" )
{
    const auto pipeline = create_pipeline( particles_pipeline );
    REQUIRE( pipeline );
    emitters = { emitter( 1, 100, 10 ), emitter( 2, 100, 10, particle_blend::alpha ) };
    draw( *pipeline, 1 );
    REQUIRE( simulated() );

    emitters = { emitter( 1, 100, 0 ), emitter( 2, 100, 0, particle_blend::alpha ) };
    draw( *pipeline, 2, 0.0f );
    CHECK_FALSE( simulated() );
    CHECK( fake.count( "execute_indirect 1 0" ) == 2 );   // 前の状態を描く(アルファは並べ直す)

    // 消えたエミッター: 描くコマンドを作り直す(パーティクルは動かさない)
    emitters = { emitter( 2, 100, 0, particle_blend::alpha ) };
    draw( *pipeline, 3, 0.0f );
    CHECK( simulated() );
    CHECK( fake.has( "execute_indirect 1 0" ) );
    CHECK_FALSE( fake.has( "execute_indirect 1 20" ) );
    CHECK( system.statistics().emitters == 1 );

    // 全部消えた: 描かない
    emitters.clear();
    draw( *pipeline, 4, 0.0f );
    CHECK_FALSE( fake.last_constants.contains( "ne.particles.vs" ) );
    CHECK( fake.errors.empty() );
}

TEST_CASE_FIXTURE( particles_fixture, "particle_system: 区画は大きさが変わると作り直し、プールが足りなければ大きくする。generation で全部消す" )
{
    const auto pipeline = create_pipeline( particles_pipeline );
    REQUIRE( pipeline );
    emitters = { emitter( 1, 1000, 0 ) };
    draw( *pipeline, 1 );
    CHECK( system.statistics().pool == 1024 );
    CHECK( system.statistics().resets == 1 );

    draw( *pipeline, 2 );
    CHECK( system.statistics().resets == 0 );

    // もう 1 つ: プールを大きくして全部借り直す
    emitters.push_back( emitter( 2, 1000, 0 ) );
    draw( *pipeline, 3 );
    CHECK( system.statistics().pool >= 2000 );
    CHECK( system.statistics().resets == 2 );

    // 大きさが変わった物だけ作り直す
    emitters[ 1 ].settings.capacity = 500;
    draw( *pipeline, 4 );
    CHECK( system.statistics().resets == 1 );
    CHECK( system.statistics().capacity == 1500 );

    // シーンが替わった
    draw( *pipeline, 5, 1.0f / 60.0f, 1 );
    CHECK( system.statistics().resets == 2 );
    CHECK( fake.errors.empty() );
}

TEST_CASE_FIXTURE( particles_fixture, "particle_system: カウンタの行はエミッターごとで、並びが変わっても空きを保つ。行を増やすときは前の中身をコピーする" )
{
    const auto pipeline = create_pipeline( particles_pipeline );
    REQUIRE( pipeline );
    for( u64 id = 1; id <= 16; ++id )
    {
        emitters.push_back( emitter( id, 10, 1 ) );
    }
    draw( *pipeline, 1 );
    CHECK( system.statistics().resets == 16 );

    // 先頭が消えて並びがずれても、残りは作り直さない
    emitters.erase( emitters.begin() );
    draw( *pipeline, 2 );
    CHECK( system.statistics().resets == 0 );
    CHECK( system.statistics().emitters == 15 );

    // 17 個目(返された行を使う)・18 個目: 行を 16 から増やし、前の 16 行をコピーする
    emitters.push_back( emitter( 100, 10, 1 ) );
    emitters.push_back( emitter( 101, 10, 1 ) );
    draw( *pipeline, 3 );
    CHECK( system.statistics().resets == 2 );
    const bool copied = std::ranges::any_of( fake.log, []( const std::string& line ) {
        return line.starts_with( "copy " ) && line.ends_with( " " + std::to_string( 16 * sizeof( shader::particle_counters ) ) );
    } );
    CHECK( copied );
    CHECK( fake.errors.empty() );

    draw( *pipeline, 4 );
    CHECK( system.statistics().resets == 0 );
    CHECK( fake.errors.empty() );
}

TEST_CASE( "particle_module: 出す数は毎秒の数 × 経過時間(端数は持ち越す)。burst は時計が進み始めて 1 回。止まっていれば 0" )
{
    scene::particle_emitter e;
    e.rate = 10.0f;
    e.burst = 5;
    app::particle_emitter_state state;
    CHECK( app::particles_to_spawn( e, state, 0.0f ) == 0 );   // 止まっている間は burst も出さない
    CHECK_FALSE( state.started );
    CHECK( app::particles_to_spawn( e, state, 0.05f ) == 5 );   // burst + 0.5
    CHECK( app::particles_to_spawn( e, state, 0.05f ) == 1 );   // 0.5 + 0.5
    CHECK( app::particles_to_spawn( e, state, 0.05f ) == 0 );
    CHECK( app::particles_to_spawn( e, state, 0.25f ) == 3 );   // 0.5 + 2.5

    e.max_particles = 4;
    e.rate = 1000.0f;
    CHECK( app::particles_to_spawn( e, state, 1.0f ) == 4 );   // 上限まで
}

TEST_CASE( "particle_module: 描画の設定はキーを time の順に並べて 4 つまで使い、色(α 以外)に明るさを掛ける" )
{
    scene::particle_emitter e;
    e.color_over_life = { { 1.0f, glm::vec4( 0.0f ) }, { 0.0f, glm::vec4( 1.0f, 0.5f, 0.25f, 0.5f ) } };
    e.size_over_life = { { 0.9f, 5.0f }, { 0.1f, 1.0f }, { 0.5f, 3.0f }, { 0.3f, 2.0f }, { 0.7f, 4.0f } };
    e.intensity = 4.0f;
    e.shape = scene::particle_shape::box;
    e.blend = scene::particle_blend::alpha;
    e.flipbook_mode = scene::particle_flipbook_mode::fps;
    e.noise_strength = 3.0f;
    e.collision = scene::particle_collision::kill;
    e.collision_thickness = 0.25f;
    e.simulation_space = scene::particle_space::local;
    e.lit = true;
    e.emission = 0.5f;
    const particle_settings s = app::particle_settings_from( e );
    CHECK( s.lit );
    CHECK( s.emission == doctest::Approx( 0.5f ) );
    CHECK( s.noise_strength == doctest::Approx( 3.0f ) );
    CHECK( s.collision == particle_collision::kill );
    CHECK( s.collision_thickness == doctest::Approx( 0.25f ) );
    CHECK( s.space == particle_space::local );
    REQUIRE( s.color.count == 2 );
    CHECK( s.color.times[ 0 ] == 0.0f );
    CHECK( s.color.values[ 0 ].r == doctest::Approx( 4.0f ) );
    CHECK( s.color.values[ 0 ].g == doctest::Approx( 2.0f ) );
    CHECK( s.color.values[ 0 ].a == doctest::Approx( 0.5f ) );
    REQUIRE( s.size.count == 4 );   // 5 つのうち time の順に先頭から 4 つ
    CHECK( s.size.values == std::array<float, 4>{ 1.0f, 2.0f, 3.0f, 4.0f } );
    CHECK( s.size.times[ 3 ] == doctest::Approx( 0.7f ) );
    CHECK( s.shape == particle_shape::box );
    CHECK( s.blend == particle_blend::alpha );
    CHECK( s.flipbook_mode == particle_flipbook_mode::fps );
    CHECK( s.capacity == e.max_particles );

    e.color_over_life.clear();   // キーが無ければ明るさの白 1 つ
    const particle_settings empty = app::particle_settings_from( e );
    CHECK( empty.color.count == 1 );
    CHECK( empty.color.values[ 0 ].r == doctest::Approx( 4.0f ) );
}

TEST_CASE( "scene::particle_emitter: シーンのファイルに保存して読める" )
{
    scene::component_registry components;
    scene::register_components( components );
    app::register_particle_components( components );
    entt::registry registry;
    const entt::entity e = registry.create();
    registry.emplace<scene::transform>( e );
    scene::particle_emitter value;
    value.rate = 123.0f;
    value.shape = scene::particle_shape::sphere;
    value.blend = scene::particle_blend::alpha;
    value.color_over_life = { { 0.25f, glm::vec4( 0.1f, 0.2f, 0.3f, 0.4f ) } };
    value.size_over_life = { { 0.0f, 1.0f }, { 0.5f, 2.0f }, { 1.0f, 0.5f } };
    value.flipbook_columns = 4;
    value.flipbook_mode = scene::particle_flipbook_mode::fps;
    value.spin_max = 3.0f;
    value.noise_frequency = 2.0f;
    value.collision = scene::particle_collision::bounce;
    value.bounce = 0.7f;
    value.simulation_space = scene::particle_space::local;
    value.lit = true;
    value.scattering = -0.4f;
    registry.emplace<scene::particle_emitter>( e, value );
    const std::string text = scene::save_scene( registry, components );
    CHECK( text.find( "\"sphere\"" ) != std::string::npos );

    entt::registry loaded;
    const auto read = scene::load_scene( text, loaded, components );
    REQUIRE( read );
    CHECK( read->warnings.empty() );
    const scene::particle_emitter& back = loaded.get<scene::particle_emitter>( read->entities[ 0 ] );
    CHECK( back.rate == doctest::Approx( 123.0f ) );
    CHECK( back.shape == scene::particle_shape::sphere );
    CHECK( back.blend == scene::particle_blend::alpha );
    REQUIRE( back.color_over_life.size() == 1 );
    CHECK( back.color_over_life[ 0 ].time == doctest::Approx( 0.25f ) );
    CHECK( back.color_over_life[ 0 ].color.w == doctest::Approx( 0.4f ) );
    REQUIRE( back.size_over_life.size() == 3 );
    CHECK( back.size_over_life[ 1 ].size == doctest::Approx( 2.0f ) );
    CHECK( back.flipbook_columns == 4 );
    CHECK( back.flipbook_mode == scene::particle_flipbook_mode::fps );
    CHECK( back.spin_max == doctest::Approx( 3.0f ) );
    CHECK( back.noise_frequency == doctest::Approx( 2.0f ) );
    CHECK( back.collision == scene::particle_collision::bounce );
    CHECK( back.bounce == doctest::Approx( 0.7f ) );
    CHECK( back.simulation_space == scene::particle_space::local );
    CHECK( back.lit );
    CHECK( back.scattering == doctest::Approx( -0.4f ) );
}

TEST_CASE( "particles: 出す形の点と向き(C++ とシェーダーで同じ式)" )
{
    namespace p = shader::particles;
    for( u32 i = 0; i < 500; ++i )
    {
        const shader::float4 random( p::random01( i * 4 ), p::random01( i * 4 + 1 ), p::random01( i * 4 + 2 ), p::random01( i * 4 + 3 ) );
        CHECK( random.x >= 0.0f );
        CHECK( random.x < 1.0f );

        const p::spawn_point point = p::spawn( shader::particle_shape_point, 0.5f, 0.3f, shader::float3( 1.0f ), random );
        CHECK( glm::length( point.direction ) == doctest::Approx( 1.0f ).epsilon( 1e-4 ) );
        CHECK( glm::length( point.position ) == 0.0f );

        const p::spawn_point sphere = p::spawn( shader::particle_shape_sphere, 0.5f, 0.3f, shader::float3( 1.0f ), random );
        CHECK( glm::length( sphere.position ) <= 0.5f + 1e-5f );

        const p::spawn_point cone = p::spawn( shader::particle_shape_cone, 0.5f, 0.3f, shader::float3( 1.0f ), random );
        CHECK( cone.direction.y >= std::cos( 0.3f ) - 1e-5f );   // 半角 0.3 の中
        CHECK( cone.position.y == 0.0f );
        CHECK( glm::length( cone.position ) <= 0.5f + 1e-5f );

        const p::spawn_point box = p::spawn( shader::particle_shape_box, 0.5f, 0.3f, shader::float3( 2.0f, 4.0f, 6.0f ), random );
        CHECK( std::abs( box.position.x ) <= 1.0f );
        CHECK( std::abs( box.position.y ) <= 2.0f );
        CHECK( std::abs( box.position.z ) <= 3.0f );
        CHECK( box.direction == shader::float3( 0.0f, 1.0f, 0.0f ) );
    }
}

TEST_CASE( "particles: 1 ステップは加速度を足し、空気抵抗で弱めて進める" )
{
    namespace p = shader::particles;
    shader::particle start{};
    start.velocity = shader::float3( 1.0f, 0.0f, 0.0f );
    start.lifetime = 2.0f;
    const shader::particle moved = p::step( start, shader::float3( 0.0f, -10.0f, 0.0f ), 0.0f, 0.5f );
    CHECK( moved.velocity.y == doctest::Approx( -5.0f ) );
    CHECK( moved.position.x == doctest::Approx( 0.5f ) );
    CHECK( moved.position.y == doctest::Approx( -2.5f ) );
    CHECK( moved.age == doctest::Approx( 0.5f ) );
    CHECK( p::life( moved ) == doctest::Approx( 0.25f ) );

    const shader::particle slowed = p::step( start, shader::float3( 0.0f ), std::log( 2.0f ), 1.0f );   // 1 秒で半分
    CHECK( slowed.velocity.x == doctest::Approx( 0.5f ) );
}

TEST_CASE( "particles: 寿命のカーブはキーの間を線形に補間し、範囲の外は端のキー" )
{
    namespace p = shader::particles;
    const shader::float4 times( 0.0f, 0.5f, 0.75f, 1.0f );
    const shader::float4 values( 1.0f, 3.0f, 5.0f, 7.0f );
    CHECK( p::curve( times, values, 1, 0.8f ) == doctest::Approx( 1.0f ) );   // キー 1 つ: いつも同じ
    CHECK( p::curve( times, values, 2, 0.25f ) == doctest::Approx( 2.0f ) );
    CHECK( p::curve( times, values, 2, 0.9f ) == doctest::Approx( 3.0f ) );   // 最後のキーより後
    CHECK( p::curve( times, values, 4, 0.625f ) == doctest::Approx( 4.0f ) );
    CHECK( p::curve( times, values, 4, 1.0f ) == doctest::Approx( 7.0f ) );
    CHECK( p::curve( shader::float4( 0.2f, 0.6f, 1.0f, 1.0f ), values, 3, 0.1f ) == doctest::Approx( 1.0f ) );   // 最初のキーより前
    CHECK( p::curve( shader::float4( 0.5f, 0.5f, 1.0f, 1.0f ), values, 3, 0.5f ) == doctest::Approx( 1.0f ) );   // 同じ位置のキー

    shader::particle_emitter e{};
    e.color_keys = 2;
    e.color_times = shader::float4( 0.0f, 1.0f, 1.0f, 1.0f );
    e.color_values[ 0 ] = shader::float4( 1.0f, 0.0f, 0.0f, 1.0f );
    e.color_values[ 1 ] = shader::float4( 0.0f, 1.0f, 0.0f, 0.0f );
    const shader::float4 middle = p::color_curve( e, 0.5f );
    CHECK( middle.r == doctest::Approx( 0.5f ) );
    CHECK( middle.g == doctest::Approx( 0.5f ) );
    CHECK( middle.a == doctest::Approx( 0.5f ) );
}

TEST_CASE( "particles: フリップブックのコマ(寿命で 1 回・毎秒で繰り返す)と UV" )
{
    namespace p = shader::particles;
    CHECK( p::flipbook_frame( 4, 2, false, 0.0f, 0.0f, 0.0f, 0 ) == 0 );
    CHECK( p::flipbook_frame( 4, 2, false, 0.0f, 0.5f, 0.0f, 0 ) == 4 );
    CHECK( p::flipbook_frame( 4, 2, false, 0.0f, 1.0f, 0.0f, 0 ) == 7 );   // 最後のコマで止まる
    CHECK( p::flipbook_frame( 4, 2, true, 10.0f, 0.0f, 0.35f, 0 ) == 3 );
    CHECK( p::flipbook_frame( 4, 2, true, 10.0f, 0.0f, 0.95f, 0 ) == 1 );  // 9 % 8
    CHECK( p::flipbook_frame( 4, 2, true, 10.0f, 0.0f, 0.0f, 5 ) == 5 );   // 始めのコマ
    CHECK( p::flipbook_frame( 1, 1, true, 10.0f, 0.3f, 5.0f, 0 ) == 0 );   // コマなし

    const shader::float2 first = p::flipbook_uv( 0, 4, 2, shader::float2( 0.0f, 0.0f ) );
    CHECK( first == shader::float2( 0.0f, 0.0f ) );
    const shader::float2 sixth = p::flipbook_uv( 5, 4, 2, shader::float2( 1.0f, 1.0f ) );   // 2 段目の 2 つ目の右下
    CHECK( sixth.x == doctest::Approx( 0.5f ) );
    CHECK( sixth.y == doctest::Approx( 1.0f ) );
    CHECK( p::flipbook_uv( 0, 1, 1, shader::float2( 0.25f, 0.75f ) ) == shader::float2( 0.25f, 0.75f ) );
}

TEST_CASE( "particles: 1 ステップは板を回す" )
{
    shader::particle start{};
    start.lifetime = 1.0f;
    start.rotation = 1.0f;
    start.spin = 2.0f;
    CHECK( shader::particles::step( start, shader::float3( 0.0f ), 0.0f, 0.25f ).rotation == doctest::Approx( 1.5f ) );
}

TEST_CASE( "particles: 勾配ノイズの勾配は数値微分と合い、カールノイズは発散が 0" )
{
    namespace p = shader::particles;
    const float h = 1e-3f;
    const std::array<shader::float3, 4> points = { shader::float3( 0.3f, 1.7f, -2.2f ), shader::float3( 5.5f, -0.25f, 3.9f ),
                                                   shader::float3( -7.1f, 2.05f, 0.6f ), shader::float3( 10.4f, 10.4f, -10.4f ) };
    const std::array<shader::float3, 3> axes = { shader::float3( 1.0f, 0.0f, 0.0f ), shader::float3( 0.0f, 1.0f, 0.0f ),
                                                 shader::float3( 0.0f, 0.0f, 1.0f ) };
    for( const shader::float3& at : points )
    {
        const shader::float4 n = p::gradient_noise( at, 7u );
        for( int axis = 0; axis < 3; ++axis )
        {
            const float numeric = ( p::gradient_noise( at + axes[ axis ] * h, 7u ).x - p::gradient_noise( at - axes[ axis ] * h, 7u ).x ) / ( 2.0f * h );
            CHECK( n[ axis + 1 ] == doctest::Approx( numeric ).epsilon( 0.01 ).scale( 1.0 ) );
        }
        float divergence = 0.0f;
        for( int axis = 0; axis < 3; ++axis )
        {
            divergence += ( p::curl_noise( at + axes[ axis ] * h )[ axis ] - p::curl_noise( at - axes[ axis ] * h )[ axis ] ) / ( 2.0f * h );
        }
        CHECK( std::abs( divergence ) < 0.02f );
        const shader::float3 curl = p::curl_noise( at );
        CHECK( glm::length( curl ) > 0.0f );
        CHECK( curl == p::curl_noise( at ) );   // 決まった値
    }
    CHECK( p::gradient_noise( shader::float3( 2.0f, 3.0f, 4.0f ), 1u ).x == doctest::Approx( 0.0f ) );   // 格子点では 0
    CHECK( p::noise_acceleration( shader::float3( 0.3f ), 0.0f, 1.0f, 1.0f, 5.0f ) == shader::float3( 0.0f ) );
}

TEST_CASE( "particles: 面に当たると、面の上へ戻し、向かう速さを跳ね返し、沿う速さを摩擦で減らす" )
{
    namespace p = shader::particles;
    const shader::float3 up( 0.0f, 1.0f, 0.0f );
    const p::collision_result hit = p::collide( shader::float3( 2.0f, -4.0f, 0.0f ), shader::float3( 1.0f, 0.0f, 1.0f ), up, 0.5f, 0.25f );
    CHECK( hit.position.y > 0.0f );
    CHECK( hit.position.x == doctest::Approx( 1.0f ) );
    CHECK( hit.velocity.x == doctest::Approx( 1.5f ) );
    CHECK( hit.velocity.y == doctest::Approx( 2.0f ) );

    const p::collision_result leaving = p::collide( shader::float3( 1.0f, 3.0f, 0.0f ), shader::float3( 0.0f ), up, 0.5f, 0.25f );
    CHECK( leaving.velocity == shader::float3( 1.0f, 3.0f, 0.0f ) );   // 離れていく速さは変えない

    const p::collision_result stopped = p::collide( shader::float3( 1.0f, -1.0f, 0.0f ), shader::float3( 0.0f ), up, 0.0f, 1.0f );
    CHECK( glm::length( stopped.velocity ) == doctest::Approx( 0.0f ) );
}

TEST_CASE( "particles: 位相関数(Henyey-Greenstein)は球の上で積分すると 1、g = 0 なら向きによらない" )
{
    for( const float g : { 0.0f, 0.5f, -0.7f, 0.9f } )
    {
        // ∫ p dω = 2π ∫ p(cos) d(cos)
        constexpr int steps = 20000;
        double sum = 0.0;
        for( int i = 0; i < steps; ++i )
        {
            const float c = -1.0f + ( float( i ) + 0.5f ) * ( 2.0f / steps );
            sum += shader::particles::henyey_greenstein( c, g );
        }
        CHECK( sum * ( 2.0 / steps ) * 2.0 * 3.14159265358979 == doctest::Approx( 1.0 ).epsilon( 0.01 ) );
    }
    CHECK( shader::particles::henyey_greenstein( 1.0f, 0.0f ) == doctest::Approx( shader::particles::henyey_greenstein( -1.0f, 0.0f ) ) );
    CHECK( shader::particles::henyey_greenstein( 1.0f, 0.5f ) > shader::particles::henyey_greenstein( -1.0f, 0.5f ) );   // 前へ多く散らばる
}

TEST_CASE_FIXTURE( particles_fixture, "ne.particles: 光を受けるエミッターがあるときだけ光の定数を置き、影があれば読む" )
{
    const auto pipeline = create_pipeline( R"(
prepare      scene_upload ne.scene_upload
opaque       opaque       ne.gbuffer
after_opaque shadows      ne.directional_shadows
lighting     lighting     ne.lighting
transparent  particles    ne.particles
output       output       ne.output
)" );
    REQUIRE( pipeline );
    emitters = { emitter( 1, 100, 10 ) };
    draw( *pipeline, 1 );
    {
        // 前のパスの定数バッファは残るので、置いたのが光の定数でないことを確認する
        const auto unlit = fake.last_constant_buffers.find( "ne.particles.additive" );
        CHECK( ( unlit == fake.last_constant_buffers.end() || unlit->second.size() != sizeof( shader::particle_light ) ) );
    }
    CHECK( fake.errors.empty() );

    emitters[ 0 ].settings.lit = true;
    emitters[ 0 ].settings.scattering = 2.0f;   // −0.9〜0.9 に収める
    draw( *pipeline, 2 );
    const auto found = fake.last_constant_buffers.find( "ne.particles.additive" );
    REQUIRE( found != fake.last_constant_buffers.end() );
    REQUIRE( found->second.size() == sizeof( shader::particle_light ) );
    shader::particle_light light;
    std::memcpy( &light, found->second.data(), sizeof( light ) );
    CHECK( light.shadow_map != shader::invalid_index );
    CHECK( light.shadow_cascades != shader::invalid_index );
    CHECK( light.light_probes == shader::invalid_index );   // ライトプローブが無い: 環境光だけ
    CHECK( glm::length( light.light_direction ) == doctest::Approx( 1.0f ) );
    CHECK( ( table_row( 0 ).flags & shader::particle_flag_lit ) != 0u );
    CHECK( table_row( 0 ).scattering == doctest::Approx( 0.9f ) );
    CHECK( fake.errors.empty() );
}

TEST_CASE( "particles: バイトニックソートの段(シェーダーと同じ式)で、キーが降順に並び、中身が付いて行く" )
{
    namespace p = shader::particles;
    constexpr u32 length = 8192;
    std::vector<shader::particle_sort_entry> entries( length );
    u32 state = 12345u;
    for( u32 i = 0; i < length; ++i )
    {
        state = p::hash( state );
        entries[ i ] = { .key = i % 5 == 0 ? 0u : ( state >> 8 ) + 1u, .payload = p::sort_payload( i % 1024, i ) };   // 0 は空き
    }
    const auto run = [ & ]( u32 k, u32 j ) {
        for( u32 t = 0; t < length / 2; ++t )
        {
            const u32 first = p::bitonic_first( t, j );
            if( p::bitonic_swap( entries[ first ].key, entries[ first + j ].key, first, k ) )
            {
                std::swap( entries[ first ], entries[ first + j ] );
            }
        }
    };
    // local(k ≤ particle_sort_block)、続いて k ごとに merge(j ≥ particle_sort_block)と local_merge(残り)
    for( u32 k = 2; k <= length; k *= 2 )
    {
        for( u32 j = k / 2; j > 0; j /= 2 )
        {
            run( k, j );
        }
    }
    for( u32 i = 1; i < length; ++i )
    {
        REQUIRE( entries[ i - 1 ].key >= entries[ i ].key );
    }
    CHECK( entries.back().key == 0u );   // 空きは末尾
    for( const shader::particle_sort_entry& entry : entries )
    {
        const u32 index = p::sort_index( entry.payload );
        CHECK_MESSAGE( p::sort_row( entry.payload ) == index % 1024, index );
    }
    CHECK( p::sort_index( p::sort_payload( 1023, shader::particle_sort_max_pool - 1 ) ) == shader::particle_sort_max_pool - 1 );
    CHECK( p::sort_row( p::sort_payload( 1023, shader::particle_sort_max_pool - 1 ) ) == 1023 );
}

static_assert( sizeof( shader::particle ) == 48, "パーティクルは 48 バイト(HLSL の構造化バッファと同じ)" );
static_assert( sizeof( shader::particle_emitter ) == 368, "エミッターの表の行は 368 バイト" );
