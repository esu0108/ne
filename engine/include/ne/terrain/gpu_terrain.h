#pragma once

// 描画スレッドで持つ地形: GPU の高さのバッファと、LOD を選ぶための木(lod_tree)のコピー。
// app::terrain_module が作り、ゲームスレッドの height_field の変更をパケットで受け取って反映する。
// 描画の機能(ne.terrain・ne.terrain_shadows)は、ビューの parameters の terrain_view でこれを受け取る。
//
// - 高さは GPU 専用のバッファ(サンプルごとに float2 = 地面の高さ、水面の高さ。x が先)。全部を入れ替えるときは作り直し(copy キューで転送)、一部の書き換えは
//   次に import() したグラフの最初のパスで、タイルの行ごとに update_buffer する(1 フレームに max_tiles_per_frame まで。
//   残りは次のフレーム)

#include "ne/core/types.h"
#include "ne/render/render_graph.h"
#include "ne/rhi/unique_handle.h"
#include "ne/terrain/cell_paint.h"
#include "ne/terrain/height_field.h"
#include "ne/terrain/lod_tree.h"
#include "ne/terrain/material.h"

#include <array>
#include <deque>
#include <memory>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace ne::rhi
{
    class device;
}

namespace ne::terrain
{
    // ワールドの x, z の長方形
    struct world_rect
    {
        glm::vec2 min = { 0.0f, 0.0f };
        glm::vec2 max = { 0.0f, 0.0f };
    };

    // GPU へ送った書き換えの記録(ワールドの x, z の長方形)。読む側がそれぞれ番号(cursor)を持ち、前に読んだ後の分を受け取る
    // (地形の見た目をためたページ(ne.terrain)が、変わった所だけを作り直す)。全部を入れ替えたときと、読まない間に
    // max_entries を越えて古い分を捨てたときは「全部変わった」
    class change_log
    {
    public:
        static constexpr std::size_t max_entries = 4096;

        void add( const world_rect& rect );
        void add_all();
        // cursor より後の長方形を out に足し、cursor を進める。全部変わったなら false(out には足さない)
        bool since( u64& cursor, std::vector<world_rect>& out ) const;

    private:
        std::deque<world_rect> m_rects;   // 番号 m_next − size() から
        u64 m_next = 1;
        u64 m_all = 0;                    // cursor がこれより前なら全部
    };

    // 書き換えたサンプルの長方形と、その値(地面の高さ、水面の高さ。行ごとに詰める。( x1 − x0 ) × ( z1 − z0 ) 個)
    struct height_patch
    {
        sample_rect rect;
        std::vector<glm::vec2> samples;
    };

    // field の rect のサンプル(地面と描く水面)をコピーする
    height_patch copy_patch( const height_field& field, sample_rect rect );

    // マスごとに塗る値の 1 行(cell_paint::row_pitch() バイト)
    struct cell_row
    {
        u32 z = 0;
        std::vector<u8> bytes;
    };

    // paint の行 rows をコピーする
    std::vector<cell_row> copy_cell_rows( const cell_paint& paint, std::span<const u32> rows );

    // 地形の見た目(仮。本物のマテリアルは後で)。色は線形の基本色
    struct terrain_look
    {
        float sea_level = 0.0f;           // 海面の高さ(メートル。この近くを砂にする。水面は height_field の水面の層)
        float snow_height = 1400.0f;      // これより高い平らな所は雪
        float rock_slope = 0.45f;         // 傾き(1 − 法線の y)がこれより大きい所は岩
        glm::vec3 grass_color = { 0.10f, 0.17f, 0.05f };
        glm::vec3 sand_color = { 0.45f, 0.40f, 0.30f };
        glm::vec3 rock_color = { 0.22f, 0.20f, 0.18f };
        glm::vec3 snow_color = { 0.85f, 0.87f, 0.90f };
    };

