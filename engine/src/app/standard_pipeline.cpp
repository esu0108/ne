#include "ne/app/standard_pipeline.h"

#include "ne/app/environment_module.h"
#include "ne/app/ddgi_module.h"
#include "ne/app/irradiance_volume_module.h"
#include "ne/app/lightmap_module.h"
#include "ne/app/particle_module.h"

#include "ne/render/builtin_features.h"
#include "ne/ui/render_feature.h"

namespace ne::app
{
    void register_standard_features( render::feature_registry& registry )
    {
        using namespace render;
        for( const feature_type* type : {
                 &builtin::scene_upload,
                 &builtin::scene_raytracing,
                 &builtin::gbuffer,
                 &builtin::gtao,
                 &builtin::directional_shadows,
                 &builtin::light_clusters,
                 &builtin::local_shadows,
                 &builtin::ddgi,
                 &builtin::lightmaps,
                 &builtin::irradiance_volume,
                 &builtin::reflections,
                 &builtin::lighting,
                 &builtin::environment_background,
                 &builtin::atmosphere,
                 &builtin::taa,
                 &builtin::particles,
                 &builtin::bloom,
                 &builtin::exposure,
                 &builtin::tonemap,
                 &builtin::debug_draw,
                 &builtin::output,
                 &ui::feature,
                 &builtin::compose,
             } )
        {
            registry.add( *type );
        }
    }

    void register_builtin_features( render::feature_registry& registry )
    {
        render::register_builtin_features( registry );
        registry.add( ui::feature );
    }

    void register_ui_features( render::feature_registry& registry )
    {
        using namespace render;
        for( const feature_type* type : { &builtin::background, &builtin::output, &ui::feature, &builtin::compose } )
        {
            registry.add( *type );
        }
    }

    void register_material_preview_features( render::feature_registry& registry )
    {
        using namespace render;
        for( const feature_type* type : { &builtin::material_preview, &builtin::environment_background, &builtin::tonemap, &builtin::output } )
        {
            registry.add( *type );
        }
    }

    void register_mesh_preview_features( render::feature_registry& registry )
    {
        using namespace render;
        for( const feature_type* type :
             { &builtin::mesh_preview, &builtin::environment_background, &builtin::tonemap, &builtin::debug_draw, &builtin::output } )
        {
            registry.add( *type );
        }
    }

    std::vector<const module_type*> standard_modules()
    {
        return { &environment_module::type, &ddgi_module::type, &lightmap_module::type, &irradiance_volume_module::type, &particle_module::type };
    }
}
