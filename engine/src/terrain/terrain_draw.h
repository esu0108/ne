#pragma once

// 地形の描画の機能(ne.terrain・ne.terrain_grass・ne.terrain_shadows・ne.terrain_water)が共有するもの。terrain の中だけで使う。
// - 定数: make_frame(ビューの見た目と LOD)、draw_constants(地形の格子)、水の計算のバッファ(import_water・read_water・bind_water)
// - 層: 本体の地形と遠景の層(terrain_far_layer)を層の番号で引く表。高さと覆いのバッファ、層ごとに選ぶノード、層ごとの frame(穴・LOD の倍率・内側の層の高さ)

#include "ne/render/render_feature.h"
#include "ne/render/render_graph.h"
#include "ne/terrain/gpu_shallow_water.h"
#include "ne/terrain/gpu_terrain.h"
#include "ne/terrain/lod_tree.h"

#include "interop/terrain.h"

#include <array>
#include <span>
#include <string_view>
#include <vector>

namespace ne::terrain::detail
{
    // ビューの見た目と LOD の定数(穴なし。遠景の層は set_layer で入れる)。view_projection は影のパスのカスケード(GBuffer のパスは単位行列)
    shader::terrain_frame make_frame( const terrain_view& source, const render::render_view& view, const glm::mat4& view_projection, u32 debug );

    // 水の計算のバッファ(地形の水面・岸の色・草が水深から水面を作る)。計算が無ければ空
    water_flow_buffers import_water( render::render_graph& graph, const terrain_view& source );
    void read_water( render::rg_builder& builder, const water_flow_buffers& water );
    void bind_water( shader::terrain_frame& frame, const water_flow_buffers& water, render::rg_context& context );

    // 覆い 2 以降のバッファ(番号をフレームの定数 terrain_frame::covers に入れる。無い覆いは無効)
    using frame_covers = std::array<render::rg_buffer, max_covers - shader::terrain_draw_covers>;
    frame_covers import_frame_covers( render::render_graph& graph, gpu_terrain& gpu );
    frame_covers read_frame_covers( render::rg_builder& builder, const frame_covers& covers );
    void bind_frame_covers( shader::terrain_frame& frame, const frame_covers& covers, render::rg_context& context );

    // 地形の格子の定数(バインドレスの番号はパスの中で入れる)
    shader::terrain_draw_constants draw_constants( const gpu_terrain& gpu, u32 first_node );

    // ノードの並びをこのフレームの一時バッファへ送る
    render::rg_buffer upload_nodes( render::render_graph& graph, std::span<const lod_node> nodes, std::string_view name );

    // ビューの地形(無いか空なら nullptr)
    const terrain_view* find_terrain( const render::render_view& view );

    // 層の表(層の番号ごと。0 が本体の地形、1 から遠景の層を内側から。遠景の層 id の内側の層は id − 1)
    inline constexpr u32 max_layers = 1 + max_far_layers;

    struct terrain_layer
    {
        gpu_terrain* terrain = nullptr;
        glm::vec2 hole_min = { 0.0f, 0.0f };   // 穴(内側の層の範囲。本体の地形は無し)
        glm::vec2 hole_max = { 0.0f, 0.0f };
        float lod_scale = 1.0f;
    };

    struct terrain_layers
    {
        std::array<terrain_layer, max_layers> layers;
        u32 count = 0;
    };

    // 本体の地形と、使える遠景の層(内側から続いている分。途中に空の層があれば、その先は内側の層が分からないので使わない)
    terrain_layers layers_of( const terrain_view& source );

    // 層の番号ごとのグラフのバッファ: 高さ(全部の層。外の層の穴の縁と中の頂点が内側の層の高さを読む)と、遠景の層の覆い(0 は covers、
    // 2 以降は more_covers。森・砂浜など)・水面の流れの速さ(gpu_terrain::reset_flow)。無ければ無効
    struct terrain_layer_buffers
    {
        std::array<render::rg_buffer, max_layers> heights;
        std::array<render::rg_buffer, max_layers> covers;
        std::array<frame_covers, max_layers> more_covers;
        std::array<render::rg_buffer, max_layers> flows;
    };

    // 高さのほかに取り込む遠景の層のバッファ
    enum class layer_extra : u8
    {
        none,
        covers,   // 覆い 0 と 2 以降(ne.terrain)
        flows,    // 水面の流れの速さ(ne.terrain_water)
    };

    // 高さは全部の層、extra は遠景の層だけ
    terrain_layer_buffers import_layers( render::render_graph& graph, const terrain_layers& layers, layer_extra extra );
    terrain_layer_buffers read_layers( render::rg_builder& builder, const terrain_layer_buffers& buffers, u32 count );

    // 層ごとに描くノード(nodes の first_node から node_count 個)
    struct terrain_layer_draw
    {
        u32 id = 0;
        u32 first_node = 0;
        u32 node_count = 0;
    };

    struct terrain_layer_draws
    {
        std::array<terrain_layer_draw, max_layers> draws;
        u32 count = 0;
    };

    // 層ごとにノードを選んで nodes に足す(ノードの無い層は描かない)。water なら水のあるノード(extra_water は本体の地形だけ)
    terrain_layer_draws select_layers( const terrain_layers& layers, const lod_settings& lod, const render::render_view& view, bool water,
                                       const water_node_mask* extra_water, std::vector<lod_node>& nodes );

    // 層 id の穴・LOD の倍率と、内側の層の高さを frame に入れる(本体の地形は穴なし)。パスの中で(バインドレスの番号)
    void set_layer( shader::terrain_frame& frame, const terrain_layers& layers, u32 id, const terrain_layer_buffers& buffers, float skirt_slope,
                    render::rg_context& context );
}
