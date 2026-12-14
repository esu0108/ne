// rhi のレイトレーシングの加速構造: 対応の判定、大きさの問い合わせ、作成と破棄、作るコマンドの記録と状態の確認、インスタンスの並び

#include "support/fake_rhi.h"

#include "ne/rhi/command_context.h"
#include "ne/rhi/device.h"
#include "ne/rhi/unique_handle.h"

#include <doctest/doctest.h>

#include <array>
#include <cstddef>

using namespace ne;
using namespace ne::rhi;

namespace
{
    void enable_raytracing( device& d )
    {
        test::fake( d ).caps.raytracing_tier = 0x11;
        test::fake( d ).caps.shader_model = 0x66;
    }

    // 三角形 2 つの頂点(float3 × 4)とインデックス(6 個)
    struct quad_buffers
    {
        unique_buffer vertices;
        unique_buffer indices;
    };

    quad_buffers make_quad( device& d )
    {
        const std::array<float, 12> positions = { 0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0 };
        const std::array<u32, 6> indices = { 0, 1, 2, 0, 2, 3 };
        return { unique_buffer( d, d.create_buffer( { .size = sizeof( positions ), .debug_name = "vertices" }, std::as_bytes( std::span( positions ) ) ).value() ),
                 unique_buffer( d, d.create_buffer( { .size = sizeof( indices ), .debug_name = "indices" }, std::as_bytes( std::span( indices ) ) ).value() ) };
    }
}

TEST_CASE( "レイトレーシング: raytracing_instance は D3D12 と同じ 64 バイトで、番号・マスク・マークを詰める" )
{
    raytracing_instance instance;
    CHECK( instance.id_and_mask == 0xFF000000u );   // 既定はすべてのマスク
    instance.set_id( 0x123456 );
    instance.set_mask( 0x0F );
    instance.set_flags( raytracing_instance_flags::triangle_cull_disable | raytracing_instance_flags::force_opaque );
    CHECK( instance.id() == 0x123456u );
    CHECK( instance.id_and_mask == 0x0F123456u );
    CHECK( ( instance.contribution_and_flags >> 24 ) == 0b101u );
    instance.set_id( 0xFFFFFFFFu );   // 24 ビットに切る
    CHECK( instance.id() == 0xFFFFFFu );
    CHECK( ( instance.id_and_mask >> 24 ) == 0x0Fu );
    CHECK( offsetof( raytracing_instance, blas_address ) == 56 );
    CHECK( instance.transform[ 0 ][ 0 ] == 1.0f );
    CHECK( instance.transform[ 2 ][ 3 ] == 0.0f );
}

TEST_CASE( "レイトレーシング: DXR 1.1 とシェーダーモデル 6.5 が無ければ加速構造は作れず、大きさは 0" )
{
    device_caps caps;
    CHECK_FALSE( caps.inline_raytracing() );
    caps.raytracing_tier = 0x10;
    caps.shader_model = 0x66;
    CHECK_FALSE( caps.inline_raytracing() );   // DXR 1.0 は RayQuery が無い
    caps.raytracing_tier = 0x11;
    caps.shader_model = 0x64;
    CHECK_FALSE( caps.inline_raytracing() );
    caps.shader_model = 0x65;
    CHECK( caps.inline_raytracing() );

    const auto d = test::create_fake_device();
    CHECK( d->tlas_sizes( 4 ).structure == 0 );
    CHECK_FALSE( d->create_acceleration_structure( { .kind = acceleration_structure_kind::top_level, .size = 1024 } ) );
}

