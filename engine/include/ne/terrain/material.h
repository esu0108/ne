#pragma once

// 地形のマテリアル: テクスチャのレイヤー(草・岩・砂・雪など)を、高さ・傾き・岸からの高さの決まり(ルール)で塗り分ける。
// ゲームが作って app::terrain_module::set_material() で渡す。描くのは ne.terrain(terrain.hlsl)。
//
//     terrain::terrain_material m;
//     m.layers.push_back( { .albedo = rt.textures().load( grass ), .normal = …, .tile_size = 3.0f } );               // 0 番目は下地(どこでも少しある)
//     m.layers.push_back( { .albedo = …, .tile_size = 8.0f, .slope_min = 0.35f, .triplanar = true } );                // 急な所は岩
//
// - 重み: 各レイヤーのルール(高さ・傾き・岸からの高さの範囲。縁は blend の幅で滑らかに)× strength。大きな模様のノイズで少し揺らし、
//   境目をまっすぐにしない。重みの大きい 2 つのレイヤーだけを読み、重みを鋭くして混ぜる(読むテクスチャの数を抑える)
// - テクスチャ: albedo(base_color、sRGB)、normal(BC5。無ければ平ら)、orm(AO・roughness・metallic。無ければ roughness の値)。
//   tile_size メートルで 1 回繰り返す。繰り返しが目立たないよう、4 分の 1 の大きさの模様と混ぜる
// - triplanar: 急な所で 3 方向から投影して読む(岩の縦の面が伸びない)
// - テクスチャが読み込み中・無いレイヤーは tint の色だけで塗る

#include "ne/core/math.h"
#include "ne/render/gpu_texture.h"

#include <array>
#include <limits>
#include <vector>

namespace ne::terrain
{
    inline constexpr u32 max_material_layers = 12;

    struct material_layer
    {
        render::texture_asset albedo;
        render::texture_asset normal;
        render::texture_asset orm;
        glm::vec3 tint = glm::vec3( 1.0f );   // albedo に掛ける(テクスチャが無ければこの色)
        float tile_size = 4.0f;               // テクスチャが 1 回繰り返す長さ(メートル)
        float roughness = 0.85f;              // orm が無いときの roughness
        float specular = 0.5f;                // 反射率(0〜1。0.5 で F0 = 4%。苔や落ち葉のような細かくざらつく面は低く。orm には無いのでレイヤーごと)
        float normal_strength = 1.0f;

        // ルール(どれも範囲の外へ blend の幅で 0 へ下がる)
        float height_min = -std::numeric_limits<float>::max();
        float height_max = std::numeric_limits<float>::max();
        float height_blend = 20.0f;          // メートル
        float slope_min = 0.0f;              // 傾き = 1 − 法線の y(0 が平ら、1 が垂直)
        float slope_max = 1.0f;
        float slope_blend = 0.05f;
        float shore_height = -1.0f;          // 0 以上なら、水面からこの高さまで(岸の近く)だけに出る(height_field_desc::shore の max_depth より小さく切る)
        float strength = 1.0f;               // 重みに掛ける
        float patches = 0.0f;                // 0〜1。重みを 9 m の模様のまだらにする割合(1 なら半分ほどの所だけに出る。斜面を取り巻く帯にしない)
        bool triplanar = false;
        // 並びのある模様(石畳・板など)。ふつうは繰り返しを隠すために、場所ごとにずらして読み、大きさの違う模様と混ぜるが、並びが崩れるので
        // そのまま 1 回だけ読む
        bool regular = false;
    };

    inline constexpr u32 max_covers = 6;   // マスごとの覆いの数(app::terrain_module::cover())
    inline constexpr float canopy_unit = 0.25f;   // マスごとの樹冠の高さ(app::terrain_module::canopy())の 1 の大きさ(メートル。255 で 63.75 m)

    // 覆いで混ぜるレイヤー
    struct cover_layer
    {
        i32 layer = -1;            // レイヤーの番号(-1 なら混ぜない)。ルールで出したくなければ、そのレイヤーの strength を 0 にする
        float occlusion = 0.0f;    // 覆いが 1 の所で、空の光(AO)をこの割合だけ減らす(森の中の暗さ。0〜1)
        // 覆いの重みに、そのレイヤーの決まり(高さ・傾き・水辺。strength と揺らしとまだらは除く)の重みを掛ける(河原: 川の近くのマスで、水辺だけ)。
        // false なら決まりは見ず、急な所(岩肌)だけ覆わない
        bool rules = false;
        // 遠くで覆いの所に見せる色(遠くの森は木の間から地面が見えず、樹冠の色の面に見える。遠くの木の板の隙間を埋める)。
        // カメラからの距離 far_start から far_end までで、覆いの重み × far_amount まで混ぜる。大きな模様で明るさを少し揺らす
        glm::vec3 far_color = { 0.035f, 0.065f, 0.018f };   // 線形の基本色
        float far_amount = 0.0f;   // 0〜1(0 なら混ぜない)
        float far_start = 150.0f;
        float far_end = 600.0f;
    };

