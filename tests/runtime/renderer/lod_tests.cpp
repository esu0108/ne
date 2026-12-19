// LOD の選び方と、間接描画(カリング・フェード中の組・まとめた視点のずれ)

#include "renderer_fixture.h"
#include "support/wait.h"

#include "interop/instance_cull.h"

#include <algorithm>
#include <format>

using namespace ne;
using namespace ne::render;
using namespace ne::render::testing;

TEST_CASE_FIXTURE( renderer_fixture, "LOD: 描画グループは (LOD, サブメッシュ) ごと。LOD ごとの誤差と、前のフレームの LOD を2組持つ" )
{
    mesh_asset lod_mesh = meshes.load( guid{ 0, 4 } );
    test::pump_until( [ & ] { return lod_mesh.ready(); }, [ & ] { meshes.update(); } );
    REQUIRE( lod_mesh.get()->lods.size() == 3 );
    CHECK( lod_mesh.get()->lods[ 2 ].error == doctest::Approx( 0.2f ) );
    CHECK( lod_mesh.get()->lods[ 1 ].submeshes[ 1 ].index_offset == 9 );   // 元の 6 の続き(LOD 1 のサブメッシュ 0 が 6〜8)
    for( int i = 0; i < 3; ++i )
    {
        const entt::entity e = scene.registry().create();
        scene.registry().emplace<scene::transform>( e, scene::transform{ .position = glm::vec3( static_cast<float>( i ), 2.0f, -5.0f ) } );
        scene.registry().emplace<scene::mesh_renderer>( e, lod_mesh );
    }
    const auto pipeline = create_pipeline( default_pipeline );
    render( *pipeline );
    render( *pipeline );

    // 10 体の 2 サブメッシュのメッシュ(LOD 1 つ)と、3 体の LOD のメッシュ(LOD 3 つ × 2 サブメッシュ)。後半は同じ並びのフェード中の組
    const auto& groups = gpu.groups();
    REQUIRE( groups.size() == ( 2 + 6 ) * 2 );
    for( std::size_t g = 0; g < 8; ++g )
    {
        const shader::draw_group& normal = groups[ g ];
        const shader::draw_group& fade = groups[ 8 + g ];
        CHECK( normal.flags == 0 );
        CHECK( fade.flags == shader::draw_group_flag_fade );
        CHECK( normal.fade_group == 8 + g );
        CHECK( fade.fade_group == 8 + g );
        CHECK( fade.first_index == normal.first_index );
        CHECK( fade.lod == normal.lod );
        CHECK( fade.visible_base == normal.visible_base + 10 * 2 + 3 * 6 );
    }
    // GBuffer は普通の組とフェード中の組を、それぞれのパイプラインで続けて描く(コマンドの後半から)
    // 詰めたコマンドを、範囲ごとの数(カウントバッファ)だけ描く。フェード中の組の範囲は普通の組の後ろ(両面の組は無い)
    CHECK( fake.has( "execute_indirect 8 0 count 0" ) );
    CHECK( fake.has( std::format( "execute_indirect 8 {} count {}", 8 * indirect_renderer::command_stride, shader::cull_range_of( true, 0 ) * 4 ) ) );
    u32 lod_groups = 0;
    for( const shader::draw_group& g : groups )
    {
        if( g.lod > 0 || g.lod_error > 0.0f )
        {
            ++lod_groups;
        }
    }
    CHECK( lod_groups == 4 * 2 );
    const gpu_scene::mesh_record* found = nullptr;
    for( const gpu_scene::mesh_record& m : gpu.meshes() )
    {
        if( m.ready && m.mesh.get()->id == guid{ 0, 4 } )
        {
            found = &m;
        }
    }
    REQUIRE( found );
    const auto& lod_record = *found;
    REQUIRE( lod_record.first_group + 6 <= groups.size() / 2 );
    for( u32 l = 0; l < 3; ++l )
    {
        for( u32 s = 0; s < 2; ++s )
        {
            const shader::draw_group& g = groups[ lod_record.first_group + l * 2 + s ];
            CHECK( g.lod == l );
            CHECK( g.lod_error == doctest::Approx( 0.1f * static_cast<float>( l ) ) );
            CHECK( g.first_index == ( l == 0 ? 3 * s : 6 + ( l - 1 ) * 6 + 3 * s ) );
        }
    }
    CHECK( gpu.tables().normal_visible_capacity == 10 * 2 + 3 * 6 );
    CHECK( gpu.tables().normal_group_count == 8 );
    CHECK( gpu.tables().group_count == 16 );
    // 前のフレームの LOD(2組。作ったときに 0 にする)と、フレームごとの入れ替え
    const gpu_scene::draw_tables before = gpu.tables();
    REQUIRE( before.lod_states );
    REQUIRE( before.next_lod_states );
    CHECK( before.lod_states != before.next_lod_states );
    gpu.apply( {} );
    CHECK( gpu.tables().lod_states == before.next_lod_states );
    bool zeroed = false;
    for( const auto& [ handle, buffer ] : fake.buffers )
    {
        if( buffer.name == "ne.gpu_scene.lod_states0" && !buffer.data.empty() )
        {
            zeroed = std::all_of( buffer.data.begin(), buffer.data.end(), []( std::byte b ) { return b == std::byte{ 0 }; } );
        }
    }
    CHECK( zeroed );
}

