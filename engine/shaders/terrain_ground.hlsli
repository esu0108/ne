// 地面の見た目(terrain.hlsl・terrain_grass.hlsl): 格子のノイズ、草・土・岩の塗り分けに使う傾き、草のムラと突風、草の地面の色、遠くの森の色。
// 先に terrain_common.hlsli を読む
#ifndef NE_TERRAIN_GROUND_HLSLI
#define NE_TERRAIN_GROUND_HLSLI

#include "terrain_common.hlsli"

// --- 塗り分けの決まり --------------------------------------------------------------------------------------------------
// 草・土・岩の塗り分け(地形のレイヤーの傾きの決まり、覆い、草の地面の色、草)に使う値。見た目の調整はここで

static const float terrain_rule_radius = 3.0f;          // 塗り分けの傾きを測る半径(メートル。角ばった急な面の角で境目が多角形にならない)
static const float terrain_jitter_scale = 23.0f;        // 傾きを揺らす模様の大きさ(メートル。3 オクターブで約 6 m まで)
static const float terrain_jitter_fine_scale = 4.0f;    // 縁をぎざぎざにする細かい模様の大きさ(メートル)
static const float terrain_jitter_fine = 0.4f;          // 細かい模様の強さ(slope_noise に対する割合)
static const float terrain_steep_start = 0.45f;         // その点の傾きがここから急になる所は草の地面と草を減らし、
static const float terrain_steep_end = 0.6f;            // ここで消す(塗り分けの傾きは周りでならすので、崖の面そのものは別に見る)
static const float terrain_steep_margin = 0.1f;         // レイヤーの傾きは max( 塗り分けの傾き, その点の傾き − これ )(崖の面は岩)
static const float terrain_meadow_reach = 1.6f;         // 草の地面の色は草の max_slope のこの倍まで薄れながら続く(下地が見えない)
static const float terrain_cover_slope_start = 0.22f;   // 覆い(森の地面など)は塗り分けの傾きがここから
static const float terrain_cover_slope_end = 0.38f;     // ここまでで消える(岩肌は覆わない)

// --- ノイズ ---------------------------------------------------------------------------------------------------------

// 0〜1 の擬似乱数(格子の点と、何番目の値か)
float ground_hash( int2 p, uint salt )
{
    uint n = asuint( p.x ) * 1597334677u ^ asuint( p.y ) * 3812015801u ^ salt * 2654435761u;
    n = ( n << 13u ) ^ n;
    n = n * ( n * n * 15731u + 789221u ) + 1376312589u;
    return float( n & 0x7fffffffu ) / 2147483647.0f;
}

// 値ノイズ(格子の点の乱数を滑らかに補間。0〜1)
float ground_noise( float2 p, uint salt )
{
    const int2 i = int2( floor( p ) );
    const float2 f = p - floor( p );
    const float2 u = f * f * ( 3.0f - 2.0f * f );
    const float a = ground_hash( i, salt );
    const float b = ground_hash( i + int2( 1, 0 ), salt );
    const float c = ground_hash( i + int2( 0, 1 ), salt );
    const float d = ground_hash( i + int2( 1, 1 ), salt );
    return lerp( lerp( a, b, u.x ), lerp( c, d, u.x ), u.y );
}

// 格子に沿わない値ノイズの重ね(0〜1 くらい)。オクターブごとに向きを変える(1 枚の値ノイズは格子に並んだ丸い斑点に見える)
float ground_fbm( float2 p, uint salt )
{
    float sum = 0.0f;
    float amplitude = 0.5f;
    for( uint i = 0u; i < 3u; ++i )
    {
        sum += ground_noise( p, salt + i ) * amplitude;
        p = float2( p.x * 0.8f - p.y * 0.6f, p.x * 0.6f + p.y * 0.8f ) * 2.03f + 17.1f;   // 37 度回して 2 倍
        amplitude *= 0.5f;
    }
    return sum / 0.875f;
}

