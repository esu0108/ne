#pragma once

// 地形のモジュール(runtime_module.h)。ne_app に置き、ne_terrain を PRIVATE でリンクする
// (地形のヘッダーを使うゲームは ne_terrain をリンクし、描画の機能を terrain::register_features() で登録する)。
//
//     desc.modules.push_back( &ne::app::terrain_module::type );
//     ne::terrain::height_field& field = rt.module<ne::app::terrain_module>().field();
//     field = ne::terrain::height_field( { .cells_x = 5120, .cells_z = 5120, .spacing = 2.0f } );
//     field.modify( field.bounds(), []( ne::u32 x, ne::u32 z, float& h ) { h = ...; } );
//     auto hit = ne::terrain::raycast( field, module.tree(), origin, direction );
//
// - ゲームスレッドで field() を書き換える。extract() で変わったタイルを集め、描画スレッドへ渡す
//   (描画しないフレームがあっても失わない。全ビューを描き直す)
// - 描画スレッド(prepare_view): 受け取った変更を terrain::gpu_terrain に入れ、ビューの parameters に terrain::terrain_view を入れる
// - 水の計算(set_water_simulation())は描画スレッドが持つ(GPU)
// - シーンを空にしたら(runtime::clear_scene()。エディタの再生を止めるなど)地形も消す。地形はシーンのファイルに入らない
//   (ゲームが作る。保存は後で)

#include "ne/app/runtime_module.h"
#include "ne/scene/camera.h"

#include <memory>
#include <vector>

namespace ne::terrain
{
    class height_field;
    class lod_tree;
    struct lod_settings;
    struct terrain_look;
    struct water_look;
    struct grass_look;
    struct waterfall_look;
    struct terrain_overlay;
    class cell_paint;
    class water_snapshot;
    struct terrain_material;
    struct water_simulation_setup;
    struct far_layer_source;
    struct water_report;
}

namespace ne::app
{
    class terrain_module final : public runtime_module
    {
    public:
        static const module_type type;

        explicit terrain_module( runtime& rt );
        ~terrain_module() override;

        // 地形の高さ(ゲームスレッド)。入れ替えてもよい(大きさが変われば全部を送り直す)
        terrain::height_field& field() noexcept;
        // field() の高さの最小・最大(ゲームスレッド。レイキャスト terrain::raycast() に渡す)。前に呼んでから field() を書き換えていれば、
        // 変わったタイルだけを反映してから返す
        const terrain::lod_tree& tree();
        // LOD の選び方と、仮の見た目(ゲームスレッド。次のフレームから使う)
        terrain::lod_settings& lod() noexcept;
        terrain::terrain_look& look() noexcept;
        terrain::water_look& water() noexcept;   // 水の見た目(ne.terrain_water)
        terrain::grass_look& grass() noexcept;   // 草の見た目と生やし方(ne.terrain_grass。enabled で生やす)
        terrain::terrain_overlay& overlay() noexcept;   // 地形に重ねて描くグリッドと範囲の強調(ne.terrain)
        // マスごとに塗るレイヤー(道など。ゲームスレッド。入れ替えてもよい。変わった行を描画へ送る)
        terrain::cell_paint& cells() noexcept;
        // マスごとの覆い(index は terrain::max_covers まで。0〜255 = 0〜1。森の地面・苔など。terrain_material::covers[ index ] を
        // この重みで混ぜる。覆い 0 は草も減らす)。格子は cells() と同じにする(違えば描かない)。書き換え方は cells() と同じ
        terrain::cell_paint& cover( u32 index ) noexcept;
        // マスごとの樹冠の上端の、地面からの高さ(terrain::canopy_unit 単位。0 は樹冠が無い)。ne.terrain_canopy が森の密度の覆いと
        // 合わせて、樹冠の中に入るほど空の光を減らす(無ければ高さ一定)。格子と書き換え方は cover() と同じ
        terrain::cell_paint& canopy() noexcept;
        // 地面を見下ろすカメラ(scene::strategy_camera)が使う地面の高さ(地面と水面の高いほう。ゲームスレッドで呼ぶ)
        scene::strategy_camera_ground camera_ground();
        // テクスチャのレイヤー(terrain/material.h。次のフレームから使う。テクスチャはゲームが rt.textures() で読む)
        void set_material( terrain::terrain_material material );
        // 滝(ne.terrain_waterfalls。水の計算が見つけたもの)の見た目
        terrain::waterfall_look& falls() noexcept;
        // 遠景の層(本体の地形の外を粗い格子で。内側から terrain::max_far_layers まで。ゲームスレッド。空で消す。clear_scene() でも消える。
        // terrain/far_layer.h)。層の穴は 1 つ内側の層(最初の層は field())の範囲。高さと描く水面は height_field の heights() と surface()、
        // 覆い 0(森など)があれば地面に混ぜる。ne.terrain が地面を、ne.terrain_water が水面を描く
        // (影・草・マスの塗り・覆い 1・2・水の計算は無い。terrain::terrain_far_layer)
        void set_far_layers( std::vector<terrain::far_layer_source> layers );
        // 浅水方程式で水を流す(GPU。ne.terrain_water_simulation がフレームごとにシーンの時計の分だけ進め、描く水面を書く)。
        // 地形を送った後に始める(field() を入れ替えたら呼び直す。湧く所も海も水も無い setup で止める。clear_scene() でも止まる)。
        // field() の水は生成の水のまま(計算の水は water_snapshot())
        void set_water_simulation( terrain::water_simulation_setup setup );
        // 湧く量の倍率(大雨・干ばつ。1 が平常。次のフレームから)
        void set_water_inflow_scale( float scale ) noexcept;
        float water_inflow_scale() const noexcept;
        // 始める前の先回し(water_simulation_setup::warm_up)の残りの秒(0 なら終わった。描画スレッドから少し遅れて届く)
        float water_warm_up_remaining() const noexcept;
        // 水の計算のタイルの状態(調べる用。眠らないタイルを探す。terrain::water_report は ne/terrain/gpu_shallow_water.h)。
        // request_water_report() で頼むと描画スレッドが次に描く前に作り、take_water_report() で受け取れる(届くまでは nullptr)
        void request_water_report();
        std::unique_ptr<terrain::water_report> take_water_report();
        // 計算の水深のスナップショット(ゲームの判定用。どのスレッドからでも。計算が無い・まだ作っていなければ nullptr。
        // gpu_shallow_water が snapshot_settings().interval フレームごとに作り、描画スレッドから少し遅れて届く)
        std::shared_ptr<const terrain::water_snapshot> water_snapshot() const;

        void extract( const module_extract_context& context ) override;
        void prepare_view( u32 packet_index, render::render_view& view ) override;
        u64 asset_revision() const override;
        void clear_scene() override;
        void release_scene() override;

    private:
        struct impl;   // terrain::height_field・gpu_terrain など(地形のヘッダーを ne_app の外へ出さない)
        std::unique_ptr<impl> m_impl;
    };
}
