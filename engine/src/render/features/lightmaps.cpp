// ne.lightmaps(after_opaque): ライトマップのベイク(ne/render/lightmaps.h)。
// view.parameters の lightmap_bake がある間、render::lightmaps::bake_job の順にページをベイクする:
//   lightmaps.targets → lightmaps.clear → lightmaps.raster → lightmaps.raster_edges(ラスター。1 フレーム)
//   lightmaps.relocate(ページの初めのトレースの前。物に埋まったテクセルをずらす)
//   lightmaps.trace(パストレーシング。経路を samples_per_frame ずつ。スロット scene_tlas_complete が無いフレームは待つ)
//   lightmaps.resolve → lightmaps.denoise × denoise_passes → lightmaps.dilate × dilation → lightmaps.pack(向き)→ lightmaps.encode(色を BC6H)
//   → lightmaps.readback
// 続けて照度のボリュームのプローブ(lightmap_bake::probes)を max_probe_batch 個ずつ:
//   lightmaps.probe_upload(位置)→ lightmaps.probe_clear → lightmaps.probe_trace(経路を probe_samples_per_frame ずつ)→ lightmaps.probe_readback
// 読むスロット: scene_tlas_complete。書くスロットは無い。
// 結果は publish_frame() で lightmap_bake_results に出す(読み戻しは frames_in_flight フレーム後。待つ間は waiting())

#include "ne/render/builtin_features.h"
#include "ne/render/gpu_mesh.h"
#include "ne/render/gpu_scene.h"
#include "ne/render/lightmaps.h"
#include "ne/render/scene_raytracing.h"
#include "ne/render/slots.h"
#include "render/features/bake_lighting.h"
#include "render/features/builtin.h"
#include "render/features/common.h"
#include "render/lightmaps/bake_job.h"

#include "interop/lightmaps.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <iterator>
#include <optional>
#include <vector>

namespace ne::render::features
{
    namespace
    {
        constexpr u32 max_page_resolution = 4096;
        constexpr u64 texel_bytes = 32;     // lightmap_texel / lightmap_accum / lightmap_value
        constexpr u64 probe_position_bytes = 16;   // float4

        // 詰めたもの(BC6H の色と RGBA8 の向き)のバイト数
        u64 packed_size( u32 resolution ) noexcept
        {
            return u64{ shader::lightmap_color_bytes( resolution ) } + shader::lightmap_direction_bytes( resolution );
        }

        // GPU のバッファ(ページの大きさが変わったら作り直す)
        struct page_buffers
        {
            rhi::unique_buffer texels;
            rhi::unique_buffer accum;
            std::array<rhi::unique_buffer, 2> values;   // ピンポン
            rhi::unique_buffer packed;
            rhi::unique_buffer readback;
            u32 resolution = 0;
        };

        result<rhi::unique_buffer> make_buffer( rhi::device& device, u64 size, const char* name, rhi::memory_type memory = rhi::memory_type::gpu )
        {
            const rhi::buffer_usage usage = memory != rhi::memory_type::gpu ? rhi::buffer_usage::none
                                                                            : rhi::buffer_usage::shader_resource | rhi::buffer_usage::unordered_access;
            auto created = device.create_buffer( { .size = size, .usage = usage, .memory = memory, .debug_name = name } );
            if( !created )
            {
                return created.error();
            }
            return rhi::unique_buffer( device, created.value() );
        }

        result<void> ensure_page_buffers( rhi::device& device, page_buffers& buffers, u32 resolution )
        {
            if( buffers.resolution == resolution )
            {
                return {};
            }
            const u64 texels = u64{ resolution } * resolution;
            page_buffers created;
            struct request
            {
                rhi::unique_buffer* buffer;
                u64 size;
                const char* name;
                rhi::memory_type memory;
            };
            for( const request& r : { request{ &created.texels, texels * texel_bytes, "ne.lightmaps.texels", rhi::memory_type::gpu },
                                      request{ &created.accum, texels * texel_bytes, "ne.lightmaps.accum", rhi::memory_type::gpu },
                                      request{ &created.values[ 0 ], texels * texel_bytes, "ne.lightmaps.values0", rhi::memory_type::gpu },
                                      request{ &created.values[ 1 ], texels * texel_bytes, "ne.lightmaps.values1", rhi::memory_type::gpu },
                                      request{ &created.packed, packed_size( resolution ), "ne.lightmaps.packed", rhi::memory_type::gpu },
                                      request{ &created.readback, packed_size( resolution ), "ne.lightmaps.readback", rhi::memory_type::readback } } )
            {
                auto made = make_buffer( device, r.size, r.name, r.memory );
                if( !made )
                {
                    return made.error();
                }
                *r.buffer = std::move( made ).value();
            }
            created.resolution = resolution;
            buffers = std::move( created );
            return {};
        }

