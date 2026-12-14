// ne.scene_upload(prepare): 常駐描画シーンの変化した部分を GPU へ書き込み、スキンのあるインスタンスをスキニングする

#include "ne/render/builtin_features.h"
#include "render/features/builtin.h"

#include "ne/render/gpu_scene.h"

#include "ne/interop/deform.h"

#include <vector>

namespace ne::render::features
{
    namespace
    {
        class scene_upload_feature final : public render_feature
        {
        public:
            explicit scene_upload_feature( rhi::unique_pipeline deform ) : m_deform_pipeline( std::move( deform ) ) {}

            void build( render_graph& graph, rg_blackboard&, const render_view& view ) override
            {
                gpu_scene* gpu = view.parameters.get<scene_source>().scene;
                if( !gpu )
                {
                    return;
                }
                m_targets.clear();
                gpu->upload_targets( [ this ]( rhi::buffer_handle buffer ) { m_targets.push_back( buffer ); } );
                if( !m_targets.empty() )
                {
                    struct pass_data
                    {
                    };
                    graph.add_pass<pass_data>(
                        "gpu_scene.upload", queue_type::graphics,
                        [ & ]( rg_builder& builder, pass_data& ) {
                            for( const rhi::buffer_handle buffer : m_targets )
                            {
                                builder.write( graph.import_buffer( "gpu_scene", buffer ), rg_access::copy_dest );
                            }
                        },
                        [ gpu ]( const pass_data&, rg_context& context ) { gpu->upload( context.commands() ); } );
                }
                if( view.parameters.get<scene_source>().deform )   // 変形はフレームに 1 回(後で描くビューは結果を読む)
                {
                    add_deform_pass( graph, *gpu );
                }
            }

        private:
            // 変形するメッシュごとに1回の dispatch(X が頂点、Y がインスタンス。ブレンドシェイプとスキニング)。描くパスは結果を読む
            void add_deform_pass( render_graph& graph, const gpu_scene& gpu )
            {
                const std::span<const gpu_scene::deform_batch> batches = gpu.deform_batches();
                if( batches.empty() )
                {
                    return;
                }
                const gpu_scene::draw_tables tables = gpu.tables();
                struct pass_data
                {
                    rg_buffer palettes;
                    rg_buffer jobs;
                    rg_buffer weights;
                    rg_buffer positions;
                    rg_buffer attributes;
                };
                graph.add_pass<pass_data>(
                    "gpu_scene.deform", queue_type::graphics,
                    [ & ]( rg_builder& builder, pass_data& data ) {
                        data.palettes = builder.read( graph.import_buffer( "gpu_scene.skin_palettes", gpu.skin_palettes() ) );
                        data.jobs = builder.read( graph.import_buffer( "gpu_scene.deform_jobs", gpu.deform_jobs() ) );
                        data.weights = builder.read( graph.import_buffer( "gpu_scene.morph_weights", gpu.morph_weights() ) );
                        data.positions = builder.write( graph.import_buffer( "gpu_scene.deformed_positions", tables.deformed_positions ) );
                        data.attributes = builder.write( graph.import_buffer( "gpu_scene.deformed_attributes", tables.deformed_attributes ) );
                    },
                    [ pipeline = m_deform_pipeline.get(), scene_pointer = &gpu ]( const pass_data& data, rg_context& context ) {
                        rhi::command_context& commands = context.commands();
                        const rhi::buffer_handle uavs[] = { context.buffer( data.positions ), context.buffer( data.attributes ) };
                        commands.set_pipeline( pipeline );
                        commands.set_unordered_access( uavs );
                        const auto index_of = [ & ]( rhi::buffer_handle buffer ) {
                            return buffer ? context.device().bindless_index( buffer ) : shader::invalid_index;
                        };
                        for( const gpu_scene::deform_batch& batch : scene_pointer->deform_batches() )
                        {
                            commands.set_constants( shader::deform_constants{ .vertex_count = batch.vertex_count,
                                                                                .first_job = batch.first_job,
                                                                                .positions = index_of( batch.positions ),
                                                                                .attributes = index_of( batch.attributes ),
                                                                                .skin = index_of( batch.skin ),
                                                                                .palettes = context.bindless( data.palettes ),
                                                                                .jobs = context.bindless( data.jobs ),
                                                                                .morph_ranges = index_of( batch.morph_ranges ),
                                                                                .morph_deltas = index_of( batch.morph_deltas ),
                                                                                .morph_weights = context.bindless( data.weights ) } );
                            commands.dispatch( rhi::group_count( batch.vertex_count, shader::deform_group_size ), batch.job_count );
                        }
                    } );
            }

            rhi::unique_pipeline m_deform_pipeline;
            std::vector<rhi::buffer_handle> m_targets;   // フレームごとに使い回す
        };
    }

    static feature_result create_scene_upload( const feature_context& context )
    {
        auto deform = context.create_compute_pipeline( "ne.deform.cs" );
        if( !deform )
        {
            return deform.error();
        }
        return std::make_unique<scene_upload_feature>( std::move( deform ).value() );
    }
}

namespace ne::render
{
    const feature_type builtin::scene_upload{ "ne.scene_upload", &features::create_scene_upload, { render_phase::prepare } };
}
