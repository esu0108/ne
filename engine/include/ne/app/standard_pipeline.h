#pragma once

// 標準のレンダーパイプライン(app::runtime_desc::pipeline にそのまま入れる定義)と、それが使う機能とモジュール:
//
//     desc.pipeline = std::string( ne::app::standard_pipeline );
//     desc.features = ne::app::register_builtin_features;   // 組み込みの機能を全部(定義を後から変えても足りる。エディタで選べる)
//     desc.features = ne::app::register_standard_features;  // standard_pipeline が使う機能だけ(実行ファイルが小さい)
//     desc.modules = ne::app::standard_modules();
//
// 遅延ライティング(GBuffer → ライティング)に、影・AO・点光源・DDGI・レイトレーシングの反射・背景(環境、空と大気)・TAA・ブルーム・自動露出・トーンマッピング・
// デバッグ描画の線・UI を並べたもの。書き方と機能の一覧は render/render_pipeline.h、足し外しは runtime::pipeline()。
//
// 使わない機能は、描くものが無ければ何もしない(点光源・DDGI のボリューム・静的な物の加速構造(と、それを使うレイトレーシングの反射)・空と大気・UI・デバッグ描画の線が無いシーンなど)。

#include <string_view>
#include <vector>

namespace ne::render
{
    class feature_registry;
}

namespace ne::app
{
    struct module_type;

    inline constexpr std::string_view standard_pipeline = R"(
prepare        scene_upload   ne.scene_upload
prepare        raytracing     ne.scene_raytracing
opaque         opaque         ne.gbuffer
after_opaque   gtao           ne.gtao
after_opaque   shadows        ne.directional_shadows
after_opaque   light_clusters ne.light_clusters
after_opaque   local_shadows  ne.local_shadows
after_opaque   ddgi           ne.ddgi
after_opaque   lightmaps      ne.lightmaps
after_opaque   irradiance     ne.irradiance_volume
after_opaque   reflections    ne.reflections
lighting       lighting       ne.lighting
after_lighting background     ne.environment_background
after_lighting atmosphere     ne.atmosphere
after_lighting taa            ne.taa
transparent    particles      ne.particles
post_process   bloom          ne.bloom
post_process   exposure       ne.exposure
output         tonemap        ne.tonemap
output         debug_draw     ne.debug_draw
output         output         ne.output
after_output   ui             ne.ui
compose        compose        ne.compose
)";

    // standard_pipeline に並べた機能(と、それだけ)を登録する。ほかの機能は足して登録する(ne/render/builtin_features.h)
    void register_standard_features( render::feature_registry& registry );

    // 組み込みの機能を全部登録する(render::register_builtin_features() と ne.ui)。定義(.nrp)をエディタや後から変えても、
    // 組み込みの機能なら足りる。機能は定義に書いたときだけ作るので、登録だけなら描画は重くならない(実行ファイルが大きくなるだけ)
    void register_builtin_features( render::feature_registry& registry );

    // フォワードで描く簡単な定義: 1 パスで描いて光を求め(ne.forward)、環境の背景を描き、トーンマッピングして出す。平行光源の影だけを使う
    // (影も要らなければ shadows の行を消す)。機能は register_builtin_features() で登録する
    inline constexpr std::string_view forward_pipeline = R"(
prepare      scene_upload ne.scene_upload
after_opaque shadows      ne.directional_shadows
lighting     forward      ne.forward
after_lighting background ne.environment_background
output       tonemap      ne.tonemap
output       debug_draw   ne.debug_draw
output       output       ne.output
after_output ui           ne.ui
compose      compose      ne.compose
)";

    // UI だけを描く定義(シーンを描かないツール。ランチャーなど): 背景色で塗り、出力変換して、UI を重ねる
    inline constexpr std::string_view ui_pipeline = R"(
opaque       background ne.background
output       output     ne.output
after_output ui         ne.ui
compose      compose    ne.compose
)";

    // ui_pipeline に並べた機能(と、それだけ)を登録する
    void register_ui_features( render::feature_registry& registry );

    // マテリアルの確認(エディタのマテリアルのタブ): 球を描き(ne.material_preview。render/material_preview.h)、環境の背景を描き、
    // トーンマッピングして出す。常駐描画シーンは描かない
    inline constexpr std::string_view material_preview_pipeline = R"(
lighting       preview    ne.material_preview
after_lighting background ne.environment_background
output         tonemap    ne.tonemap
output         output     ne.output
)";

    // material_preview_pipeline に並べた機能(と、それだけ)を登録する
    void register_material_preview_features( render::feature_registry& registry );

    // メッシュの確認(エディタのメッシュのタブ): メッシュを描き(ne.mesh_preview。render/mesh_preview.h)、環境の背景を描き、
    // トーンマッピングして、線(ワイヤーフレーム・境界・ボーン。scene::debug_lines)を重ねて出す。常駐描画シーンは描かない
    inline constexpr std::string_view mesh_preview_pipeline = R"(
lighting       preview    ne.mesh_preview
after_lighting background ne.environment_background
output         tonemap    ne.tonemap
output         debug_draw ne.debug_draw
output         output     ne.output
)";

    // mesh_preview_pipeline に並べた機能(と、それだけ)を登録する
    void register_mesh_preview_features( render::feature_registry& registry );

    // standard_pipeline の機能に光を渡すモジュール: 環境光(app::environment_module)、DDGI(app::ddgi_module)、
    // ライトマップ(app::lightmap_module)、照度のボリューム(app::irradiance_volume_module)。
    // 空と大気は ne.atmosphere のパラメータ(シーンのコンポーネントは要らない)。
    // スキンやブレンドシェイプを描くなら app::animation_module も足す
    std::vector<const module_type*> standard_modules();
}
