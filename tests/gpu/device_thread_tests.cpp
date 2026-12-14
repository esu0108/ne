// rhi::device を 2 つのスレッドから使う(Windows・D3D12。GPU を使えなければ飛ばす):
// 描画スレッドがフレームの中で描く先を作り直している間に、別のスレッドも描く先を作り・壊す(エディタの view_target)

#include "gpu_device.h"

#include <doctest/doctest.h>

#include <atomic>
#include <thread>
#include <vector>

using namespace ne;

namespace
{
    rhi::texture_desc target_desc( u32 size, const char* name )
    {
        return { .width = size,
                 .height = size,
                 .texture_format = rhi::format::r8g8b8a8_unorm_srgb,
                 .usage = rhi::texture_usage::render_target | rhi::texture_usage::shader_resource,
                 .debug_name = name };
    }

    // 描く先を count 個作って壊すのを rounds 回。作れなかった数を返す
    u32 churn( rhi::device& device, u32 rounds, u32 count, u32 size, const char* name, bool check_bindless )
    {
        u32 failed = 0;
        std::vector<rhi::texture_handle> made;
        for( u32 r = 0; r < rounds; ++r )
        {
            for( u32 i = 0; i < count; ++i )
            {
                auto created = device.create_texture( target_desc( size + i, name ) );
                if( !created )
                {
                    ++failed;
                    continue;
                }
                if( check_bindless && device.bindless_index( created.value() ) == rhi::invalid_bindless_index )
                {
                    ++failed;
                }
                made.push_back( created.value() );
            }
            for( const rhi::texture_handle t : made )
            {
                device.destroy( t );
            }
            made.clear();
        }
        return failed;
    }
}

TEST_CASE( "rhi::device: フレームを描くスレッドと別のスレッドが同時に描く先を作り・壊しても壊れない" * doctest::test_suite( test::gpu_suite ) )
{
    rhi::device* device = test::gpu();
    REQUIRE( device != nullptr );   // 無ければ main が組ごと飛ばす
    std::atomic<bool> rendering = true;
    std::atomic<u32> other_failed = 0;
    std::thread other( [ & ] {
        while( rendering.load() )
        {
            other_failed += churn( *device, 1, 4, 64, "test.other", true );
        }
    } );
    u32 frame_failed = 0;
    for( u32 frame = 0; frame < 60; ++frame )
    {
        (void)device->begin_frame();
        frame_failed += churn( *device, 1, 6, 32, "test.frame", false );   // レンダーグラフの一時テクスチャの作り直しの代わり
        device->end_frame();
    }
    rendering = false;
    other.join();
    device->wait_idle();
    CHECK( frame_failed == 0 );
    CHECK( other_failed.load() == 0 );
}
