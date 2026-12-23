#pragma once

// 組み込みのブラックボードのスロット(公開の仕様)。
// render_feature を置き換えるときは、同じスロットに同じ仕様のリソースを書く。
// 任意のスロットのうち、既定値で意味が合わないもの(シャドウ、露出、ブルーム)は、読む側が rg_blackboard::find() で読み、
// 無ければその機能なしで描く。

#include "ne/render/blackboard.h"
#include "ne/render/shadow_cascades.h"

namespace ne::render
{
    // 平行光源の影のカスケード(CPU の値。ne.directional_shadows が directional_shadow と一緒に書く)。
    // 常駐描画シーンに入れない物(機能が自分で描く物)が影を落とすには、after_opaque の ne.directional_shadows より後の機能が、
    // directional_shadow のスライス i に load で深度を描き足し、directional_shadow に書き直す。
    // 描き方は ne.directional_shadows と同じにする: 視点 = set.cascades[ i ].view_projection、深度テスト greater_equal と書き込み、
    // 深度クリップなし(光源の手前の物を押し込む)、このラスタライザーの深度バイアス
    struct directional_shadow_views
    {
        shadow_cascade_set set;
        u32 resolution = 0;   // シャドウマップの一辺(テクセル)
        i32 depth_bias = 0;
        float slope_scaled_depth_bias = 0.0f;
    };
}

namespace ne::render::slots
{
    // 最終的な出力先(ビューのバックバッファ)。renderer がフレームの最初に書く。形式はスワップチェーンによる
    inline constexpr rg_slot<rg_texture> final_output{ .name = "final_output" };

    // シーンの色。線形 HDR(RGBA16F か R11G11B10F)。トーンマッピングの後は表示用の線形な値(0〜1、Rec.709 の原色)
    inline constexpr rg_slot<rg_texture> scene_color{
        .name = "scene_color", .formats = { rhi::format::r16g16b16a16_float, rhi::format::r11g11b10_float } };

    // シーンの深度。D32F、reversed-Z(近くが 1、遠くが 0)、遠方無限
    inline constexpr rg_slot<rg_texture> scene_depth{ .name = "scene_depth", .formats = { rhi::format::d32_float } };

    // GBuffer(中身は ne/gbuffer.hlsli の ne_decode_gbuffer() で読む。d はシェーディングモデルごとの値)
    //
    // 描き足し: 常駐描画シーンに入れない不透明な物(機能が自分で描く物)は、opaque のフェーズで ne.gbuffer より後の機能が描き足してよい。
    // scene_depth(深度テスト greater_equal と書き込み)と gbuffer_a〜d・scene_color・motion_vectors を load で描く先にし、
    // ピクセルシェーダーは ne_encode_gbuffer() で GBuffer を書き、scene_color に自己発光(無ければ 0)、motion_vectors に画面上の動きを書く。
    // 描いた後は同じスロットに書き直す(後の機能が描き足した結果を読む)
    inline constexpr rg_slot<rg_texture> gbuffer_a{ .name = "gbuffer_a", .formats = { rhi::format::r8g8b8a8_unorm_srgb } };
    inline constexpr rg_slot<rg_texture> gbuffer_b{ .name = "gbuffer_b", .formats = { rhi::format::r10g10b10a2_unorm } };
    inline constexpr rg_slot<rg_texture> gbuffer_c{ .name = "gbuffer_c", .formats = { rhi::format::r8g8b8a8_unorm } };
    inline constexpr rg_slot<rg_texture> gbuffer_d{ .name = "gbuffer_d", .formats = { rhi::format::r8g8b8a8_unorm } };

    // 環境光の遮蔽。R8、1 が遮蔽なし。間接光に掛ける(任意。書く機能が無ければ 1)
    inline constexpr rg_slot<rg_texture> ambient_occlusion{ .name = "ambient_occlusion",
                                                            .formats = { rhi::format::r8_unorm },
                                                            .optional = true,
                                                            .default_value = { 1.0f, 1.0f, 1.0f, 1.0f } };

    // スペキュラ反射(任意。ne.reflections が書く。無ければスペキュラの環境光は環境マップだけ)。scene_depth と同じ大きさの RGBA16F で、
    // rgb = 下のレイヤーのスペキュラに入ってくる放射輝度(線形)、a = 環境マップの代わりに使う重み(0〜1。粗い面・何も無い所は 0)
    inline constexpr rg_slot<rg_texture> specular_reflection{
        .name = "specular_reflection", .formats = { rhi::format::r16g16b16a16_float }, .optional = true };

    // ne.reflections の途中(任意。デバッグ用: ne.debug.reflections が読む)。トレースの大きさの RGBA16F で、中身は shaders/interop/reflections.h
    //   reflection_trace    : トレースの出力(rgb = 放射輝度、a = 当たった距離)
    //   reflection_temporal : 時間方向の出力(rgb = 混ぜた放射輝度、a = 履歴の長さ)。temporal が無効なら無い
    //   reflection_source   : どこで求めたか(R8_UNORM。画面内・DXR・空)。ne.reflections の hybrid は次のフレームの判断にも使う
    inline constexpr rg_slot<rg_texture> reflection_trace{
        .name = "reflection_trace", .formats = { rhi::format::r16g16b16a16_float }, .optional = true };
    inline constexpr rg_slot<rg_texture> reflection_temporal{
        .name = "reflection_temporal", .formats = { rhi::format::r16g16b16a16_float }, .optional = true };
    inline constexpr rg_slot<rg_texture> reflection_source{ .name = "reflection_source", .formats = { rhi::format::r8_unorm }, .optional = true };

