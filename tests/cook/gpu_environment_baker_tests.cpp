// GPU の environment_baker の手順(偽の rhi。シェーダーは動かないので、結果の中身は Windows の ne_gpu_tests で確認する):
// ディスパッチの大きさ、定数、出力の大きさ、設定の誤り、compute キューで記録したときの状態、runner が受け付けないとき

#include "support/fake_rhi.h"
#include "support/test_assets.h"

#include "ne/asset/brdf_lut_format.h"
#include "ne/asset/environment_format.h"
#include "ne/cook/gpu_environment_baker.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <iterator>
#include <cstddef>
#include <string>

using namespace ne;

namespace
{
    namespace ef = asset::environment_format;

    struct baker_fixture
    {
        std::unique_ptr<rhi::device> device = test::create_fake_device();
        test::shader_folder shaders{ "ne_cook.environment_downsample.cs", "ne_cook.environment_prefilter.cs", "ne_cook.environment_bc6h.cs", "ne_cook.environment_sh.cs", "ne_cook.brdf_lut.cs" };
        std::unique_ptr<cook::environment_baker> baker = cook::make_gpu_environment_baker( shaders.path(), cook::make_frame_runner( *device ) );

        test::fake_device& fake() { return test::fake( *device ); }
        std::ptrdiff_t count( std::string_view line ) { return std::count( fake().log.begin(), fake().log.end(), line ); }
    };

    cook::panorama_image constant_panorama( u32 width, u32 height )
    {
        return { .width = width, .height = height, .rgb = std::vector<float>( std::size_t{ width } * height * 3, 1.0f ) };
    }
}

TEST_CASE_FIXTURE( baker_fixture, "GPU の環境のベイク: パノラマの mip を GPU で作り、mip ごとにプリフィルタと BC6H、SH は 256 × 128 の格子。1 フレームで読み戻す" )
{
    auto baked = baker->bake( constant_panorama( 1024, 512 ), { .face_size = 16, .sample_count = 8, .high_quality = false } );
    REQUIRE_MESSAGE( baked.has_value(), ( baked ? std::string() : baked.error().message ) );
    CHECK( baked->face_size == 16 );
    CHECK( baked->mip_count == 3 );   // 16、8、4
    CHECK( baked->cube.size() == ef::cube_size( 16, 3 ) );
    CHECK( fake().errors.empty() );
    CHECK( fake().frame_number == 1 );

    // パノラマの mip 1〜10(512 × 256 → 1 × 1)、プリフィルタと BC6H(16² は 2 × 2 グループ、ほかは 1 グループ × 面 6)、SH(32 × 16 グループ)
    std::vector<std::string> dispatches;
    std::copy_if( fake().log.begin(), fake().log.end(), std::back_inserter( dispatches ),
                  []( const std::string& line ) { return line.starts_with( "dispatch" ); } );
    const std::vector<std::string> expected = { "dispatch 64 32 1", "dispatch 32 16 1", "dispatch 16 8 1", "dispatch 8 4 1", "dispatch 4 2 1",
                                                "dispatch 2 1 1",   "dispatch 1 1 1",   "dispatch 1 1 1",  "dispatch 1 1 1", "dispatch 1 1 1",
                                                "dispatch 2 2 6",   "dispatch 1 1 6",   "dispatch 1 1 6",  "dispatch 1 1 6", "dispatch 1 1 6",
                                                "dispatch 1 1 6",   "dispatch 32 16 1" };
    CHECK( dispatches == expected );
    CHECK( fake().last_constants[ "ne_cook.environment_downsample.cs" ][ 4 ] == 10 );   // 最後に作った mip

    // SH の定数(environment_sh_constants): パノラマ 1024 × 512・mip の数 11、格子 256 × 128、パノラマの mip 2(1024 ÷ 256)
    const std::vector<u32>& sh = fake().last_constants[ "ne_cook.environment_sh.cs" ];
    REQUIRE( sh.size() == 8 );
    CHECK( sh[ 1 ] == 1024 );
    CHECK( sh[ 2 ] == 512 );
    CHECK( sh[ 3 ] == 11 );
    CHECK( sh[ 4 ] == 256 );
    CHECK( sh[ 5 ] == 128 );
    CHECK( sh[ 6 ] == 2 );
    // 最後のプリフィルタは mip 2(一辺 4、粗さ 1)。画素の先頭は 16² × 6 + 8² × 6
    const std::vector<u32>& prefilter = fake().last_constants[ "ne_cook.environment_prefilter.cs" ];
    REQUIRE( prefilter.size() == 12 );
    CHECK( prefilter[ 4 ] == 4 );
    CHECK( prefilter[ 5 ] == 2 );
    CHECK( prefilter[ 6 ] == 3 );
    CHECK( prefilter[ 7 ] == 8 );
    CHECK( prefilter[ 8 ] == 16 * 16 * 6 + 8 * 8 * 6 );
    const std::vector<u32>& bc6h = fake().last_constants[ "ne_cook.environment_bc6h.cs" ];
    REQUIRE( bc6h.size() == 4 );
    CHECK( bc6h[ 2 ] == 4 * 4 * 6 + 2 * 2 * 6 );   // ブロックの先頭
    CHECK( bc6h[ 3 ] == 0 );                      // 速い BC6H
}

