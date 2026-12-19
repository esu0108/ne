// ne.pick(prepare 以降のどこでも。ふつうは after_opaque): 画面の点に描かれたインスタンスを調べる(ne/render/picking.h)。
// view.parameters の render::picking の要求について、
//   1. 要求ごとの「その画素だけをコピーする視錐台」で、まとめて 1 回カリング(pick.cull_*。視点 = 要求)
//   2. 要求ごとに、1×1 の描く先にスロット + 1 と深度を描く(pick.draw)
//   3. 要求ごとに、読み出して結果の buffer に並べる(pick.resolve)
// を作り、最後に読み戻し用のバッファへコピーする(pick.copy)。読み戻したものは frames_in_flight フレーム後の build() で読み、
// publish() で view_outputs の pick_hits に出す。要求の無いフレームはパスを作らない

#include "ne/render/builtin_features.h"
#include "render/features/builtin.h"
#include "render/features/common.h"

#include "ne/core/math.h"
#include "ne/render/gpu_scene.h"
#include "ne/render/indirect_renderer.h"
#include "ne/render/picking.h"

#include "interop/pick.h"

#include <algorithm>
#include <array>
#include <cstring>

namespace ne::render
{
    glm::mat4 pick_matrix( glm::vec2 pixel, glm::vec2 viewport ) noexcept
    {
        return math::crop_matrix( pixel, glm::vec2( 1.0f ), viewport );
    }
}

namespace ne::render::features
{
    namespace
    {
        constexpr rhi::format id_format = rhi::format::r32_float;
        constexpr u64 result_bytes = 8;   // u32 のスロット + 1、float の深度

        // 読み戻しを待っている要求(当たった点を求めるのに、要求したときのカメラを覚えておく)
        struct pending_request
        {
            u64 id = 0;
            glm::vec2 ndc = glm::vec2( 0.0f );         // 画素の中心
            glm::mat4 inverse_view_projection = glm::mat4( 1.0f );
        };

        // フレームごと(frame_number() % frames_in_flight)の読み戻し
        struct readback_slot
        {
            rhi::unique_buffer buffer;
            std::vector<pending_request> requests;   // 空なら待っていない
            std::vector<entt::entity> entities;      // 要求したフレームのスロット → エンティティ(読むまでにスロットが使い回されても引ける)
        };

        class pick_feature final : public render_feature
        {
        public:
            pick_feature( rhi::device& device, rhi::unique_pipeline draw, rhi::unique_pipeline resolve,
                          std::array<readback_slot, rhi::frames_in_flight> readbacks )
                : m_device( device ), m_draw( std::move( draw ) ), m_resolve( std::move( resolve ) ), m_slots( std::move( readbacks ) )
            {
            }

            void build( render_graph& graph, rg_blackboard&, const render_view& view ) override
            {
                // このフレームの番号を前に使ったフレームの GPU は終わっているので、そのときコピーしたものを読める
                readback_slot& slot = m_slots[ m_device.frame_number() % rhi::frames_in_flight ];
                if( !slot.requests.empty() )
                {
                    collect( slot );
                    slot.requests.clear();
                }
                const std::span<const pick_request> requests = view.parameters.get<picking>().requests;
                if( requests.empty() )
                {
                    return;
                }
                // 受け付けられないもの(多すぎる・シーンが無い)は、何も当たらなかったことにしてすぐ返す
                const scene_source source = view.parameters.get<scene_source>();
                const std::size_t accepted = source.scene && source.indirect ? std::min<std::size_t>( requests.size(), max_pick_requests ) : 0;
                for( const pick_request& request : requests.subspan( accepted ) )
                {
                    m_hits.push_back( { .id = request.id } );
                }
                if( accepted > 0 )
                {
                    add_passes( graph, view, source, requests.first( accepted ), slot );
                }
            }

