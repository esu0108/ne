// シーンの加速構造(render::scene_raytracing と ne.scene_raytracing): 静的なインスタンスだけの TLAS、メッシュごとの BLAS、
// 変わったときだけ作り直すこと、1 フレームの上限、パスが動かなかったフレーム、DXR に対応していないとき

#include "renderer_fixture.h"
#include "support/wait.h"

#include "ne/render/scene_raytracing.h"

#include "interop/raytrace_debug.h"

#include <cstring>
#include <optional>

using namespace ne;
using namespace ne::render;
using namespace ne::render::testing;

namespace
{
    struct raytracing_fixture : renderer_fixture
    {
        rg_resource_pool pool{ *device };
        render_graph graph{ *device, pool };
        scene_raytracing raytracing{ *device };
        rg_acceleration_structure tlas;
        bool complete = false;

        raytracing_fixture()
        {
            fake.caps.raytracing_tier = 0x11;
            fake.caps.shader_model = 0x65;
        }
        ~raytracing_fixture() { graph.reset(); }

        std::vector<entt::entity> entities()
        {
            const auto view = scene.registry().view<scene::mesh_renderer>();
            return { view.begin(), view.end() };
        }

        void set_static( entt::entity e, bool value )
        {
            scene.registry().patch<scene::mesh_renderer>( e, [ & ]( scene::mesh_renderer& m ) { m.static_object = value; } );
        }

        // 差分を当てて加速構造のパスと、TLAS を読むパスを記録する(execute = false なら記録せずに捨てる)。
        // skins があれば差分に足す(変形するインスタンス)
        void frame( bool execute = true, const scene::scene_delta* skins = nullptr )
        {
            scene::scene_delta delta = scene.extract_changes();
            if( skins )
            {
                delta.skins = skins->skins;
                delta.skin_matrices = skins->skin_matrices;
            }
            gpu.apply( delta );
            graph.reset();
            fake.log.clear();
            const rg_scene_tlas added = raytracing.add_passes( graph, gpu );
            tlas = added.tlas;
            complete = added.complete;
            if( tlas )
            {
                struct no_data
                {
                };
                const rg_acceleration_structure read = tlas;
                graph.add_pass<no_data>(
                    "trace", queue_type::graphics,
                    [ & ]( rg_builder& builder, no_data& ) {
                        builder.read( read );
                        builder.side_effect();
                    },
                    []( const no_data&, rg_context& ) {} );
            }
            if( !execute )
            {
                graph.reset();
                return;
            }
            rhi::command_context& commands = device->begin_frame();
            const result<void> compiled = graph.compile();
            REQUIRE_MESSAGE( compiled, ( compiled ? std::string() : compiled.error().message ) );
            graph.execute( commands );
            device->end_frame();
            CHECK_MESSAGE( fake.errors.empty(), fake.errors.front() );
        }

        std::string tlas_build( u32 count ) const { return std::format( "build_tlas ne.scene_raytracing.tlas {}", count ); }

        // 最後に送った TLAS のインスタンス(偽の rhi のバッファの中身)
        std::vector<rhi::raytracing_instance> tlas_instances() const
        {
            for( const auto& [ index, record ] : fake.buffers )
            {
                if( record.name == "ne.scene_raytracing.instances" )
                {
                    const u32 count = raytracing.statistics().instances;
                    std::vector<rhi::raytracing_instance> out( count );
                    std::memcpy( out.data(), record.data.data(), count * sizeof( rhi::raytracing_instance ) );
                    return out;
                }
            }
            return {};
        }
    };
}