// 傾き(1 − 法線の y)を場所ごとに揺らす量(terrain_material::slope_noise。23 m から 6 m の模様と、縁をぎざぎざにする 4 m からの細かい模様)
float terrain_slope_jitter( float2 xz )
{
    const float amount = NE_TERRAIN_FRAME.slope_noise;
    if( amount <= 0.0f )
    {
        return 0.0f;
    }
    return ( ( ground_fbm( xz / terrain_jitter_scale, 91u ) - 0.5f ) * 2.0f +
             ( ground_fbm( xz / terrain_jitter_fine_scale, 95u ) - 0.5f ) * 2.0f * terrain_jitter_fine ) * amount;
}

// 草・土・岩の塗り分け(レイヤーの傾きの決まり・覆い・草の地面の色・草)に使う傾き: 周り(terrain_rule_radius)の高さの差の傾きに、場所ごとの揺らし。
// その点の法線を使うと、急な所を角ばらせた平らな面の角で境目が多角形になる
float terrain_rule_slope( float2 xz )
{
    const float r = terrain_rule_radius;
    const float dx = terrain_height( xz + float2( r, 0.0f ) ) - terrain_height( xz - float2( r, 0.0f ) );
    const float dz = terrain_height( xz + float2( 0.0f, r ) ) - terrain_height( xz - float2( 0.0f, r ) );
    // 傾きは 0 以上(揺らして負になると、傾きの下限が 0 のレイヤー(砂・河原・雪)が平らな所で「下限より緩い」と判定されて消え、
    // 平らな川底や浜に下地の草の斑が出る)
    return max( 1.0f - normalize( float3( -dx, 2.0f * r, -dz ) ).y + terrain_slope_jitter( xz ), 0.0f );
}

// --- 草と草の地面 -----------------------------------------------------------------------------------------------------

// 背丈と色のムラ(0〜1。大きさ patch_size。草と、草の生える所の地面で同じ)
float grass_mottle( float2 xz )
{
    return ground_fbm( xz / max( NE_TERRAIN_FRAME.grass.patch_size, 0.1f ), 41u );
}

// 突風(0〜1): 風下へ gust_speed で流れる、風に直角に長い帯(大きさ gust_size)。強い所だけ 1 へ上がる(草原を波が渡る)
float grass_gust( float2 xz )
{
    const ne::shader::terrain_grass_look g = NE_TERRAIN_FRAME.grass;
    const float2 moved = xz - g.wind_direction * g.gust_speed * g.time;
    const float along = dot( moved, g.wind_direction );                                  // 風の向き: 帯の幅
    const float across = dot( moved, float2( -g.wind_direction.y, g.wind_direction.x ) ); // 風に直角: 帯の長さ(3 倍に引き伸ばす)
    const float n = ground_fbm( float2( along, across / 3.0f ) / max( g.gust_size, 0.1f ), 31u );
    return smoothstep( 0.45f, 0.8f, n );
}

// 覆い index のバッファ(覆い 0・1 は描画の定数、2 以降はフレームの定数にある)
uint terrain_cover_buffer( uint index )
{
    if( index < ne::shader::terrain_draw_covers )
    {
        return index == 0u ? g_draw.cover : g_draw.cover1;
    }
    return index < ne::shader::terrain_max_covers ? NE_TERRAIN_FRAME.covers[ index - ne::shader::terrain_draw_covers ].buffer : ne::shader::invalid_index;
}

// 覆い index があるか(バッファとマスがある)
bool terrain_has_cover( uint index )
{
    return terrain_cover_buffer( index ) != ne::shader::invalid_index && g_draw.cells_x != 0u && g_draw.cells_z != 0u;
}

// 地面の 1 点の塗り分けの値。地面のピクセルシェーダーは 1 回だけ読み、マテリアル・草の地面・遠くの森が共有する
// (どれも同じ値を読む。別々に読むと、同じノイズと同じバッファを何度も読む)
struct terrain_ground_point
{
    float3 world;
    float rule_slope;    // 塗り分けの傾き(terrain_rule_slope)
    float rule_height;   // 塗り分けの高さ(terrain_rule_height)
    float water;         // 地面の側が読む水面(terrain_ground_water)
    uint painted;        // マスの塗り(terrain_cell_value)
    float cover[ ne::shader::terrain_max_covers ];   // 覆いの重み(terrain_cover_of。覆いが無ければ 0)
};

