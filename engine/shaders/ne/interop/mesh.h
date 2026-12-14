// GPU に転送したメッシュの頂点(render::gpu_mesh の positions / attributes バッファ)。
// .nmesh の VPOS / VATR チャンク(asset::mesh_format)をそのまま転送するので、並びはそれと同じ(gpu_mesh.cpp で確認する)。
#ifndef NE_INTEROP_MESH_H
#define NE_INTEROP_MESH_H

#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        // positions: float3 × 頂点数

        // attributes: 頂点ごとの属性
        struct vertex_attributes
        {
            float3 normal;
            float4 tangent;   // w は従法線の向き(±1)
            float2 uv;
        };
        NE_SHADER_SIZE( vertex_attributes, 36 );
    }
}

#endif
