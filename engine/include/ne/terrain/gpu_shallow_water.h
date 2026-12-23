#pragma once

// 浅水方程式の水の GPU 版(式・タイル・眠り方は CPU 版 shallow_water と同じ。1 ステップのパスと共有する式は interop/shallow_water.h、シェーダーは shallow_water.hlsl)。
//
// - タイルの持ち方(water_tiles)は CPU が決める。水深・流量は GPU だけが持ち、枠ごとのバッファ(枠の数が足りなければ大きくして中身をコピーする)。
// - add_passes() が 1 フレーム分のパスを足す。時間をためて、1 ステップの時間がたまったら進める(1 フレームに max_steps_per_frame まで。
//   足りなければ遅れる。statistics().behind)。1 ステップの時間は、読み戻したタイルの状態(水深の一番大きな値)に dt_margin を掛けて決める
//   (読み戻しは rhi::frames_in_flight フレーム遅れ、その間に深くなる分)。
// - 持つタイル: 水のあるタイルの周り ring_radius() 個。読み戻しが遅れる間(frames_in_flight + 1 フレームのステップ)に、水の先端が進める
//   距離(1 ステップに courant サンプル)より広くする(持たないタイルへ流れた水は消える)。
// - 眠る・起きるも読み戻したタイルの状態で決め、タイルの表(眠っているフラグ)を送る。
// - 先回し(warm_up()): 読み込みの間に、フレームの時間によらず 1 フレームに指定のステップずつ進め、釣り合った水にする。
// - 滝: fall_settings().interval フレームごとに、持っているタイルの滝の面を GPU で並べ、読み戻してまとめる(water_falls.h。falls())。
// - 水深のスナップショット(snapshot()。ゲームの判定用): snapshot_settings().interval フレームごとに、前に読んでから計算したタイル(と新しく持ったタイル)の
//   水深を読み戻し、frames_in_flight フレーム後に新しいスナップショットを作る(変わらないタイルは前のスナップショットと共有)。手放したタイルは水が無い。
// - 地面は gpu_terrain の高さのバッファ(.x)を読む(書かない)。水は水深だけを持つ。地形を変えたら wake() でその周りを起こす。
// - 描く側(地形の水面・岸の色・草)のための値: 水が変わったタイルとその隣で、サンプルごとの「一番近い水の中のサンプルまでの距離と
//   その水面」を作り直す(drawn_water_settings。段 wet・shore)。描く側は import_flow() の
//   shore から描く水面を作る(岸の線は水面と地面の交わり。水辺の帯は水からのまっすぐな距離で決まり、格子に沿った階段にならない)。

#include "ne/core/types.h"
#include "ne/render/render_graph.h"
#include "ne/rhi/types.h"
#include "ne/terrain/lod_tree.h"
#include "ne/terrain/shallow_water.h"
#include "ne/terrain/water_falls.h"
#include "ne/terrain/water_snapshot.h"
#include "ne/terrain/water_tiles.h"

#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace ne::rhi
{
    class device;
}

namespace ne::terrain
{
    // 1 ステップのパスのパイプライン(shallow_water.hlsl。ne.shallow_water_*.cs)
    struct shallow_water_pipelines
    {
        rhi::pipeline_handle reset;
        rhi::pipeline_handle copy;
        rhi::pipeline_handle faces;
        rhi::pipeline_handle limit;
        rhi::pipeline_handle apply;
        rhi::pipeline_handle depth;
        rhi::pipeline_handle falls;
        rhi::pipeline_handle wet;
        rhi::pipeline_handle shore;
    };

    // 描く側のための値の作り方(gpu_shallow_water::set_drawn_water())
    struct drawn_water_settings
    {
        // 薄い流れ: 水深が shallow_water_settings::wet_depth より浅くても、単位幅の流量が thin_flow(m²/s)以上のサンプルは水の中
        // (地面の film_depth 上に水面を描く。細い沢の急な所は水深が数 mm。0 なら薄い流れは水の外)
        float thin_flow = 0.001f;
        float film_depth = 0.02f;
        u32 shore_radius = 3;   // 一番近い水の中のサンプルを探す範囲(サンプル。まわりの四角。水のタイルの周りに持つタイル 1 つ分より小さく)
        u32 interval = 4;       // 作り直す間隔(フレーム。その間に水が変わったタイルをまとめて)

