// 地形の見た目をためて使い回す仕組み(RVT。エンジンの内部。ne.terrain の terrain_feature.cpp が使う)。
// 決まりは interop/terrain_virtual_texture.h、表と枠の管理は terrain_virtual_texture.hlsl、ページを作るのは terrain.hlsl の terrain_vt_bake_cs。
//
// 1 フレームの流れ(ne.terrain の build()):
//   1. begin(): フレームをまたぐ表・枠・要求・アトラスを取り込む。作り直した(中身が無い)か、ためる値の決まりが変わったら全部消すパス
//   2. GBuffer(ne.terrain_equal): frame() の定数で、ためたページを読み、要るページを要求する(requests へ書く)
//   3. add_update(): 要求から、要るページに枠を当てる(terrain_vt.parents・mark・victims・assign)。仕事の並びを返す
//   4. ne.terrain が仕事のページを作る(terrain_vt.bake。地形のバッファを読むので ne.terrain が足す)
#pragma once

#include "ne/render/render_feature.h"
#include "ne/render/render_graph.h"

#include "ne/terrain/gpu_terrain.h"

#include "interop/terrain.h"

#include <array>
#include <span>

namespace ne::terrain::detail
{
    // RVT の大きさと進め方
    struct virtual_texture_settings
    {
        u32 slots_x = 32;     // アトラスの一辺の枠の数(枠は slots_x²。1 枠 = slot_texels²。vt_slots_for())
        u32 levels = shader::terrain_vt::max_levels;
        float texel = 0.004f; // レベル 0 のテクセルの大きさ(メートル)
        u32 budget = 64;      // 1 フレームに作るページの数の上限
        u32 keep = 32;        // このフレームのあいだ要ると言われなかった枠を使い回す
        u32 refresh = 8;      // 1 フレームに作り直す、水際の動いているページの数の上限
    };

    // 書き換えた所の表(地形の格子をタイルに分け、タイルごとに 1 バイト。shader::terrain_vt::stale_*)
    struct vt_dirty_tiles
    {
        std::vector<u8> tiles;           // 行のバイト数は 4 の倍数(tiles_x を切り上げ)
        u32 tiles_x = 0;
        u32 tiles_z = 0;
        float tile = 0.0f;               // タイルの一辺(メートル)
        glm::vec2 origin{ 0.0f };
        glm::uvec4 bounds{ 0u };         // 書き換えたタイルを囲む範囲(x0, z0, x1, z1。x1・z1 は含まない)
        bool empty() const noexcept { return bounds.x >= bounds.z || bounds.y >= bounds.w; }

        // 地形の範囲 low〜high を tile の格子に分ける(どのタイルも書き換えなし)
        void reset( glm::vec2 low, glm::vec2 high, float tile_size );
        // 長方形 rect(ワールドの x, z)を margin だけ広げた範囲のタイルにフラグ flag を足す
        void mark( const world_rect& rect, float margin, u8 flag );
    };

    using vt_windows = std::array<shader::uint4, shader::terrain_vt::max_levels / 2>;

    // カメラの x, z を真ん中にした、レベルごとの窓
    [[nodiscard]] vt_windows vt_windows_at( glm::vec2 camera, float texel, u32 levels ) noexcept;

    // いつも置いておくレベルの始まり: ページの一辺が地形の範囲 size(x, z のメートル)の半分以上になる一番細かいレベル
    // (置くページは 1 レベルあたり 3 × 3 以下。足りなければ一番粗いレベルだけ)
    [[nodiscard]] u32 vt_pin_level( glm::vec2 size, float texel, u32 levels ) noexcept;

    // 画面 width × height に要るアトラスの一辺の枠の数(8〜63)。1 ピクセルの大きさからレベルを切り捨てで選ぶので、1 ピクセルあたり
    // 1〜4 テクセル(平均 約 2.5)を読む。混ぜる粗いレベルと、画面の端で一部だけ見えるページの分を足して、ピクセルの 3.5 倍のテクセル
    // (4K で 43² = 1849 枠。足りないと、近くの地面が粗いレベルのままぼける)
    [[nodiscard]] u32 vt_slots_for( u32 width, u32 height ) noexcept;

    // ためる値の決まり(地形のフレームの定数のうち、位置で決まる部分が読むもの)のハッシュ。変われば全部作り直す
    [[nodiscard]] u64 vt_settings_hash( const shader::terrain_frame& frame ) noexcept;

    class virtual_texture
    {
    public:
        static constexpr u32 atlas_count = 5;   // color・tint・normal・surface・vary

        static result<virtual_texture> create( const render::feature_context& context );

        // このフレームのリソース
        struct resources
        {
            render::rg_buffer table;
            render::rg_buffer slots;
            render::rg_buffer requests;
            std::array<render::rg_texture, atlas_count> atlas;
            vt_windows windows{};
            u32 frame = 0;           // フレームの番号(1 から)
            u32 pin_level = 0;
            glm::vec2 terrain_min{ 0.0f };
            glm::vec2 terrain_max{ 0.0f };
            virtual_texture_settings settings;
            explicit operator bool() const noexcept { return static_cast<bool>( table ); }
        };

        // 1. camera は地形のカメラの x, z。terrain_min・max は本体の地形の範囲。hash は vt_settings_hash()、
        //    rebuild なら中身を捨てる(地形・覆いを書き換えた)
        resources begin( render::render_graph& graph, const virtual_texture_settings& settings, glm::vec2 camera, glm::vec2 terrain_min,
                         glm::vec2 terrain_max, u64 hash, bool rebuild );

        // 2. GBuffer とページを作るパスが読む定数(パスの中で。アトラスは読むか書くかで番号を入れる)
        //    GBuffer は table と読むアトラス(atlas)を、ページを作るパスは jobs を渡す(無いものは無効)
        static shader::terrain_vt::frame frame( const resources& r, render::rg_context& context, render::rg_buffer table,
                                                std::span<const render::rg_texture> atlas, render::rg_buffer jobs, u32 far_covers );

        // 3. 要求から仕事を作る(数と並び。terrain_vt::job)。dirty に書き換えたタイルがあれば、かかるページを作り直す
        render::rg_buffer add_update( render::render_graph& graph, const resources& r, const vt_dirty_tiles& dirty ) const;

        // アトラスの形式と大きさ
        static rhi::format atlas_format( u32 index ) noexcept;
        static u32 atlas_size( const virtual_texture_settings& settings ) noexcept { return settings.slots_x * shader::terrain_vt::slot_texels; }

    private:
        // 表と枠を管理するコンピュート(terrain_virtual_texture.hlsl)
        struct pipelines
        {
            rhi::unique_pipeline clear;
            rhi::unique_pipeline begin;
            rhi::unique_pipeline parents;
            rhi::unique_pipeline mark;
            rhi::unique_pipeline invalidate;
            rhi::unique_pipeline victims;
            rhi::unique_pipeline assign;
        };

        explicit virtual_texture( pipelines created ) : m_pipelines( std::move( created ) ) {}

        static shader::terrain_vt::update update_constants( const resources& r, const vt_dirty_tiles* dirty ) noexcept;

        pipelines m_pipelines;
        render::rg_persistent_content m_content;   // アトラスと表を自分が書いた中身として持ち続けているか
        u64 m_hash = 0;
        u32 m_frame = 0;
    };
}
