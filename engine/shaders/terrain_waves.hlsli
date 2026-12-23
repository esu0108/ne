// 水面の波の表(ne::shader::terrain_wave。C++ の terrain::water_waves()・caustics_waves() が作る。決まりは engine/src/terrain/water_waves.h)
// を読むときに、水面の法線(terrain_water.hlsl)と水底の光の網(terrain_caustics.hlsl)が共有するもの
#ifndef NE_TERRAIN_WAVES_HLSLI
#define NE_TERRAIN_WAVES_HLSLI

#include "interop/terrain.h"

// 波 1 つの、位置 xz・時刻 time での傾き(dh/dx, dh/dz)
float2 terrain_wave_slope( ne::shader::terrain_wave wave, float2 xz, float time )
{
    return wave.direction * ( wave.steep * cos( wave.k * dot( wave.direction, xz ) - wave.omega * time + wave.phase ) );
}

#endif