    // 画面上の動き(任意。R16G16F)。UV の単位で「このフレームの位置 − 前のフレームの位置」(前のフレームの位置は uv − 動き)。
    // ジッターを含まない。物体とカメラの両方の動きを含み、何も描かれていない所(背景)は 0。
    // 読む側は find() で読み、無い所・背景はカメラの動きを深度から求める
    inline constexpr rg_slot<rg_texture> motion_vectors{
        .name = "motion_vectors", .formats = { rhi::format::r16g16_float }, .optional = true };

    // 平行光源のカスケードシャドウ(任意。書く機能が無ければ影なし)
    // directional_shadow: D32F のテクスチャ配列(スライス = カスケード)、reversed-Z(光源に近いほど 1)
    // shadow_cascades: カスケードの行列と分割(ne/interop/shadow_cascades.h の shader::shadow_cascades、ne/shadow.hlsli で読む)
    inline constexpr rg_slot<rg_texture> directional_shadow{
        .name = "directional_shadow", .formats = { rhi::format::d32_float }, .optional = true };
    inline constexpr rg_slot<rg_buffer> shadow_cascades{ .name = "shadow_cascades", .optional = true };

    // 平行光源の影のカスケード(任意。CPU の値。render::directional_shadow_views)
    inline constexpr rg_value_slot<directional_shadow_views> directional_shadow_views{ .name = "directional_shadow_views" };

    // 点光源・スポットライトと、視錐台のクラスタごとの光の一覧(任意。ne.light_clusters が書く。無ければ平行光源と環境光だけ)。
    // 並びは ne/interop/light_clusters.h、シェーダーは ne/light_clusters.hlsli で読む
    inline constexpr rg_slot<rg_buffer> light_clusters{ .name = "light_clusters", .optional = true };

    // 点光源・スポットライトの影(任意。ne.local_shadows が書く。無ければ影なし)。
    // local_shadows: 光ごとの面とアトラスの中の場所(ne/interop/local_shadows.h、シェーダーは ne/local_shadows.hlsli で読む)。
    // local_shadow_atlas: D32F の 2D テクスチャ(面ごとの区画に分ける。reversed-Z で光に近いほど 1)
    inline constexpr rg_slot<rg_buffer> local_shadows{ .name = "local_shadows", .optional = true };
    inline constexpr rg_slot<rg_texture> local_shadow_atlas{
        .name = "local_shadow_atlas", .formats = { rhi::format::d32_float }, .optional = true };

    // DDGI(任意。ne.ddgi が書く。無ければディフューズの環境光は環境マップか半球の色だけ)。
    // ddgi: プローブ(DDGI。64 個ずつのスロット)、ddgi_index: インデックス(ボリューム・スロット・格子・ブリックの表・粗い代わり。
    // ne/interop/ddgi.h、シェーダーは ne/ddgi.hlsli で読む)
    inline constexpr rg_slot<rg_buffer> ddgi{ .name = "ddgi", .optional = true };
    inline constexpr rg_slot<rg_buffer> ddgi_index{ .name = "ddgi_index", .optional = true };

    // 照度のボリューム(任意。ne.irradiance_volume が書く。並びは ne/interop/irradiance_volume.h、シェーダーは ne/irradiance_volume.hlsli で読む)。
    // ne.lighting はライトマップの無いピクセルのディフューズの環境光を、ボリュームの中ではこれから読む(DDGI より先)
    inline constexpr rg_slot<rg_buffer> irradiance_volumes{ .name = "irradiance_volumes", .optional = true };

    // シーンのレイトレーシングの TLAS(任意。ne.scene_raytracing が書く。DXR 1.1 に対応していなければ無い)。
    // 静的なインスタンスだけを入れ、インスタンスの番号(InstanceID())は常駐描画シーンのインスタンスの番号、
    // 三角形の組の番号(GeometryIndex())は LOD 0 のサブメッシュの番号。すべて不透明。
    // シェーダーは ne/raytracing.hlsli の NE_ACCELERATION_STRUCTURE( 番号 ) で読む。
    // scene_tlas: メッシュの BLAS を作っている途中なら、作り終えた物だけの TLAS(見た目に使うもの向け)。
    // scene_tlas_complete: 同じ TLAS を、静的な物の BLAS がすべてそろったフレームだけ書く(DDGI のベイクのように、
    // 入っていない物があると結果が残ってしまうもの向け)
    inline constexpr rg_slot<rg_acceleration_structure> scene_tlas{ .name = "scene_tlas", .optional = true };
    inline constexpr rg_slot<rg_acceleration_structure> scene_tlas_complete{ .name = "scene_tlas_complete", .optional = true };

    // ポストエフェクト(任意)
    // exposure: 露出の状態(ne/interop/exposure_state.h の shader::exposure_state)。無ければ倍率 1
    // bloom: ブルーム(scene_color の半分の解像度、線形 HDR、露出をかける前)。トーンマッピングが scene_color と混ぜる
    inline constexpr rg_slot<rg_buffer> exposure{ .name = "exposure", .optional = true };
    inline constexpr rg_slot<rg_texture> bloom{ .name = "bloom", .optional = true };

    // HDR10 のときの UI(任意。output_mode::hdr10 のときだけ ne.ui が書く)。final_output と同じ大きさの RGBA8、
    // premultiplied alpha の sRGB の値(SDR で final_output に重ねるのと同じ値)。compose のフェーズで合わせる
    inline constexpr rg_slot<rg_texture> ui_overlay{ .name = "ui_overlay", .formats = { rhi::format::r8g8b8a8_unorm }, .optional = true };
}
