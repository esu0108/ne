// ne.environment_capture(transparent・post_process): ビューの parameters に environment_capture_request があれば、
// scene_color(線形 HDR、露出をかける前)を読み戻し、frames_in_flight フレーム後に publish_frame() で environment_capture_results に出す
// (app::render_result::frame_outputs。読み戻しを待つ間は waiting() なので、描くものが無くてもフレームが回る)。
// 頼みが無いビューでは何もしない。エディタがシーンのパネルのパイプラインの transparent の最後に足す(ポストプロセスの手前)。
//
//   environment_capture.pack(scene_color → float3 の並び)→ environment_capture.readback(読み戻しのバッファへコピーする)
//
// 読むスロット: scene_color。書くスロットは無い。読み戻しのバッファは頼みごとに作り、読んだら捨てる

#include "ne/render/builtin_features.h"
#include "ne/render/environment_capture.h"
#include "ne/render/slots.h"
#include "render/features/builtin.h"
#include "render/features/common.h"

#include "interop/environment_capture.h"

#include <cstring>
#include <vector>

namespace ne::render::features
{
    namespace
    {
        static_assert( sizeof( glm::vec3 ) == shader::environment_capture_texel_bytes );

        class environment_capture_feature final : public render_feature
        {
        public:
            environment_capture_feature( rhi::device& device, rhi::unique_pipeline pack ) : m_device( device ), m_pack( std::move( pack ) ) {}

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                collect();
                const environment_capture_request* request = view.parameters.find<environment_capture_request>();
                const rg_texture color = blackboard.get( slots::scene_color );
                if( request == nullptr || request->request == 0 || !color )
                {
                    return;
                }
                const rg_texture_desc& desc = graph.desc( color );
                const u64 size = u64{ desc.width } * desc.height * shader::environment_capture_texel_bytes;
                auto buffer = m_device.create_buffer(
                    { .size = size, .usage = rhi::buffer_usage::none, .memory = rhi::memory_type::readback, .debug_name = "ne.environment_capture.readback" } );
                if( !buffer )
                {
                    return;
                }
                pending& p = m_pending.emplace_back( pending{ .face = { .request = request->request, .face = request->face, .width = desc.width, .height = desc.height, .radiance = {} },
                                                              .readback = rhi::unique_buffer( m_device, buffer.value() ),
                                                              .frame = m_device.frame_number() } );

                struct pack_data
                {
                    rg_texture color;
                    rg_buffer packed;
                };
                rg_buffer packed;
                graph.add_pass<pack_data>(
                    "environment_capture.pack", queue_type::graphics,
                    [ & ]( rg_builder& builder, pack_data& d ) {
                        d.color = builder.read( color );
                        d.packed = builder.write( builder.create_buffer( "environment_capture.packed", { size } ) );
                        packed = d.packed;
                    },
                    [ pipeline = m_pack.get(), width = desc.width, height = desc.height ]( const pack_data& d, rg_context& context ) {
                        const shader::environment_capture_constants constants{ .color = context.bindless( d.color ), .width = width, .height = height, .padding0 = 0 };
                        dispatch_pixels( bind_compute( context, pipeline, constants, { context.uav( d.packed ) } ), width, height,
                                         shader::environment_capture_group_size );
                    } );

                struct copy_data
                {
                    rg_buffer packed;
                };
                graph.add_pass<copy_data>(
                    "environment_capture.readback", queue_type::graphics,
                    [ & ]( rg_builder& builder, copy_data& d ) {
                        d.packed = builder.read( packed, rg_access::copy_source );
                        builder.side_effect();   // 読み戻しのバッファはグラフの外
                    },
                    [ readback = p.readback.get(), size ]( const copy_data& d, rg_context& context ) {
                        context.commands().copy_buffer( readback, 0, context.buffer( d.packed ), 0, size );
                    } );
            }

            bool waiting() const override { return !m_pending.empty() || !m_done.empty(); }

            void publish_frame( view_outputs& outputs ) override
            {
                collect();
                if( !m_done.empty() )
                {
                    std::vector<environment_capture_face>& faces = outputs.get<environment_capture_results>().faces;
                    for( environment_capture_face& face : m_done )
                    {
                        faces.push_back( std::move( face ) );
                    }
                    m_done.clear();
                }
            }

        private:
            struct pending
            {
                environment_capture_face face;
                rhi::unique_buffer readback;
                u64 frame = 0;   // コピーしたフレーム
            };

            // コピーしてから frames_in_flight フレーム後(GPU はもう書き終えている)のものを読む
            void collect()
            {
                std::erase_if( m_pending, [ & ]( pending& p ) {
                    if( m_device.frame_number() < p.frame + rhi::frames_in_flight )
                    {
                        return false;
                    }
                    const std::byte* data = m_device.mapped_data( p.readback.get() );
                    if( data != nullptr )
                    {
                        p.face.radiance.resize( std::size_t{ p.face.width } * p.face.height );
                        std::memcpy( p.face.radiance.data(), data, p.face.radiance.size() * sizeof( glm::vec3 ) );
                        m_done.push_back( std::move( p.face ) );
                    }
                    return true;
                } );
            }

            rhi::device& m_device;
            rhi::unique_pipeline m_pack;
            std::vector<pending> m_pending;
            std::vector<environment_capture_face> m_done;
        };
    }

    static feature_result create_environment_capture( const feature_context& context )
    {
        auto pack = context.create_compute_pipeline( "ne.environment_capture.cs" );
        if( !pack )
        {
            return pack.error();
        }
        return std::make_unique<environment_capture_feature>( context.device, std::move( pack ).value() );
    }
}

namespace ne::render
{
    const feature_type builtin::environment_capture{ "ne.environment_capture", &features::create_environment_capture,
                                                     { render_phase::transparent, render_phase::post_process } };
}
