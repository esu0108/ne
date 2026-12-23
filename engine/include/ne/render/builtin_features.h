#pragma once

// 組み込みの描画機能の種類。使う機能だけを登録する:
//
//     registry.add( ne::render::builtin::lighting );   // "ne.lighting"
//
// 種類はそれぞれの機能の実装ファイルにあるので、登録しない機能のコードは実行ファイルに入らない。
// 標準の定義(app::standard_pipeline)の機能をまとめて登録するのは app::register_standard_features()、
// 組み込みを全部(UI も)登録するのは app::register_builtin_features()。
// UI(ne.ui)は ui::feature(ne/ui/render_feature.h)。

#include "ne/render/render_pipeline.h"

namespace ne::render
{
    namespace builtin
    {
        // prepare
        extern const feature_type scene_upload;       // ne.scene_upload: 常駐描画シーンの転送と変形
        extern const feature_type scene_raytracing;   // ne.scene_raytracing: 静的な物の BLAS / TLAS(DXR 1.1)

        // opaque / after_opaque / lighting
        extern const feature_type gbuffer;               // ne.gbuffer: 不透明な物を GBuffer に描く(ライトマップの間接光もここで足す)
        extern const feature_type background;            // ne.background: 背景色の scene_color だけ(シーンを描かない UI のツール)
        extern const feature_type directional_shadows;   // ne.directional_shadows: 平行光源のカスケードシャドウマップ
        extern const feature_type gtao;                  // ne.gtao: 画面空間のアンビエントオクルージョン(GTAO)
        extern const feature_type light_clusters;        // ne.light_clusters: 点光源・スポットライトを視錐台のクラスタに振り分ける
        extern const feature_type local_shadows;         // ne.local_shadows: 点光源・スポットライトの影(アトラス)
        extern const feature_type ddgi;                  // ne.ddgi: DDGI(拡散の間接光)のベイクと配置(render/ddgi.h)
        extern const feature_type lightmaps;             // ne.lightmaps: ライトマップのベイク(render/lightmaps.h)
        extern const feature_type irradiance_volume;     // ne.irradiance_volume: 照度のボリュームを GPU に置く(render/irradiance_volume.h)
        extern const feature_type reflections;           // ne.reflections: レイトレーシングのスペキュラ反射(DXR 1.1)
        extern const feature_type lighting;              // ne.lighting: GBuffer から光を求める(平行光源・点光源・環境光・DDGI)
        extern const feature_type forward;               // ne.forward: 1 パスで描いて光を求める(GBuffer なし。平行光源と環境光だけ)

        // after_lighting / post_process
        extern const feature_type environment_background;   // ne.environment_background: 何も描かれていない所に環境のキューブマップ
        extern const feature_type atmosphere;       // ne.atmosphere: 空と大気(Hillaire 2020。render/atmosphere.h)
        extern const feature_type environment_capture;   // ne.environment_capture: 環境マップの撮影の読み戻し(render/environment_capture.h)
        extern const feature_type taa;              // ne.taa: テンポラル アンチエイリアシング(ジッターと前のフレームの積み上げ)

        // transparent
        extern const feature_type particles;        // ne.particles: GPU パーティクル(render/particles.h)
        extern const feature_type depth_of_field;   // ne.depth_of_field: 被写界深度(ぼけ。render/depth_of_field.h)
        extern const feature_type motion_blur;      // ne.motion_blur: モーションブラー
        extern const feature_type bloom;            // ne.bloom: ブルーム(明るい所のにじみ)
        extern const feature_type exposure;         // ne.exposure: 露出(自動・手動)を求める

        // output / compose
        extern const feature_type tonemap;      // ne.tonemap: トーンマップ(HDR の scene_color を表示の値にする)
        extern const feature_type debug_draw;   // ne.debug_draw: scene::debug_draw の線(ne.tonemap と ne.output の間)
        extern const feature_type outline;      // ne.outline: 選んだ物の輪郭線
        extern const feature_type output;       // ne.output: scene_color を出力先(final_output)の形式に変換して書く
        extern const feature_type compose;      // ne.compose: HDR10 のとき、シーンと UI を合成して final_output に書く

        // エディタのツール
        extern const feature_type pick;               // ne.pick: 画面の点に写っている物
        extern const feature_type material_preview;   // ne.material_preview: マテリアルの確認の球(render/material_preview.h)
        extern const feature_type mesh_preview;       // ne.mesh_preview: メッシュの確認(render/mesh_preview.h)

        // デバッグ表示
        extern const feature_type debug_ambient_occlusion;    // ne.debug.ambient_occlusion: アンビエントオクルージョンを灰色で見せる
        extern const feature_type debug_motion_vectors;       // ne.debug.motion_vectors: 画面空間の動き(モーションベクトル)の大きさを色で見せる
        extern const feature_type debug_light_clusters;       // ne.debug.light_clusters: ピクセルのクラスタの光源の数を色で重ねる
        extern const feature_type debug_ddgi;                 // ne.debug.ddgi: DDGI のプローブを球で見せる
        extern const feature_type debug_circle_of_confusion;  // ne.debug.circle_of_confusion: ぼけの大きさを色で見せる
        extern const feature_type debug_raytrace;             // ne.debug.raytrace: カメラから光線をシーンの TLAS に飛ばし、当たった面を見せる
        extern const feature_type debug_reflections;          // ne.debug.reflections: ne.reflections の途中のデータを見せる
    }

    // 組み込みの機能をすべて登録する(エディタのツールの ne.pick・ne.outline も。UI の ne.ui は ui::feature で別に足す。
    // すべての機能が実行ファイルに入る)。アプリは app::register_builtin_features()(ne.ui も足す)
    void register_builtin_features( feature_registry& registry );
}