    // 水の見た目(ne.terrain_water)
    struct water_look
    {
        glm::vec3 absorption = { 0.45f, 0.09f, 0.06f };   // 1 メートルあたりの吸収(赤から先に消える)
        glm::vec3 scattering = { 0.008f, 0.030f, 0.035f };  // 水の中で散った光の色(深い所の色。光の照度に掛ける)
        float roughness = 0.06f;                          // 水面の粗さ(太陽の照り返しの広がり)
        float wave_height = 0.25f;                        // 一番長い波の高さの目安(メートル。波の険しさ = wave_height / wave_length)
        float wave_length = 9.0f;                         // 一番長い波の波長(メートル)
        float wave_speed = 1.0f;                          // 波の進む速さの倍率
        // 風の波の育つ距離(吹送距離): 風の波は、風が水の上を吹き渡る距離が長いほど長い波まで育つ(一番育つ波長 ∝ 距離^0.66。JONSWAP)。
        // 短い波は狭い水でもすぐ育ちきるので、広さで変わるのは長い波だけ。細い川・池は細かいさざ波だけで、湖・海ほど大きなうねりになる。
        // fetch_cover は水際までの距離の覆い(マスごと。値の詰め方は shader::terrain_water::shore_distance()。−1 なら使わず、どこも広い水)。
        // 水際までの距離が fetch_full(メートル)なら一番長い波(wave_length)まで育つ。距離が短いほど、長い波から消える。
        // 既定は秒速 5 m ほどの風の JONSWAP(一番育つ波長 ≈ 0.082 m × (吹送距離 / 10 m)^0.66)に、吹送距離 ≈ 水際までの距離の 2 倍として
        // 合わせた値(幅 40 m の川の真ん中で 0.2 m、1 km 四方の湖の真ん中で 1.6 m、波長 9 m は水際から 6 km)
        i32 fetch_cover = -1;
        float fetch_full = 6000.0f;
        // 流れの乱れのさざ波: 川の水面は、風より流れで荒れる(川底の摩擦で生まれた乱れが水面に出て、細かい波が立つ)。流れが摩擦で失う力
        // (瀬の泡と同じ式)が ripple_power_start から ripple_power_end までで、短い波を 0 から全部へ。立つ波の一番長い波長は、流れが
        // 運べる波の長さ 2π v² / g(流れの速さ v で止まって見える波。速い瀬ほど長い)を ripple_shortest〜ripple_longest で抑えたもの。
        // 淵・ゆったりした流れ(秒速 0.4 m ほど)は 1〜2 W/m² で静か(空が映る)、秒速 1 m ほどの流れは 10〜20 W/m² で細かく波立ち、
        // 速い所は 30 W/m² から全部立つ
        float ripple_power_start = 2.0f;
        float ripple_power_end = 30.0f;
        float ripple_shortest = 0.3f;
        float ripple_longest = 2.0f;
        // 地形と画面内の物の映り込み(ne.terrain_water の reflections。地形は本体と遠景の層の高さを reflection_distance(メートル)までたどる)。
        // 木は高さに入っていないので、森の密度の覆い reflection_canopy_cover(−1 なら無し)の所を、密度 × reflection_canopy_height(メートル)
        // だけ高い面として当て、樹冠の色(terrain_material::covers[ その番号 ].far_color)で塗る
        i32 reflection_canopy_cover = -1;
        float reflection_canopy_height = 15.0f;
        float reflection_distance = 8000.0f;
        float refraction = 0.04f;                         // 水の下の景色のゆがみ(画面の UV)
        // 水底の光の網(コースティクス): 波で屈折した太陽の光が水底で集まる模様。毎フレーム、水面の点を水底へ写して届いた光を数えた
        // テクスチャ(水深 0.5・1・2・4 m の 4 つ。繰り返して敷く)を作り、水の中の景色の太陽の光の分に掛ける。波は水面と同じ決まりだが、
        // 繰り返しに合うよう波の数を丸める(水面に見える波の 1 つ 1 つとは対応しない)。太陽が地平線の下なら作らない
        float caustics = 1.0f;             // 強さ(0 なら作らない)
        float caustics_size = 12.0f;       // テクスチャ 1 枚の大きさ(メートル)
        u32 caustics_resolution = 768;     // テクスチャの一辺(テクセル。32 の倍数に丸める)
        // 網目の細かさ: これより短い波は、光の網を作るときに弱める(メートル。半分の波長で無し、1.5 倍から全部。0 なら弱めない)。
        // 一番短い波が網目の大きさを決める(0 だと網目が 0.3 m ほどの細かい模様、0.5 で 0.7〜1 m、1 で柔らかい大きな模様)。見た目の調整
        float caustics_shortest_wave = 0.5f;
        // 瀬の泡(流れの速さがあるとき: 水の計算 terrain_view::simulation か、遠景の層の流れ far_layer_source::flow)。
        // 流れが摩擦で失う力(面積あたり ρ g n² |v|³ / h^(1/3) W/m²。n は foam_manning、h は水深)が foam_power_start から
        // foam_power_end までで 0 から rapids へ(0 なら出さない)。穏やかな川は数 W/m²、波立つ速い川は 100〜300 W/m²、白く泡立つ瀬は 1000 W/m² 以上。
        // フルード数は使わない(水の計算はフルード数を 1 で抑えるので、少し急な所はどこでも上限に張り付く。本物でも 1 未満は波立つ程度)
        float rapids = 0.9f;
        glm::vec3 foam_color = { 0.62f, 0.66f, 0.68f };
        float foam_power_start = 300.0f;
        float foam_power_end = 1500.0f;
        float foam_manning = 0.035f;   // 浅水方程式の shallow_water_settings::manning と同じに
        // 薄い流れ(水の計算): 水深が shallow_water_settings::wet_depth より浅くても、単位幅の流量が thin_flow(m²/s)以上のサンプルは、
        // 地面の film_depth 上に水面を描く(細い沢の急な所は水深が数 mm で、描かないと滝の沢に水が見えない。0 なら描かない)
        float thin_flow = 0.001f;
        float film_depth = 0.02f;
        // 岸(水の計算): 水の外のサンプルの描く水面は、「一番近い水の中のサンプルの水面」と「自分の地面 − 沈める深さ」の低いほう。
        // - 水際の外 1 サンプル(斜めも)までは、shore_gap だけ沈める(水面を隣へそのまま延ばすので、岸の線は地面の等高線になる。自分は
        //   乾いているので、水面は自分の地面より上に出ない)。shore_gap は水面と地面が重なってちらつかないための小さな値(メートル)。
        //   大きいと、ゆるい岸で岸の線が水の中のサンプルの並びに寄って階段になる
        // - その先は、まっすぐな距離で shore_range(メートル)かけて shore_settings::max_depth まで深く沈める。水辺のレイヤー・濡れた地面・
        //   草は「描く水面からの高さ」で決めるので、水辺の帯は水からの距離(と高さ)で決まり、縁が格子に沿った階段にならない
        float shore_gap = 0.03f;
        float shore_range = 3.0f;
    };