terrain_ground_point terrain_ground_point_at( float3 world, float rule_slope, float rule_height )
{
    terrain_ground_point p;
    p.world = world;
    p.rule_slope = rule_slope;
    p.rule_height = rule_height;
    p.water = terrain_ground_water( world.xz, world.y );
    p.painted = terrain_cell_value( world.xz );
    [unroll] for( uint i = 0u; i < ne::shader::terrain_max_covers; ++i )
    {
        p.cover[ i ] = terrain_cover_of( terrain_cover_buffer( i ), world.xz );
    }
    return p;
}

// 草の育ち具合(−1 = 乾いてやせた所、0 = ふつう、1 = 湿って肥えた所。grass_look::vigor_cover の覆い)。覆いが無ければ 0。
// amount は vigor_cover の覆いの重み
float grass_vigor_of( float amount )
{
    return terrain_has_cover( NE_TERRAIN_FRAME.grass.vigor_cover ) ? clamp( amount * ( 255.0f / 128.0f ) - 1.0f, -1.0f, 1.0f ) : 0.0f;   // 128 = ふつう
}

float grass_vigor( float2 xz )
{
    return grass_vigor_of( terrain_cover_of( terrain_cover_buffer( NE_TERRAIN_FRAME.grass.vigor_cover ), xz ) );
}

float grass_vigor_at( terrain_ground_point p )
{
    const uint index = NE_TERRAIN_FRAME.grass.vigor_cover;
    return index < ne::shader::terrain_max_covers ? grass_vigor_of( p.cover[ index ] ) : 0.0f;
}

// 育ち具合で変わる背丈の倍率
float grass_vigor_height( float vigor )
{
    const float2 h = NE_TERRAIN_FRAME.grass.vigor_height;
    return vigor < 0.0f ? lerp( 1.0f, h.x, -vigor ) : lerp( 1.0f, h.y, vigor );
}

// 育ち具合で変わる色(やせた所は黄ばみ、肥えた所は濃い緑)。葉と地面の色が同じ決まりを読む
float3 grass_vigor_color( float3 color, float vigor )
{
    const ne::shader::terrain_grass_look g = NE_TERRAIN_FRAME.grass;
    return color * ( vigor < 0.0f ? lerp( float3( 1.0f, 1.0f, 1.0f ), g.vigor_dry_tint, -vigor ) : lerp( float3( 1.0f, 1.0f, 1.0f ), g.vigor_wet_tint, vigor ) );
}

// 覆い index(1 以降)の terrain::grass_look::bare(覆い 0 は草を生やす。0 を返す)
float terrain_cover_bare( uint index )
{
    if( index == 0u )
    {
        return 0.0f;
    }
    return index < ne::shader::terrain_draw_covers ? NE_TERRAIN_FRAME.grass.cover1_bare : NE_TERRAIN_FRAME.covers[ index - ne::shader::terrain_draw_covers ].grass_bare;
}

// 覆い(苔・砂浜など。覆い 1 以降)で草を生やさない割合(0〜1。覆いの重み × terrain::grass_look::bare の、一番大きいもの)
float terrain_grass_bare( float2 xz )
{
    float bare = 0.0f;
    [unroll] for( uint i = 1u; i < ne::shader::terrain_max_covers; ++i )
    {
        if( terrain_cover_bare( i ) > 0.0f )
        {
            bare = max( bare, terrain_cover_of( terrain_cover_buffer( i ), xz ) * terrain_cover_bare( i ) );
        }
    }
    return saturate( bare );
}

float terrain_grass_bare_at( terrain_ground_point p )
{
    float bare = 0.0f;
    [unroll] for( uint i = 1u; i < ne::shader::terrain_max_covers; ++i )
    {
        bare = max( bare, p.cover[ i ] * terrain_cover_bare( i ) );
    }
    return saturate( bare );
}

