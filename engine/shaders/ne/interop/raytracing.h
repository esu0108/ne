// レイトレーシングのシーンの表(C++ は render::rg_raytracing_scene::bind() が作り、シェーダーは ne/raytracing.hlsli で読む)
#ifndef NE_INTEROP_RAYTRACING_H
#define NE_INTEROP_RAYTRACING_H

#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        // レイを飛ばして当たった面を読むためのバインドレス番号(ルート定数に入れる)。TLAS はスロット scene_tlas、
        // ほかは常駐描画シーンのバッファ(gpu_scene::draw_tables)
        struct raytracing_scene
        {
            uint tlas;              // g_acceleration_structures の番号
            uint instances;         // shader::instance
            uint instance_meshes;   // u32(下位 24bit がメッシュ番号)
            uint mesh_draws;        // shader::mesh_draws
            uint groups;            // shader::draw_group
            uint instance_deforms;  // shader::instance_deform(変形するインスタンスは、変形済みの頂点を読む)
        };
        NE_SHADER_SIZE( raytracing_scene, 24 );

        // TLAS のインスタンスのマスク(InstanceInclusionMask)。ベイク(ライトプローブ・ライトマップ)は静的な物だけに当てる
        static const uint raytracing_mask_static = 0x01;
        static const uint raytracing_mask_dynamic = 0x02;   // 静的でない(動く)物。scene_raytracing_settings::dynamic_objects
        static const uint raytracing_mask_all = 0xFF;
    }
}

#endif