        bool operator==( const drawn_water_settings& ) const = default;
    };

    // ゲームが渡す水の計算の始め方(app::terrain_module::set_water_simulation())
    struct water_simulation_setup
    {
        shallow_water_settings settings;
        std::vector<water_source> sources;
        std::vector<u8> sea;        // 水面を sea_level に保つサンプル(samples_x × samples_z 個。空なら無し)
        float sea_level = 0.0f;
        std::vector<water_edge> edges;    // 地図の縁の外の水(shallow_water::set_edges。空なら無し)
        float edge_distance = 0.0f;       // 縁のサンプルから edges の水面の所までの距離(m)
        std::vector<float> water;   // 初めの水面(height_field::water() と同じ並び。空なら水が無い所から)
        std::vector<float> ground;  // water の地面(空なら terrain_module が field() から入れる)
        float warm_up = 0.0f;       // 始める前に先に進める時間(秒。gpu_shallow_water::warm_up())
        u32 warm_up_steps = 32;     // 先回しの間の 1 フレームのステップの数
    };

    struct gpu_shallow_water_statistics
    {
        u32 tiles = 0;          // 持っているタイル
        u32 awake = 0;          // そのうち起きているタイル(最後のフレーム)
        u32 slots = 0;          // GPU のバッファの枠の数
        u32 steps = 0;          // 最後のフレームのステップの数
        u32 shore_tiles = 0;    // 最後のフレームに、描く側のための値を作り直したタイル
        float dt = 0.0f;        // 最後のフレームの 1 ステップの時間(秒)
        u64 behind = 0;         // ステップが足りず、ためた時間を進めきれなかったフレームの数
        double lost_time = 0.0; // そうして進めなかった時間の合計(秒)
    };

    // 水の計算のタイルの状態(調べる用。app::terrain_module::take_water_report())
    struct water_report
    {
        std::vector<water_tile_report> tiles;   // 持っているタイル(gpu_shallow_water::report())
        u32 tiles_x = 0;
        u32 tiles_z = 0;
        float tile_size = 0.0f;                 // タイルの一辺(メートル)
        glm::vec2 origin{ 0.0f };               // 地形の始まり(ワールドの x, z)
        gpu_shallow_water_statistics statistics;
        float warm_up_remaining = 0.0f;
    };

    // 描くときに読む計算のバッファ(タイルの表、水深、東・南の面の流量、一番近い水までの距離とその水面、水面を保つサンプル。読むだけ。
    // add_passes() の後に)
    struct water_flow_buffers
    {
        render::rg_buffer tiles;
        render::rg_buffer depth;
        render::rg_buffer east;
        render::rg_buffer south;
        render::rg_buffer shore;    // shader::shallow_water_shore(枠ごと)
        render::rg_buffer fixed;    // 無ければ無効
        u32 tiles_x = 0;
        float fixed_level = 0.0f;
        explicit operator bool() const noexcept { return static_cast<bool>( tiles ); }
    };

    class gpu_shallow_water final : non_copyable
    {
    public:
        static constexpr u32 max_steps_per_frame = 8;
        static constexpr float dt_margin = 1.5f;   // 1 ステップの時間を決める水深に掛ける(読み戻しの遅れの間に深くなる分)

        gpu_shallow_water( rhi::device& device, u32 sample_count_x, u32 sample_count_z, float spacing, const shallow_water_settings& water_settings = {} );
        ~gpu_shallow_water();

        const shallow_water_settings& settings() const noexcept;
        u32 samples_x() const noexcept;
        u32 samples_z() const noexcept;
        const water_tiles& tiles() const noexcept;

