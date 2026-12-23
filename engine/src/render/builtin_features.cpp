#include "ne/render/builtin_features.h"

namespace ne::render
{
    void register_builtin_features( feature_registry& registry )
    {
        for( const feature_type* type : {
                 &builtin::scene_upload,
                 &builtin::scene_raytracing,
                 &builtin::gbuffer,
                 &builtin::background,
                 &builtin::directional_shadows,
                 &builtin::gtao,
                 &builtin::light_clusters,
                 &builtin::local_shadows,
                 &builtin::ddgi,
                 &builtin::lightmaps,
                 &builtin::irradiance_volume,
                 &builtin::reflections,
                 &builtin::lighting,
                 &builtin::forward,
                 &builtin::environment_background,
                 &builtin::atmosphere,
                 &builtin::environment_capture,
                 &builtin::taa,
                 &builtin::particles,
                 &builtin::depth_of_field,
                 &builtin::motion_blur,
                 &builtin::bloom,
                 &builtin::exposure,
                 &builtin::tonemap,
                 &builtin::debug_draw,
                 &builtin::outline,
                 &builtin::output,
                 &builtin::compose,
                 &builtin::pick,
                 &builtin::material_preview,
                 &builtin::mesh_preview,
                 &builtin::debug_ambient_occlusion,
                 &builtin::debug_motion_vectors,
                 &builtin::debug_light_clusters,
                 &builtin::debug_ddgi,
                 &builtin::debug_circle_of_confusion,
                 &builtin::debug_raytrace,
                 &builtin::debug_reflections,
             } )
        {
            registry.add( *type );
        }
    }
}