TEST_CASE( "lod_selection::from: 画面の高さの半分 × 投影の倍率 ÷ 許す画素数。固定と影の LOD" )
{
    render_view view;
    view.camera = render_camera::from( glm::mat4( 1.0f ), math::perspective_reversed_z( glm::radians( 90.0f ), 1.0f, 0.1f ) );
    view.camera.position = glm::vec3( 1.0f, 2.0f, 3.0f );
    view.height = 1000;
    lod_settings lod;
    lod.pixel_error = 2.0f;
    view.parameters.set( lod );
    const lod_selection s = lod_selection::from( view, 1, true );
    CHECK( s.factor == doctest::Approx( 1.0f * 500.0f / 2.0f ) );   // tan 45° = 1
    CHECK( s.camera == view.camera.position );
    CHECK( s.offset == 1 );
    CHECK( s.write );
    CHECK( s.forced == ~0u );
    // 誤差 0.1 m の LOD は 25 m より遠ければ使える(画面上で 2 ピクセル以下)
    CHECK( 0.1f * s.factor == doctest::Approx( 25.0f ) );
    lod.forced = 2;
    view.parameters.set( lod );
    CHECK( lod_selection::from( view ).forced == 2 );
    // 切り替えのフェード: 残すパスだけ、1 フレームに進める割合(delta_time ÷ fade_time)
    lod.fade_time = 0.25f;
    view.parameters.set( lod );
    view.delta_time = 0.05f;
    CHECK( lod_selection::from( view, 0, true ).fade_step == doctest::Approx( 0.2f ) );
    CHECK( lod_selection::from( view, 1, false ).fade_step == 0.0f );
    view.delta_time = 1.0f;
    CHECK( lod_selection::from( view, 0, true ).fade_step == 1.0f );
    view.delta_time = 0.0f;
    CHECK( lod_selection::from( view, 0, true ).fade_step > 0.0f );   // 止まらない
    lod.fade_time = 0.0f;
    view.parameters.set( lod );
    view.delta_time = 0.05f;
    CHECK( lod_selection::from( view, 0, true ).fade_step == 0.0f );
    // 残さないビュー(同じシーンの 2 つ目のビュー): 自分のカメラで選ぶが、残さず、フェードしない
    lod.fade_time = 0.25f;
    lod.keep_state = false;
    view.parameters.set( lod );
    const lod_selection other = lod_selection::from( view, 0, true );
    CHECK_FALSE( other.write );
    CHECK( other.fade_step == 0.0f );
    CHECK( other.factor == doctest::Approx( s.factor ) );
}

