// 環境光(IBL)の読み方。並びは ne/asset/environment_format.h。
// - ディフューズ: 照度 ÷ π の SH(9 係数。基底は ne/interop/sh.h で C++ と共有)。ライトプローブも同じ形で持つ
// - スペキュラ: プリフィルタしたキューブマップ(mip = roughness × ( mip の数 − 1 ))と BRDF の表(split-sum)
// 環境の定数は ne::shader::environment_light(ne/interop/environment.h。定数バッファから ne_read_environment() で読む)。環境マップが無ければ(cube が invalid_index)
// 上と下の半球の色を向きの y で混ぜる。光を求める機能(ne/lighting.hlsli)とベイク(ライトプローブ・ライトマップ)が共有する:
// - ne_environment_radiance(): 向きの放射輝度(スペキュラ。roughness の mip)。ne_sky_radiance() は mip 0(何にも当たらなかったレイ)
// - ne_ambient_irradiance() / ne_ambient_irradiance_pair(): 法線の向きの照度 ÷ π(ディフューズ。表面下は裏の向きも)
#ifndef NE_ENVIRONMENT_HLSLI
#define NE_ENVIRONMENT_HLSLI

#include "ne/bindless.hlsli"
#include "ne/interop/environment.h"
#include "ne/interop/sh.h"

// 定数バッファの環境の定数を、ローカルの値として一度だけ読む。光を求めるシェーダーは関数に渡す前にこれを通す:
// 定数バッファの構造体をそのまま関数に渡すと、DXC はフィールドを使う所(分岐ごと・呼び出しごと)で定数を読み直す
// (192 バイトの構造体で、静的な読み込みの命令が倍近くになる)。SH は使う分岐で読む(配列は使う所まで読まない)
ne::shader::environment_light ne_read_environment( ne::shader::environment_light source )
{
    ne::shader::environment_light e;
    e.sky_ambient = source.sky_ambient;
    e.cube = source.cube;
    e.ground_ambient = source.ground_ambient;
    e.brdf_lut = source.brdf_lut;
    e.rotation = source.rotation;
    e.intensity = source.intensity;
    e.max_mip = source.max_mip;
    e.sh = source.sh;
    return e;
}

// 環境を Y 軸の周りに回す(rotation = 回す角度の cos、sin)。ワールドの向きを、環境の中の向きにする
float3 ne_environment_direction( float3 direction, float2 rotation )
{
    return float3( direction.x * rotation.x - direction.z * rotation.y, direction.y, direction.x * rotation.y + direction.z * rotation.x );
}

// ne の向き(右手系)を、キューブマップ(Direct3D の TextureCube の面の決まり。左手系)の向きにする
float3 ne_cube_direction( float3 direction )
{
    return float3( direction.x, direction.y, -direction.z );
}

// 単位の向き n での SH の値(Σ sh[ i ] × Y_i( n )。rgb を使う)。負にはしない
float3 ne_evaluate_sh9( float4 sh[ ne::shader::sh9_count ], float3 n )
{
    const ne::shader::sh9_basis basis = ne::shader::sh9_basis_at( n );
    float3 sum = float3( 0.0f, 0.0f, 0.0f );
    [unroll] for( uint i = 0; i < ne::shader::sh9_count; ++i )
    {
        sum += sh[ i ].rgb * basis.value[ i ];
    }
    return max( sum, 0.0f );
}

// プリフィルタしたキューブマップを、環境の中の向きと roughness で読む
float3 ne_prefiltered_radiance( TextureCube cube, SamplerState linear_sampler, float3 direction, float roughness, float max_mip )
{
    return cube.SampleLevel( linear_sampler, ne_cube_direction( direction ), roughness * max_mip ).rgb;
}

// 向き direction(ワールド)の放射輝度(知覚的な roughness の mip)。環境が無ければ半球の色(地面から空へ向きの y で混ぜる)
float3 ne_environment_radiance( ne::shader::environment_light e, float3 direction, float roughness )
{
    if( e.cube == ne::shader::invalid_index )
    {
        return lerp( e.ground_ambient, e.sky_ambient, direction.y * 0.5f + 0.5f );
    }
    return ne_prefiltered_radiance( g_cube_textures[ e.cube ], g_linear_clamp, ne_environment_direction( direction, e.rotation ), roughness, e.max_mip ) *
           e.intensity;
}

// 空の放射輝度(ベイクのレイが何にも当たらなかった向き。環境マップの mip 0)
float3 ne_sky_radiance( ne::shader::environment_light e, float3 direction )
{
    return ne_environment_radiance( e, direction, 0.0f );
}

// 法線の向きの照度 ÷ π(環境マップの SH。無ければ半球の色)
float3 ne_ambient_irradiance( ne::shader::environment_light e, float3 normal )
{
    if( e.cube == ne::shader::invalid_index )
    {
        return lerp( e.ground_ambient, e.sky_ambient, normal.y * 0.5f + 0.5f );
    }
    return ne_evaluate_sh9( e.sh, ne_environment_direction( normal, e.rotation ) ) * e.intensity;
}

// 表(法線)と裏(−法線)の照度 ÷ π
struct ne_irradiance_pair
{
    float3 front;
    float3 back;   // 求めなければ 0
};

// 環境光の表と裏の照度。裏は back のときだけ求める(表面下。ne_needs_back_irradiance())
ne_irradiance_pair ne_ambient_irradiance_pair( ne::shader::environment_light e, float3 normal, bool back )
{
    ne_irradiance_pair pair;
    pair.front = ne_ambient_irradiance( e, normal );
    pair.back = back ? ne_ambient_irradiance( e, -normal ) : float3( 0.0f, 0.0f, 0.0f );
    return pair;
}

// 共通の BRDF の表(ne/asset/brdf_lut_format.h。x: F0 の係数、y: 加算)
float2 ne_environment_brdf_lut( Texture2D lut, SamplerState linear_sampler, float roughness, float n_dot_v )
{
    return lut.SampleLevel( linear_sampler, float2( n_dot_v, roughness ), 0.0f ).rg;
}

#endif