    // 急な所(岩肌)の大きな模様。岩のテクスチャの繰り返し(数 m)では山の大きさで一様に見えるので、地形の形から色を変える:
    // 尾根(出っ張り)は明るい岩、谷筋(くぼみ)は暗いガレ、高さに沿って地層の縞。傾き slope_start から slope_end で効かせる
    struct rock_look
    {
        float amount = 0.0f;                                  // 強さ(0〜1。0 なら使わない)
        glm::vec3 ridge_tint = { 1.15f, 1.13f, 1.1f };        // 尾根に掛ける色
        glm::vec3 gully_tint = { 0.68f, 0.66f, 0.64f };       // 谷筋に掛ける色
        float curvature_radius = 12.0f;                       // くぼみを測る半径(メートル)
        float curvature_depth = 2.5f;                         // この深さのくぼみ・出っ張りで tint が全部(メートル)
        glm::vec3 band_tint = { 0.82f, 0.8f, 0.78f };         // 地層の縞に掛ける色
        float band_height = 16.0f;                            // 縞の間隔(メートル。縞は少し傾けて揺らす)
        float band_amount = 0.5f;                             // 縞の強さ(0〜1)
        float slope_start = 0.3f;                             // 傾き(1 − 法線の y)
        float slope_end = 0.55f;
        // 岩の板と割れ目(近くで見る岩肌。地形の高さは 2 m おきでなめらかなので、シェーダーで岩にする): 花崗岩の崖のように、
        // 空間に固定した節理(縦の 2 組と斜めの 1 組の平らな割れ目)で岩を細長い板に割る。板ごとに奥行きと面の向きが違い、
        // 高い板の縁は丸く落ちて側面が見え、低い板は陰になる。大きな板(間隔の 3 倍)と小さな板。画面で細かすぎる所では消す
        float detail_amount = 0.0f;   // 0〜1(0 なら描かない)
        float joint_spacing = 2.4f;   // 縦の割れ目の間隔(メートル。横は約 2 倍)
        float slab_tilt = 0.22f;      // 板ごとの面の向きのずれ
        float step_height = 0.6f;     // 板の奥行きの違いの最大(メートル)
    };

    // 水辺の濡れた地面: 水の中と、描く水面から height メートル上までの地面(石・砂・土。どのレイヤーも)を、濡れた色にする
    // (基本色に darkening × tint を掛け、粗さを roughness へ寄せる)。水面の近くほど強く、height で 0
    struct wet_look
    {
        float height = 0.0f;                        // 0 なら濡らさない
        float darkening = 0.55f;                    // 濡れた所の基本色の倍率
        glm::vec3 tint = { 1.0f, 1.0f, 1.0f };      // 濡れた所の色(水の中の石の藻など)
        float roughness = 0.35f;                    // 濡れた所の粗さ(つや)
    };

    struct terrain_material
    {
        std::vector<material_layer> layers;   // max_material_layers まで。0 番目は下地(重みが無い所はこれ)
        float variation_scale = 180.0f;       // 境目を揺らす模様の大きさ(メートル)
        float variation = 0.35f;              // 揺らす強さ
        float sharpness = 4.0f;               // 2 つのレイヤーを混ぜるときの重みの鋭さ(大きいほど境目が細い)
        // 傾きを場所ごとに ± この値だけ揺らす(23 m から 6 m の大きさの模様)。レイヤーの傾きの決まり・覆い・草の地面の色・草が同じ量で
        // 揺らすので、草・土・岩の境目が斜面の形(等高線や面の角)に沿わず入り組む。0 なら揺らさない
        float slope_noise = 0.0f;
        // 塗り分けに使う高さの揺らし。レイヤーの高さの決まり(雪など)と草の上限(grass_look::snow_height)が同じ量で揺らす。
        // そのままの高さで決めると、どの山も同じ高さの水平な線で切り替わる
        float height_noise = 0.0f;                    // 模様で ± この高さ(メートル。境目が入り組み、舌のように伸びる。0 なら揺らさない)
        float height_noise_scale = 200.0f;            // 模様の大きさ(メートル。その 1/8 の細かい模様も重ねる)
        glm::vec2 height_aspect = { 0.0f, 0.0f };     // 斜面の向きで変える高さ(メートル。日の当たる向きの単位ベクトル(x, z)× 量)。日の当たる向きの
                                                      // 急な斜面はこの量だけ低く数え(雪が高い所まで無い)、日陰の向きは高く数える
        // 覆いごとのレイヤー(森の地面・苔など): マスごとの覆いの重み(app::terrain_module::cover( i ))で、ほかのレイヤーの上に
        // 覆い 0、覆い 1 の順に混ぜる。急な所(傾き 0.22 から 0.38 で消す)は覆わない
        std::array<cover_layer, max_covers> covers;
        rock_look rock;   // 急な所の大きな模様
        wet_look wet;     // 水辺の濡れた地面
        // 水辺のレイヤーの shore_height を場所ごとに ± この割合だけ揺らす(7 m と 2.6 m の模様。水辺の帯の幅が不ぞろいになり、
        // 縁が川岸に沿ったまっすぐな線にならない。どのレイヤーも同じ模様なので、水辺のレイヤーどうしの境目はそろう)。0 なら揺らさない
        float shore_noise = 0.0f;
    };
}