        // プローブのバッファ(1 回にベイクする数が増えたら作り直す)
        struct probe_buffers
        {
            rhi::unique_buffer upload;      // 位置(CPU が書く)
            rhi::unique_buffer positions;   // 位置(GPU)
            rhi::unique_buffer accum;
            rhi::unique_buffer readback;
            u32 capacity = 0;
        };

        result<void> ensure_probe_buffers( rhi::device& device, probe_buffers& buffers, u32 capacity )
        {
            if( buffers.capacity >= capacity )
            {
                return {};
            }
            const u64 accum_bytes = u64{ capacity } * sizeof( shader::irradiance_probe_accum );
            probe_buffers created;
            struct request
            {
                rhi::unique_buffer* buffer;
                u64 size;
                const char* name;
                rhi::memory_type memory;
            };
            for( const request& r : { request{ &created.upload, capacity * probe_position_bytes, "ne.lightmaps.probe_upload", rhi::memory_type::upload },
                                      request{ &created.positions, capacity * probe_position_bytes, "ne.lightmaps.probe_positions", rhi::memory_type::gpu },
                                      request{ &created.accum, accum_bytes, "ne.lightmaps.probe_accum", rhi::memory_type::gpu },
                                      request{ &created.readback, accum_bytes, "ne.lightmaps.probe_readback", rhi::memory_type::readback } } )
            {
                auto made = make_buffer( device, r.size, r.name, r.memory );
                if( !made )
                {
                    return made.error();
                }
                *r.buffer = std::move( made ).value();
            }
            created.capacity = capacity;
            buffers = std::move( created );
            return {};
        }

        shader::lightmap_target target_entry( const rhi::device& device, const lightmap_bake_target& target, const gpu_mesh& mesh )
        {
            return { .world = math::to_affine_rows( target.world ),
                     .normal_matrix = math::to_affine_rows( glm::mat4( glm::transpose( glm::inverse( glm::mat3( target.world ) ) ) ) ),
                     .scale_offset = target.scale_offset,
                     .positions = device.bindless_index( mesh.positions ),
                     .attributes = device.bindless_index( mesh.attributes ),
                     .lightmap_uvs = device.bindless_index( mesh.lightmap_uvs ),
                     .indices = device.bindless_index( mesh.indices ),
                     .triangle_count = mesh.lods.front().index_count / 3,
                     .padding0 = 0,
                     .padding1 = 0,
                     .padding2 = 0 };
        }

        // ページの物(読み込み中があれば無し。ライトマップの UV が無い・読めなかった物は入れない)
        std::optional<std::vector<shader::lightmap_target>> page_targets( const rhi::device& device, const lightmap_bake& bake, u32 page )
        {
            std::vector<shader::lightmap_target> out;
            for( const lightmap_bake_target& target : bake.targets )
            {
                if( target.page != page )
                {
                    continue;
                }
                if( target.mesh.state() == asset::asset_state::loading )
                {
                    return std::nullopt;
                }
                const gpu_mesh* mesh = target.mesh.get();
                if( mesh != nullptr && mesh->lightmap_uvs && !mesh->lods.empty() )
                {
                    out.push_back( target_entry( device, target, *mesh ) );
                }
            }
            return out;
        }

        // 平均・ノイズ除去・埋める・詰めるの定数
        shader::lightmap_filter_constants filter_constants( u32 texels, u32 source, u32 resolution, u32 step, const lightmap_bake_settings& settings,
                                                            u32 samples )
        {
            return { .texels = texels,
                     .source = source,
                     .page_size = resolution,
                     .step = step,
                     .sample_count = static_cast<float>( samples ),
                     .inside_ratio = settings.inside_ratio,
                     .padding0 = 0,
                     .padding1 = 0 };
        }

        struct pipelines
        {
            rhi::unique_pipeline clear;
            rhi::unique_pipeline raster;
            rhi::unique_pipeline relocate;
            rhi::unique_pipeline trace;
            rhi::unique_pipeline resolve;
            rhi::unique_pipeline denoise;
            rhi::unique_pipeline dilate;
            rhi::unique_pipeline pack;
            rhi::unique_pipeline encode;
            rhi::unique_pipeline probe_clear;
            rhi::unique_pipeline probe_trace;
        };

        class lightmaps_feature final : public render_feature
        {
        public:
            lightmaps_feature( rhi::device& device, pipelines made ) : m_device( device ), m_pipelines( std::move( made ) ) {}