TEST_CASE_FIXTURE( baker_fixture, "GPU の環境のベイク: BRDF の表は 128² を 1 回で(R16G16_FLOAT にする)" )
{
    auto table = baker->bake_brdf_lut();
    REQUIRE( table.has_value() );
    CHECK( table->size() == asset::brdf_lut_format::file_size );
    CHECK( count( "dispatch 16 16 1" ) == 1 );
    const std::vector<u32>& c = fake().last_constants[ "ne_cook.brdf_lut.cs" ];
    CHECK( c[ 0 ] == asset::brdf_lut_format::size );
    CHECK( c[ 1 ] == asset::brdf_lut_format::sample_count );
    CHECK( fake().errors.empty() );
}

TEST_CASE_FIXTURE( baker_fixture, "GPU の環境のベイク: 面の一辺・見本の数・画素の数の誤りは GPU を使う前に失敗する" )
{
    CHECK( !baker->bake( constant_panorama( 8, 4 ), { .face_size = 24 } ) );    // 2 の累乗でない
    CHECK( !baker->bake( constant_panorama( 8, 4 ), { .face_size = 8 } ) );     // 小さすぎる
    CHECK( !baker->bake( constant_panorama( 8, 4 ), { .face_size = 4096 } ) );  // 大きすぎる
    CHECK( !baker->bake( constant_panorama( 8, 4 ), { .sample_count = 0 } ) );
    cook::panorama_image broken = constant_panorama( 8, 4 );
    broken.rgb.pop_back();
    CHECK( !baker->bake( broken, {} ) );
    CHECK( fake().frame_number == 0 );
}

TEST_CASE( "GPU の環境のベイク: シェーダーが無ければ失敗する" )
{
    std::unique_ptr<rhi::device> device = test::create_fake_device();
    test::temp_folder empty;
    const auto baker = cook::make_gpu_environment_baker( empty.path(), cook::make_frame_runner( *device ) );
    CHECK( !baker->bake( constant_panorama( 8, 4 ), { .face_size = 16 } ) );
    CHECK( !baker->bake_brdf_lut() );
}

namespace
{
    // エディタと同じく、描画のフレームの中で compute キューに記録する runner
    class compute_runner final : public cook::gpu_runner
    {
    public:
        explicit compute_runner( rhi::device& target ) : m_target( target ) {}
        result<rhi::device*> device() override { return &m_target; }
        result<void> run( function_ref<void( rhi::command_context& )> record ) override
        {
            (void)m_target.begin_frame();
            record( m_target.compute_context() );
            m_target.end_frame();
            m_target.wait_idle();
            return {};
        }

    private:
        rhi::device& m_target;
    };

    // GPU の作業を受け付けない runner(エディタを終えるところ)
    class refusing_runner final : public cook::gpu_runner
    {
    public:
        explicit refusing_runner( rhi::device& target ) : m_target( target ) {}
        result<rhi::device*> device() override { return &m_target; }
        result<void> run( function_ref<void( rhi::command_context& )> ) override { return make_error( "受け付けない" ); }

    private:
        rhi::device& m_target;
    };
}

TEST_CASE( "GPU の環境のベイク: compute キューで記録しても、compute キューで使えない状態に遷移しない" )
{
    std::unique_ptr<rhi::device> device = test::create_fake_device();
    test::shader_folder shaders{ "ne_cook.environment_downsample.cs", "ne_cook.environment_prefilter.cs", "ne_cook.environment_bc6h.cs", "ne_cook.environment_sh.cs", "ne_cook.brdf_lut.cs" };
    const auto baker = cook::make_gpu_environment_baker( shaders.path(), std::make_unique<compute_runner>( *device ) );
    auto baked = baker->bake( constant_panorama( 64, 32 ), { .face_size = 16, .sample_count = 8, .high_quality = false } );
    REQUIRE( baked.has_value() );
    CHECK( baker->bake_brdf_lut().has_value() );
    const test::fake_device& state = test::fake( *device );
    CHECK_MESSAGE( state.errors.empty(), ( state.errors.empty() ? std::string() : state.errors.front() ) );
}

TEST_CASE( "GPU の環境のベイク: runner が受け付けなければ失敗する" )
{
    std::unique_ptr<rhi::device> device = test::create_fake_device();
    test::shader_folder shaders{ "ne_cook.environment_downsample.cs", "ne_cook.environment_prefilter.cs", "ne_cook.environment_bc6h.cs", "ne_cook.environment_sh.cs", "ne_cook.brdf_lut.cs" };
    const auto baker = cook::make_gpu_environment_baker( shaders.path(), std::make_unique<refusing_runner>( *device ) );
    const auto baked = baker->bake( constant_panorama( 64, 32 ), { .face_size = 16, .sample_count = 8 } );
    REQUIRE_FALSE( baked.has_value() );
    CHECK( baked.error().message == "受け付けない" );
    CHECK_FALSE( baker->bake_brdf_lut().has_value() );
}
