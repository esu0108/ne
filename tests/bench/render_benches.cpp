// 描画の CPU 側の計測(偽の rhi。tests/runtime/renderer/renderer_fixture.h の renderer と常駐描画シーンを使う):
// - gpu_scene: 10000 インスタンスのうち 1 つ・全部を動かしたフレームの差分の取り出し・apply()・upload()
//   (送ったバイト数と update_buffer の回数も)
// - レンダーグラフ: 標準のパイプライン(app::standard_pipeline)の宣言(各機能の build)と compile()
// - renderer::render(): 標準のパイプラインの 1 フレーム(宣言・compile・execute。偽の rhi はコマンドを文字で記録する分だけ重い。
//   定数バッファ(b1)で送ったバイト数も)

#include "bench.h"

#include "renderer/renderer_fixture.h"

#include "ne/app/standard_pipeline.h"
#include "ne/render/blackboard.h"
#include "ne/render/render_graph.h"
#include "ne/render/slots.h"

#include <glm/gtc/matrix_transform.hpp>

#include <memory>
#include <vector>

namespace ne::bench
{
    namespace
    {
        constexpr u32 instance_count = 10000;

        // renderer_fixture に 10000 インスタンスのシーンと標準のパイプラインを足したもの
        struct render_scene : render::testing::renderer_fixture
        {
            render_scene()
            {
                const render::mesh_asset mesh = meshes.load( guid{ 0, 1 } );
                for( const auto e : scene.registry().view<scene::mesh_renderer>() )
                {
                    entities.push_back( e );   // renderer_fixture が置いた 10 個
                }
                while( entities.size() < instance_count )
                {
                    const u32 i = static_cast<u32>( entities.size() );
                    const entt::entity e = scene.registry().create();
                    scene::transform t;
                    t.position = glm::vec3( static_cast<float>( i % 100 ), 0.0f, -static_cast<float>( i / 100 ) );
                    scene.registry().emplace<scene::transform>( e, t );
                    scene.registry().emplace<scene::mesh_renderer>( e, mesh );
                    entities.push_back( e );
                }
                pipeline = create_pipeline( app::standard_pipeline );
                gpu.apply( scene.extract_changes() );
                upload();
            }

            // 1 つのエンティティを x に動かす
            void move( entt::entity e, float x )
            {
                scene.registry().patch<scene::transform>( e, [ x ]( scene::transform& t ) { t.position.x = x; } );
            }

            struct upload_result
            {
                u64 bytes = 0;     // 送ったバイト数
                int updates = 0;   // update_buffer の回数
            };

            // 常駐描画シーンの書き込み(ne.scene_upload と同じく、書く先を copy_dest にしてから)
            upload_result upload()
            {
                std::vector<rhi::resource_barrier> to_copy;
                std::vector<rhi::resource_barrier> to_common;
                gpu.upload_targets( [ & ]( rhi::buffer_handle b ) {
                    to_copy.push_back( rhi::resource_barrier::transition( b, rhi::resource_state::common, rhi::resource_state::copy_dest ) );
                    to_common.push_back( rhi::resource_barrier::transition( b, rhi::resource_state::copy_dest, rhi::resource_state::common ) );
                } );
                const u64 before = fake.uploaded_bytes;
                rhi::command_context& commands = device->begin_frame();
                commands.barriers( to_copy );
                gpu.upload( commands );
                commands.barriers( to_common );
                device->end_frame();
                const int updates = fake.count( "update " );
                fake.log.clear();
                return { fake.uploaded_bytes - before, updates };
            }

            // renderer_fixture::render() と同じビュー(シーンと平行光源。UI は無し)
            render::render_view view()
            {
                render::render_view v;
                v.camera = render::render_camera::from( glm::lookAt( glm::vec3( 50, 30, 40 ), glm::vec3( 50, 0, -50 ), glm::vec3( 0, 1, 0 ) ),
                                                        math::perspective_reversed_z( glm::radians( 50.0f ), 16.0f / 9.0f, 0.1f ) );
                v.delta_time = 1.0f / 60.0f;
                v.light = sun;
                v.parameters.set( render::scene_source{ &gpu, indirect.get() } );
                v.parameters.set( ui::ui_overlay{ nullptr } );
                v.parameters.set( ui::world_ui_panels{ {} } );
                return v;
            }