            void publish( view_outputs& outputs ) override
            {
                std::vector<pick_hit>& hits = outputs.get<pick_hits>().hits;
                hits.insert( hits.end(), m_hits.begin(), m_hits.end() );
                m_hits.clear();
            }

        private:
            void add_passes( render_graph& graph, const render_view& view, const scene_source& source, std::span<const pick_request> requests,
                             readback_slot& slot )
            {
                const glm::vec2 viewport( static_cast<float>( std::max( view.width, 1u ) ), static_cast<float>( std::max( view.height, 1u ) ) );
                const glm::mat4& camera = view.camera.unjittered_view_projection;
                const glm::mat4 inverse_camera = glm::inverse( camera );
                slot.entities.clear();
                for( const auto& instance : source.scene->instances() )
                {
                    slot.entities.push_back( instance.entity );
                }
                // 要求ごとの 1 画素の視錐台を、まとめて 1 回でカリングする(視点 = 要求)
                std::array<glm::mat4, max_pick_requests> view_projections;
                std::array<cull_view_desc, max_pick_requests> views;
                for( u32 i = 0; i < requests.size(); ++i )
                {
                    const glm::vec2 pixel = requests[ i ].pixel;
                    view_projections[ i ] = pick_matrix( pixel, viewport ) * camera;
                    views[ i ] = { math::extract_frustum( view_projections[ i ] ), { .lod = lod_selection::from( view ) } };
                    slot.requests.push_back( { .id = requests[ i ].id,
                                               .ndc = glm::vec2( 2.0f * ( pixel.x + 0.5f ) / viewport.x - 1.0f, 1.0f - 2.0f * ( pixel.y + 0.5f ) / viewport.y ),
                                               .inverse_view_projection = inverse_camera } );
                }
                const std::vector<indirect_draw_list> lists =
                    source.indirect->add_cull_passes( graph, *source.scene, std::span( views.data(), requests.size() ), "pick" );
                rg_buffer results;
                for( u32 i = 0; i < requests.size(); ++i )
                {
                    results = add_request_passes( graph, source, lists[ i ], view_projections[ i ], i, results );
                }

                struct copy_data
                {
                    rg_buffer results;
                };
                graph.add_pass<copy_data>(
                    "pick.copy", queue_type::graphics,
                    [ & ]( rg_builder& builder, copy_data& d ) {
                        d.results = builder.read( results, rg_access::copy_source );
                        builder.side_effect();   // 読み戻し用のバッファはグラフの外
                    },
                    [ readback = slot.buffer.get(), bytes = requests.size() * result_bytes ]( const copy_data& d, rg_context& context ) {
                        context.commands().copy_buffer( readback, 0, context.buffer( d.results ), 0, bytes );
                    } );
            }

            // 1 つの要求の描くパスと読み出すパス。結果の buffer(index 番目に書く)を返す
            rg_buffer add_request_passes( render_graph& graph, const scene_source& source, const indirect_draw_list& list, const glm::mat4& view_projection,
                                          u32 index, rg_buffer results )
            {
                struct draw_data
                {
                    rg_texture id;
                    rg_texture depth;
                };
                const draw_data& draw = graph.add_pass<draw_data>(
                    "pick.draw", queue_type::graphics,
                    [ & ]( rg_builder& builder, draw_data& d ) {
                        d.id = builder.create_texture( "pick.id", { .width = 1, .height = 1, .format = id_format } );
                        d.depth = builder.create_texture( "pick.depth", { .width = 1, .height = 1, .format = rhi::format::d32_float } );
                        builder.color_target( d.id, rhi::load_op::clear );   // 0 = 何も無い
                        builder.depth_target( d.depth, { .load = rhi::load_op::clear } );
                        if( list )
                        {
                            source.indirect->read( builder, list );
                        }
                    },
                    [ pipeline = m_draw.get(), frame = shader::pick_frame{ .view_projection = view_projection }, list,
                      indirect = source.indirect ]( const draw_data&, rg_context& context ) {
                        if( !list )
                        {
                            return;
                        }
                        context.commands().set_pipeline( pipeline );
                        context.commands().set_constant_buffer( frame );
                        indirect->draw( context, list );   // LOD の切り替え中の組も、捨てずに描く(どちらの LOD でも当たる)
                    } );

                struct resolve_data
                {
                    rg_texture id;
                    rg_texture depth;
                    rg_buffer results;
                };
                const resolve_data& resolve = graph.add_pass<resolve_data>(
                    "pick.resolve", queue_type::graphics,
                    [ & ]( rg_builder& builder, resolve_data& d ) {
                        d.id = builder.read( draw.id );
                        d.depth = builder.read( draw.depth );
                        d.results = builder.write(
                            results ? results : builder.create_buffer( "pick.results", { .size = max_pick_requests * result_bytes } ) );
                    },
                    [ pipeline = m_resolve.get(), index ]( const resolve_data& d, rg_context& context ) {
                        const shader::pick_resolve_constants constants{
                            .id_texture = context.bindless( d.id ), .depth_texture = context.bindless( d.depth ), .index = index, .padding = 0 };
                        bind_compute( context, pipeline, constants, { context.uav( d.results ) } ).dispatch( 1 );
                    } );
                return resolve.results;
            }

