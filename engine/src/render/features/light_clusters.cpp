// ne.light_clusters(after_opaque など、lighting より前): 点光源・スポットライト(render::local_lights)を、
// 視錐台のクラスタ(ne/interop/light_clusters.h)ごとの一覧に分ける(クラスタードライティング)。
// 光の境界球はビュー空間で CPU が求め、クラスタとの重なりは compute で調べる。
// 書くスロット: light_clusters(光が無いフレームは書かない。ne.lighting は平行光源と環境光だけで描く)
// 確認するための表示は ne.debug.light_clusters(features/debug_view.cpp)

#include "ne/render/builtin_features.h"
#include "render/features/builtin.h"
#include "render/features/common.h"

#include "ne/core/log.h"
#include "ne/render/local_lights.h"
#include "ne/render/slots.h"

#include "interop/light_clusters.h"
#include "ne/interop/light_clusters.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace ne::render::features
{
    namespace
    {
        // 光を GPU の並びにする(スポットの角度の減衰の係数と、クラスタ分けに使うビュー空間の境界球)
        shader::local_light to_gpu( const local_light& light, const glm::mat4& view )
        {
            shader::local_light out = {};
            out.position = light.position;
            out.range = std::max( light.range, 1e-3f );
            out.intensity = light.intensity;
            out.direction = glm::normalize( light.direction );
            glm::vec3 center = light.position;
            float radius = out.range;
            if( light.spot() )
            {
                const float outer = std::clamp( light.outer_angle, 1e-3f, glm::radians( 89.0f ) );
                const float inner = std::clamp( light.inner_angle, 0.0f, outer );
                const float cos_outer = std::cos( outer );
                out.spot_scale = 1.0f / std::max( std::cos( inner ) - cos_outer, 1e-4f );
                out.spot_offset = -cos_outer * out.spot_scale;
                // 円錐を囲む最小の球(半角が 45 度より狭ければ、頂点ではなく軸の途中が中心になる)
                if( outer < glm::radians( 45.0f ) )
                {
                    radius = out.range / ( 2.0f * cos_outer );
                    center = light.position + out.direction * radius;
                }
            }
            else
            {
                out.spot_scale = 0.0f;
                out.spot_offset = 1.0f;
            }
            out.view_center = glm::vec3( view * glm::vec4( center, 1.0f ) );
            out.cull_radius = radius;
            return out;
        }

        class light_clusters_feature final : public render_feature
        {
        public:
            explicit light_clusters_feature( rhi::unique_pipeline pipeline ) : m_pipeline( std::move( pipeline ) ) {}

            void parameters( parameter_list& list ) override
            {
                list.add( "distance", m_distance, 1.0f, 100000.0f );   // 段に分ける距離(これより先は最後の段)
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const local_lights& all = view.parameters.get<local_lights>();
                const std::span<const local_light> lights = all.gpu_lights();   // 番号 = GPU の光の番号
                if( lights.empty() )
                {
                    return;
                }
                if( all.truncated() && !m_warned_count )
                {
                    log_warning( "点光源とスポットライトが {} 個あります。使うのは {} 個までです", all.lights.size(), shader::max_local_lights );
                    m_warned_count = true;
                }
                const std::size_t count = lights.size();

                const float near_plane = view.camera.near_plane();
                const glm::vec2 slice = shader::light_cluster_slice_params( near_plane, std::max( m_distance, near_plane * 2.0f ) );
                const shader::light_cluster_header header{
                    .light_count = static_cast<u32>( count ), .near_plane = near_plane, .slice_scale = slice.x, .slice_bias = slice.y };

                // 見出しと光は続けて並ぶので、1 回で送る
                std::vector<std::byte> upload( sizeof( header ) + count * sizeof( shader::local_light ) );
                std::memcpy( upload.data(), &header, sizeof( header ) );
                for( std::size_t i = 0; i < count; ++i )
                {
                    const shader::local_light gpu = to_gpu( lights[ i ], view.camera.view );
                    std::memcpy( upload.data() + sizeof( header ) + i * sizeof( gpu ), &gpu, sizeof( gpu ) );
                }

                struct upload_data
                {
                    rg_buffer clusters;
                };
                const upload_data& uploaded = graph.add_pass<upload_data>(
                    "light_clusters.upload", queue_type::graphics,
                    [ & ]( rg_builder& builder, upload_data& d ) {
                        d.clusters = builder.write( builder.create_buffer( "light_clusters", { shader::light_clusters_size } ), rg_access::copy_dest );
                    },
                    [ bytes = std::move( upload ) ]( const upload_data& d, rg_context& context ) {
                        context.commands().update_buffer( context.buffer( d.clusters ), 0, bytes );
                    } );

                struct cull_data
                {
                    rg_buffer clusters;
                };
                const shader::light_cull_constants constants{ .last_far = 1e30f };
                const cull_data& culled = graph.add_pass<cull_data>(
                    "light_clusters.cull", queue_type::graphics,
                    [ & ]( rg_builder& builder, cull_data& d ) { d.clusters = builder.write( uploaded.clusters ); },
                    [ pipeline = m_pipeline.get(), constants ]( const cull_data& d, rg_context& context ) {
                        bind_compute( context, pipeline, constants, { context.uav( d.clusters ) } ).dispatch( rhi::group_count( shader::light_cluster_count, shader::light_cluster_group_size ) );
                    } );

                blackboard.set( slots::light_clusters, culled.clusters );
            }

        private:
            rhi::unique_pipeline m_pipeline;
            float m_distance = 500.0f;
            bool m_warned_count = false;
        };
    }

    static feature_result create_light_clusters( const feature_context& context )
    {
        auto pipeline = context.create_compute_pipeline( "ne.light_cull.cs" );
        if( !pipeline )
        {
            return pipeline.error();
        }
        return std::make_unique<light_clusters_feature>( std::move( pipeline ).value() );
    }
}

namespace ne::render
{
    const feature_type builtin::light_clusters{ "ne.light_clusters", &features::create_light_clusters, { render_phase::after_opaque } };
}