TEST_CASE_FIXTURE( raytracing_fixture, "シーンの加速構造: dynamic_objects でなければ静的なインスタンスだけを入れ、静的な物が変わったときだけ作り直す" )
{
    raytracing.settings().dynamic_objects = false;
    frame();
    CHECK_FALSE( tlas );   // 静的な物が無い
    CHECK( fake.count( "build" ) == 0 );

    const std::vector<entt::entity> all = entities();
    for( int i = 0; i < 3; ++i )
    {
        set_static( all[ i ], true );
    }
    frame();
    INFO( fake.dump() );
    REQUIRE( tlas );
    CHECK( complete );
    CHECK( fake.count( "build_blas ne.scene_raytracing.blas 2" ) == 1 );   // メッシュ 1 つ、サブメッシュ 2 つ
    CHECK( fake.has( tlas_build( 3 ) ) );
    CHECK( fake.count( "uav AS" ) == 2 );   // BLAS の後(パスの中)と、TLAS を作った後に読む前
    CHECK( graph.statistics().transient_buffers == 0 );   // 入力と作業用は自前のバッファ(エイリアシングで重ねない)
    CHECK( raytracing.statistics().instances == 3 );
    CHECK( raytracing.statistics().meshes == 1 );
    CHECK( raytracing.statistics().memory > 0 );

    SUBCASE( "変わらなければ作らず、前の TLAS を返す" )
    {
        frame();
        CHECK( tlas );
        CHECK( fake.count( "build" ) == 0 );
        CHECK_FALSE( raytracing.statistics().tlas_build );
    }
    SUBCASE( "動く物が動いても作り直さない。静的な物が動けば TLAS だけ" )
    {
        scene.registry().patch<scene::transform>( all[ 5 ], []( scene::transform& t ) { t.position.y += 1.0f; } );
        frame();
        CHECK( fake.count( "build" ) == 0 );
        scene.registry().patch<scene::transform>( all[ 1 ], []( scene::transform& t ) { t.position.y += 1.0f; } );
        frame();
        CHECK( fake.count( "build_blas" ) == 0 );
        CHECK( fake.has( tlas_build( 3 ) ) );
    }
    SUBCASE( "静的でなくなった物は外し、消したら番号を付け直す" )
    {
        set_static( all[ 2 ], false );
        frame();
        CHECK( fake.has( tlas_build( 2 ) ) );
        scene.registry().destroy( all[ 9 ] );   // 動く物でも、末尾が空いた番号へ動く
        frame();
        CHECK( fake.has( tlas_build( 2 ) ) );
    }
    SUBCASE( "静的な物が無くなれば TLAS も無い" )
    {
        for( int i = 0; i < 3; ++i )
        {
            set_static( all[ i ], false );
        }
        frame();
        CHECK_FALSE( tlas );
        CHECK( fake.count( "build" ) == 0 );
    }
    SUBCASE( "apply() を読まなかったフレームの後は、読み直す" )
    {
        scene.registry().patch<scene::transform>( all[ 0 ], []( scene::transform& t ) { t.position.x += 1.0f; } );
        gpu.apply( scene.extract_changes() );   // このフレームの変化を読まない
        frame();
        CHECK( fake.has( tlas_build( 3 ) ) );
    }
}

