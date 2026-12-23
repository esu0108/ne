#pragma once

// 地形の描画の機能。ゲームが使うときだけ登録し、レンダーパイプライン(.nrp)に並べる:
//
//     desc.features = []( ne::render::feature_registry& registry ) {
//         ne::app::register_builtin_features( registry );
//         ne::terrain::register_features( registry );
//     };
//
//     prepare        water_simulation ne.terrain_water_simulation  # 地形の機能より前(水の計算。terrain_view::simulation があるとき)
//     opaque         terrain         ne.terrain           # ne.gbuffer の後
//     opaque         grass           ne.terrain_grass     # ne.terrain の後(terrain_view::grass の enabled で生やす)
//     after_opaque   terrain_shadows ne.terrain_shadows   # ne.directional_shadows の後
//     after_lighting water           ne.terrain_water     # ne.atmosphere の前(水面にも空気遠近が掛かる)
//     after_opaque   canopy          ne.terrain_canopy    # ne.gtao の後、ne.lighting の前(森の中の空の光を減らす)
//     after_lighting waterfalls      ne.terrain_waterfalls  # ne.terrain_water の後、ne.atmosphere の前
//     opaque         foliage         ne.foliage           # ne.gbuffer の後(木など。terrain/foliage.h)
//     after_opaque   foliage_shadows ne.foliage_shadows   # ne.directional_shadows の後
//
// - ne.terrain_water_simulation(prepare): terrain_view::simulation の gpu_shallow_water を 1 フレームに 1 回進め、地形の高さのバッファの
//   描く水面(.y)を計算の水から書く(ne.terrain_water・水辺のレイヤー・草はそれを読む)。地形を書き換えた所は同じフレームで書き直す
// - ne.terrain(opaque): ne.gbuffer が書いた GBuffer・scene_depth・scene_color・motion_vectors に地形を描き足す
//   (ne/render/slots.h の「描き足し」)。パラメータ: show_lod(LOD ごとの色。デバッグ)、depth_prepass(既定でオン)。描く速さを調べるために、GBuffer のピクセルシェーダーの一部を切る:
//   flat(true なら穴の判定だけで一定の色)、material・meadow・rock・water_edge・covers(false ならマテリアルのレイヤー・草地の見た目・岩の見た目と模様・
//   水際の判定・覆いを求めない)、rock_look・rock_big・rock_small・rock_surface(false なら岩の見た目・大きな板・小さな板・面の凹凸と雨の筋を求めない)
// - 見た目をためたページ(RVT。ne.terrain のパラメータ virtual_texture、既定でオン。プリパスの後の GBuffer だけ): 地面の見た目のうち位置だけで
//   決まる部分(マテリアル・岩・塗り分け・覆いの重み・草地の材料。terrain_ground_texel.hlsli)を、カメラを中心にしたクリップマップのページ
//   (レベル 0 のテクセル 4 mm から 2 倍ずつ 14 レベル、レベルごとに 64 × 64 ページの表、ページは 128 テクセル)にためて使い回す。
//   GBuffer は 1 ピクセルの大きさでレベルを選んでページを読み(隣の 2 レベルを混ぜる)、見る向き・距離・時間で変わる部分(草原の見え方・
//   突風・地面の絵・遠くの森の色)だけを毎フレーム足す。置いていないページは粗いレベルで代わりに描き、どのレベルも無ければ毎ピクセル求める。
//   要るページは、読む 2 つのレベルは全ピクセルが毎フレーム(同じ wave の同じページは 1 つにまとめて)要求し、その上の粗いレベルは
//   terrain_vt.parents が親をたどって要求し(粗いレベルをいつも置き、無いページは 2〜4 倍粗いだけのページで代わりに描く)、terrain_vt.mark・victims・assign が使われなくなった枠を
//   当て(粗いレベルから。1 フレーム vt_budget ページまで)、terrain_vt.bake が作る(CPU に読み戻さない)。ためる値の決まり
//   (マテリアル・草・岩などの設定)が変わったときと、高さ・覆いを全部入れ替えたときは全部作り直す。高さ・マスの塗り・覆いを送った所
//   (gpu_terrain::changes())にかかるページは、すぐ同じ枠のまま作り直し(作るまでは前の中身)、水際が見た目に出るだけ動いた水のタイル(gpu_shallow_water::shore_moved_since())に
//   かかるページは 1 フレーム vt_refresh ページずつ順に作り直す(terrain_vt.invalidate。書き換えた所は 32 m のタイルで測り、16 m 広げる)。
//   パラメータ: show_vt(読んだレベルの色。読まなかった所は黒)、vt_budget(既定 64)、vt_refresh(既定 8)、vt_slots(アトラスの一辺の枠の数。既定 0 で画面の大きさから。4K で 43 = 1849 枠)。決まりは interop/terrain_virtual_texture.h
// - デプスプリパス(ne.terrain・ne.foliage のパラメータ depth_prepass。render_feature::build_depth()): opaque のどの GBuffer の
//   パスよりも先に、同じ頂点シェーダーで深度だけを scene_depth に描き(gpu.depth・foliage.depth。穴・ディザ・葉のアルファで捨てるのは
//   GBuffer と同じ)、GBuffer は深度が等しいピクセルだけを描く(深度は書かない)。木に隠れた地面、手前の地面に隠れた奥の地面を
//   シェーディングしない
// - ne.terrain_grass(opaque): カメラの周りの輪(外ほど格子の間隔が 2 倍)ごとに、格子の点へ草の株(弓なりの葉を grass_look::blades 枚)を
//   生やして GBuffer に描き足す。いつもの風下へ寝かせ、風下へ流れる突風の模様の所はさらに倒れる。
//   カリング(gpu.grass_cull)が株ごとに 1 回だけ生やすかを判定し、画面の外と、先に描いた深度(デプスプリパスの木と地形。一番奥の
//   深度のピラミッド gpu.grass_occlusion)に隠れた株を捨てて詰め、輪ごとに間接描画する(頂点シェーダーは葉を作るだけ)。
//   パラメータ: occlusion(隠れた株を捨てる。既定でオン)。マスの塗り(道など)・水・急な所・雪には生やさない。見た目と生やし方は terrain_view::grass
// - ne.terrain_shadows(after_opaque): ne.directional_shadows のカスケード(slots::directional_shadow_views)に地形の深度を描き足す
// - ne.terrain_canopy(after_opaque): 樹冠による空の遮り。森の密度の覆い(terrain_module::cover( cover ))と、マスごとの樹冠の上端の高さ
//   (terrain_module::canopy()。無ければ height で一定)から、空の光(環境光のディフューズとスペキュラ)の届く割合を求めて
//   ambient_occlusion に掛ける(無ければ作る。大きさは ambient_occlusion と同じ)。
//   植物は環境マップ・DDGI・レイの反射に入らないので、これが無いと森の中も開けた空に照らされ、明るい空が映り込む。
//   葉の中を通る長さ = clamp( 樹冠の上端 − 点の地面からの高さ, 0, depth )、遮り = strength × ( 1 − e^( −density × 森の密度 × 長さ ) )。
//   樹冠の上の葉はほとんど遮られず、中に入るほど暗い。fade_start〜fade_end(カメラからの距離)で遮りを弱めて 0 に(遠くは樹冠の上の面が見える)。
//   パラメータ: strength・density・depth・height・fade_start・fade_end・cover。
//   木を切ったマスの覆いをゲームが 0 にすれば、そこは空が見える
// - ne.terrain_water(after_lighting): height_field の水面の層を、水のあるノードだけ同じ格子で描く。scene_color のコピーを読んで
//   水の中の景色(吸収・散乱・波でゆがめる)を作り、映り込み(環境光。ne.atmosphere の sky_lighting があれば空)・太陽の照り返しと Fresnel で混ぜて
//   scene_color に書く。深度とモーションベクトルも書く(後の空気遠近・TAA が水面を見る)。見た目は terrain_view::water
//   水底の光の網(コースティクス。water_look::caustics が 0 より大きく、太陽が地平線の上のとき): 毎フレーム、水面の格子を水底へ写して届いた光を
//   数えたテクスチャを作り(gpu.water_caustics・gpu.water_caustics_mips)、水の中の景色の太陽の光の分に掛ける
//   地形と画面内の物の映り込み(パラメータ reflections。既定でオン。water_look::reflection_*): 水面の深度を半分の解像度で描き(gpu.water_guide)、
//   平らな鏡の反射を画面内 → 地形の高さの順で探して時間方向にため(terrain_water.reflection_*)、水面が波でずらして読む
// - ne.terrain_waterfalls(after_lighting): 水の計算(terrain_view::simulation)が見つけた滝(gpu_shallow_water::falls())を、scene_color に
//   不透明度を掛けた色で重ねて描く(深度は読むだけ)。落ちる水の幕(滝の上端から放物線で前へ飛び、下ほど広がる。下へ流れる縦の筋の模様、
//   下ほど泡が多く、縁と上端のすぐ下ほど透ける)、滝つぼの泡の輪、立ちのぼるしぶき(カメラに向けた板)。光は太陽(回り込む)と空の光。
//   見た目は terrain_view::falls。水の計算が無ければ描かない
// - ne.foliage(opaque): foliage_view(app::foliage_module が入れる)の植物を、塊(gpu_foliage::chunks())ごとに CPU でふるってから、毎フレーム GPU で 1 本ずつカリングし(foliage_cull.hlsl:
//   距離・視錐台・先に描いた深度(地形・建物など)に隠れているか(パラメータ occlusion。既定でオン)・メッシュの LOD。種類と LOD の組ごとに数え、先頭を決めて、可視リストに書く)、種類・LOD・サブメッシュごとに間接描画で
//   GBuffer に描き足す。LOD の切り替えの幅(foliage_look::lod_band)では 2 つの LOD を、遠くの max_distance の手前ではディザで混ぜる。
//   マテリアルは種類のスロットごと(ne::shader::material)。描くのは位置・y 軸の回転・倍率だけの動かない物。
//   地形の覆い(foliage_look::shade_cover・moss_cover。terrain_view の gpu_terrain から読む)で、森の中は根元ほど空の光を減らし、幹・岩などに苔を付ける。
//   種類の表(種類・描くもの・マテリアル)は foliage_view::kinds_revision か LOD の距離が変わったときだけ作り直し、GPU のバッファに残す
// - ne.foliage_shadows(after_opaque): 同じカリングをカスケードごとに(影がカメラに見えている所へ届かない物は捨てる(render::shadow_cascade::receivers)。LOD はメインのカメラで選び lod_settings::shadow_offset を足す。ディザなし)して深度を描き足す
// - 地形の機能はビューの parameters の terrain::terrain_view(app::terrain_module が入れる)から地形を読む。無ければ何もしない

#include "ne/render/render_feature.h"
#include "ne/render/render_pipeline.h"

namespace ne::terrain
{
    extern const render::feature_type terrain_feature;           // "ne.terrain"
    extern const render::feature_type terrain_grass_feature;     // "ne.terrain_grass"
    extern const render::feature_type terrain_shadows_feature;   // "ne.terrain_shadows"
    extern const render::feature_type terrain_water_feature;     // "ne.terrain_water"
    extern const render::feature_type terrain_canopy_feature;    // "ne.terrain_canopy"
    extern const render::feature_type terrain_waterfalls_feature;   // "ne.terrain_waterfalls"
    extern const render::feature_type terrain_water_simulation_feature;   // "ne.terrain_water_simulation"
    extern const render::feature_type foliage_feature;           // "ne.foliage"
    extern const render::feature_type foliage_shadows_feature;   // "ne.foliage_shadows"

    void register_features( render::feature_registry& registry );

}