TEST_CASE_FIXTURE( renderer_fixture, "間接描画: フェードを使うパスだけフェード中の組を取り、空のコマンドは詰めて数のバッファで描く" )
{
    mesh_asset lod_mesh = meshes.load( guid{ 0, 4 } );
    test::pump_until( [ & ] { return lod_mesh.ready(); }, [ & ] { meshes.update(); } );
    for( int i = 0; i < 3; ++i )
    {
        const entt::entity e = scene.registry().create();
        scene.registry().emplace<scene::transform>( e, scene::transform{ .position = glm::vec3( static_cast<float>( i ), 2.0f, -5.0f ) } );
        scene.registry().emplace<scene::mesh_renderer>( e, lod_mesh );
    }
    const auto pipeline = create_pipeline( default_pipeline );
    const auto visible_sizes = [ & ] {
        std::vector<std::pair<std::string, u64>> out;
        for( const auto& [ handle, buffer ] : fake.buffers )
        {
            if( buffer.name.ends_with( ".visible" ) )
            {
                out.emplace_back( buffer.name, buffer.size );
            }
        }
        return out;
    };
    render( *pipeline );
    render( *pipeline );
    const u64 normal = static_cast<u64>( gpu.tables().normal_visible_capacity ) * sizeof( u32 );
    REQUIRE( normal > 0 );
    // レンダーグラフの一時バッファは 2 の冪(256 以上)に切り上げる
    const auto rounded = []( u64 size ) {
        u64 r = 256;
        while( r < size )
        {
            r *= 2;
        }
        return r;
    };
    REQUIRE( rounded( normal ) != rounded( normal * 2 ) );
    for( const auto& [ name, size ] : visible_sizes() )
    {
        // 影のパス(フェードを使わない)は普通の組の分だけ(4 つのカスケードをまとめてカリングするので 4 つ分)。
        // メインのパス(書く・フェードあり)だけ 2 倍
        const u64 expected = name == "rg.gbuffer.visible" ? rounded( normal * 2 ) : name == "rg.shadow.visible" ? rounded( normal * 4 ) : rounded( normal );
        CHECK_MESSAGE( size == expected, name << " " << size );
    }
    CHECK( fake.count( "execute_indirect 8 0 count 0" ) == 3 );   // 深度のプリパスと GBuffer の普通の組、1 つ目のカスケード
    for( u32 cascade = 1; cascade < 4; ++cascade )
    {
        // カスケードごとのコマンドと数は、まとめたバッファの中で 8 コマンド・cull_range_count 個の数ずつずれる
        CHECK( fake.count( std::format( "execute_indirect 8 {} count {}", cascade * 8 * indirect_renderer::command_stride,
                                        cascade * shader::cull_range_count * 4 ) ) == 1 );
    }
    CHECK( fake.has( std::format( "execute_indirect 8 {} count {}", 8 * indirect_renderer::command_stride, shader::cull_range_of( true, 0 ) * 4 ) ) );

    // フェードを止めると、メインのパスもフェード中の組を取らず、fade は何も描かない
    lod = lod_settings{ .fade_time = 0.0f };
    render( *pipeline );
    CHECK( fake.count( "execute_indirect" ) == 6 );
    CHECK_FALSE( fake.has( std::format( "execute_indirect 8 {} count", 8 * indirect_renderer::command_stride ) ) );
}

