// ne.scene_raytracing(prepare。ne.scene_upload の後): インスタンスの TLAS とメッシュの BLAS を作り(静的な物は変わったときだけ、
// 動く物を入れていれば TLAS は毎フレーム。dynamic_objects)、
// スロット scene_tlas(と、BLAS がそろったフレームは scene_tlas_complete)に書く(DXR 1.1 に対応していなければ何もしない)。
// 中身は render::scene_raytracing

#include "ne/render/builtin_features.h"
#include "render/features/builtin.h"

#include "ne/render/gpu_scene.h"
#include "ne/render/scene_raytracing.h"
#include "ne/render/slots.h"

namespace ne::render::features
{
    namespace
    {
        class scene_raytracing_feature final : public render_feature
        {
        public:
            explicit scene_raytracing_feature( rhi::device& device ) : m_raytracing( device ) {}

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const gpu_scene* gpu = view.parameters.get<scene_source>().scene;
                if( !gpu )
                {
                    return;
                }
                const rg_scene_tlas built = m_raytracing.add_passes( graph, *gpu );
                if( !built.tlas )
                {
                    return;
                }
                blackboard.set( slots::scene_tlas, built.tlas );
                if( built.complete )
                {
                    blackboard.set( slots::scene_tlas_complete, built.tlas );
                }
            }

            void parameters( parameter_list& list ) override
            {
                scene_raytracing_settings& settings = m_raytracing.settings();
                list.add( "max_blas_builds", settings.max_blas_builds, 0u, 1024u );
                list.add( "max_blas_triangles", settings.max_blas_triangles, 0u, 1u << 26 );
                list.add( "dynamic_objects", settings.dynamic_objects );
                list.add( "deformed_objects", settings.deformed_objects );
                list.add( "deformed_rebuild_frames", settings.deformed_rebuild_frames, 0u, 1000u );
            }

        private:
            scene_raytracing m_raytracing;
        };
    }

    static feature_result create_scene_raytracing( const feature_context& context )
    {
        return std::make_unique<scene_raytracing_feature>( context.device );
    }
}

namespace ne::render
{
    const feature_type builtin::scene_raytracing{ "ne.scene_raytracing", &features::create_scene_raytracing, { render_phase::prepare } };
}