TEST_CASE( "レイトレーシング: 大きさを問い合わせて BLAS と TLAS を作り、作るコマンドを記録する。TLAS はバインドレスの番号を持つ" )
{
    const auto d = test::create_fake_device();
    enable_raytracing( *d );
    test::fake_device& fake = test::fake( *d );
    const quad_buffers quad = make_quad( *d );
    const std::array geometry = { blas_geometry{ .vertices = quad.vertices.get(), .vertex_count = 4, .indices = quad.indices.get(), .index_count = 6 } };
    const blas_desc blas{ .geometries = geometry };
    const acceleration_structure_sizes blas_size = d->blas_sizes( blas );
    REQUIRE( blas_size.structure > 0 );
    CHECK( blas_size.scratch > 0 );
    auto bottom = adopt( *d, d->create_acceleration_structure( { .kind = acceleration_structure_kind::bottom_level, .size = blas_size.structure, .debug_name = "quad" } ) );
    REQUIRE( bottom );
    CHECK( d->bindless_index( bottom->get() ) == invalid_bindless_index );   // BLAS はシェーダーから引かない
    CHECK( d->acceleration_structure_address( bottom->get() ) != 0 );

    // インスタンス 3 つ
    std::array<raytracing_instance, 3> instances;
    for( u32 i = 0; i < instances.size(); ++i )
    {
        instances[ i ].transform[ 0 ][ 3 ] = 2.0f * static_cast<float>( i );
        instances[ i ].set_id( i );
        instances[ i ].blas_address = d->acceleration_structure_address( bottom->get() );
    }
    auto instance_buffer = adopt( *d, d->create_buffer( { .size = sizeof( instances ), .debug_name = "instances" }, std::as_bytes( std::span( instances ) ) ) );
    REQUIRE( instance_buffer );
    const acceleration_structure_sizes tlas_size = d->tlas_sizes( 3 );
    auto top = adopt( *d, d->create_acceleration_structure( { .kind = acceleration_structure_kind::top_level, .size = tlas_size.structure, .debug_name = "scene" } ) );
    REQUIRE( top );
    CHECK( d->bindless_index( top->get() ) != invalid_bindless_index );
    auto scratch = adopt( *d, d->create_buffer( { .size = std::max( blas_size.scratch, tlas_size.scratch ), .usage = buffer_usage::unordered_access, .debug_name = "scratch" } ) );
    REQUIRE( scratch );

    command_context& ctx = d->begin_frame();
    ctx.barrier( quad.vertices.get(), resource_state::common, resource_state::shader_resource );
    ctx.barrier( quad.indices.get(), resource_state::common, resource_state::shader_resource );
    ctx.barrier( instance_buffer->get(), resource_state::common, resource_state::shader_resource );
    ctx.barrier( scratch->get(), resource_state::common, resource_state::unordered_access );
    ctx.build_blas( bottom->get(), blas, scratch->get() );
    ctx.uav_barrier( bottom->get() );   // 作業用のバッファを使い回す前と、TLAS に入れる前
    ctx.build_tlas( top->get(), instance_buffer->get(), 0, 3, scratch->get() );
    ctx.uav_barrier( top->get() );
    d->end_frame();
    INFO( fake.dump() );
    CHECK( fake.errors.empty() );
    CHECK( fake.has( "build_blas quad 1" ) );
    CHECK( fake.has( "build_tlas scene 3" ) );
    CHECK( fake.find_prefix( "build_blas" ) < fake.find_prefix( "uav AS" ) );
    CHECK( fake.find_prefix( "uav AS" ) < fake.find_prefix( "build_tlas" ) );
    CHECK( fake.acceleration_structures.at( top->get().value() ).instances == 3 );

    // 破棄すると記録から消える(unique_acceleration_structure)
    const u32 value = bottom->get().value();
    *bottom = {};
    CHECK_FALSE( fake.acceleration_structures.contains( value ) );
}

TEST_CASE( "レイトレーシング: 状態の誤り・小さい作業用のバッファ・作っていない BLAS を指すインスタンスはエラーにする" )
{
    const auto d = test::create_fake_device();
    enable_raytracing( *d );
    test::fake_device& fake = test::fake( *d );
    const quad_buffers quad = make_quad( *d );
    const std::array geometry = { blas_geometry{ .vertices = quad.vertices.get(), .vertex_count = 4, .indices = quad.indices.get(), .index_count = 6 } };
    const blas_desc blas{ .geometries = geometry };
    const acceleration_structure_sizes size = d->blas_sizes( blas );
    auto bottom = adopt( *d, d->create_acceleration_structure( { .kind = acceleration_structure_kind::bottom_level, .size = size.structure, .debug_name = "quad" } ) );
    auto small = adopt( *d, d->create_buffer( { .size = 64, .usage = buffer_usage::unordered_access } ) );
    REQUIRE( bottom );
    REQUIRE( small );

    command_context& ctx = d->begin_frame();
    ctx.build_blas( bottom->get(), blas, small->get() );   // 入力が shader_resource でなく、作業用は小さく uav でもない
    CHECK( fake.errors.size() == 2 );

    // 作っていない BLAS を指すインスタンス
    fake.errors.clear();
    raytracing_instance instance;
    instance.blas_address = d->acceleration_structure_address( bottom->get() );
    auto other = adopt( *d, d->create_acceleration_structure( { .kind = acceleration_structure_kind::bottom_level, .size = size.structure } ) );
    REQUIRE( other );
    fake.acceleration_structures.at( bottom->get().value() ).built = false;
    auto instance_buffer = adopt( *d, d->create_buffer( { .size = sizeof( instance ) }, std::as_bytes( std::span( &instance, 1 ) ) ) );
    const acceleration_structure_sizes tlas_size = d->tlas_sizes( 1 );
    auto top = adopt( *d, d->create_acceleration_structure( { .kind = acceleration_structure_kind::top_level, .size = tlas_size.structure, .debug_name = "scene" } ) );
    auto scratch = adopt( *d, d->create_buffer( { .size = tlas_size.scratch, .usage = buffer_usage::unordered_access } ) );
    REQUIRE( top );
    REQUIRE( scratch );
    ctx.barrier( instance_buffer->get(), resource_state::common, resource_state::shader_resource );
    ctx.barrier( scratch->get(), resource_state::common, resource_state::unordered_access );
    ctx.build_tlas( top->get(), instance_buffer->get(), 0, 1, scratch->get() );
    REQUIRE( fake.errors.size() == 1 );
    CHECK( fake.errors[ 0 ].find( "BLAS を指していない" ) != std::string::npos );

    // 種類の違う加速構造
    fake.errors.clear();
    ctx.build_tlas( bottom->get(), instance_buffer->get(), 0, 1, scratch->get() );
    CHECK( fake.errors.size() == 1 );
    d->end_frame();
}