// 塗り分けに使う高さ(メートル)。レイヤーの高さの決まり(雪など)と草の上限が読む。world は地面の点、n はその法線。
// 雪の始まる高さや草の上限は、場所と斜面の向きで上下する(そのままの高さで決めると、どの山も同じ高さの水平な線で切り替わる):
// - 模様で ± height_noise(大きさ height_noise_scale の重ねた模様と、その 1/8 の細かい模様。境目が入り組み、舌のように伸びる)
// - 日の当たる向きの斜面は低く数え(雪が高い所まで無い)、日陰の向きは高く数える(法線の x・z と height_aspect の内積。急な面ほど大きい)
float terrain_rule_height( float3 world, float3 n )
{
    float height = world.y - dot( n.xz, NE_TERRAIN_FRAME.height_aspect );
    if( NE_TERRAIN_FRAME.height_noise > 0.0f )
    {
        const float scale = max( NE_TERRAIN_FRAME.height_noise_scale, 1.0f );
        const float coarse = ground_fbm( world.xz / scale, 71u ) - 0.5f;
        const float fine = ground_noise( world.xz / ( scale * 0.125f ) + 3.3f, 73u ) - 0.5f;
        height += NE_TERRAIN_FRAME.height_noise * ( coarse * 1.5f + fine * 0.5f );
    }
    return height;
}

// --- 草原の見え方(葉を 1 枚ずつ描く ne.terrain_grass と、地面 ne.terrain が同じ決まりを使う)--------------------------------------
//
// 草原は、日の当たる上の葉と、葉の間の陰の重なり。葉を描ける数は本物よりずっと少ないので、見え方を地面と分け合う:
// - 近く(葉を 1 枚ずつ描く所): 地面は葉の間の陰の色。葉の隙間が暗く沈み、葉が密に見える
// - 遠く(葉が疎らな所): 地面が草原全体の見え方を受け持つ(grass_canopy())
// その間は、そこに描いている葉の量(grass_amount())でつなぐ。
// どの距離でも葉は地面を覆いきれない(覆うのは半分ほど)ので、地面には上から見た葉の絵を掛ける(grass_ground_picture())

// 葉が地面になじむ割合(0 = 近く、1 = 遠く)。distance_3d はカメラからの距離
float grass_settle( float distance_3d )
{
    const float near = NE_TERRAIN_FRAME.grass.near_radius;
    return smoothstep( 0.5f * near, 2.5f * near, distance_3d );
}

// 高い所で草が減る割合(0〜1)。rule_height は塗り分けの高さ(terrain_rule_height)。snow_height の手前 snow_blend から減り始め、snow_height で無くなる
float grass_snow_thinning( float rule_height )
{
    const ne::shader::terrain_grass_look g = NE_TERRAIN_FRAME.grass;
    return smoothstep( g.snow_height - max( g.snow_blend, 0.01f ), g.snow_height, rule_height );
}

// そこに描いている葉の量(一番内側の輪を 1 とした割合)。distance_3d はカメラからの距離。
// 一番内側の輪の真ん中(near_radius の半分)まで 1、その先は輪 1 つ(距離 2 倍)ごとに 2 の terrain_grass_amount_power 乗
// (ne.terrain_grass の輪の決まり。輪の外側の半分で株を間引いて、次の輪の量へなだらかにつなぐ)
float grass_amount( float distance_3d )
{
    const float full = 0.5f * NE_TERRAIN_FRAME.grass.near_radius;
    return pow( max( distance_3d / max( full, 1e-3f ), 1.0f ), ne::shader::terrain_grass_amount_power );
}

static const float grass_under_occlusion = 0.7f;   // 葉の下の地面と葉の根元で、葉が遮る空の光の割合

// 葉の間の陰の色(根元の色よりずっと暗い。葉の影と、葉の下の枯れ草・土。日の光は葉に遮られてほとんど届かない)
float3 grass_deep_color()
{
    return NE_TERRAIN_FRAME.grass.base_color * 0.35f;
}

// 明るさと色合いのムラ(variation)の倍率。mottle は背丈と色のムラ(grass_mottle())、vigor は育ち具合(grass_vigor())。
// 明るさは大きな模様(patch_size)と中くらいの模様(その 1/5)、色合いは青みの緑へ寄る所をさらに大きな模様で(黄みは patch_color が別に足す)。
// 色に掛ける倍率だけなので、位置で決まる(地面は RVT にためる)
float3 grass_vary_factor( float2 xz, float mottle, float vigor )
{
    const ne::shader::terrain_grass_look g = NE_TERRAIN_FRAME.grass;
    float3 factor = grass_vigor_color( float3( 1.0f, 1.0f, 1.0f ), vigor );
    if( g.variation <= 0.0f )
    {
        return factor;
    }
    const float size = max( g.patch_size, 0.1f );
    const float2 turned = float2( xz.x * 0.6f - xz.y * 0.8f, xz.x * 0.8f + xz.y * 0.6f );   // 格子に沿わない向き
    const float middle = ground_noise( turned / ( size * 0.2f ), 45u );
    const float cool = smoothstep( 0.5f, 0.2f, ground_fbm( xz / ( size * 1.7f ) + 31.7f, 47u ) );
    factor *= lerp( 1.0f, lerp( 0.78f, 1.2f, mottle ) * lerp( 0.8f, 1.25f, middle ), g.variation );
    return factor * lerp( float3( 1.0f, 1.0f, 1.0f ), float3( 0.85f, 1.0f, 1.15f ), g.variation * 0.4f * cool );
}