            void parameters( parameter_list& list ) override
            {
                list.add( "samples", m_settings.samples, 1u, 65536u );
                list.add( "samples_per_frame", m_settings.samples_per_frame, 1u, 256u );
                list.add( "bounces", m_settings.bounces, 1u, 16u );
                list.add( "denoise_passes", m_settings.denoise_passes, 0u, 5u );
                list.add( "dilation", m_settings.dilation, 0u, 16u );
                list.add( "inside_ratio", m_settings.inside_ratio, 0.0f, 1.0f );
                list.add( "probe_samples", m_settings.probe_samples, 1u, 65536u );
                list.add( "probe_samples_per_frame", m_settings.probe_samples_per_frame, 1u, 1024u );
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const lightmap_bake* bake = view.parameters.find<lightmap_bake>();
                if( bake == nullptr || bake->request == 0 )
                {
                    m_job.reset();   // 止める
                    m_request = 0;
                    return;
                }
                if( bake->request != m_request && !start( *bake ) )
                {
                    return;
                }
                if( !m_job || m_job->done() )
                {
                    return;
                }
                collect();
                if( m_job->done() )
                {
                    return;
                }
                const lightmaps::bake_job::step step = m_job->next();
                switch( step.kind )
                {
                case lightmaps::bake_job::stage::raster:
                    add_raster( graph, *bake, step.page );
                    break;
                case lightmaps::bake_job::stage::upload:
                    add_probe_upload( graph, *bake, step.page );
                    break;
                case lightmaps::bake_job::stage::trace:
                    if( step.probes )
                    {
                        add_probe_trace( graph, blackboard, view, step );
                    }
                    else
                    {
                        add_trace( graph, blackboard, view, step );
                    }
                    break;
                case lightmaps::bake_job::stage::finish:
                    if( step.probes )
                    {
                        add_probe_finish( graph );
                    }
                    else
                    {
                        add_finish( graph );
                    }
                    break;
                case lightmaps::bake_job::stage::wait_readback:
                case lightmaps::bake_job::stage::done:
                    report( lightmap_bake_state::baking );
                    break;
                }
            }

            bool waiting() const override { return m_readback_frame.has_value() || !m_results.empty(); }

            void publish_frame( view_outputs& outputs ) override
            {
                if( !m_results.empty() )
                {
                    std::ranges::move( m_results, std::back_inserter( outputs.get<lightmap_bake_results>().results ) );
                    m_results.clear();
                }
            }

        private:
            bool start( const lightmap_bake& bake )
            {
                m_request = bake.request;
                m_job.reset();
                m_readback_frame.reset();
                if( !m_pipelines.trace )
                {
                    fail( "レイトレーシング(DXR 1.1)に対応していないので、ライトマップをベイクできません" );
                    return false;
                }
                if( bake.page_count > 0 )
                {
                    const u32 resolution = std::clamp( bake.page_resolution / 4 * 4, 4u, max_page_resolution );
                    if( auto ready = ensure_page_buffers( m_device, m_buffers, resolution ); !ready )
                    {
                        fail( ready.error().message );
                        return false;
                    }
                }
                const u32 probe_count = static_cast<u32>( bake.probes.size() );
                if( probe_count > 0 )
                {
                    if( auto ready = ensure_probe_buffers( m_device, m_probe_buffers, std::min( probe_count, max_probe_batch ) ); !ready )
                    {
                        fail( ready.error().message );
                        return false;
                    }
                }
                m_job.emplace( lightmaps::bake_job_desc{ .pages = bake.page_count,
                                                         .samples = m_settings.samples,
                                                         .samples_per_frame = m_settings.samples_per_frame,
                                                         .probe_batches = ( probe_count + max_probe_batch - 1 ) / max_probe_batch,
                                                         .probe_samples = m_settings.probe_samples,
                                                         .probe_samples_per_frame = m_settings.probe_samples_per_frame } );
                m_probe_total = probe_count;
                if( m_job->done() )
                {
                    report( lightmap_bake_state::finished );
                }
                return true;
            }

            void report( lightmap_bake_state state, std::optional<lightmap_page_values> values = std::nullopt )
            {
                m_results.push_back( { .request = m_request,
                                       .state = state,
                                       .page = m_job ? m_job->page() : 0,
                                       .page_count = m_job ? m_job->page_count() : 0,
                                       .progress = m_job ? m_job->progress() : 0.0f,
                                       .values = std::move( values ),
                                       .error = {} } );
            }

            void fail( std::string message )
            {
                m_results.push_back( { .request = m_request, .state = lightmap_bake_state::failed, .error = std::move( message ) } );
                m_job.reset();
            }