    // 滝(ne.terrain_waterfalls。gpu_shallow_water が見つける)。滝の上端の水面の真ん中の位置、落ちる向き(水平)、幅、落差
    struct waterfall
    {
        glm::vec3 top = { 0.0f, 0.0f, 0.0f };
        glm::vec2 direction = { 1.0f, 0.0f };
        float width = 4.0f;    // メートル
        float height = 10.0f;  // メートル
        float run = 0.0f;      // 0 なら宙を落ちる。正なら急な岩肌を滑り落ちる滝で、上端から落ちた所までの水平の距離(メートル)
        float flow = 1.0f;     // 単位幅の流量(m²/s。waterfall_look::full_flow 以上で濃い幕、少ないほど透けた細い筋)
    };

    // 滝の見た目: 落ちる水の幕(下へ流れる白い筋。縁と上ほど透ける)、滝つぼの泡の輪、立ちのぼるしぶき
    struct waterfall_look
    {
        glm::vec3 foam_color = { 0.85f, 0.88f, 0.9f };     // 泡の基本色(線形)
        glm::vec3 water_color = { 0.03f, 0.06f, 0.06f };   // 泡の少ない所の水の色
        float opacity = 0.95f;     // 幕の不透明度の最大
        float speed = 1.0f;        // 流れの速さの倍率(落ちる速さは落差から)
        float throw_distance = 0.15f;   // 滝の上端から前へ飛ぶ距離(落差に対する割合。0.5〜4 m に切る)
        float mist = 0.35f;        // しぶきの濃さ(0 なら描かない。低い落ち込みは落差 6 m までに比例して薄く)
        // 落差が large_height 以上の滝は細かく(幕 2 枚)、それより低い落ち込み(沢の淵の間など)は粗く(幕 1 枚)描く。
        // 落差 / カメラからの距離が min_angle より小さい滝は描かない(画面で小さすぎる。低い落ち込みは数が多いので近くだけになる。
        // 0.004 なら落差 1 m は 250 m まで、8 m は 2 km まで)
        float large_height = 6.0f;
        float min_angle = 0.004f;
        // 単位幅の流量(m²/s)がこれ以上の滝は濃い幕。少ないほど筋がまばらで透け、幕が細く、滝つぼの泡としぶきが薄い(水の量 √(flow / full_flow))
        float full_flow = 0.5f;
    };

