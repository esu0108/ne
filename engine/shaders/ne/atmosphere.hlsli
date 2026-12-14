// 空と大気の表の引き方(ne/interop/atmosphere.h の散乱を積む関数に渡す lookups)
#ifndef NE_ATMOSPHERE_HLSLI
#define NE_ATMOSPHERE_HLSLI

#include "ne/bindless.hlsli"
#include "ne/interop/atmosphere.h"

float3 ne_atmosphere_sample_transmittance( uint lut, ne::shader::atmosphere::parameters a, float r, float mu )
{
    return g_textures[ lut ].SampleLevel( g_linear_clamp, ne::shader::atmosphere::transmittance_uv( a, r, mu ), 0.0f ).rgb;
}

// 透過率の表だけ(多重散乱は 0。多重散乱の表を作るとき)
struct ne_atmosphere_transmittance_lut
{
    uint transmittance_lut;

    float3 transmittance( ne::shader::atmosphere::parameters a, float r, float mu )
    {
        return ne_atmosphere_sample_transmittance( transmittance_lut, a, r, mu );
    }

    float3 multiple_scattering( ne::shader::atmosphere::parameters a, float r, float sun_zenith_cos )
    {
        return float3( 0.0f, 0.0f, 0.0f );
    }
};

// 透過率と多重散乱の表
struct ne_atmosphere_luts
{
    uint transmittance_lut;
    uint multiple_scattering_lut;

    float3 transmittance( ne::shader::atmosphere::parameters a, float r, float mu )
    {
        return ne_atmosphere_sample_transmittance( transmittance_lut, a, r, mu );
    }

    float3 multiple_scattering( ne::shader::atmosphere::parameters a, float r, float sun_zenith_cos )
    {
        const float2 uv = ne::shader::atmosphere::multiple_scattering_uv( a, r, sun_zenith_cos );
        return g_textures[ multiple_scattering_lut ].SampleLevel( g_linear_clamp, uv, 0.0f ).rgb;
    }
};

ne_atmosphere_transmittance_lut ne_make_atmosphere_transmittance_lut( uint transmittance_lut )
{
    ne_atmosphere_transmittance_lut lut;
    lut.transmittance_lut = transmittance_lut;
    return lut;
}

ne_atmosphere_luts ne_make_atmosphere_luts( uint transmittance_lut, uint multiple_scattering_lut )
{
    ne_atmosphere_luts luts;
    luts.transmittance_lut = transmittance_lut;
    luts.multiple_scattering_lut = multiple_scattering_lut;
    return luts;
}

#endif