TEST_CASE_FIXTURE( renderer_fixture, "マテリアル: 両面・アルファで抜く組はカリングの範囲が分かれ、深度のプリパス・GBuffer・影がそれぞれのパイプラインで描く" )
{
    mesh_asset mesh = meshes.load( guid{ 0, 8 } );
    test::pump_until( [ & ] { return mesh.ready(); }, [ & ] { meshes.update(); } );
    REQUIRE( mesh.get()->submeshes.size() == 3 );
    REQUIRE( mesh.get()->material_slots == std::vector<std::string>{ "opaque", "masked", "double_sided" } );
    const std::vector<material_asset> material_slots = slot_materials();
    CHECK( material_slots[ 1 ].get()->group_flags == ( shader::draw_group_flag_double_sided | shader::draw_group_flag_alpha_mask ) );
    CHECK( material_slots[ 2 ].get()->group_flags == shader::draw_group_flag_double_sided );
    const entt::entity e = scene.registry().create();
    scene.registry().emplace<scene::transform>( e, scene::transform{ .position = glm::vec3( 0.0f, 0.0f, -5.0f ) } );
    scene.registry().emplace<scene::mesh_renderer>( e, mesh, material_slots );
    const auto pipeline = create_pipeline( default_pipeline );
    render( *pipeline );
    render( *pipeline );

    // 10 体の 2 サブメッシュのメッシュ(片面)と、このメッシュ(片面 1 つ、両面 2 つ)。フェード中の組も同じフラグ
    const auto& groups = gpu.groups();
    const u32 n = gpu.tables().normal_group_count;
    REQUIRE( n == 5 );
    CHECK( gpu.tables().class_group_counts == std::array<u32, shader::material_class_count>{ 3, 1, 0, 1 } );
    u32 double_sided = 0, masked = 0;
    for( u32 g = 0; g < n; ++g )
    {
        double_sided += ( groups[ g ].flags & shader::draw_group_flag_double_sided ) != 0;
        masked += ( groups[ g ].flags & shader::draw_group_flag_alpha_mask ) != 0;
        CHECK( groups[ n + g ].flags == ( groups[ g ].flags | shader::draw_group_flag_fade ) );
    }
    CHECK( double_sided == 2 );
    CHECK( masked == 1 );

    // 範囲はマテリアルの種類の順: [不透明 3 | 両面 1 | 抜く 0 | 抜く両面 1]、フェード中の組も同じ並びで後ろに。
    // 深度のプリパスと GBuffer が同じ範囲を描く(無い種類は描かない)。普通の組は 1 つ目のカスケードも同じ位置を描く
    const u32 stride = indirect_renderer::command_stride;
    const auto draws = [ & ]( u32 count, u32 first, bool fade, u32 material_class ) {
        return fake.count( std::format( "execute_indirect {} {} count {}", count, first * stride, shader::cull_range_of( fade, material_class ) * 4 ) );
    };
    CHECK( draws( 3, 0, false, shader::material_class_opaque ) == 3 );
    CHECK( draws( 1, 3, false, shader::material_class_double_sided ) == 3 );
    CHECK( draws( 1, 4, false, shader::material_class_alpha_mask_double_sided ) == 3 );
    CHECK( draws( 3, 5, true, shader::material_class_opaque ) == 2 );
    CHECK( draws( 1, 9, true, shader::material_class_alpha_mask_double_sided ) == 2 );
    CHECK_FALSE( fake.has( std::format( "count {}", shader::cull_range_of( false, shader::material_class_alpha_mask ) * 4 ) ) );
    const auto has_pipeline = [ & ]( std::string_view name ) {
        return std::ranges::any_of( fake.pipeline_names, [ & ]( const auto& entry ) { return entry.second == name; } );
    };
    CHECK( has_pipeline( "ne.gbuffer_double_sided" ) );
    CHECK( has_pipeline( "ne.gbuffer_depth_mask_double_sided" ) );
    CHECK( has_pipeline( "ne.gbuffer_depth_fade" ) );

    // 影も種類ごとのパイプラインで描く(抜く物は抜き、両面の物は裏面も描く)。組の無い種類のパイプラインには切り替えない
    CHECK( fake.last_constant_buffers.contains( "ne.directional_shadows" ) );
    CHECK( fake.last_constant_buffers.contains( "ne.directional_shadows_double_sided" ) );
    CHECK( fake.last_constant_buffers.contains( "ne.directional_shadows_mask_double_sided" ) );
    CHECK_FALSE( fake.last_constant_buffers.contains( "ne.directional_shadows_mask" ) );

    // フレームの定数(b1)はパスごとに 1 回だけ送り、種類ごとのパイプラインは同じものを使う(set_pipeline() をまたいで残る)
    const auto frame_of = [ & ]( std::string_view name ) { return fake.last_constant_buffers.at( std::string( name ) ); };
    CHECK( frame_of( "ne.directional_shadows_double_sided" ) == frame_of( "ne.directional_shadows" ) );
    CHECK( frame_of( "ne.gbuffer_double_sided" ) == frame_of( "ne.gbuffer" ) );
    // 深度のプリパスは b1 を使わない(行列とフレーム番号はビューの定数 b2。どの種類のパイプラインにも同じものが置いてある)
    const auto bound_views = fake.view_constants_by_pipeline();
    CHECK( bound_views.at( "ne.gbuffer_depth_mask_double_sided" ) == bound_views.at( "ne.gbuffer_depth" ) );
    const u64 sets_before = fake.constant_buffer_sets;
    render( *pipeline );
    const u64 sets = fake.constant_buffer_sets - sets_before;
    CHECK( sets > 0 );
    // GBuffer・影は種類ごとのパイプラインで何度も描くが、送るのはパスごとに 1 回
    CHECK( sets < static_cast<u64>( fake.count( "execute_indirect" ) ) );
    CHECK( fake.errors.empty() );
}