    // 草の見た目と生やし方(ne.terrain_grass)。カメラの周りの輪ごとに格子の点へ 1 本ずつ生やす(外の輪ほど間隔が 2 倍)
    struct grass_look
    {
        bool enabled = false;
        glm::vec3 base_color = { 0.035f, 0.07f, 0.015f };   // 根元(線形の基本色)
        glm::vec3 tip_color = { 0.16f, 0.22f, 0.05f };      // 先
        float height = 0.45f;             // 葉の長さ(メートル。背丈のムラと葉ごとの違いを掛ける)
        float width = 0.07f;              // 一番内側の輪の葉の幅(メートル。外の輪は間隔と葉の数に合わせて広げる)
        float spacing = 0.3f;             // 一番内側の輪の格子(株)の間隔(メートル)
        u32 blades = 1;                   // 一番内側の輪の株 1 つの葉の数(輪ごとに半分。1 まで)
        float clump_radius = 0.0f;        // 株の根元の広がり(メートル)
        float curl = 0.3f;                // 葉が弓なりに曲がる強さ(先までに曲がる角度。ラジアン)
        float lodging = 0.0f;             // 葉がいつもの風下(wind_direction)へ寝る強さ(0〜1)
        float gust = 0.0f;                // 突風で倒れる強さ(0〜1)。風下へ流れる模様の所だけ倒れ、草原を波が渡る
        float gust_size = 30.0f;          // 突風の模様の大きさ(メートル)
        float gust_speed = 6.0f;          // 突風の模様が流れる速さ(メートル/秒)
        glm::vec3 patch_color = { 0.2f, 0.24f, 0.05f };   // 色のムラの色(線形。黄みなど)
        float patch_amount = 0.0f;        // 色のムラの強さ(0〜1)
        float patch_size = 40.0f;         // 色と背丈のムラの模様の大きさ(メートル。向きを変えて重ねた 3 オクターブ)
        glm::vec3 dry_color = { 0.3f, 0.25f, 0.12f };     // 枯れ葉の色(線形)
        float dry = 0.0f;                 // 枯れ葉の割合(0〜1)
        // 草の生える所の地面(ne.terrain)を草原の色にする強さ(0〜1)。葉を描ける数は本物よりずっと少ないので、見え方を地面と分け合う:
        // 近く(葉を 1 枚ずつ描く所)の地面は葉の間の陰の色(隙間が暗く沈み、葉が密に見える)、遠くの地面は草原全体の見え方
        // (日の当たる上の葉と葉の間の陰を、見る角度で混ぜる。色のムラ・突風の明るさも葉と同じ模様)
        float ground = 0.0f;
        float canopy_depth = 1.2f;        // 葉の重なりの厚さ。見下ろしたとき、葉の間の陰の奥が見える割合 = exp( −これ ÷ 見下ろす角度の余弦 )。
                                          // 浅い角度で見ると葉先ばかり見えて明るく、見下ろすと陰が見えて暗い
        float variation = 0.0f;           // 明るさと色合い(青みの緑)のムラの強さ(0〜1。模様の大きさは patch_size とその 1/5・1.7 倍)
        // 草原の地面の絵(上から見た草の葉の base_color)。葉を描ききれない所(高い視点ではほとんどの所)で、地面が草の葉に見えるようにする。
        // 色は草原の色のまま、絵の「平均の色に対する明暗と色合いの違い」だけを掛ける。同じ絵を ground_texture_size とその約 3 倍・8 倍の
        // 大きさで向きを変えて重ねる(近くでは葉、離れると葉の束や株に見える。1 つの大きさだと、離れたときに平らな色になる)
        render::texture_asset ground_texture;
        float ground_texture_size = 4.0f;     // 絵が 1 回繰り返す長さ(メートル。一番細かい大きさ)
        float ground_texture_amount = 1.0f;   // 強さ(0〜1。絵が無ければ効かない)
        // 草の育ち具合: マスごとの覆い vigor_cover(0 = 乾いてやせた所、0.5 = ふつう、1 = 湿って肥えた所。−1 なら使わない)で、
        // 背丈・色・枯れ葉の割合を変える(水辺やくぼ地は丈が高く濃い緑、尾根は低く黄ばむ)。葉と地面の色が同じ決まりを読む。
        // 覆いの無い層(遠景など)はふつうの所として描く
        i32 vigor_cover = -1;
        glm::vec2 vigor_height = { 0.7f, 1.6f };              // 背丈の倍率( やせた所, 肥えた所 )
        glm::vec3 vigor_dry_tint = { 1.15f, 1.0f, 0.75f };    // やせた所の色に掛ける色(黄ばむ)
        glm::vec3 vigor_wet_tint = { 0.78f, 0.95f, 0.85f };   // 肥えた所の色に掛ける色(濃い緑)
        float vigor_dry_leaves = 0.2f;                        // やせた所で増える枯れ葉の割合(0〜1)
        float radius = 16.0f;             // 一番内側の輪の外の半径(メートル。輪ごとに 2 倍)
        u32 rings = 4;                    // 輪の数(一番外は radius × 2^( rings − 1 ))
        float fade = 0.7f;                // 一番外の輪のこの割合から先で低くして消す
        float density = 0.85f;            // 格子の点のうち生やす割合
        // 覆い(森の地面など)の所: 茂みの模様の中だけに生やす(茂みの中は density のまま。覆いの重みで原っぱとなじませる)
        float cover_density = 0.35f;      // 覆いが 1 の所で茂る面積の割合(およそ)
        float cover_patch_size = 4.0f;    // 茂みの模様の大きさ(メートル)
        // 覆い i(苔・砂浜など)が 1 の所で草を生やさない割合(0〜1。覆いの重みに比例)。覆い 0 は上の茂みの決まりなので使わない
        std::array<float, max_covers> bare = {};
        float max_slope = 0.3f;           // 傾き(1 − 法線の y)がこれより大きい所には生やさない
        float min_above_water = 0.3f;     // 描く水面よりこれだけ高い所から(メートル)
        float snow_height = 900.0f;       // これより高い所には生やさない(高さは terrain_material の height_noise・height_aspect で揺らす)
        float snow_blend = 5.0f;          // snow_height の手前この高さ(メートル)から、高いほど草が疎らになる(株を間引き、地面の草の色も薄れる)
        float wind = 0.35f;               // 揺れの強さ(0〜1)
        glm::vec2 wind_direction = { 0.8f, 0.6f };
    };