            // 読み戻したページかプローブのまとまり(コピーしてから frames_in_flight フレーム後。GPU はもう書き終えている)
            void collect()
            {
                if( !m_readback_frame || m_device.frame_number() < *m_readback_frame + rhi::frames_in_flight )
                {
                    return;
                }
                m_readback_frame.reset();
                if( m_job->probes() )
                {
                    collect_probes();
                    return;
                }
                const u32 resolution = m_buffers.resolution;
                const std::byte* data = m_device.mapped_data( m_buffers.readback.get() );
                if( data == nullptr )
                {
                    fail( "ライトマップを読み戻せませんでした" );
                    return;
                }
                lightmap_page_values values{ .page = m_job->page(), .resolution = resolution };
                const std::size_t color_bytes = shader::lightmap_color_bytes( resolution );
                values.color.assign( data, data + color_bytes );
                values.direction.assign( data + color_bytes, data + packed_size( resolution ) );
                m_job->page_read();
                report( m_job->done() ? lightmap_bake_state::finished : lightmap_bake_state::baking, std::move( values ) );
            }

            // 読み戻したプローブの集計を、SH(見本の数で割って全方向の立体角 4π を掛ける)と裏の割合にする
            void collect_probes()
            {
                const std::byte* data = m_device.mapped_data( m_probe_buffers.readback.get() );
                if( data == nullptr )
                {
                    fail( "プローブの値を読み戻せませんでした" );
                    return;
                }
                const u32 first = m_job->batch() * max_probe_batch;
                const u32 count = std::min( m_probe_total - first, max_probe_batch );
                const float samples = static_cast<float>( m_job->sample_count() );
                const float weight = 4.0f * 3.14159265358979f / samples;
                irradiance_probe_values values{ .first = first, .sh = {}, .back_ratio = {} };
                values.sh.resize( count );
                values.back_ratio.resize( count );
                for( u32 i = 0; i < count; ++i )
                {
                    shader::irradiance_probe_accum a;
                    std::memcpy( &a, data + std::size_t( i ) * sizeof( a ), sizeof( a ) );
                    values.sh[ i ] = { .r = a.r * weight, .g = a.g * weight, .b = a.b * weight };
                    values.back_ratio[ i ] = a.back.x / samples;
                }
                m_job->page_read();
                m_results.push_back( { .request = m_request,
                                       .state = m_job->done() ? lightmap_bake_state::finished : lightmap_bake_state::baking,
                                       .page = m_job->page(),
                                       .page_count = m_job->page_count(),
                                       .progress = m_job->progress(),
                                       .values = std::nullopt,
                                       .probes = std::move( values ),
                                       .error = {} } );
            }

            // まとまり batch の位置を送る
            void add_probe_upload( render_graph& graph, const lightmap_bake& bake, u32 batch )
            {
                const u32 first = batch * max_probe_batch;
                const u32 count = std::min( m_probe_total - first, max_probe_batch );
                std::byte* mapped = m_device.mapped_data( m_probe_buffers.upload.get() );
                if( mapped == nullptr || bake.probes.size() < std::size_t( first ) + count )
                {
                    fail( "プローブの位置を送れませんでした" );
                    return;
                }
                for( u32 i = 0; i < count; ++i )
                {
                    const glm::vec4 p( bake.probes[ first + i ], 1.0f );
                    std::memcpy( mapped + std::size_t( i ) * probe_position_bytes, &p, sizeof( p ) );
                }
                m_probe_count = count;
                struct upload_data
                {
                    rg_buffer positions;
                };
                const rg_buffer positions = graph.import_buffer( "lightmaps.probe_positions", m_probe_buffers.positions.get() );
                graph.add_pass<upload_data>(
                    "lightmaps.probe_upload", queue_type::graphics,
                    [ & ]( rg_builder& builder, upload_data& d ) {
                        d.positions = builder.write( positions, rg_access::copy_dest );
                        builder.side_effect();
                    },
                    [ upload = m_probe_buffers.upload.get(), size = u64{ count } * probe_position_bytes ]( const upload_data& d, rg_context& context ) {
                        context.commands().copy_buffer( context.buffer( d.positions ), 0, upload, 0, size );
                    } );
                m_job->advance();
                report( lightmap_bake_state::baking );
            }

