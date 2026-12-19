// 地形の描画の機能を登録する(ne/terrain/render_features.h)。機能ごとのファイルは terrain_feature.cpp(ne.terrain・ne.terrain_shadows)・
// terrain_grass_feature.cpp・terrain_water_feature.cpp・terrain_waterfalls_feature.cpp・terrain_canopy_feature.cpp・water_simulation_feature.cpp・
// foliage_features.cpp。共有するものは terrain_draw.h

#include "ne/terrain/render_features.h"

namespace ne::terrain
{
    void register_features( render::feature_registry& registry )
    {
        registry.add( terrain_feature );
        registry.add( terrain_grass_feature );
        registry.add( terrain_shadows_feature );
        registry.add( terrain_water_feature );
        registry.add( terrain_canopy_feature );
        registry.add( terrain_waterfalls_feature );
        registry.add( terrain_water_simulation_feature );
        registry.add( foliage_feature );
        registry.add( foliage_shadows_feature );
    }
}