    // 地形に重ねて描くもの(ne.terrain が地面と、地面として扱うメッシュ(scene::mesh_renderer::ground)の色に、ne.terrain_grass が草の色に混ぜる。水の中には描かない。線は点の x, z で決まり、長い草の上にも見える)。グリッドと、長方形の範囲の強調(カーソルのマス・敷地など。4 つまで)
    struct terrain_overlay
    {
        struct grid
        {
            bool visible = false;
            float cell_size = 8.0f;                      // マスの一辺(メートル)
            glm::vec2 origin = { 0.0f, 0.0f };           // 線の通る点(ワールドの x, z)
            glm::vec3 color = { 1.0f, 1.0f, 1.0f };      // 線の色(線形)
            float opacity = 0.5f;
            float line_width = 1.5f;                     // 線の太さ(画面のピクセル。遠くでも細くならない)
            glm::vec2 focus = { 0.0f, 0.0f };            // ここから radius まで描く(ワールドの x, z)
            float radius = 0.0f;                         // 0 ならどこにでも描く
            float fade = 0.3f;                           // radius の内側のこの割合の幅で薄くする
            float min_cell_pixels = 12.0f;               // マスが画面でこれより小さく見える所では消す(その 2 倍で元の濃さ。遠くで線が詰まって白っぽくならない)
        };