float3 grass_vary( float3 color, float2 xz, float mottle, float vigor )
{
    return color * grass_vary_factor( xz, mottle, vigor );
}

// 草原を見たときに patch_color へ寄せる割合(遠くから広く見えるので、葉より控えめに)
float grass_canopy_patch( float mottle )
{
    return NE_TERRAIN_FRAME.grass.patch_amount * 0.6f * smoothstep( 0.3f, 0.9f, mottle );
}

// 草原を見たときの色(葉を 1 枚ずつ描かない遠くの見え方)。
// 日の当たる上の葉の色と葉の間の陰の色を、陰の奥が見える割合で混ぜる。奥が見える割合 = exp( −canopy_depth ÷ 見下ろす角度の余弦 )
// (視線が葉の重なりを通り抜ける確率)。浅い角度で見ると葉先ばかり見えて明るく(上の葉の色も葉先の色に寄る)、見下ろすと陰が見えて暗い。
// ムラ・突風で寝て明るい所は、ne.terrain_grass の葉と同じ模様。down は見下ろす角度の余弦(grass_view_down())、vary はムラの倍率
// (grass_vary_factor())、patch は grass_canopy_patch()、xz は突風の模様を読む位置
float3 grass_canopy( float2 xz, float down, float3 vary, float patch )
{
    const ne::shader::terrain_grass_look g = NE_TERRAIN_FRAME.grass;
    const float3 lit = lerp( g.base_color, g.tip_color, lerp( 0.9f, 0.6f, down ) );
    const float3 color = lerp( lerp( lit, grass_deep_color(), exp( -g.canopy_depth / down ) ) * vary, g.patch_color * 0.85f, patch );
    return color * ( 1.0f + 0.3f * grass_gust( xz ) * g.gust );   // 突風で寝た所は葉の面が見えて明るい
}

// 草原の地面の絵(grass_look::ground_texture。上から見た草の葉)。葉を描ききれない所で、地面が葉に見えるようにする。
// 返すのは草原の色に掛ける倍率(絵の色 ÷ 絵の平均の色。明暗と色合いの違いだけを取り出す。色そのものは草原の決まりが決める)。
// 同じ絵を grass_picture_layers 個の大きさで重ねる: 1 つの大きさだと、離れたときに mip で平らな色になる。大きく読んだ絵は、
// 離れても葉の束や株の大きさの模様として残る。向きを変えるのは、繰り返しと葉の向きをそろえないため。
// dx・dy は画面の右・下へ 1 ピクセル動いたときの xz の変化(mip を選ぶ。頂点シェーダーからは 0 を渡す)
static const uint grass_picture_layers = 3;
static const float grass_picture_sizes[ grass_picture_layers ] = { 1.0f, 2.75f, 7.5f };   // ground_texture_size に対する倍率(約 2.7 倍ずつ。整数倍にしない)
static const float2 grass_picture_turns[ grass_picture_layers ] = { float2( 1.0f, 0.0f ), float2( 0.6216f, 0.7833f ), float2( -0.2272f, 0.9738f ) };   // 向き(cos, sin)。0・0.9・1.8 ラジアン
static const float grass_picture_darkest = 0.2f;     // 掛け合わせた倍率を収める範囲(3 枚の暗い所・明るい所が重なった点が、黒い穴や白い点にならない)
static const float grass_picture_brightest = 3.0f;
static const float grass_picture_occlusion = 0.5f;   // 絵の暗い所(葉の間)で空の光を遮る強さ(1 なら暗さに比例)