TEST_CASE_FIXTURE( renderer_fixture, "LOD: 状態の枠はビューごと(カメラの違うビューが取り合わない)。無い枠は 0 番、使わない枠は捨てて使い回す" )
{
    mesh_asset lod_mesh = meshes.load( guid{ 0, 4 } );
    test::pump_until( [ & ] { return lod_mesh.ready(); }, [ & ] { meshes.update(); } );
    const entt::entity e = scene.registry().create();
    scene.registry().emplace<scene::transform>( e, scene::transform{ .position = glm::vec3( 0.0f, 2.0f, -5.0f ) } );
    scene.registry().emplace<scene::mesh_renderer>( e, lod_mesh );
    const auto pipeline = create_pipeline( default_pipeline );
    render( *pipeline );
    CHECK( gpu.lod_slot_count() == 1 );

    CHECK( gpu.lod_slot_for( 0 ) == 0 );   // 番号 0 のビューは 0 番
    const u32 game = gpu.lod_slot_for( 42 );   // ゲームのパネルなど、2 つ目のビュー
    CHECK( game != 0 );
    CHECK( gpu.lod_slot_for( 42 ) == game );   // 同じビューは同じ枠
    CHECK( gpu.lod_slot_count() == 2 );
    const gpu_scene::draw_tables first = gpu.tables( 0 );
    const gpu_scene::draw_tables second = gpu.tables( game );
    REQUIRE( second.lod_states );
    CHECK( second.lod_states != first.lod_states );
    CHECK( second.next_lod_states != first.next_lod_states );
    CHECK( second.next_lod_states != first.lod_states );
    CHECK( gpu.tables( 7 ).lod_states == first.lod_states );   // 作っていない枠は 0 番
    // 新しい枠も次の upload() で 0 にする
    bool upload_target = false;
    gpu.upload_targets( [ & ]( rhi::buffer_handle b ) { upload_target = upload_target || b == second.lod_states; } );
    CHECK( upload_target );
    // フレームごとの入れ替えは枠ごと
    gpu.apply( {} );
    CHECK( gpu.tables( game ).lod_states == second.next_lod_states );
    CHECK( gpu.tables( 0 ).lod_states == first.next_lod_states );

    // しばらく使わない枠は捨てる(0 番は残す)
    for( int i = 0; i < 700; ++i )
    {
        gpu.apply( {} );
    }
    CHECK( gpu.lod_slot_count() == 1 );
    CHECK( gpu.tables( game ).lod_states == gpu.tables( 0 ).lod_states );
    // 空いた枠は別のビューが使い回す(足さない)
    CHECK( gpu.lod_slot_for( 7 ) == game );
    CHECK( gpu.lod_slot_count() == 2 );
}
