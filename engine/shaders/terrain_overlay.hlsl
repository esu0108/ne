// ne.terrain: 地面として扱うメッシュ(scene::mesh_renderer::ground。GBuffer の ne_gbuffer_flag_ground)の色に、地形に重ねて描くもの
// (グリッドと強調)を混ぜる。画面全体に描き、フラグのあるピクセルだけ、深度から求めたワールドの位置で決める(地形・草と同じ式)。
// 混ぜるのは gbuffer_a の色(乗算済みアルファ。アルファのチャンネルのマテリアルの AO も、混ぜた割合だけ 1 に近づく)

#include "ne/bindless.hlsli"
#include "ne/fullscreen.hlsli"
#include "ne/gbuffer.hlsli"
#include "ne/view.hlsli"

#include "terrain_overlay.hlsli"

ConstantBuffer<ne::shader::terrain_overlay_constants> g_overlay_draw : register( b0, space0 );
ConstantBuffer<ne::shader::terrain_overlay> g_overlay : register( b1, space0 );

float4 terrain_overlay_vs( uint vertex_id : SV_VertexID ) : SV_Position { return ne_fullscreen_position( vertex_id ); }

// ピクセルのワールドの位置。何も描かれていなければ false
bool overlay_world( int2 pixel, out float3 world )
{
    const float depth = g_textures[ g_overlay_draw.depth ].Load( int3( pixel, 0 ) ).r;
    const float2 uv = ( float2( pixel ) + 0.5f ) / float2( g_overlay_draw.width, g_overlay_draw.height );
    world = depth > 0.0f ? ne_view_position( uv, ne_view.near_plane / depth ) : float3( 0.0f, 0.0f, 0.0f );
    return depth > 0.0f;
}

// 画面の step の向きの隣との位置の差。前と後ろの小さいほう(物の輪郭をまたがない)
float3 overlay_step( int2 pixel, float3 world, int2 step )
{
    float3 before;
    float3 after;
    const bool has_before = overlay_world( pixel - step, before );
    const bool has_after = overlay_world( pixel + step, after );
    const float3 a = world - before;
    const float3 b = after - world;
    if( !has_before || !has_after )
    {
        return has_after ? b : a;
    }
    return dot( a, a ) < dot( b, b ) ? a : b;
}

// 線と範囲を決める位置。立った面(壁など)は、面の少し内側にする: マスの境に立つ面は、線や範囲の縁とちょうど重なり、
// そのままでは丸めの誤差だけで中か外かが決まってちらつく。内側にすれば、面はそれを支えるマスのものになる
float3 overlay_owner( float3 world, float3 dx, float3 dy )
{
    static const float inset = 0.05f;      // 内側へ入れる長さ(メートル)
    static const float upright = 0.5f;     // 法線の y がこれより小さい面(60° より急)を立った面とみなす
    const float3 across = cross( dx, dy );
    const float size = length( across );
    if( size <= 0.0f || abs( across.y ) >= upright * size )
    {
        return world;
    }
    const float3 normal = across / size;
    return world - normal * ( dot( normal, ne_view.camera_position - world ) < 0.0f ? -inset : inset );
}

float4 terrain_overlay_ps( float4 position : SV_Position ) : SV_Target0
{
    const int2 pixel = int2( position.xy );
    const uint flags = uint( g_textures[ g_overlay_draw.gbuffer_c ].Load( int3( pixel, 0 ) ).b * 255.0f + 0.5f );
    float3 world;
    if( ( flags & ne_gbuffer_flag_ground ) == 0u || !overlay_world( pixel, world ) )
    {
        discard;
    }
    const float3 dx = overlay_step( pixel, world, int2( 1, 0 ) );
    const float3 dy = overlay_step( pixel, world, int2( 0, 1 ) );
    const float2 footprint = terrain_pixel_footprint( dx, dy );
    world = overlay_owner( world, dx, dy );
    // 混ぜる式は「色 × ( 1 − a ) + 重ねる色」なので、黒に混ぜれば重ねる色、白との差から 1 − a が出る
    const float3 over = terrain_overlay_color( g_overlay, float3( 0.0f, 0.0f, 0.0f ), world, footprint, 1.0f );
    const float kept = terrain_overlay_color( g_overlay, float3( 1.0f, 1.0f, 1.0f ), world, footprint, 1.0f ).r - over.r;
    return float4( over, 1.0f - kept );
}