            void add_probe_trace( render_graph& graph, rg_blackboard& blackboard, const render_view& view, const lightmaps::bake_job::step& step )
            {
                const scene_source source = view.parameters.get<scene_source>();
                const rg_acceleration_structure tlas = blackboard.find( slots::scene_tlas_complete );
                if( source.scene == nullptr || !tlas )
                {
                    report( lightmap_bake_state::waiting );
                    return;
                }
                const shader::bake_lighting lighting = make_bake_lighting( view );
                const rg_buffer positions = graph.import_buffer( "lightmaps.probe_positions", m_probe_buffers.positions.get() );
                rg_buffer accum = graph.import_buffer( "lightmaps.probe_accum", m_probe_buffers.accum.get() );
                const u32 count = m_probe_count;
                if( step.first_sample == 0 )
                {
                    struct clear_data
                    {
                        rg_buffer accum;
                    };
                    const clear_data& cleared = graph.add_pass<clear_data>(
                        "lightmaps.probe_clear", queue_type::graphics,
                        [ & ]( rg_builder& builder, clear_data& d ) {
                            d.accum = builder.write( accum );
                            builder.side_effect();
                        },
                        [ pipeline = m_pipelines.probe_clear.get(), count ]( const clear_data& d, rg_context& context ) {
                            const shader::irradiance_probe_trace_constants constants{ .probe_count = count };
                            bind_compute( context, pipeline, constants, { context.uav( d.accum ) } )
                                .dispatch( rhi::group_count( count, shader::irradiance_probe_group_size ) );
                        } );
                    accum = cleared.accum;
                }
                struct trace_data
                {
                    rg_raytracing_scene scene;
                    rg_buffer positions;
                    rg_buffer accum;
                };
                graph.add_pass<trace_data>(
                    "lightmaps.probe_trace", queue_type::graphics,
                    [ & ]( rg_builder& builder, trace_data& d ) {
                        d.scene = rg_raytracing_scene::read( builder, graph, *source.scene, tlas );
                        d.positions = builder.read( positions );
                        d.accum = builder.write( accum );
                        builder.side_effect();
                    },
                    [ pipeline = m_pipelines.probe_trace.get(), lighting, count, step, bounces = m_settings.bounces ]( const trace_data& d, rg_context& context ) {
                        const shader::irradiance_probe_trace_constants constants{ .scene = d.scene.bind( context ),
                                                                                  .positions = context.bindless( d.positions ),
                                                                                  .probe_count = count,
                                                                                  .first_sample = step.first_sample,
                                                                                  .samples = step.samples,
                                                                                  .bounces = std::max( bounces, 1u ) };
                        rhi::command_context& commands = bind_compute( context, pipeline, constants, { context.uav( d.accum ) } );
                        commands.set_constant_buffer( lighting );
                        commands.dispatch( rhi::group_count( count, shader::irradiance_probe_group_size ) );
                    } );
                m_job->advance();
                report( lightmap_bake_state::baking );
            }

            void add_probe_finish( render_graph& graph )
            {
                struct copy_data
                {
                    rg_buffer accum;
                };
                const rg_buffer accum = graph.import_buffer( "lightmaps.probe_accum", m_probe_buffers.accum.get() );
                graph.add_pass<copy_data>(
                    "lightmaps.probe_readback", queue_type::graphics,
                    [ & ]( rg_builder& builder, copy_data& d ) {
                        d.accum = builder.read( accum, rg_access::copy_source );
                        builder.side_effect();   // 読み戻しのバッファはグラフの外
                    },
                    [ readback = m_probe_buffers.readback.get(), size = u64{ m_probe_count } * sizeof( shader::irradiance_probe_accum ) ]( const copy_data& d,
                                                                                                                                       rg_context& context ) {
                        context.commands().copy_buffer( readback, 0, context.buffer( d.accum ), 0, size );
                    } );
                m_readback_frame = m_device.frame_number();
                m_job->advance();
                report( lightmap_bake_state::baking );
            }

