// terrain.hlsl と ne.terrain・ne.terrain_shadows(engine/src/terrain/render_features.cpp)が共有する定義
#ifndef NE_INTEROP_TERRAIN_H
#define NE_INTEROP_TERRAIN_H

#include "ne/interop/environment.h"
#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        static const uint terrain_patch_quads = 32;   // ノードを描く格子の一辺(四角の数。terrain::patch_quads)
        static const uint terrain_patch_vertices = terrain_patch_quads * terrain_patch_quads * 6;   // 1 つのノードの頂点(三角形のリスト)
        static const uint terrain_max_levels = 16;

        // 描くノード(g_buffers[ nodes ] に並べる。16 バイト)
        struct terrain_node
        {
            float2 origin;   // ワールドの x, z(ノードの角)
            float size;      // 一辺(メートル)
            uint level;      // LOD(形を寄せる範囲を選ぶ)
        };
        NE_SHADER_SIZE( terrain_node, 16 );

        // ルート定数(b0)
        struct terrain_draw_constants
        {
            uint heights;       // 高さ(サンプルごとに float2 = 地面、水面。x が先に並ぶ。g_buffers の番号)
            uint nodes;         // terrain_node の並び
            uint first_node;    // このドローの最初のノード(SV_InstanceID に足す)
            uint samples_x;
            uint samples_z;
            float spacing;      // サンプルの間隔(メートル)
            float2 origin;      // サンプル (0, 0) のワールドの x, z
            uint cells;         // マスごとに塗る値(terrain::cell_paint。1 バイトずつ、行は 4 バイトの倍数。g_buffers の番号。無ければ invalid_index)
            uint cells_x;
            uint cells_z;
            float cell_size;    // マスの一辺(メートル)
            float2 cell_origin; // マス (0, 0) の角(ワールドの x, z)
            uint cover;         // マスごとの覆い 0(0〜255 = 0〜1。格子は cells と同じ。g_buffers の番号。無ければ invalid_index)
            uint cover1;        // 覆い 1(同じ)
        };
        NE_SHADER_SIZE( terrain_draw_constants, 64 );

        static const uint terrain_max_material_layers = 10;
        static const uint terrain_max_covers = 3;   // terrain::max_covers
        static const uint terrain_layer_triplanar = 1u << 0;

        // マテリアルのレイヤー(terrain::material_layer。テクスチャはバインドレスの番号、無ければ invalid_index)
        struct terrain_material_layer
        {
            uint albedo;
            uint normal;
            uint orm;
            uint flags;           // terrain_layer_triplanar
            float3 tint;
            float inverse_tile;   // 1 / tile_size
            float height_min;
            float height_max;
            float height_blend;
            float roughness;
            float slope_min;
            float slope_max;
            float slope_blend;
            float shore_height;   // 負なら岸のルールなし
            float strength;
            float normal_strength;
            float specular;       // 反射率(ne_surface::specular。0.5 で F0 = 4%)
            float patches;        // 0〜1。重みを 9 m の模様のまだらにする割合(terrain::material_layer::patches)
        };
        NE_SHADER_SIZE( terrain_material_layer, 80 );

        static const uint terrain_max_highlights = 4;

        // 強調する長方形(terrain::terrain_overlay::highlight。48 バイト)
        struct terrain_highlight
        {
            float3 color;
            float fill;           // 中を塗る濃さ
            float2 min;           // 長方形(ワールドの x, z)
            float2 max;
            float border;         // 縁の線の濃さ
            float width;          // 縁の線の太さ(ピクセル)
            float2 padding;
        };
        NE_SHADER_SIZE( terrain_highlight, 48 );

        // 地形に重ねて描くもの(terrain::terrain_overlay。256 バイト)。opacity が 0 なら描かない
        struct terrain_overlay
        {
            float3 grid_color;
            float grid_opacity;
            float2 grid_origin;         // 線の通る点(ワールドの x, z)
            float grid_cell;            // マスの一辺(メートル)
            float grid_line_width;      // 線の太さ(ピクセル)
            float2 grid_focus;          // ここから grid_radius まで描く
            float grid_radius;          // 0 ならどこにでも
            float grid_fade;            // grid_radius の内側のこの割合の幅で薄くする
            float grid_min_cell_pixels; // マスが画面でこれより小さく見える所では消す(その 2 倍で元の濃さ)
            uint highlight_count;       // highlights の使う数
            float2 padding;
            terrain_highlight highlights[ terrain_max_highlights ];
        };
        NE_SHADER_SIZE( terrain_overlay, 256 );

        // 急な所(岩肌)の大きな模様(terrain::rock_look。64 バイト)。岩のテクスチャの繰り返しより大きい、山の大きさの模様
        struct terrain_rock_look
        {
            float3 ridge_tint;          // 尾根(出っ張り)に掛ける色
            float amount;               // 強さ(0 なら描かない)
            float3 gully_tint;          // 谷筋(くぼみ)に掛ける色
            float curvature_radius;     // くぼみを測る半径(メートル)
            float3 band_tint;           // 地層の縞に掛ける色
            float curvature_depth;      // この深さ(メートル)のくぼみ・出っ張りで tint が全部
            float band_height;          // 縞の間隔(メートル)
            float band_amount;          // 縞の強さ(0〜1)
            float slope_start;          // 傾き(1 − 法線の y)がここから効かせ始め、
            float slope_end;            // ここで全部
            float detail_amount;        // 岩の板と割れ目の強さ(0 なら描かない)
            float joint_spacing;        // 小さな板の縦の割れ目の間隔(メートル。大きな板は 3 倍)
            float slab_tilt;            // 板ごとの面の向きのずれ(法線に足す長さ)
            float step_height;          // 小さな板の奥行きの違いの最大(メートル。大きな板は 3 倍)
        };
        NE_SHADER_SIZE( terrain_rock_look, 80 );

        // 遠くで覆いの所に見せる色(terrain::cover_layer の far_*。32 バイト)。遠くの森は木の間から地面が見えず、樹冠の色の面に見える
        struct terrain_cover_far
        {
            float3 color;               // 線形の基本色
            float amount;               // 遠くで混ぜる強さ(0 なら混ぜない)
            float start;                // カメラからの距離(メートル): ここから混ぜ始め、
            float end;                  // ここで amount まで
            float2 padding;
        };
        NE_SHADER_SIZE( terrain_cover_far, 32 );

        // 草の見た目(terrain::grass_look。144 バイト)。ne.terrain_grass が草を生やし、ne.terrain は草の生える所の地面を草の色にする
        // (草の下と、草が消えた先。ground の強さで)
        struct terrain_grass_look
        {
            float3 base_color;          // 根元の色(線形の基本色)
            float height;               // 葉の長さ(メートル)
            float3 tip_color;           // 先の色
            float time;                 // 風で揺らす時刻(秒)
            float3 patch_color;         // 色のムラの色(黄みなど)
            float patch_size;           // 色と背丈のムラの模様の大きさ(メートル)
            float3 dry_color;           // 枯れ葉の色
            float dry;                  // 枯れ葉の割合(0〜1)
            float2 wind_direction;      // 風の向き(x, z。単位)
            float wind;                 // 揺れの強さ(0〜1)
            float patch_amount;         // 色のムラの強さ(0〜1)
            float max_slope;            // 傾き(1 − 法線の y)がこれより大きい所には生やさない
            float min_above_water;      // 描く水面よりこれだけ高い所から生やす(メートル)
            float snow_height;          // これより高い所には生やさない
            float density;              // 格子の点のうち生やす割合(0〜1)
            float cover_density;        // 覆い(森の地面など)が 1 の所で草の茂る面積の割合(およそ)
            float cover_patch_size;     // 覆いの所の茂みの模様の大きさ(メートル)
            float cover1_bare;          // 覆い 1(苔など)が 1 の所で草を生やさない割合(0〜1)
            float clump_radius;         // 株の根元の広がり(メートル)
            float curl;                 // 葉が弓なりに曲がる強さ(先までに曲がる角度。ラジアン)
            float lodging;              // 葉が風下へ寝る強さ(0〜1。いつもの風で倒れた草原)
            float gust;                 // 突風で倒れる強さ(0〜1)
            float gust_size;            // 突風の模様の大きさ(メートル)
            float gust_speed;           // 突風の模様が風下へ流れる速さ(メートル/秒)
            float ground;               // 草の生える所の地面を草の色にする強さ(0〜1。ne.terrain)
            uint enabled;               // 0 なら草は無い(ne.terrain も地面を変えない)
            float near_radius;          // 一番内側の輪の外の半径。この 2 倍より遠い草は、遠いほど地面の草原の色へ寄せる
        };
        NE_SHADER_SIZE( terrain_grass_look, 144 );

        // フレームの定数(b1)
        // 水の計算(terrain::gpu_shallow_water)の水深から水面を作るときに読むもの(tiles が invalid_index なら高さのバッファの描く水面を読む)。
        // 水の中(水深が wet_depth 以上か、水面を保つサンプルか、流れている薄い水: 単位幅の流量が thin_flow 以上なら地面の film_depth 上)は水面、水の外は周り 8 サンプルの水の中の一番高い水面を地面の shore_min_depth 下まで
        // 下げたもの(岸の線は水面と地面の交わり)、その先は地面の shore_max_depth 下。計算はタイルの水が無ければ周りのタイルも持たないので、
        // 持たないタイルのサンプルはすぐ乾いていると分かる
        struct terrain_water_source
        {
            uint tiles;          // タイルの表(interop/shallow_water.h)。パスの中で入れる
            uint depth;          // 水深(枠ごと)
            uint fixed;          // 水面を保つサンプル(1 ビットずつ。無ければ invalid_index)
            uint tiles_x;
            float fixed_level;
            float wet_depth;
            float shore_min_depth;
            float shore_max_depth;
            uint east;           // 東・南の面の流量(枠ごと。interop/shallow_water.h の並び)
            uint south;
            float thin_flow;     // 0 なら薄い流れは描かない
            float film_depth;
        };
        NE_SHADER_SIZE( terrain_water_source, 48 );

        struct terrain_frame
        {
            float4x4 view_projection;       // 影のパス: カスケードの ワールド → クリップ(GBuffer のパスはビューの定数を使う)
            float3 lod_position;            // LOD を選んだ位置(形を寄せる距離をここから測る)
            float sea_level;                // 海面の高さ(色を決めるのに使う)
            float4 morph[ terrain_max_levels ];   // LOD ごとの x = 寄せ始める距離、y = 1 / ( 寄せ終わる距離 − 寄せ始める距離 )
            float3 sand_color;              // 砂浜(線形の基本色)
            float snow_height;              // これより高い平らな所は雪
            float3 grass_color;
            float rock_slope;               // 傾き(1 − 法線の y)がこれより大きい所は岩
            float3 rock_color;
            uint show_lod;                  // 0 以外なら LOD ごとの色(デバッグ)
            float3 snow_color;
            uint layer_count;               // マテリアルのレイヤーの数(0 なら上の色で塗る)
            terrain_material_layer layers[ terrain_max_material_layers ];
            float variation_scale;          // 境目を揺らす模様の大きさ(メートル)
            float variation;
            float sharpness;
            uint cover_layer;               // 覆い 0 の重みで混ぜるレイヤーの番号 + 1(0 なら混ぜない。terrain_material::covers)
            uint cover1_layer;              // 覆い 1 の重みで混ぜるレイヤーの番号 + 1
            float cover_occlusion;          // 覆い 0 が 1 の所で、空の光(AO)を減らす割合
            float cover1_occlusion;
            float slope_noise;              // 傾きを場所ごとに揺らす量(terrain_material::slope_noise。0 なら揺らさない)
            terrain_overlay overlay;
            terrain_grass_look grass;
            terrain_cover_far cover_far[ terrain_max_covers ];   // 遠くで覆いの所に見せる色(森の樹冠など)
            terrain_rock_look rock;                              // 急な所の大きな模様
            // 覆い 2(ルート定数に空きが無いので、バッファの番号もここ。パスの中で入れる。無ければ invalid_index)
            uint cover2;
            uint cover2_layer;
            float cover2_occlusion;
            uint cover_rules;                                    // ビット i が立っていれば、覆い i の重みにレイヤーの決まりを掛ける(terrain::cover_layer::rules)
            // 水辺の濡れた地面(terrain::wet_look)と、水辺のレイヤーの高さの揺らし(terrain_material::shore_noise)
            float3 wet_tint;          // darkening × tint
            float wet_height;         // 0 なら濡らさない
            float wet_roughness;
            float shore_noise;
            float2 wet_padding;
            terrain_water_source water;
            // 遠景の層(terrain::terrain_far_layer)。穴(内側の層が描く長方形。ワールドの x, z の最小 xy・最大 zw。空なら x > z)の縁と中の頂点は
            // 内側の層の高さ(inner_*)にし(縁の頂点は内側の層の頂点と同じ高さになる)、中の頂点はさらに頂点の間隔 × skirt_slope だけ沈める
            // (縁から内側へわずかに下がるスカート。残る隙間を地面とほぼ同じ高さの面でふさぐ)。頂点が全部穴の中の三角形は描かない
            float4 hole;
            float lod_scale;          // LOD の距離の倍率(層のサンプルの間隔 / 本体の地形の間隔。本体の地形は 1)
            float skirt_slope;
            uint inner_heights;       // 内側の層の高さ(terrain_draw_constants::heights と同じ並び。g_buffers の番号。無ければ invalid_index)
            uint inner_samples_x;
            uint inner_samples_z;
            float inner_spacing;
            float2 inner_origin;
        };
        NE_SHADER_SIZE( terrain_frame, 1328 + 144 + 64 + 80 + 160 + 32 + 16 + 32 + 32 + 48 + 16 );

        // 滝(ne.terrain_waterfalls)。1 つの滝 = 落ちる水の幕(列 × 行の四角を 1〜2 枚)、滝つぼの泡(四角 1 つ)、しぶき(カメラに向けた板)。
        // 頂点のバッファは無く、SV_VertexID から作る。滝は SV_InstanceID + first。細かさ(列・行・枚数・しぶきの数)はドローごと
        // (大きな滝は細かく、沢の小さな落ち込みは粗く)。頂点の数 = 列 × 行 × 6 × 枚数 + 6(滝つぼ)+ しぶき × 6
        static const uint terrain_waterfall_pool_vertices = 6;

        // 滝 1 つ(g_buffers に並べる。32 バイト。terrain::waterfall)
        struct terrain_waterfall
        {
            float3 top;           // 滝の上端の水面の真ん中(ワールド)
            float width;
            float2 direction;     // 落ちる向き(水平。単位)
            float height;         // 落差
            float seed;           // 模様をずらす値
            float run;            // 0 なら宙を落ちる。正なら急な岩肌を滑り落ちる滝で、滝の上端から落ちた所までの水平の距離
            float amount;         // 水の量(0〜1。1 で濃い幕。waterfall_look::full_flow に対する √)
            float2 padding;
        };
        NE_SHADER_SIZE( terrain_waterfall, 48 );

        // ルート定数(b0)
        struct terrain_waterfall_constants
        {
            uint falls;           // terrain_waterfall の並び(g_buffers の番号)
            uint first;           // このドローの最初の滝(SV_InstanceID に足す)
            uint shape;           // 幕の列(下位 8 ビット)・行(次の 8 ビット)・枚数(次の 8 ビット)・しぶきの数(上位 8 ビット)
            uint padding;
        };
        NE_SHADER_SIZE( terrain_waterfall_constants, 16 );

        // フレームの定数(b1。terrain::waterfall_look)
        struct terrain_waterfall_frame
        {
            environment_light environment;   // 空の光(ne/environment.hlsli)
            float3 sun_direction;            // 太陽への向き(単位)
            float time;
            float3 sun_illuminance;
            float speed;
            float3 foam_color;
            float opacity;
            float3 water_color;
            float throw_distance;
            float mist;
            uint shadow_cascades;            // 平行光源の影(slots::shadow_cascades と directional_shadow。パスの中で入れる。無ければ invalid_index)
            uint shadow_map;
            float padding;
        };
        NE_SHADER_SIZE( terrain_waterfall_frame, 192 + 80 );

        // 水面のフレームの定数(b1。ne.terrain_water)
        struct terrain_water_frame
        {
            terrain_frame terrain;           // 格子と形の寄せ方(色は使わない)
            environment_light environment;   // 映り込みと水の中の光(ne/environment.hlsli)
            float3 sun_direction;            // 太陽への向き(単位)
            float time;                      // 波を動かす時刻(秒)
            float3 sun_illuminance;
            uint background;                 // 水を描く前の scene_color のコピー(g_textures の番号。パスの中で入れる)
            float3 absorption;               // 1 メートルあたりの吸収
            float roughness;
            float3 scattering;               // 水の中で散った光の色
            float wave_height;
            float wave_length;
            float wave_speed;
            float refraction;
            uint debug;                      // 調べるための表示(ne.terrain_water の debug。terrain_water_debug_*。0 なら普通に描く)
            float3 foam_color;               // 瀬の泡の基本色(線形)
            float rapids;                    // 瀬の泡の強さ(terrain::water_look::rapids)
            // 水の計算(terrain.water.tiles が invalid_index でなければ): 格子の水面の流れの向きと速さを、計算のタイルの表・水深・
            // 東と南の面の流量(terrain.water)から求めて、波を流れに乗せて流し、流れが摩擦で失う力で瀬の泡を出す
            float foam_power_start;          // 流れが摩擦で失う力(W/m²。ρ g n² |v|³ / h^(1/3))がここから泡を出し始め、
            float foam_power_end;            // ここで全部(rapids)
            // 遠景の層の水面の流れの速さ(水の計算が無い層。float2 = ワールドの x, z の m/s をサンプルごとに。g_buffers の番号。無ければ invalid_index)。
            // 水の計算と同じく波を流れに乗せ、流れが失う力で瀬の泡を出す(水深は層の水面 − 地面)
            uint layer_flow;
            float foam_manning;              // 流れが失う力の Manning の粗さ
        };
        NE_SHADER_SIZE( terrain_water_frame, 1600 + 144 + 64 + 80 + 160 + 32 + 16 + 32 + 32 + 16 + 32 + 32 - 48 + 48 + 16 );

        // ne.terrain_water の debug(調べるための表示)
        static const uint terrain_water_debug_off = 0;
        static const uint terrain_water_debug_normal = 1;       // 法線(0.5 + 0.5 × n)
        static const uint terrain_water_debug_depth = 2;        // 水の深さ(1 m で白。0 は赤)
        static const uint terrain_water_debug_below = 3;        // 水の中の景色だけ(屈折と吸収)
        static const uint terrain_water_debug_reflection = 4;   // 映り込みと太陽の照り返しだけ(Fresnel を掛けた後)
        static const uint terrain_water_debug_flow = 5;         // 流れ(水の計算か遠景の層の流れ)の向きと速さ(赤緑。4 m/s で全部)と瀬の泡(青)

        // 草のフレームの定数(b1。ne.terrain_grass。輪ごとに 1 回描く)。見た目は terrain.grass
        struct terrain_grass_frame
        {
            terrain_frame terrain;      // 高さの読み方と草の見た目(色・形の寄せ方は使わない)
            float2 grid_origin;         // この輪の格子の角(ワールドの x, z。間隔の倍数にそろえる)
            float spacing;              // 格子(株)の間隔(メートル)
            uint grid_count;            // 格子の一辺の点の数(インスタンスは grid_count²)
            float2 center;              // 輪の真ん中(カメラの x, z)
            float inner_radius;         // この輪が受け持つ距離(inner 以上 outer 未満)
            float outer_radius;
            float fade_radius;          // ここから一番外の輪の終わりまでで低くして消す
            float max_radius;
            float width;                // 葉の幅(メートル。この輪の間隔と葉の数に合わせて広げた値)
            uint blades;                // 株 1 つの葉の数(この輪。インスタンス 1 つが株 1 つ)
            float keep_end;             // この輪の外の端で残す株の割合(輪の外側の半分で 1 からこれへ減らし、次の輪の草の量とそろえる。段が見えない)
            float clump_scale;          // 株の葉を散らす範囲の倍率(間隔と同じ割合。外の輪でも葉が房に固まらず、遠くが点々にならない)
            float2 padding;
        };
        NE_SHADER_SIZE( terrain_grass_frame, 1328 + 144 + 64 + 80 + 160 + 32 + 16 + 32 + 64 + 32 + 48 + 16 );
        static const uint terrain_grass_segments = 4;   // 葉 1 枚の節の数
        static const float terrain_grass_ring_overlap = 0.1f;   // 輪の境目を重ねる幅(半径に対して ±)。内の輪の株が縮み、外の輪の株が育つ
        static const uint terrain_grass_blade_vertices = ( terrain_grass_segments - 1u ) * 6u + 3u;   // 葉 1 枚: 四角(三角形 2 つ)の列と先の三角形

        // scene_color をコピーする(ルート定数)
        struct terrain_water_copy_constants
        {
            uint source;
            uint width;
            uint height;
            uint padding;
        };
        NE_SHADER_SIZE( terrain_water_copy_constants, 16 );
        static const uint terrain_water_copy_group = 8;

        // ne.terrain_canopy: 樹冠による空の遮り(ルート定数)。出力は ambient_occlusion と同じ大きさ
        struct terrain_canopy_constants
        {
            uint depth;          // scene_depth
            uint ao_in;          // 前の ambient_occlusion(invalid_index なら 1)
            uint cover;          // 森の密度の覆い(cell_paint。1 マス 1 バイト、行は 4 バイトの倍数)
            uint canopy;         // マスの樹冠の上端の、地面からの高さ(同じ並び。canopy_unit 単位。invalid_index なら canopy_height で一定)
            uint heights;        // 地形の高さ(サンプルごとに float2 = 地面、水面。invalid_index なら地面の高さを 0 とする)
            uint width;          // 出力の大きさ
            uint height;
            uint depth_width;    // scene_depth の大きさ
            uint depth_height;
            uint cells_x;
            uint cells_z;
            uint samples_x;
            uint samples_z;
            uint padding1;
            uint padding2;
            uint padding3;
        };
        NE_SHADER_SIZE( terrain_canopy_constants, 64 );

        // ne.terrain_canopy のフレームの定数(b1)
        struct terrain_canopy_frame
        {
            float2 cell_origin;     // 覆いのマス (0, 0) の角のワールドの x, z
            float  cell_size;
            float  strength;        // 覆いが 1 で樹冠の下のときに減らす空の光の割合
            float2 height_origin;   // 高さのサンプル (0, 0) のワールドの x, z
            float  spacing;         // 高さのサンプルの間隔
            float  canopy_height;   // 樹冠の上端の地面からの高さ(メートル。canopy が無いとき)。これより上は遮らない
            float  depth;           // 樹冠の厚み(メートル)。上端からこれより下は、葉の量が増えない(幹だけ)
            float  density;         // 森の密度が 1 の所の、樹冠の中の葉の濃さ(1 メートルあたりの光の減り方)
            float  canopy_unit;     // canopy の 1 の大きさ(メートル)
            float  fade_start;      // カメラからの距離(メートル): ここから遮りを弱め、fade_end で 0(遠くは日の当たる樹冠の上の面が見える)。
            float  fade_end;        // fade_end が fade_start 以下なら弱めない
            float3 padding;
        };
        NE_SHADER_SIZE( terrain_canopy_frame, 64 );
        static const uint terrain_canopy_group = 8;
    }
}

#endif
