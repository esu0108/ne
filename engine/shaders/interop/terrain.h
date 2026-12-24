// terrain.hlsl と ne.terrain・ne.terrain_shadows(engine/src/terrain/render_features.cpp)が共有する定義
#ifndef NE_INTEROP_TERRAIN_H
#define NE_INTEROP_TERRAIN_H

#include "ne/interop/environment.h"
#include "ne/interop/types.h"

#include "interop/terrain_virtual_texture.h"

#ifdef __HLSL_VERSION
#define NE_TERRAIN_FN
#else
#define NE_TERRAIN_FN inline
#include <algorithm>
#include <cmath>
#endif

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

        static const uint terrain_max_material_layers = 12;
        static const uint terrain_max_covers = 6;    // terrain::max_covers
        static const uint terrain_draw_covers = 2;   // 覆い 0・1 のバッファの番号は terrain_draw_constants(cover・cover1)。その先は terrain_frame::covers
        static const uint terrain_layer_triplanar = 1u << 0;
        static const uint terrain_layer_regular = 1u << 1;     // 並びのある模様(terrain::material_layer::regular)

        // マテリアルのレイヤー(terrain::material_layer。テクスチャはバインドレスの番号、無ければ invalid_index)
        struct terrain_material_layer
        {
            uint albedo;
            uint normal;
            uint orm;
            uint flags;           // terrain_layer_triplanar・terrain_layer_regular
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

        // terrain_overlay.hlsl の定数(b0。b1 は terrain_overlay)
        struct terrain_overlay_constants
        {
            uint depth;       // scene_depth
            uint gbuffer_c;   // フラグを読む
            uint width;
            uint height;
        };
        NE_SHADER_SIZE( terrain_overlay_constants, 16 );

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

        // 覆い terrain_draw_covers 以降(terrain_frame::covers。ルート定数に空きが無いので、バッファの番号もフレームの定数に置く)
        struct terrain_frame_cover
        {
            uint buffer;        // マスごとの覆い(パスの中で入れる。無ければ invalid_index)
            uint layer;         // 覆いの重みで混ぜるレイヤーの番号 + 1(0 なら混ぜない)
            float occlusion;    // 覆いが 1 の所で、空の光(AO)を減らす割合
            float grass_bare;   // 覆いが 1 の所で草を生やさない割合(0〜1。terrain::grass_look::bare)
        };
        NE_SHADER_SIZE( terrain_frame_cover, 16 );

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
            float cover1_bare;          // 覆い 1(苔など)が 1 の所で草を生やさない割合(0〜1。覆い 2 以降は terrain_frame_cover::grass_bare)
            float clump_radius;         // 株の根元の広がり(メートル)
            float curl;                 // 葉が弓なりに曲がる強さ(先までに曲がる角度。ラジアン)
            float lodging;              // 葉が風下へ寝る強さ(0〜1。いつもの風で倒れた草原)
            float gust;                 // 突風で倒れる強さ(0〜1)
            float gust_size;            // 突風の模様の大きさ(メートル)
            float gust_speed;           // 突風の模様が風下へ流れる速さ(メートル/秒)
            float ground;               // 草の生える所の地面を草の色にする強さ(0〜1。ne.terrain)
            uint enabled;               // 0 なら草は無い(ne.terrain も地面を変えない)
            float near_radius;          // 一番内側の輪の外の半径。この 2 倍より遠い草は、遠いほど地面の草原の色へ寄せる
            float canopy_depth;         // 葉の重なりの厚さ(見下ろしたとき、葉の間の陰の奥が見える割合 = exp( −これ ÷ 見下ろす角度の余弦 ))
            float variation;            // 明るさと色合いのムラの強さ(0〜1)
            float snow_blend;           // snow_height の手前この高さ(メートル)から、高いほど草が疎らになる
            float ground_texture_amount;   // 草原の地面の絵の強さ(0〜1)
            uint ground_texture;        // 草原の地面の絵(上から見た草の葉の base_color。無ければ invalid_index)
            float ground_texture_size;  // 絵が 1 回繰り返す長さ(メートル。一番細かい大きさ)
            // 草の育ち具合(覆い vigor_cover。0 = 乾いてやせた所、0.5 = ふつう、1 = 湿って肥えた所)で変えるもの
            float2 vigor_height;        // 背丈の倍率( やせた所, 肥えた所 )
            float3 vigor_dry_tint;      // やせた所の葉と地面の色に掛ける色
            uint vigor_cover;           // 育ち具合の覆いの番号(無ければ invalid_index)
            float3 vigor_wet_tint;      // 肥えた所の色に掛ける色
            float vigor_dry_leaves;     // やせた所で増える枯れ葉の割合(0〜1)
        };
        NE_SHADER_SIZE( terrain_grass_look, 208 );

        // フレームの定数(b1)
        // 水の計算(terrain::gpu_shallow_water)の水から描く水面を作るときに読むもの(tiles が invalid_index なら高さのバッファの描く水面を読む)。
        // 計算が作った「水際までの距離と近くの水面」(shore。interop/shallow_water.h の shallow_water_shore)から:
        // - 水の中(距離が 0 以下)はその水面
        // - 水の外は、その水面と「地面 − 沈める深さ」の低いほう。沈める深さは、距離が terrain_shore_first サンプルまでは shore_min_depth
        //   (terrain::water_look::shore_gap。岸の線は水面と地面の交わりで、地面の等高線になる)、その先 shore_range メートルかけて
        //   shore_max_depth まで(水辺の帯は水際からのまっすぐな距離で決まる)
        // - 近くに水が無ければ地面の shore_max_depth 下
        // 水面のメッシュはサンプルごとにこの値を作って混ぜる(terrain_water_level)。地面の側(濡れた色・水辺の帯・草)は、距離と水面を混ぜてから
        // 沈める(terrain_ground_water。縁が格子の階段にならない)
        // 計算が持たないタイルは、水面を保つサンプル(海)だけが水の中(周り 8 サンプルを調べる。海だけのタイルを計算は持たない)
        static const float terrain_shore_first = 1.5f;   // 水際の外 1 サンプル(斜めは √2)まで
        struct terrain_water_source
        {
            uint tiles;          // タイルの表(interop/shallow_water.h)。パスの中で入れる
            uint depth;          // 水深(枠ごと。流れの速さに使う)
            uint fixed;          // 水面を保つサンプル(1 ビットずつ。無ければ invalid_index)
            uint tiles_x;
            float fixed_level;
            float shore_range;
            float shore_min_depth;
            float shore_max_depth;
            uint east;           // 東・南の面の流量(枠ごと。interop/shallow_water.h の並び)
            uint south;
            uint shore;          // 一番近い水の中のサンプルまでの距離とその水面(枠ごと)
            uint padding;
        };
        NE_SHADER_SIZE( terrain_water_source, 48 );

        // terrain_frame::debug(ne.terrain のパラメータ。描く速さを調べるために、GBuffer のピクセルシェーダーの一部を切る)
        static const uint terrain_debug_show_lod = 1u;      // LOD ごとの色
        static const uint terrain_debug_flat = 2u;          // 穴の判定だけ残し、一定の色と上向きの法線を書く(頂点・ラスタライズの時間だけになる)
        static const uint terrain_debug_no_material = 4u;   // マテリアルのレイヤー(重み・テクスチャ・覆い・濡れ)を読まず、高さと傾きの色にする
        static const uint terrain_debug_no_meadow = 8u;     // 草地の見た目(terrain_meadow)を求めない
        static const uint terrain_debug_no_rock = 16u;      // 岩の見た目と岩の模様(terrain_apply_rock_look・_detail)を求めない
        static const uint terrain_debug_no_water = 32u;     // 水際の判定(terrain_ground_water)を読まず、乾いた地面とする
        static const uint terrain_debug_no_covers = 64u;    // 覆い(terrain_apply_cover・terrain_apply_cover_far)を混ぜない
        static const uint terrain_debug_no_rock_look = 128u;      // 岩の見た目(terrain_apply_rock_look。くぼみと地層の縞)を求めない
        static const uint terrain_debug_no_rock_big = 256u;       // 岩の模様の大きな板を求めない
        static const uint terrain_debug_no_rock_small = 512u;     // 岩の模様の小さな板を求めない
        static const uint terrain_debug_no_rock_surface = 1024u;  // 岩の面のゆるい凹凸と雨の筋を求めない
        static const uint terrain_debug_show_vt = 2048u;          // 見た目をためたページ(RVT)のレベルの色(読まなかった所は黒)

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
            uint debug;                     // 調べるためのフラグ(terrain_debug_*。ne.terrain のパラメータ)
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
            terrain_frame_cover covers[ terrain_max_covers - terrain_draw_covers ];   // 覆い 2 以降
            uint cover_rules;                                    // ビット i が立っていれば、覆い i の重みにレイヤーの決まりを掛ける(terrain::cover_layer::rules)
            uint3 cover_padding;
            // 水辺の濡れた地面(terrain::wet_look)と、水辺のレイヤーの高さの揺らし(terrain_material::shore_noise)
            float3 wet_tint;          // darkening × tint
            float wet_height;         // 0 なら濡らさない
            float wet_roughness;
            float shore_noise;
            // 塗り分けに使う高さの揺らし(terrain_material::height_noise・height_aspect。terrain_ground.hlsli の terrain_rule_height())
            float height_noise;       // 模様で ± この高さ(メートル。0 なら揺らさない)
            float height_noise_scale; // 模様の大きさ(メートル)
            float2 height_aspect;     // 斜面の向きで変える高さ(メートル。日の当たる向き × 量。法線の x・z との内積だけ低く数える)
            float2 height_padding;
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
            terrain_vt::frame vt;     // 見た目をためたページ(本体の地形の GBuffer だけ。ほかは vt.table が invalid_index)
        };
        NE_SHADER_SIZE( terrain_frame, 1328 + 144 + 64 + 80 + 160 + 32 + 16 + 32 + 32 + 48 + 16 + 32 + 32 + 16 + 32 + 80 + 48 + 176 + 160 );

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

        // 水面の波 1 つ(波の表の要素。作るのは C++ の terrain::water_waves()・caustics_waves()。決まりは engine/src/terrain/water_waves.h)。
        // 位置 xz・時刻 t での傾き(dh/dx, dh/dz)= direction × steep × cos( k × dot( direction, xz ) − omega × t + phase )
        static const uint terrain_max_waves = 48;   // 波の表に入る波の数の上限
        struct terrain_wave
        {
            float2 direction;   // 進む向き(単位)
            float k;            // 波数(2π ÷ 波長。ラジアン/m)
            float omega;        // 角速度(ラジアン/秒)
            float phase;        // 位相(ラジアン)
            float steep;        // 傾きの振幅(振幅 × 波数)
            float wave_length;  // 波長(メートル)。表は長い順
            float power_after;  // この波から表の終わりまでの、steep の 2 乗の合計(interop/wave_range.h)
        };
        NE_SHADER_SIZE( terrain_wave, 32 );
        static const float terrain_water_grown_limit = 1.5f;   // 育つ一番長い波長のこの倍から先の波は立たない(terrain_water::wave_up_to())
        static const float terrain_water_shortest_pixels = 2.0f;   // 1 ピクセルの幅のこの倍より短い波は形に出ない(terrain_water::wave_fade())
        static const float terrain_water_eta = 1.0f / 1.333f;   // 空気から水へ入る光の屈折(屈折率の比)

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
            float refraction;
            float3 foam_color;               // 瀬の泡の基本色(線形)
            uint debug;                      // 調べるための表示(ne.terrain_water の debug。terrain_water_debug_*。0 なら普通に描く)
            float rapids;                    // 瀬の泡の強さ(terrain::water_look::rapids)
            // 水の計算(terrain.water.tiles が invalid_index でなければ): 格子の水面の流れの向きと速さを、計算のタイルの表・水深・
            // 東と南の面の流量(terrain.water)から求めて、波を流れに乗せて流し、流れが摩擦で失う力で瀬の泡を出す
            float foam_power_start;          // 流れが摩擦で失う力(W/m²。ρ g n² |v|³ / h^(1/3))がここから泡を出し始め、
            float foam_power_end;            // ここで全部(rapids)
            // 遠景の層の水面の流れの速さ(水の計算が無い層。float2 = ワールドの x, z の m/s をサンプルごとに。g_buffers の番号。無ければ invalid_index)。
            // 水の計算と同じく波を流れに乗せ、流れが失う力で瀬の泡を出す(水深は層の水面 − 地面)
            uint layer_flow;
            float foam_manning;              // 流れが失う力の Manning の粗さ
            // 水底の光の網(コースティクス。terrain_caustics.hlsl が作るテクスチャ): 水の中の景色のうち、太陽の光の分を明るく・暗くする
            uint caustics;                   // g_textures の番号(無ければ invalid_index。パスの中で入れる)
            float caustics_size;             // テクスチャ 1 枚の大きさ(メートル。繰り返す)
            float caustics_texel;            // mip 0 の 1 テクセルの大きさ(メートル)
            float caustics_strength;         // 強さ(terrain::water_look::caustics)
            uint wave_count;                 // 水面の波の表の、波の数
            // 風の波が育つ距離(吹送距離): 覆いのバッファ fetch_cover(水際までの距離。terrain_water::shore_distance()。パスの中で入れる)から、場所ごとに。無ければ invalid_index
            // (どこも fetch_full の広い水)。長い波ほど広い水でしか育たない(一番育つ波長 ∝ 吹送距離^0.66。JONSWAP)
            uint fetch_cover;
            float fetch_full;                // この吹送距離(メートル)で、一番長い波(wave_longest)まで育つ
            float wave_longest;              // 波の表の一番長い波長(メートル。terrain::water_look::wave_length)
            // 流れの乱れのさざ波: 流れが摩擦で失う力(W/m²)が ripple_power_start から ripple_power_end までで、短い波を 0 から全部へ
            // (川の水面は、風より流れで荒れる。淵の遅く深い所は静かで、瀬の速く浅い所は細かく波立つ)
            float ripple_power_start;
            float ripple_power_end;
            float ripple_shortest;           // 流れの乱れで立つ一番長い波長の下限・上限(メートル。その間は 2π v² / g)
            float ripple_longest;
            // 水面の反射(interop/water_reflections.h。半分の解像度。パスの中で入れる。無ければ invalid_index なら空の映り込みだけ):
            // rgba16f の rgb = 当たった光 × 当たった割合、a = 当たった割合と、r32f の当たった距離
            uint reflection;
            uint reflection_distance;
            uint caustics_use;               // このフレームに光の網を作ったか(terrain_caustics_use のバッファ。g_buffers の番号。invalid_index ならいつも作る)
            terrain_wave waves[ terrain_max_waves ];   // 水面の波の表(terrain::water_waves()。前から wave_count 個。長い順)
        };
        NE_SHADER_SIZE( terrain_water_frame, 1600 + 144 + 64 + 80 + 160 + 32 + 16 + 32 + 32 + 16 + 32 + 32 - 48 + 48 + 16 + 64 + 16 + 32 * 48 + 16 + 32 + 80 + 48 + 32 + 176 + 160 );   // 48: 覆い 5、32: 波の育ち(吹送距離・流れのさざ波)、176: terrain_frame::vt

        // 水底の光の網のテクスチャ(terrain_caustics.hlsl)。色の i 番目の成分 = 水深 terrain_caustics_first_depth × 2^i での明るさ(平均 1)
        static const uint terrain_caustics_slices = 4;
        static const float terrain_caustics_first_depth = 0.5f;
        static const uint terrain_caustics_mips = 6;          // mip の数(一辺は 32 の倍数)
        static const uint terrain_caustics_group = 8;
        static const float terrain_caustics_max_light = 64.0f;   // 描くときの 1 ピクセルの明るさの上限(光が 1 点に集まる所)
        static const float terrain_caustics_vanish_mip = 6.0f;   // この mip より粗く見る所は一様(1 つ手前の mip から消していく)
        static const float terrain_caustics_max_gain = 8.0f;     // 読むときの明るさの上限(倍。細い線の輝きを抑える)
        // 作るときの定数(b1)
        struct terrain_caustics_frame
        {
            float3 sun_direction;   // 太陽への向き(単位)
            float time;             // 波を動かす時刻(秒)
            float size;             // テクスチャ 1 枚の大きさ(メートル)
            float resolution;       // 一辺のテクセル
            float step;             // 水面の格子の間隔(メートル)
            uint grid;              // 水面の格子の一辺のマス(両側の margin を含む)
            uint margin;            // 繰り返しの 1 つ分の外に足すマス(片側)
            uint wave_count;        // 波の表の、波の数
            uint shifts;            // 格子の点ごとのずれ(terrain_caustics_shifts_cs が書く float2。g_buffers の番号。パスの中で入れる)
            uint padding1;
            terrain_wave waves[ terrain_max_waves ];   // 繰り返しに合わせた波の表(terrain::caustics_waves()。前から wave_count 個)
        };
        NE_SHADER_SIZE( terrain_caustics_frame, 48 + 32 * 48 );
        // mip を作るときの定数(b0)。UAV は u0〜u5 = mip 0〜5
        struct terrain_caustics_mips_constants
        {
            uint source;       // 描いた結果(g_textures の番号)
            uint resolution;   // 一辺のテクセル
            uint padding0;
            uint padding1;
        };
        NE_SHADER_SIZE( terrain_caustics_mips_constants, 16 );

        // 光の網が見える画素があるかを調べる(terrain_caustics_use_cs)。無ければ網を作らない
        // 出力 u0 のバッファ: 初めは全部 0。見える画素があれば、網を描く数と mip のディスパッチの数を入れる
        struct terrain_caustics_use
        {
            uint draw[ 4 ];       // 間接描画の引数(頂点の数、水深の数、0、0)
            uint dispatch[ 3 ];   // mip を作る間接ディスパッチの引数
            uint used;            // 1 なら網を作った(水面のシェーダーが読む)
            uint shifts[ 3 ];     // 格子の点ごとのずれを求める間接ディスパッチの引数
            uint padding;
        };
        NE_SHADER_SIZE( terrain_caustics_use, 48 );

        // その定数(b0)
        struct terrain_caustics_use_constants
        {
            uint guide;           // 水面の深度(半分の解像度。g_textures の番号)
            uint depth;           // 水を描く前の scene_depth(元の大きさ)
            uint width;           // 半分の解像度
            uint height;
            uint full_width;      // 元の大きさ
            uint full_height;
            float vanish;         // 1 ピクセルの幅がこの長さ(メートル)から先は、網が消える
            uint vertices;        // 網を描く頂点の数
            uint groups;          // mip を作るグループの数(一辺)
            uint shift_groups;    // 格子の点ごとのずれを求めるグループの数(一辺)
        };
        NE_SHADER_SIZE( terrain_caustics_use_constants, 40 );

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
            uint leaf_kind;             // この輪の葉の種類(terrain_grass_leaf_*)
            uint segments;              // 葉 1 枚の節の数(terrain_grass_leaf_blade のとき)
            float strand_pitch;         // 葉の束を切り抜くときの、葉 1 本あたりの幅(メートル。1 ピクセルの 2 倍より細かくはしない)
            uint ring;                  // 輪の番号(引数バッファの terrain_grass_arguments の位置)
            uint first_clump;           // 選んだ株のバッファ(terrain_grass_clump)の、この輪の先頭
            uint clumps;                // 選んだ株のバッファ(バインドレス。頂点シェーダーが読む)
            uint pyramid;               // 隠れているかを調べる深度のピラミッド(セルの一番奥。バインドレス。カリングが読む。無ければ invalid_index)
            uint3 padding;
        };
        NE_SHADER_SIZE( terrain_grass_frame, 1328 + 144 + 64 + 80 + 160 + 32 + 16 + 32 + 64 + 32 + 48 + 16 + 64 + 16 + 32 + 16 + 80 + 48 + 16 + 176 + 160 );   // 48: 覆い 5 の cover_far と covers、16: カリング、176: terrain_frame::vt

        // カリング(terrain_grass_cull_cs)が選んだ株 1 つ。頂点シェーダーは株を判定し直さず、これを読んで葉を作る
        struct terrain_grass_clump
        {
            float2 xz;            // 株の真ん中
            float ground;         // 地面の高さ
            float height;         // 株の背丈(消し方・なじませ方・輪の重ねを掛けた値)
            float2 slope;         // 地面の傾き(1 メートルあたりの高さの差。x・z)
            float presence;       // 株の大きさの割合(輪の重ねと間引き。葉の幅に掛ける)
            float gust;           // 突風の強さ
            float mottle;         // 背丈と色のムラ(0〜1)
            float vigor;          // 育ち具合
            float rule_slope;     // 地形の塗り分けと同じ傾き・高さ(遠くの葉の色を草原に寄せる)
            float rule_height;
            uint2 cell;           // 格子の点(int2 のビット。乱数の種)
            float2 padding;
        };
        NE_SHADER_SIZE( terrain_grass_clump, 64 );
        static const uint terrain_grass_cull_group = 64;   // カリングのスレッド数(株 1 つに 1 スレッド)
        static const uint terrain_grass_segments = 4;   // 一番内側の輪の、葉 1 枚の節の数
        static const float terrain_grass_ring_overlap = 0.1f;   // 輪の境目を重ねる幅(半径に対して ±)。内の輪の株が縮み、外の輪の株が育つ
        // 葉の種類
        static const uint terrain_grass_leaf_blade = 0u;    // 葉 1 枚: 節ごとの四角の列と先の三角形。幅は先へ細る(terrain_grass::blade_width())
        static const uint terrain_grass_leaf_bundle = 1u;   // 葉の束: 根元から扇に開く三角形 1 つを、根元から伸びる何本かの細い葉に切り抜く
        // 外の輪の葉の決まり(輪 k は株の間隔が 2^k 倍。engine/src/terrain/grass_rings.cpp が輪を作る)。
        // - 葉の形: 節の数を輪ごとに半分にする(4 → 2)。節が 1 つになる輪から先は葉の束
        // - 葉の数: 株 1 つの頂点の数を、輪 2 つで半分にする(2^k の −blades_power 乗)。形を簡単にして浮いた頂点は、葉の数に回す
        // - 葉の幅: 描く葉の量(葉の面積 ÷ 地面の面積)が、輪 1 つごとに 2 の terrain_grass_amount_power 乗(約 0.71 倍)になるように決める
        // 地面の側(terrain_ground.hlsli の grass_amount())は、葉の量に合わせて葉の下の陰を薄くする
        static const float terrain_grass_ring_blades_power = 0.5f;
        static const float terrain_grass_amount_power = -0.5f;
        static const float terrain_grass_blade_taper = 0.8f;   // 葉 1 枚の幅が先までに細る割合(幅 = 1 − これ × t²)
        // 葉の束の中の葉 1 本(束の幅を本数で割った持ち分の中に 1 本)
        static const float terrain_grass_strand_fill = 0.85f;      // 葉の幅(持ち分の幅に対して。束の先での値)
        static const float terrain_grass_strand_tip = 0.3f;        // 葉の先のこの割合で、幅が 0 まで細る
        static const float terrain_grass_strand_top_min = 0.7f;    // 葉の長さ(束の長さに対して。これ〜1 の乱数)
        static const float terrain_grass_strand_wander = 0.4f;     // 葉の真ん中が持ち分の真ん中からずれる幅(持ち分の幅に対して。± この半分の乱数)

        // 水際までの距離の覆い(terrain::water_look::fetch_cover)の詰め方: 0〜255 に log2( 1 + 距離 ) を 0〜log2( 1 + terrain_shore_distance_max )
        // で詰める(細い川の数メートルと、湖・海の数キロメートルを、同じ割合の細かさで)
        static const float terrain_shore_distance_max = 4095.0f;   // メートル(これより遠い所は同じ値)
        namespace terrain_water
        {
#ifndef __HLSL_VERSION
            using std::clamp;
            using std::exp2;
            using std::log2;
            using std::max;
            using std::min;
            using std::pow;
#endif
            // 覆いの値(0〜1)から距離(メートル)
            NE_TERRAIN_FN float shore_distance( float value ) { return exp2( value * log2( 1.0f + terrain_shore_distance_max ) ) - 1.0f; }

            // 距離(メートル)から覆いの値(0〜1。覆いのバイトは × 255 を丸める)
            NE_TERRAIN_FN float shore_distance_value( float distance )
            {
                return log2( 1.0f + clamp( distance, 0.0f, terrain_shore_distance_max ) ) / log2( 1.0f + terrain_shore_distance_max );
            }

            // 波の育ち(水面のピクセルシェーダー terrain_water.hlsl と、テストが同じ式を使う)。波の表は広い水で風の波が育ちきった形で、
            // 場所ごとに波 1 つずつの強さ(0〜1)を掛ける

            // 一番長い波長 longest まで立つ強さ: それより短い波は 1、longest の terrain_water_grown_limit 倍で 0
            NE_TERRAIN_FN float wave_up_to( float wave_length, float longest )
            {
                return clamp( ( terrain_water_grown_limit * longest - wave_length ) / max( ( terrain_water_grown_limit - 1.0f ) * longest, 1e-4f ), 0.0f, 1.0f );
            }

            // 風の波が育つ一番長い波長(メートル): 水際までの距離 shore が fetch_full なら wave_longest(JONSWAP: 距離^0.66)
            NE_TERRAIN_FN float wind_longest( float wave_longest, float shore, float fetch_full )
            {
                return wave_longest * pow( clamp( shore / max( fetch_full, 1e-3f ), 0.0f, 1.0f ), 0.66f );
            }

            // 流れの乱れで立つ一番長い波長(メートル): 流れの速さ speed で止まって見える波 2π v² / g を shortest〜longest で抑える
            NE_TERRAIN_FN float ripple_longest( float speed, float shortest, float longest )
            {
                return clamp( 6.2831853f * speed * speed / 9.81f, shortest, max( longest, shortest ) );
            }

            // 波 1 つの強さ(0〜1): 風の波と、流れの乱れのさざ波(強さ ripple)の大きいほう
            NE_TERRAIN_FN float wave_grown( float wave_length, float wind, float ripple, float ripple_length )
            {
                return max( wave_up_to( wave_length, wind ), ripple * wave_up_to( wave_length, ripple_length ) );
            }

            // 波 1 つが形に出る割合(0〜1): 1 ピクセルの幅 footprint(メートル)の terrain_water_shortest_pixels 倍の波長で 0
            NE_TERRAIN_FN float wave_fade( float wave_length, float footprint )
            {
                return clamp( 1.0f - terrain_water_shortest_pixels * footprint / wave_length, 0.0f, 1.0f );
            }
        }

        // 草の葉の形の式(頂点シェーダー・ピクセルシェーダーと、葉の面積を数える grass_rings.cpp が同じ式を使う)
        namespace terrain_grass
        {
#ifndef __HLSL_VERSION
            using std::max;
            using std::min;
#endif
            // 葉 1 枚(または葉の束 1 つ)の頂点の数
            NE_TERRAIN_FN uint leaf_vertices( uint kind, uint segments ) { return kind == terrain_grass_leaf_bundle ? 3u : ( segments - 1u ) * 6u + 3u; }

            // 葉 1 枚の幅(根元の幅に対して)。t は根元 0 〜 先 1
            NE_TERRAIN_FN float blade_width( float t ) { return 1.0f - terrain_grass_blade_taper * t * t; }

            // 葉の束の中の葉 1 本が、高さ along(束の根元 0 〜 先 1)の所で、持ち分の幅に占める割合(0〜1)。top は葉の長さ(束の長さに対して)。
            // 束は扇の形(幅が along に比例)なので、割合を along に反比例させると葉の実際の幅がほぼ一定になる。
            // 根元の近くは 1(隣の葉とつながる)。割合を一定にすると、葉が 1 ピクセルよりずっと細くなって見えない
            NE_TERRAIN_FN float strand_cover( float along, float top )
            {
                if( along > top )
                {
                    return 0.0f;
                }
                const float tip = min( max( ( 1.0f - along / top ) / terrain_grass_strand_tip, 0.0f ), 1.0f );
                return tip * min( 1.0f, terrain_grass_strand_fill / max( along, 1e-3f ) );
            }
        }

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

#undef NE_TERRAIN_FN

#endif