float3 grass_ground_picture( float2 xz, float2 dx, float2 dy )
{
    const ne::shader::terrain_grass_look g = NE_TERRAIN_FRAME.grass;
    if( g.ground_texture == ne::shader::invalid_index || g.ground_texture_amount <= 0.0f )
    {
        return float3( 1.0f, 1.0f, 1.0f );
    }
    const Texture2D picture = g_textures[ NonUniformResourceIndex( g.ground_texture ) ];
    const float3 average = max( picture.SampleLevel( g_anisotropic_wrap, float2( 0.5f, 0.5f ), 16.0f ).rgb, 1e-4f );   // 一番小さい mip(1 テクセル)= 絵の平均の色
    float3 detail = float3( 1.0f, 1.0f, 1.0f );
    for( uint i = 0u; i < grass_picture_layers; ++i )
    {
        const float2 t = grass_picture_turns[ i ] / ( g.ground_texture_size * grass_picture_sizes[ i ] );
        const float2 u = float2( t.x, -t.y ), v = float2( t.y, t.x );
        detail *= picture.SampleGrad( g_anisotropic_wrap, float2( dot( u, xz ), dot( v, xz ) ), float2( dot( u, dx ), dot( v, dx ) ), float2( dot( u, dy ), dot( v, dy ) ) ).rgb / average;
    }
    return lerp( float3( 1.0f, 1.0f, 1.0f ), clamp( detail, grass_picture_darkest, grass_picture_brightest ), g.ground_texture_amount );
}

// 見下ろす角度の余弦(真上から 1、地面すれすれで 0 に近い)
float grass_view_down( float3 world )
{
    return max( abs( normalize( ne_view.camera_position - world ).y ), 0.05f );
}

// 草の生える所の地面の見え方(ne.terrain)。草の生えない所は weight が 0(ne.terrain_grass と同じ決まり)。
// 位置で決まる部分(terrain_meadow_place。地面は RVT にためる)と、見る向き・距離・時間で変わる部分(terrain_meadow_look_of())に分ける
struct terrain_meadow_place
{
    float weight;      // 混ぜる重み(0〜1)
    float standing;    // 葉の立つ割合(0〜1。葉を生やす傾きの中で、森の外)
    float3 vary;       // ムラの倍率(grass_vary_factor()。ためるときは ÷ 2 で 0〜1 に収まる)
    float patch;       // 草原を見たときに patch_color へ寄せる割合(grass_canopy_patch())
};

struct terrain_meadow_look
{
    float3 color;      // 地面の色(葉の間の陰と草原の見え方を葉の量で混ぜ、地面の絵を掛けたもの)
    float weight;      // 混ぜる重み(0〜1)
    float3 canopy;     // 草原を見たときの色(grass_canopy()。ne.terrain_grass が遠くの葉をなじませる先)
    float occlusion;   // 空の光を遮る割合(0〜1。葉の下の地面と、絵の暗い所)
    float roughness;   // 粗さ(浅い角度で見ると、寝た葉の面の照りが見える)
};

// 草の生えない所(重み 0)
terrain_meadow_place terrain_meadow_place_none()
{
    terrain_meadow_place place;
    place.weight = 0.0f;
    place.standing = 0.0f;
    place.vary = float3( 1.0f, 1.0f, 1.0f );
    place.patch = 0.0f;
    return place;
}