            std::vector<entt::entity> entities;
            std::unique_ptr<render::render_pipeline> pipeline;
        };

        void count_upload( state& s, const render_scene::upload_result& uploaded )
        {
            s.count( "upload_bytes", static_cast<double>( uploaded.bytes ) );
            s.count( "updates", static_cast<double>( uploaded.updates ) );
        }

        // 1 つを動かしたフレーム: 差分の取り出し → apply() → upload()
        void gpu_scene_move_one( state& s )
        {
            render_scene r;
            const entt::entity moved = r.entities[ instance_count / 2 ];
            s.measure( [ & ] {
                r.move( moved, s.index() % 2 == 0 ? 1000.0f : -1000.0f );
                r.gpu.apply( r.scene.extract_changes() );
                count_upload( s, r.upload() );
            } );
        }

        // 全部を動かしたフレーム(大量に変わったときに遅くならないか)
        void gpu_scene_move_all( state& s )
        {
            render_scene r;
            s.measure( [ & ] {
                const float x = s.index() % 2 == 0 ? 1000.0f : -1000.0f;
                for( const entt::entity e : r.entities )
                {
                    r.move( e, x );
                }
                r.gpu.apply( r.scene.extract_changes() );
                count_upload( s, r.upload() );
            } );
        }

        // 何も動かないフレーム(前のフレームで動いたものの前の行列の書き戻しが終わった後)
        void gpu_scene_idle( state& s )
        {
            render_scene r;
            s.measure( [ & ] {
                r.gpu.apply( r.scene.extract_changes() );
                count_upload( s, r.upload() );
            } );
        }

        // レンダーグラフの宣言(各機能の build)と compile()。実行はしない
        void graph_build( state& s )
        {
            render_scene r;
            render::rg_resource_pool pool( *r.device );
            render::render_graph graph( *r.device, pool );
            render::rg_blackboard blackboard( graph );
            const render::render_view base = r.view();
            s.measure( [ & ] {
                rhi::command_context& commands = r.device->begin_frame();
                (void)commands;
                graph.reset();
                blackboard.reset();
                render::render_view v = base;
                v.width = r.swap_chain->width();
                v.height = r.swap_chain->height();
                graph.set_scope( "ne.renderer" );
                blackboard.set( render::slots::final_output, graph.import_back_buffer( "back_buffer", *r.swap_chain ) );
                r.pipeline->build( graph, blackboard, v );
                const auto compiled = graph.compile();
                REQUIRE( compiled );
                s.count( "passes", graph.statistics().passes );
                r.device->end_frame();
                r.fake.log.clear();
            } );
        }

        // renderer::render() の 1 フレーム(シーンは動かない)
        void renderer_frame( state& s )
        {
            render_scene r;
            const render::render_view base = r.view();
            s.measure( [ & ] { r.fake.log.clear(); },
                       [ & ] {
                                      render::view_outputs outputs;
                           const u64 constant_bytes = r.fake.constant_buffer_bytes;
                           const u64 root_bytes = r.fake.root_constant_bytes;
                           const u64 view_bytes = r.fake.view_constant_bytes;
                           const auto rendered = r.frame_renderer.render( *r.swap_chain, *r.pipeline, base, &outputs );
                           REQUIRE( rendered );
                           r.pipeline->publish_frame( outputs );
                           s.count( "commands", static_cast<double>( r.fake.log.size() ) );
                           s.count( "constant_bytes", static_cast<double>( r.fake.constant_buffer_bytes - constant_bytes ) );
                           s.count( "root_constant_bytes", static_cast<double>( r.fake.root_constant_bytes - root_bytes ) );
                           s.count( "view_bytes", static_cast<double>( r.fake.view_constant_bytes - view_bytes ) );
                       } );
        }

        const registrar registered[] = {
            { "render/gpu_scene_move_1_of_10000", gpu_scene_move_one },
            { "render/gpu_scene_move_10000_of_10000", gpu_scene_move_all },
            { "render/gpu_scene_idle_10000", gpu_scene_idle },
            { "render/graph_build_standard", graph_build },
            { "render/renderer_frame_standard", renderer_frame },
        };
    }
}