        static constexpr std::size_t max_highlights = 4;

        struct highlight
        {
            bool visible = false;
            glm::vec2 min = { 0.0f, 0.0f };              // 長方形(ワールドの x, z)
            glm::vec2 max = { 0.0f, 0.0f };
            glm::vec3 color = { 1.0f, 0.85f, 0.2f };
            float fill_opacity = 0.25f;                  // 中を塗る濃さ
            float border_opacity = 0.9f;                 // 縁の線の濃さ
            float border_width = 2.5f;                   // 縁の線の太さ(画面のピクセル)
        };

        grid grid;
        std::array<highlight, max_highlights> highlights;   // 見せるもの(visible)を前から使う
    };

    // マスごとの 1 バイトの値(cell_paint)の GPU のバッファ。全部の入れ替えは作り直し、行の書き換えは次の import() で送る
    class gpu_cell_map final : non_copyable
    {
    public:
        // name: グラフでの名前、debug_name: バッファの名前(どちらも文字列の定数)。changes があれば、送った行と入れ替えを記録する
        gpu_cell_map( rhi::device& device, std::string_view name, std::string_view debug_name, change_log* changes = nullptr )
            : m_device( device ), m_name( name ), m_debug_name( debug_name ), m_changes( changes )
        {
        }

        void reset( const cell_paint_desc& paint_desc, std::span<const u8> values );   // values が空なら消す
        void update( std::vector<cell_row> rows );
        bool empty() const noexcept { return !m_buffer; }
        const cell_paint_desc& desc() const noexcept { return m_desc; }
        std::size_t pending_rows() const noexcept { return m_pending.size(); }
        render::rg_buffer import( render::render_graph& graph );   // 残っている行があれば先に送る

    private:
        rhi::device& m_device;
        std::string_view m_name;
        std::string_view m_debug_name;
        change_log* m_changes = nullptr;
        cell_paint_desc m_desc;
        u32 m_pitch = 0;
        rhi::unique_buffer m_buffer;
        std::deque<cell_row> m_pending;
    };

    class gpu_terrain final : non_copyable
    {
    public:
        static constexpr u32 max_tiles_per_frame = 256;

        explicit gpu_terrain( rhi::device& device );
        ~gpu_terrain();

        // 高さを全部入れ替える(大きさが変わってもよい。マスの塗りはそのまま)。heights・surface(描く水面。height_field::surface())は samples_x × samples_z 個。
        // 失敗すれば空になる
        void reset( const height_field_desc& field_desc, std::span<const float> heights, std::span<const float> surface, std::shared_ptr<const lod_tree> new_tree );
        // 一部を書き換える。new_tree は書き換えた後の木
        void update( std::vector<height_patch> patches, std::shared_ptr<const lod_tree> new_tree );
        void clear();   // 高さもマスの格子・塗り・覆いも消す

        // マスの格子(塗り・覆い・樹冠が使う。cells_x が 0 なら格子は無い)。塗り・覆い・樹冠は、この格子と同じ格子のときだけ使う
        // (app::terrain_module は、本体の地形は塗りの格子、遠景の層は覆い 0 の格子にする)
        void set_cell_grid( const cell_paint_desc& paint_desc ) noexcept { m_cell_grid = paint_desc; }
        const cell_paint_desc& cell_grid() const noexcept { return m_cell_grid; }