// p は地面の点(terrain_ground_point_at)、local_slope はその点の傾き(急な面には草の地面を付けない)
terrain_meadow_place terrain_meadow_place_at( terrain_ground_point p, float local_slope )
{
    terrain_meadow_place place = terrain_meadow_place_none();
    const ne::shader::terrain_grass_look g = NE_TERRAIN_FRAME.grass;
    if( g.enabled == 0u || g.ground <= 0.0f || p.painted != 0u )
    {
        return place;
    }
    const float3 world = p.world;
    const float2 xz = world.xz;
    float weight = g.ground * g.density;
    weight *= 1.0f - smoothstep( g.max_slope, g.max_slope * terrain_meadow_reach, p.rule_slope );   // 草の生えない先も短い草の地面として少し続く
    weight *= 1.0f - smoothstep( terrain_steep_start, terrain_steep_end, local_slope );   // 塗り分けの傾きは周りでならすので、崖の面そのものは除く
    weight *= smoothstep( 0.0f, 0.5f, world.y - p.water - g.min_above_water );
    weight *= 1.0f - grass_snow_thinning( p.rule_height );   // 高い所ほど草が疎らになり、下の土と岩が見える
    weight *= lerp( 1.0f, g.cover_density, p.cover[ 0 ] );   // 森の中は茂みの所だけ
    weight *= 1.0f - terrain_grass_bare_at( p );             // 苔の森・砂浜には無い
    if( weight <= 0.0f )
    {
        return place;
    }
    const float mottle = grass_mottle( xz );
    place.weight = weight;
    // 葉の立つ所は、描いている葉の量だけ葉の間の陰(同じムラ)にする(terrain_meadow_look_of())。葉の立たない所(葉を生やす傾きを越えた先の
    // 短い草の地面、森の中)は、近くでも草原の見え方のまま
    place.standing = ( 1.0f - smoothstep( 0.9f * g.max_slope, g.max_slope, p.rule_slope ) ) * ( 1.0f - p.cover[ 0 ] );
    place.vary = grass_vary_factor( xz, mottle, grass_vigor_at( p ) );
    place.patch = grass_canopy_patch( mottle );
    return place;
}

// 見る向き・距離・時間で変わる部分と、地面の絵(テクスチャを読むだけなので、ためずにここで読む)。world は地面の点、
// dx・dy は画面の右・下へ 1 ピクセル動いたときの xz の変化(地面の絵の mip。頂点シェーダーからは 0)
terrain_meadow_look terrain_meadow_look_of( terrain_meadow_place place, float3 world, float2 dx, float2 dy )
{
    terrain_meadow_look look = (terrain_meadow_look)0;
    if( place.weight <= 0.0f )
    {
        return look;
    }
    const float down = grass_view_down( world );
    look.weight = place.weight;
    look.canopy = grass_canopy( world.xz, down, place.vary, place.patch );
    // 葉が減る遠くは草原の見え方(葉が少ないのに地面だけ暗いと、カメラの周りに暗い帯が見える)
    const float under = place.standing * grass_amount( distance( world, ne_view.camera_position ) );
    const float3 picture = grass_ground_picture( world.xz, dx, dy );
    look.color = lerp( look.canopy, grass_deep_color() * place.vary, under ) * picture;
    const float picture_shade = 1.0f - saturate( dot( picture, float3( 1.0f, 1.0f, 1.0f ) / 3.0f ) );   // 絵の暗さ(0 = 平均以上)
    look.occlusion = 1.0f - ( 1.0f - grass_under_occlusion * under ) * ( 1.0f - grass_picture_occlusion * picture_shade );
    look.roughness = lerp( 0.65f, 0.8f, down );
    return look;
}

terrain_meadow_look terrain_meadow( terrain_ground_point p, float local_slope, float2 dx, float2 dy )
{
    return terrain_meadow_look_of( terrain_meadow_place_at( p, local_slope ), p.world, dx, dy );
}

// --- 遠くの森 -------------------------------------------------------------------------------------------------------

// 遠くで覆いの所に見せる色を混ぜる(terrain::cover_layer の far_*。遠くの森は樹冠の色の面に見える)。cover は覆いの重み
// (terrain_ground_point::cover)、distance_3d はカメラからの距離
float3 terrain_apply_cover_far( float3 color, float2 xz, float cover[ ne::shader::terrain_max_covers ], float distance_3d )
{
    [unroll] for( uint i = 0u; i < ne::shader::terrain_max_covers; ++i )
    {
        const ne::shader::terrain_cover_far f = NE_TERRAIN_FRAME.cover_far[ i ];
        if( f.amount <= 0.0f )
        {
            continue;
        }
        const float weight = f.amount * smoothstep( f.start, f.end, distance_3d ) * cover[ i ];
        if( weight > 0.0f )
        {
            const float mottle = ground_fbm( xz / 60.0f, 51u + i * 4u );   // 林ごとの明るさのムラ(樹冠の凹凸と種類の違い)
            color = lerp( color, f.color * lerp( 0.82f, 1.12f, mottle ), weight );
        }
    }
    return color;
}

#endif