            void add_raster( render_graph& graph, const lightmap_bake& bake, u32 page )
            {
                std::optional<std::vector<shader::lightmap_target>> targets = page_targets( m_device, bake, page );
                if( !targets )
                {
                    report( lightmap_bake_state::waiting );
                    return;
                }
                const u64 table_bytes = std::max<u64>( targets->size(), 1 ) * sizeof( shader::lightmap_target );
                if( m_table_bytes < table_bytes )
                {
                    auto made = make_buffer( m_device, table_bytes, "ne.lightmaps.targets" );
                    if( !made )
                    {
                        fail( made.error().message );
                        return;
                    }
                    m_table = std::move( made ).value();
                    m_table_bytes = table_bytes;
                }
                const u32 resolution = m_buffers.resolution;
                const rg_buffer table = graph.import_buffer( "lightmaps.targets", m_table.get() );
                const rg_buffer texels = graph.import_buffer( "lightmaps.texels", m_buffers.texels.get() );
                const rg_buffer accum = graph.import_buffer( "lightmaps.accum", m_buffers.accum.get() );
                struct upload_data
                {
                    rg_buffer table;
                };
                const upload_data& upload = graph.add_pass<upload_data>(
                    "lightmaps.targets", queue_type::graphics,
                    [ & ]( rg_builder& builder, upload_data& d ) {
                        d.table = builder.write( table, rg_access::copy_dest );
                        builder.side_effect();
                    },
                    [ copy = *targets ]( const upload_data& d, rg_context& context ) {
                        context.commands().update_buffer( context.buffer( d.table ), 0, std::as_bytes( std::span( copy ) ) );
                    } );
                struct clear_data
                {
                    rg_buffer texels;
                    rg_buffer accum;
                };
                const clear_data& cleared = graph.add_pass<clear_data>(
                    "lightmaps.clear", queue_type::graphics,
                    [ & ]( rg_builder& builder, clear_data& d ) {
                        d.texels = builder.write( texels );
                        d.accum = builder.write( accum );
                        builder.side_effect();
                    },
                    [ pipeline = m_pipelines.clear.get(), resolution ]( const clear_data& d, rg_context& context ) {
                        const shader::lightmap_filter_constants constants{ .page_size = resolution };
                        const u32 groups = rhi::group_count( resolution * resolution, 64 );
                        bind_compute( context, pipeline, constants, { context.uav( d.texels ) } ).dispatch( groups );
                        bind_compute( context, pipeline, constants, { context.uav( d.accum ) } ).dispatch( groups );
                    } );
                rg_buffer written = cleared.texels;
                for( const u32 edges : { 0u, 1u } )
                {
                    written = add_raster_pass( graph, upload.table, written, *targets, resolution, edges );
                }
                m_job->advance();
                report( lightmap_bake_state::baking );
            }

            rg_buffer add_raster_pass( render_graph& graph, rg_buffer table, rg_buffer texels, std::span<const shader::lightmap_target> targets, u32 resolution,
                                       u32 edges )
            {
                std::vector<u32> triangles;
                for( const shader::lightmap_target& t : targets )
                {
                    triangles.push_back( t.triangle_count );
                }
                struct raster_data
                {
                    rg_buffer table;
                    rg_buffer texels;
                };
                const raster_data& data = graph.add_pass<raster_data>(
                    edges != 0 ? "lightmaps.raster_edges" : "lightmaps.raster", queue_type::graphics,
                    [ & ]( rg_builder& builder, raster_data& d ) {
                        d.table = builder.read( table );
                        d.texels = builder.write( texels );
                        builder.side_effect();
                    },
                    [ pipeline = m_pipelines.raster.get(), triangles = std::move( triangles ), resolution, edges ]( const raster_data& d, rg_context& context ) {
                        rhi::command_context& commands = context.commands();
                        commands.set_pipeline( pipeline );
                        const rhi::unordered_access_view uavs[] = { context.uav( d.texels ) };
                        commands.set_unordered_access( uavs );
                        for( u32 i = 0; i < triangles.size(); ++i )
                        {
                            if( triangles[ i ] == 0 )
                            {
                                continue;
                            }
                            commands.set_constants( shader::lightmap_raster_constants{
                                .targets = context.bindless( d.table ), .target = i, .page_size = resolution, .edges = edges } );
                            commands.dispatch( rhi::group_count( triangles[ i ], shader::lightmap_raster_group_size ) );
                        }
                    } );
                return data.texels;
            }