        // マスごとに塗る値(cell_paint)を全部入れ替える(values が空なら消す)/ 行を書き換える
        void reset_cells( const cell_paint_desc& paint_desc, std::span<const u8> values ) { m_cells.reset( paint_desc, values ); }
        void update_cells( std::vector<cell_row> rows ) { m_cells.update( std::move( rows ) ); }
        bool has_cells() const noexcept { return same_grid( m_cells ); }
        const cell_paint_desc& cells_desc() const noexcept { return m_cells.desc(); }
        std::size_t pending_cell_rows() const noexcept { return m_cells.pending_rows(); }

        // マスごとの覆い(index は max_covers まで。0〜255 = 0〜1。森の地面・苔など。terrain_material::covers[ index ] をこの重みで混ぜる。
        // 覆い 0 は草も減らす)。格子はマスの格子(cell_grid())と同じにする(違えば使わない)
        void reset_cover( u32 index, const cell_paint_desc& paint_desc, std::span<const u8> values ) { m_covers[ index ].reset( paint_desc, values ); }
        void update_cover( u32 index, std::vector<cell_row> rows ) { m_covers[ index ].update( std::move( rows ) ); }
        // 覆いを使えるか(あり、マスの格子と同じ格子)
        bool has_cover( u32 index ) const noexcept;
        std::size_t pending_cover_rows( u32 index ) const noexcept { return m_covers[ index ].pending_rows(); }

        // マスごとの樹冠の上端の、地面からの高さ(canopy_unit 単位。0 は樹冠が無い。ne.terrain_canopy が読む)。格子はマスの格子と同じにする
        void reset_canopy( const cell_paint_desc& paint_desc, std::span<const u8> values ) { m_canopy.reset( paint_desc, values ); }
        void update_canopy( std::vector<cell_row> rows ) { m_canopy.update( std::move( rows ) ); }
        bool has_canopy() const noexcept { return same_grid( m_canopy ); }
        std::size_t pending_canopy_rows() const noexcept { return m_canopy.pending_rows(); }

        bool empty() const noexcept { return !m_heights; }
        const height_field_desc& desc() const noexcept { return m_desc; }
        u32 samples_x() const noexcept { return m_desc.cells_x + 1; }
        u32 samples_z() const noexcept { return m_desc.cells_z + 1; }
        const lod_tree& tree() const noexcept { return *m_tree; }
        std::size_t pending_patches() const noexcept { return m_pending.size(); }

        // 高さのバッファをグラフに取り込む。残っている書き換えがあれば、先に転送のパスを足す(読む側は builder.read() する)
        render::rg_buffer import( render::render_graph& graph );
        // LOD の木のノードごとの一番高い所(lod_tree::copy_tops() の並び)のバッファを取り込む(空でないときだけ)。木が変わっていれば、
        // 変わった所を先に送る。水面の反射が、何も無い所を飛ばすのに使う
        render::rg_buffer import_node_tops( render::render_graph& graph );
        // 前に呼んでから import() が送った書き換えの長方形(水の計算が、その周りを起こす)
        std::vector<sample_rect> take_sent() { return std::exchange( m_sent, {} ); }
        // 地面の見た目が読むもの(高さ・マスの塗り・覆い)の、GPU へ送った書き換えと入れ替えの記録
        const change_log& changes() const noexcept { return m_changes; }
        // マスの塗りのバッファを取り込む(has_cells() のときだけ。残っている書き換えは先に送る)
        render::rg_buffer import_cells( render::render_graph& graph ) { return m_cells.import( graph ); }
        // 覆いのバッファを取り込む(has_cover( index ) のときだけ。使えなければ無効な rg_buffer)
        render::rg_buffer import_cover( render::render_graph& graph, u32 index ) { return has_cover( index ) ? m_covers[ index ].import( graph ) : render::rg_buffer{}; }
        // 樹冠の高さのバッファを取り込む(has_canopy() のときだけ。使えなければ無効な rg_buffer)
        render::rg_buffer import_canopy( render::render_graph& graph ) { return has_canopy() ? m_canopy.import( graph ) : render::rg_buffer{}; }