TEST_CASE_FIXTURE( raytracing_fixture, "シーンの加速構造: 動く物もマスクを分けて入れ、動く物があるあいだは TLAS を毎フレーム作り直す" )
{
    const std::vector<entt::entity> all = entities();
    REQUIRE( all.size() == 10 );
    set_static( all[ 0 ], true );
    frame();
    INFO( fake.dump() );
    REQUIRE( tlas );
    CHECK( fake.has( tlas_build( 10 ) ) );   // 静的な物 1 つと動く物 9 つ
    CHECK( raytracing.statistics().instances == 10 );
    CHECK( raytracing.statistics().dynamic_instances == 9 );
    const std::vector<rhi::raytracing_instance> sent = tlas_instances();
    REQUIRE( sent.size() == 10 );
    for( const rhi::raytracing_instance& i : sent )
    {
        const u32 mask = i.id_and_mask >> 24;
        CHECK( mask == ( i.id() == 0 ? shader::raytracing_mask_static : shader::raytracing_mask_dynamic ) );
    }

    // 何も変わらなくても、動く物がある間は毎フレーム(行列を入れ直す)。BLAS は作らない
    frame();
    CHECK( fake.has( tlas_build( 10 ) ) );
    CHECK( fake.count( "build_blas" ) == 0 );

    SUBCASE( "動いた物の行列が入る" )
    {
        scene.registry().patch<scene::transform>( all[ 4 ], []( scene::transform& t ) { t.position.y += 3.0f; } );
        frame();
        const std::optional<u32> index = gpu.find_instance( all[ 4 ] );
        REQUIRE( index );
        bool found = false;
        for( const rhi::raytracing_instance& i : tlas_instances() )
        {
            if( i.id() == *index )
            {
                found = true;
                CHECK( i.transform[ 1 ][ 3 ] == doctest::Approx( gpu.instance_data()[ *index ].world.rows[ 1 ][ 3 ] ) );
            }
        }
        CHECK( found );
    }
    SUBCASE( "dynamic_objects を切ると静的な物だけになり、毎フレームは作り直さない" )
    {
        raytracing.settings().dynamic_objects = false;
        frame();
        CHECK( fake.has( tlas_build( 1 ) ) );
        CHECK( raytracing.statistics().dynamic_instances == 0 );
        frame();
        CHECK( fake.count( "build" ) == 0 );
    }
    SUBCASE( "静的な物を動く物にしても入ったまま(マスクが替わる)" )
    {
        set_static( all[ 0 ], false );
        frame();
        CHECK( fake.has( tlas_build( 10 ) ) );
        CHECK( raytracing.statistics().dynamic_instances == 10 );
    }
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.scene_raytracing: パラメータ dynamic_objects" )
{
    fake.caps.raytracing_tier = 0x11;
    fake.caps.shader_model = 0x65;
    const auto pipeline = create_pipeline( R"(
prepare      scene_upload ne.scene_upload
prepare      raytracing   ne.scene_raytracing dynamic_objects=false
opaque       opaque       ne.gbuffer
output       output       ne.output
)" );
    REQUIRE( pipeline );
    render( *pipeline );
    CHECK( fake.count( "build_tlas" ) == 0 );   // 静的な物が無い
    REQUIRE( pipeline->set_parameter( "raytracing", "dynamic_objects", "true" ) );
    render( *pipeline );
    CHECK( fake.count( "build_tlas" ) > 0 );
    CHECK( fake.errors.empty() );
}

TEST_CASE_FIXTURE( raytracing_fixture, "シーンの加速構造: 変形するメッシュは入れず、BLAS は 1 フレームの上限まで少しずつ作る" )
{
    for( const entt::entity e : entities() )
    {
        scene.registry().destroy( e );
    }
    const mesh_asset plain = meshes.load( guid{ 0, 1 } );
    const mesh_asset lods = meshes.load( guid{ 0, 4 } );
    const mesh_asset skinned = meshes.load( guid{ 0, 2 } );
    const mesh_asset morph = meshes.load( guid{ 0, 5 } );
    test::pump_until( [ & ] { return plain.ready() && lods.ready() && skinned.ready() && morph.ready(); }, [ & ] { meshes.update(); } );
    for( const mesh_asset& mesh : { plain, lods, skinned, morph } )
    {
        const entt::entity e = scene.registry().create();
        scene.registry().emplace<scene::transform>( e );
        scene.registry().emplace<scene::mesh_renderer>( e, scene::mesh_renderer{ .mesh = mesh, .static_object = true } );
    }
    raytracing.settings().max_blas_builds = 1;

    frame();
    CHECK( fake.count( "build_blas" ) == 1 );
    CHECK( fake.has( tlas_build( 1 ) ) );   // 作った BLAS の分だけ
    CHECK( raytracing.statistics().pending_meshes == 1 );
    CHECK( tlas );                           // 作り終えた物だけの TLAS
    CHECK_FALSE( complete );                 // まだそろっていない

    frame();
    CHECK( fake.count( "build_blas" ) == 1 );
    CHECK( fake.has( tlas_build( 2 ) ) );   // スキンとブレンドシェイプのメッシュは入らない
    CHECK( raytracing.statistics().meshes == 2 );
    CHECK( raytracing.statistics().pending_meshes == 0 );
    CHECK( complete );

    frame();
    CHECK( fake.count( "build" ) == 0 );

    SUBCASE( "三角形の数の上限(1 つ目は超えても作る)" )
    {
        scene_raytracing limited{ *device, { .max_blas_builds = 16, .max_blas_triangles = 1 } };
        gpu.apply( scene.extract_changes() );
        graph.reset();
        fake.log.clear();
        CHECK_FALSE( limited.add_passes( graph, gpu ).complete );   // 1 つ目だけ作り、もう 1 つを待つ
        CHECK( limited.statistics().blas_builds == 1 );
        graph.reset();
    }
}

TEST_CASE_FIXTURE( raytracing_fixture, "シーンの加速構造: 変形する物はインスタンスごとの BLAS を作り、変形したら合わせ直し、ときどき作り直す" )
{
    raytracing.settings().dynamic_objects = false;   // 変形する物だけを見る
    raytracing.settings().deformed_rebuild_frames = 3;
    mesh_asset skinned = meshes.load( guid{ 0, 2 } );
    test::pump_until( [ & ] { return skinned.ready(); }, [ & ] { meshes.update(); } );
    const entt::entity e = scene.registry().create();
    scene.registry().emplace<scene::transform>( e );
    scene.registry().emplace<scene::mesh_renderer>( e, skinned );
    scene::scene_delta skins;
    skins.skins.push_back( { e, 0, 3 } );
    for( int j = 0; j < 3; ++j )
    {
        skins.skin_matrices.push_back( glm::translate( glm::mat4( 1.0f ), glm::vec3( 0.0f, static_cast<float>( j + 1 ), 0.0f ) ) );
    }

    frame( true, &skins );
    INFO( fake.dump() );
    REQUIRE( tlas );
    CHECK( fake.count( "build_blas ne.scene_raytracing.deformed_blas" ) == 1 );
    CHECK( fake.has( tlas_build( 1 ) ) );
    CHECK( raytracing.statistics().deformed_instances == 1 );
    CHECK( raytracing.statistics().dynamic_instances == 1 );
    const std::vector<rhi::raytracing_instance> sent = tlas_instances();
    REQUIRE( sent.size() == 1 );
    CHECK( ( sent[ 0 ].id_and_mask >> 24 ) == shader::raytracing_mask_dynamic );   // ベイクは当てない

    // 変形したフレームは合わせ直す(作り直さない)。3 フレームごとに作り直す
    frame( true, &skins );
    CHECK( fake.count( "update_blas ne.scene_raytracing.deformed_blas" ) == 1 );
    CHECK( fake.count( "build_blas" ) == 0 );
    CHECK( raytracing.statistics().blas_updates == 1 );
    frame( true, &skins );
    CHECK( fake.count( "update_blas" ) == 1 );
    frame( true, &skins );
    CHECK( fake.count( "build_blas ne.scene_raytracing.deformed_blas" ) == 1 );
    CHECK( fake.count( "update_blas" ) == 0 );

    SUBCASE( "deformed_objects を切ると入れない" )
    {
        raytracing.settings().deformed_objects = false;
        frame( true, &skins );
        CHECK_FALSE( tlas );
        CHECK( raytracing.statistics().deformed_instances == 0 );
    }
}

TEST_CASE_FIXTURE( raytracing_fixture, "シーンの加速構造: パスが動かなかったフレームは、次のフレームにもう一度作る" )
{
    raytracing.settings().dynamic_objects = false;
    set_static( entities()[ 0 ], true );
    frame( false );
    frame();
    CHECK( fake.count( "build_blas" ) == 1 );
    CHECK( fake.has( tlas_build( 1 ) ) );
}

TEST_CASE_FIXTURE( raytracing_fixture, "シーンの加速構造: アルファで抜くマテリアルのサブメッシュだけ不透明でないジオメトリにし、変われば作り直す" )
{
    raytracing.settings().dynamic_objects = false;
    mesh_asset mesh = meshes.load( guid{ 0, 8 } );   // スロット opaque・masked・double_sided
    test::pump_until( [ & ] { return mesh.ready(); }, [ & ] { meshes.update(); } );
    const entt::entity e = scene.registry().create();
    scene.registry().emplace<scene::transform>( e );
    scene.registry().emplace<scene::mesh_renderer>( e, scene::mesh_renderer{ .mesh = mesh, .materials = slot_materials(), .static_object = true } );
    // このエンティティのインスタンスが指す BLAS の、不透明でない三角形の組の数(偽の rhi のアドレスの上位 32 ビットはハンドル)
    const auto non_opaque = [ & ]() -> std::optional<u32> {
        const std::optional<u32> index = gpu.find_instance( e );
        for( const rhi::raytracing_instance& instance : tlas_instances() )
        {
            if( index && instance.id() == *index )
            {
                const auto found = fake.acceleration_structures.find( static_cast<u32>( instance.blas_address >> 32 ) );
                return found != fake.acceleration_structures.end() ? std::optional( found->second.non_opaque ) : std::nullopt;
            }
        }
        return std::nullopt;
    };
    for( int i = 0; i < 4 && !fake.has( "build_blas ne.scene_raytracing.blas 3" ); ++i )
    {
        frame();
    }
    CHECK( fake.has( "build_blas ne.scene_raytracing.blas 3" ) );
    CHECK( non_opaque() == 1u );   // masked のサブメッシュだけ
    for( const rhi::raytracing_instance& instance : tlas_instances() )
    {
        CHECK_FALSE( has_flag( instance.flags(), rhi::raytracing_instance_flags::force_opaque ) );
    }

    // マテリアルを不透明にした: 作り直す
    scene.registry().patch<scene::mesh_renderer>( e, [ & ]( scene::mesh_renderer& m ) { m.materials = { material_asset{}, material_asset{}, material_asset{} }; } );
    fake.log.clear();
    for( int i = 0; i < 4 && !fake.has( "build_blas ne.scene_raytracing.blas 3" ); ++i )
    {
        frame();
    }
    CHECK( fake.has( "build_blas ne.scene_raytracing.blas 3" ) );
    CHECK( non_opaque() == 0u );
}

TEST_CASE_FIXTURE( raytracing_fixture, "シーンの加速構造: DXR 1.1 に対応していなければ何もしない" )
{
    fake.caps.raytracing_tier = 0x10;
    set_static( entities()[ 0 ], true );
    frame();
    CHECK_FALSE( tlas );
    CHECK( fake.count( "build" ) == 0 );
    CHECK( raytracing.statistics().memory == 0 );
}

namespace
{
    class tlas_reader final : public render_feature
    {
    public:
        struct seen
        {
            bool tlas = false;
            bool complete = false;
        };
        explicit tlas_reader( seen& out ) : m_out( out ) {}
        void build( render_graph&, rg_blackboard& blackboard, const render_view& ) override
        {
            m_out.tlas = static_cast<bool>( blackboard.find( slots::scene_tlas ) );
            m_out.complete = static_cast<bool>( blackboard.find( slots::scene_tlas_complete ) );
        }

    private:
        seen& m_out;
    };
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.scene_raytracing: TLAS をスロット scene_tlas に、BLAS がそろったら scene_tlas_complete にも書く" )
{
    fake.caps.raytracing_tier = 0x11;
    fake.caps.shader_model = 0x65;
    tlas_reader::seen seen;
    registry.add( "test.tlas_reader", [ &seen ]( const feature_context& ) -> result<std::unique_ptr<render_feature>> {
        return std::unique_ptr<render_feature>( std::make_unique<tlas_reader>( seen ) );
    } );
    const auto pipeline = create_pipeline( std::string( default_pipeline ) + "prepare raytracing ne.scene_raytracing dynamic_objects=false\nafter_opaque reader test.tlas_reader\n" );
    REQUIRE( pipeline->set_parameter( "raytracing", "max_blas_builds", "1" ) );
    render( *pipeline );
    CHECK_FALSE( seen.tlas );   // 静的な物が無い

    // 静的な物 2 つ(メッシュが違う)。1 フレームに BLAS を 1 つずつ作る
    const entt::entity first = *scene.registry().view<scene::mesh_renderer>().begin();
    scene.registry().patch<scene::mesh_renderer>( first, []( scene::mesh_renderer& m ) { m.static_object = true; } );
    const mesh_asset lods = meshes.load( guid{ 0, 4 } );
    test::pump_until( [ & ] { return lods.ready(); }, [ & ] { meshes.update(); } );
    const entt::entity second = scene.registry().create();
    scene.registry().emplace<scene::transform>( second );
    scene.registry().emplace<scene::mesh_renderer>( second, scene::mesh_renderer{ .mesh = lods, .static_object = true } );
    render( *pipeline );
    CHECK( seen.tlas );
    CHECK_FALSE( seen.complete );   // もう 1 つの BLAS を待つ
    CHECK( fake.count( "build_tlas" ) == 1 );
    render( *pipeline );
    CHECK( seen.tlas );
    CHECK( seen.complete );
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.debug.raytrace: シーンの表と表示の種類を渡して 1 ピクセル 1 本のレイを飛ばす" )
{
    constexpr std::string_view description = R"(
prepare      scene_upload ne.scene_upload
prepare      raytracing   ne.scene_raytracing dynamic_objects=false
opaque       opaque       ne.gbuffer
post_process debug_view   ne.debug.raytrace
output       output       ne.output
)";
    SUBCASE( "DXR 1.1 に対応していなければシェーダーを作らず、何もしない" )
    {
        const auto pipeline = create_pipeline( description );
        render( *pipeline );
        CHECK_FALSE( fake.last_constants.contains( "ne.debug_raytrace.cs" ) );
    }
    SUBCASE( "対応していれば、静的な物があるときだけ" )
    {
        fake.caps.raytracing_tier = 0x11;
        fake.caps.shader_model = 0x65;
        const auto pipeline = create_pipeline( description );
        render( *pipeline );
        CHECK_FALSE( fake.last_constants.contains( "ne.debug_raytrace.cs" ) );   // TLAS が無い

        const entt::entity first = *scene.registry().view<scene::mesh_renderer>().begin();
        scene.registry().patch<scene::mesh_renderer>( first, []( scene::mesh_renderer& m ) { m.static_object = true; } );
        REQUIRE( pipeline->set_parameter( "debug_view", "mode", "faces" ) );
        render( *pipeline );
        const auto found = fake.last_constants.find( "ne.debug_raytrace.cs" );
        REQUIRE( found != fake.last_constants.end() );
        const std::vector<u32>& c = found->second;   // shader::raytrace_debug_constants
        REQUIRE( c.size() == 9 );
        const gpu_scene::draw_tables tables = gpu.tables();
        CHECK( c[ 0 ] >= 2000 );   // 偽の rhi の TLAS の番号
        CHECK( c[ 1 ] == device->bindless_index( tables.instances ) );
        CHECK( c[ 2 ] == device->bindless_index( tables.instance_meshes ) );
        CHECK( c[ 3 ] == device->bindless_index( tables.mesh_draws ) );
        CHECK( c[ 4 ] == device->bindless_index( tables.groups ) );
        CHECK( c[ 5 ] == device->bindless_index( tables.instance_deforms ) );
        CHECK( c[ 6 ] == 320 );
        CHECK( c[ 7 ] == 180 );
        CHECK( c[ 8 ] == shader::raytrace_debug_faces );
        CHECK( fake.has( "dispatch 40 23 1" ) );
    }
}