            void add_trace( render_graph& graph, rg_blackboard& blackboard, const render_view& view, const lightmaps::bake_job::step& step )
            {
                const scene_source source = view.parameters.get<scene_source>();
                const rg_acceleration_structure tlas = blackboard.find( slots::scene_tlas_complete );
                if( source.scene == nullptr || !tlas )
                {
                    report( lightmap_bake_state::waiting );   // 静的な物の加速構造がそろうのを待つ
                    return;
                }
                const shader::bake_lighting lighting = make_bake_lighting( view );
                const rg_buffer texels = graph.import_buffer( "lightmaps.texels", m_buffers.texels.get() );
                const rg_buffer accum = graph.import_buffer( "lightmaps.accum", m_buffers.accum.get() );
                if( step.first_sample == 0 )
                {
                    add_relocate( graph, *source.scene, tlas, texels );
                }
                struct trace_data
                {
                    rg_raytracing_scene scene;
                    rg_buffer texels;
                    rg_buffer accum;
                };
                graph.add_pass<trace_data>(
                    "lightmaps.trace", queue_type::graphics,
                    [ & ]( rg_builder& builder, trace_data& d ) {
                        d.scene = rg_raytracing_scene::read( builder, graph, *source.scene, tlas );
                        d.texels = builder.read( texels );
                        d.accum = builder.write( accum );
                        builder.side_effect();
                    },
                    [ pipeline = m_pipelines.trace.get(), lighting, resolution = m_buffers.resolution, step,
                      bounces = m_settings.bounces ]( const trace_data& d, rg_context& context ) {
                        const shader::lightmap_trace_constants constants{ .scene = d.scene.bind( context ),
                                                                          .texels = context.bindless( d.texels ),
                                                                          .page_size = resolution,
                                                                          .first_sample = step.first_sample,
                                                                          .samples = step.samples,
                                                                          .bounces = std::max( bounces, 1u ) };
                        rhi::command_context& commands = bind_compute( context, pipeline, constants, { context.uav( d.accum ) } );
                        commands.set_constant_buffer( lighting );
                        dispatch_pixels( commands, resolution, resolution, shader::lightmap_group_size );
                    } );
                m_job->advance();
                report( lightmap_bake_state::baking );
            }

            // 物に埋まったテクセルをずらす(ページの初めに 1 回。加速構造が要るのでトレースと同じフレーム)
            void add_relocate( render_graph& graph, const gpu_scene& resident, rg_acceleration_structure tlas, rg_buffer texels )
            {
                struct relocate_data
                {
                    rg_raytracing_scene scene;
                    rg_buffer texels;
                };
                graph.add_pass<relocate_data>(
                    "lightmaps.relocate", queue_type::graphics,
                    [ & ]( rg_builder& builder, relocate_data& d ) {
                        d.scene = rg_raytracing_scene::read( builder, graph, resident, tlas );
                        d.texels = builder.write( texels );
                    },
                    [ pipeline = m_pipelines.relocate.get(), resolution = m_buffers.resolution ]( const relocate_data& d, rg_context& context ) {
                        const shader::lightmap_relocate_constants constants{
                            .scene = d.scene.bind( context ), .page_size = resolution, .padding0 = 0, .padding1 = 0 };
                        rhi::command_context& commands = bind_compute( context, pipeline, constants, { context.uav( d.texels ) } );
                        dispatch_pixels( commands, resolution, resolution, shader::lightmap_group_size );
                    } );
            }

            // 1 回のフィルタ(source → 書く先)
            rg_buffer add_filter( render_graph& graph, const char* name, rhi::pipeline_handle pipeline, rg_buffer texels, rg_buffer source, rg_buffer target,
                                  u32 step )
            {
                struct filter_data
                {
                    rg_buffer texels;
                    rg_buffer source;
                    rg_buffer target;
                };
                const filter_data& data = graph.add_pass<filter_data>(
                    name, queue_type::graphics,
                    [ & ]( rg_builder& builder, filter_data& d ) {
                        d.texels = builder.read( texels );
                        d.source = builder.read( source );
                        d.target = builder.write( target );
                    },
                    [ pipeline, step, resolution = m_buffers.resolution, settings = m_settings, samples = m_job->sample_count() ]( const filter_data& d,
                                                                                                                                rg_context& context ) {
                        const shader::lightmap_filter_constants constants =
                            filter_constants( context.bindless( d.texels ), context.bindless( d.source ), resolution, step, settings, samples );
                        dispatch_pixels( bind_compute( context, pipeline, constants, { context.uav( d.target ) } ), resolution, resolution,
                                         shader::lightmap_group_size );
                    } );
                return data.target;
            }

            // 色を BC6H にする(1 スレッド 1 ブロック)
            rg_buffer add_encode( render_graph& graph, rg_buffer source, rg_buffer packed )
            {
                struct encode_data
                {
                    rg_buffer source;
                    rg_buffer packed;
                };
                const encode_data& data = graph.add_pass<encode_data>(
                    "lightmaps.encode", queue_type::graphics,
                    [ & ]( rg_builder& builder, encode_data& d ) {
                        d.source = builder.read( source );
                        d.packed = builder.write( packed );
                    },
                    [ pipeline = m_pipelines.encode.get(), resolution = m_buffers.resolution ]( const encode_data& d, rg_context& context ) {
                        const shader::lightmap_filter_constants constants{ .source = context.bindless( d.source ), .page_size = resolution };
                        dispatch_pixels( bind_compute( context, pipeline, constants, { context.uav( d.packed ) } ), resolution / 4, resolution / 4,
                                         shader::lightmap_group_size );
                    } );
                return data.packed;
            }