        // 水面の流れの速さ(遠景の層。far_layer_source::flow。samples_x × samples_z 個。空か数が合わなければ消す)。高さを reset() すると消える
        void reset_flow( std::span<const glm::vec2> flow );
        bool has_flow() const noexcept { return static_cast<bool>( m_flow ); }
        // 流れの速さのバッファを取り込む(has_flow() のときだけ。使えなければ無効な rg_buffer)
        render::rg_buffer import_flow( render::render_graph& graph );

    private:
        // map がある、塗りと同じ格子
        bool same_grid( const gpu_cell_map& map ) const noexcept;

        rhi::device& m_device;
        height_field_desc m_desc;
        rhi::unique_buffer m_heights;
        rhi::unique_buffer m_flow;
        std::shared_ptr<const lod_tree> m_tree;
        rhi::unique_buffer m_node_tops;
        std::vector<float> m_sent_tops;                    // m_node_tops の中身
        std::shared_ptr<const lod_tree> m_sent_tops_tree;   // それを作った木
        std::deque<height_patch> m_pending;
        std::vector<sample_rect> m_sent;
        change_log m_changes;   // m_cells・m_covers より先に作る(渡す)
        cell_paint_desc m_cell_grid;
        gpu_cell_map m_cells;
        std::array<gpu_cell_map, max_covers> m_covers;
        gpu_cell_map m_canopy;
    };

    class gpu_shallow_water;

    // 水の計算(ne.terrain_water_simulation が 1 フレームに 1 回進める)
    struct water_simulation_frame
    {
        gpu_shallow_water* system = nullptr;   // 無ければ計算しない(描く水面は height_field の水のまま)
        u64 frame = 0;                         // フレームの番号(同じ値のフレームは 1 回だけ進める)
        float seconds = 0.0f;                  // このフレームに進める時間(止めている間は 0)
    };

    // 遠景の層(本体の地形の外を粗い格子で。app::terrain_module::set_far_layers)。ne.terrain が地面を、ne.terrain_water が水面(生成の水)を描く。
    // 影・草・マスの塗り・覆い・水の計算は無い
    // - 穴(hole_min〜hole_max): 内側の層(1 つ内の遠景の層か、本体の地形)の範囲。穴の中に収まるノードは選ばない。穴の縁と中の頂点は
    //   内側の層の高さにし(格子の原点を頂点の間隔の倍数にそろえれば、縁の頂点は内側の層の頂点と同じ位置・同じ高さになり、隙間ができない)、
    //   中の頂点はさらに頂点の間隔 × skirt_slope だけ沈める(縁から内側へわずかに下がるスカート。カメラのすぐ近くなどで残る隙間を、
    //   地面とほぼ同じ高さの面でふさぐ)。頂点が全部穴の中の三角形は描かない
    // - LOD: 距離を lod_scale(層の間隔 / 本体の地形の間隔)倍にした範囲で選ぶ(画面での三角形の大きさが本体の地形とそろう)
    struct terrain_far_layer
    {
        gpu_terrain* terrain = nullptr;
        glm::vec2 hole_min = { 0.0f, 0.0f };
        glm::vec2 hole_max = { 0.0f, 0.0f };
        float lod_scale = 1.0f;
    };
    inline constexpr u32 max_far_layers = 4;

    // ビューの parameters に入れる(app::terrain_module が入れる)。無ければ ne.terrain・ne.terrain_shadows は何もしない
    struct terrain_view
    {
        gpu_terrain* terrain = nullptr;
        lod_settings lod;
        terrain_look look;                                 // material が無い(レイヤーが 0)ときの色
        water_look water;
        grass_look grass;
        terrain_overlay overlay;
        std::shared_ptr<const terrain_material> material;   // テクスチャのレイヤー
        waterfall_look falls;                               // 滝(水の計算が見つけたもの)の見た目
        water_simulation_frame simulation;
        std::array<terrain_far_layer, max_far_layers> far;   // 遠景の層(内側から。far_count 個)
        u32 far_count = 0;
        float skirt_slope = 0.02f;                           // 遠景の層の穴の中の頂点を沈める量(頂点の間隔に対する割合)
    };
}