        // ---- 始め方 ----
        void set_sources( std::span<const water_source> sources );
        // 水面を保つサンプル(0 でないもの。samples_x × samples_z 個。空なら無し)と水面の高さ。
        // 海岸のタイル(海のサンプルから drawn_water_settings::shore_radius サンプル以内)は、水が無くても持つ(描く側が水際までの距離を読む)
        void set_fixed( std::vector<u8> mask, float level );
        // 地図の縁の外の水と、縁のサンプルからその水面の所までの距離(m)(shallow_water::set_edges と同じ)
        void set_edges( std::span<const water_edge> edges, float distance );
        // 書いた水面から水深を作る(前の水と流れは捨てる。次の add_passes() で送る)。ground・water は samples_x × samples_z 個(x が先)
        void fill_from( std::span<const float> ground, std::span<const float> water );
        void fill_from( const height_field& field ) { fill_from( field.heights(), field.water() ); }
        // サンプル (0, 0) のワールドの x, z(滝の位置)
        void set_origin( glm::vec2 origin ) noexcept;
        // 先に seconds 秒だけ進める(読み込みの間に、釣り合った水にする)。その間は 1 フレームに steps_per_frame ステップずつ
        void warm_up( float seconds, u32 steps_per_frame = 32 );
        float warm_up_remaining() const noexcept;   // 0 なら先回しは終わった

        // ---- 動かしている間 ----
        // 湧く量に掛ける倍率(大雨・干ばつ。1 が平常)。変われば全部起こす
        void set_source_scale( float scale );
        float source_scale() const noexcept;
        void wake( sample_rect rect );
        // 描く側のための値の作り方(変われば全部作り直す)
        void set_drawn_water( const drawn_water_settings& drawn );
        const drawn_water_settings& drawn_water() const noexcept;
        water_fall_settings& fall_settings() noexcept;

        // 1 フレームに 1 回だけ進める(同じ frame なら false)
        bool begin_frame( u64 frame ) noexcept;
        // seconds 秒だけ進めるパスを graph に足す(1 ステップに足りない時間は次のフレームへ)。heights は地形の高さ(gpu_terrain::import()。読むだけ)。
        // ステップの数を返す
        u32 add_passes( render::render_graph& graph, render::rg_buffer heights, float seconds, const shallow_water_pipelines& pipelines );

        // ---- 描く側へ ----
        water_flow_buffers import_flow( render::render_graph& graph ) const;
        // 持っているタイルの、tree の LOD ごとのノードのフラグ(水面を描くノードを選ぶ lod_query::extra_water。持つタイルが変わったら作り直す)
        const water_node_mask& node_mask( const lod_tree& tree );
        // 計算から見つけた滝(fall_settings().interval フレームごとに見つけ、frames_in_flight フレーム遅れて入れ替わる)
        const std::vector<waterfall>& falls() const noexcept;
        u64 falls_version() const noexcept;
        // 水際の値(import_flow() の shore)が見た目に出るだけ動いたタイル(水面が shallow_water_moved_level か、水際までの距離が
        // shallow_water_moved_distance。小さい動きはたまってから。水が現れた・消えたタイルはすぐ)。cursor(初めは 0)より後の分を
        // out に足し、cursor を進める。読む側がそれぞれ cursor を持つ。知らせるのは値を作り直した数フレーム後(読み戻しの分)
        void shore_moved_since( u64& cursor, std::vector<u32>& out ) const;
        // 水深のスナップショット(ゲームの判定用。まだ無ければ nullptr。新しいスナップショットは別のオブジェクトなので、持っている間は変わらない)
        std::shared_ptr<const water_snapshot> snapshot() const noexcept;
        water_snapshot_settings& snapshot_settings() noexcept;

        // ---- 調べる ----
        // 縁から流れ出た水の合計(m³。読み戻した流れ出る速さ × 時間。眠っているタイルは眠る前の速さで数える)
        double outflow() const noexcept;
        const gpu_shallow_water_statistics& statistics() const noexcept;
        std::vector<water_tile_report> report() const;   // 持っているタイルの状態(water_tiles::report() と、水際が動いたと知らせた回数)
        // 持つタイルの周りの数(水のタイルの周り。読み戻しの遅れの間に水の先端が進める距離より広い)
        u32 ring_radius() const noexcept;
        // 次の add_passes() の後の水深を読み戻す(デバッグとテスト)。GPU がそのフレームを終えたら(frames_in_flight フレーム後。
        // device::wait_idle() の後なら gpu_idle = true)、take_capture() がサンプルごとの水深(samples_x × samples_z。海と持っていないタイルは 0)を返す
        void request_capture() noexcept;
        std::optional<std::vector<float>> take_capture( bool gpu_idle = false );

    private:
        struct impl;
        std::unique_ptr<impl> m_impl;
    };
}