            void add_finish( render_graph& graph )
            {
                const rg_buffer texels = graph.import_buffer( "lightmaps.texels", m_buffers.texels.get() );
                const rg_buffer accum = graph.import_buffer( "lightmaps.accum", m_buffers.accum.get() );
                std::array<rg_buffer, 2> values = { graph.import_buffer( "lightmaps.values0", m_buffers.values[ 0 ].get() ),
                                                    graph.import_buffer( "lightmaps.values1", m_buffers.values[ 1 ].get() ) };
                u32 current = 0;
                values[ 0 ] = add_filter( graph, "lightmaps.resolve", m_pipelines.resolve.get(), texels, accum, values[ 0 ], 1 );
                const auto next = [ & ]( const char* name, rhi::pipeline_handle pipeline, u32 step ) {
                    values[ 1 - current ] = add_filter( graph, name, pipeline, texels, values[ current ], values[ 1 - current ], step );
                    current = 1 - current;
                };
                for( u32 i = 0; i < m_settings.denoise_passes; ++i )
                {
                    next( "lightmaps.denoise", m_pipelines.denoise.get(), 1u << i );
                }
                for( u32 i = 0; i < m_settings.dilation; ++i )
                {
                    next( "lightmaps.dilate", m_pipelines.dilate.get(), 1 );
                }
                rg_buffer packed = add_filter( graph, "lightmaps.pack", m_pipelines.pack.get(), texels, values[ current ],
                                               graph.import_buffer( "lightmaps.packed", m_buffers.packed.get() ), 1 );
                packed = add_encode( graph, values[ current ], packed );
                struct copy_data
                {
                    rg_buffer packed;
                };
                const u64 size = packed_size( m_buffers.resolution );
                graph.add_pass<copy_data>(
                    "lightmaps.readback", queue_type::graphics,
                    [ & ]( rg_builder& builder, copy_data& d ) {
                        d.packed = builder.read( packed, rg_access::copy_source );
                        builder.side_effect();   // 読み戻しのバッファはグラフの外
                    },
                    [ readback = m_buffers.readback.get(), size ]( const copy_data& d, rg_context& context ) {
                        context.commands().copy_buffer( readback, 0, context.buffer( d.packed ), 0, size );
                    } );
                m_readback_frame = m_device.frame_number();
                m_job->advance();
                report( lightmap_bake_state::baking );
            }

            rhi::device& m_device;
            pipelines m_pipelines;
            lightmap_bake_settings m_settings;
            page_buffers m_buffers;
            probe_buffers m_probe_buffers;
            u32 m_probe_total = 0;   // ベイクするプローブの数
            u32 m_probe_count = 0;   // 今のまとまりのプローブの数
            rhi::unique_buffer m_table;
            u64 m_table_bytes = 0;
            u64 m_request = 0;
            std::optional<lightmaps::bake_job> m_job;
            std::optional<u64> m_readback_frame;   // 読み戻しをコピーしたフレーム
            std::vector<lightmap_bake_result> m_results;
        };
    }

    static feature_result create_lightmaps( const feature_context& context )
    {
        pipelines made;
        const std::array<std::pair<rhi::unique_pipeline*, std::string_view>, 11> all = { {
            { &made.clear, "ne.lightmap_clear.cs" },
            { &made.raster, "ne.lightmap_raster.cs" },
            { &made.relocate, "ne.lightmap_relocate.cs" },
            { &made.trace, "ne.lightmap_trace.cs" },
            { &made.resolve, "ne.lightmap_resolve.cs" },
            { &made.denoise, "ne.lightmap_denoise.cs" },
            { &made.dilate, "ne.lightmap_dilate.cs" },
            { &made.pack, "ne.lightmap_pack.cs" },
            { &made.encode, "ne.lightmap_encode.cs" },
            { &made.probe_clear, "ne.irradiance_probe_clear.cs" },
            { &made.probe_trace, "ne.irradiance_probe_trace.cs" },
        } };
        // どれもシェーダーモデル 6.5(レイトレーシングと同じファイル)なので、DXR 1.1 に対応しているときだけ作る(trace が無ければベイクできない)
        if( context.device.caps().inline_raytracing() )
        {
            for( const auto& [ pipeline, name ] : all )
            {
                auto created = context.create_compute_pipeline( name );
                if( !created )
                {
                    return created.error();
                }
                *pipeline = std::move( created ).value();
            }
        }
        return std::make_unique<lightmaps_feature>( context.device, std::move( made ) );
    }
}

namespace ne::render
{
    const feature_type builtin::lightmaps{ "ne.lightmaps", &features::create_lightmaps, { render_phase::after_opaque } };
}