            // 読み戻した結果をエンティティと点にする
            void collect( const readback_slot& slot )
            {
                const std::byte* data = m_device.mapped_data( slot.buffer.get() );
                for( std::size_t i = 0; i < slot.requests.size(); ++i )
                {
                    const pending_request& request = slot.requests[ i ];
                    pick_hit hit{ .id = request.id };
                    u32 id = 0;
                    float depth = 0.0f;
                    if( data != nullptr )
                    {
                        std::memcpy( &id, data + i * result_bytes, sizeof( id ) );
                        std::memcpy( &depth, data + i * result_bytes + sizeof( id ), sizeof( depth ) );
                    }
                    // 深度は reversed-Z(0 が無限遠)
                    if( id != 0 && depth > 0.0f && id - 1 < slot.entities.size() )
                    {
                        hit.entity = slot.entities[ id - 1 ];
                        const glm::vec4 world = request.inverse_view_projection * glm::vec4( request.ndc, depth, 1.0f );
                        hit.position = glm::vec3( world ) / world.w;
                    }
                    m_hits.push_back( hit );
                }
            }

            rhi::device& m_device;
            rhi::unique_pipeline m_draw;
            rhi::unique_pipeline m_resolve;
            std::array<readback_slot, rhi::frames_in_flight> m_slots;
            std::vector<pick_hit> m_hits;   // 次の publish() で出す
        };
    }

    static feature_result create_pick( const feature_context& context )
    {
        auto draw = context.create_graphics_pipeline( "ne.pick.vs", "ne.pick.ps",
                                                      { .render_target_formats = { id_format },
                                                        .depth_format = rhi::format::d32_float,
                                                        .depth_test = true,
                                                        .depth_write = true,
                                                        .debug_name = "ne.pick" } );
        if( !draw )
        {
            return draw.error();
        }
        auto resolve = context.create_compute_pipeline( "ne.pick_resolve.cs" );
        if( !resolve )
        {
            return resolve.error();
        }
        std::array<readback_slot, rhi::frames_in_flight> readbacks;
        for( readback_slot& slot : readbacks )
        {
            auto buffer = context.device.create_buffer(
                { .size = max_pick_requests * result_bytes, .usage = rhi::buffer_usage::none, .memory = rhi::memory_type::readback, .debug_name = "ne.pick.readback" } );
            if( !buffer )
            {
                return buffer.error();
            }
            slot.buffer = rhi::unique_buffer( context.device, buffer.value() );
        }
        return std::make_unique<pick_feature>( context.device, std::move( draw ).value(), std::move( resolve ).value(), std::move( readbacks ) );
    }
}

namespace ne::render
{
    const feature_type builtin::pick{ "ne.pick", &features::create_pick };
}
