#include "ne/app/terrain_module.h"

#include "ne/app/frame_pipeline.h"
#include "ne/app/runtime.h"
#include "ne/core/log.h"
#include "ne/render/render_feature.h"
#include "ne/terrain/gpu_shallow_water.h"
#include "ne/terrain/far_layer.h"
#include "ne/terrain/gpu_terrain.h"
#include "ne/terrain/height_field.h"
#include "ne/terrain/lod_tree.h"
#include "ne/terrain/material.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <mutex>
#include <optional>
#include <vector>

namespace ne::app
{
    namespace
    {
        result<std::unique_ptr<runtime_module>> create_terrain_module( runtime& rt )
        {
            return std::unique_ptr<runtime_module>( std::make_unique<terrain_module>( rt ) );
        }

        // ゲームスレッドから描画スレッドへ渡す変更(届くまでためる)
        struct terrain_change
        {
            bool reset = false;                                // 全部を入れ替える(heights が空なら地形を消す)
            terrain::height_field_desc desc;
            std::vector<float> heights;                        // reset のとき
            std::vector<float> surface;                        // reset のとき(描く水面)
            std::vector<terrain::height_patch> patches;        // reset でないとき
            std::shared_ptr<const terrain::lod_tree> tree;
        };

        // 遠景の層の境目で頂点がそろっていてほしい間隔: カメラが本体の地形にいるとき、境目(内側の層の縁)までの水平の距離は
        // 内側の層の対角線まで。その距離までに使う LOD の頂点の間隔(カメラの高さは数えない)
        float needed_alignment( const terrain::height_field_desc& inner, const terrain::height_field_desc& layer, const terrain::lod_settings& lod,
                                float lod_scale )
        {
            const float reach = glm::length( glm::vec2( float( inner.cells_x ), float( inner.cells_z ) ) * inner.spacing );
            float spacing = layer.spacing;
            for( u32 level = 0; level + 1 < terrain::max_lod_levels && terrain::lod_range_of( lod, level ).morph_end * lod_scale < reach; ++level )
            {
                spacing *= 2.0f;
            }
            return spacing;
        }

        // マスごとの値の番号: 0 = 塗り、1 〜 max_covers = 覆い、canopy_map = 樹冠の高さ
        inline constexpr u32 canopy_map = terrain::max_covers + 1;
        inline constexpr u32 cell_maps = canopy_map + 1;

        // 遠景の層の 1 つ(set_far_layers)
        struct far_layer_data
        {
            terrain::height_field_desc desc;
            std::vector<float> heights;
            std::vector<float> surface;
            std::shared_ptr<const terrain::lod_tree> tree;
            terrain::cell_paint_desc cover_desc;   // 覆いの格子(どの覆いも同じ。覆いが無ければ既定の値)
            std::array<std::vector<u8>, terrain::max_covers> covers;   // 覆い i(無ければ空)
            std::vector<glm::vec2> flow;           // 水面の流れの速さ(無ければ空)
        };

        // マスの塗り・覆い・樹冠の高さの変更
        struct cell_change
        {
            u32 map = 0;                             // cell_maps の番号(0 なら塗り、1 〜 max_covers は覆い map − 1、canopy_map は樹冠の高さ)
            bool reset = false;                      // 全部を入れ替える(values が空なら消す)
            terrain::cell_paint_desc desc;
            std::vector<u8> values;                  // reset のとき
            std::vector<terrain::cell_row> rows;     // reset でないとき
        };
    }

    const module_type terrain_module::type{ "ne.terrain", &create_terrain_module };

    struct terrain_module::impl
    {
        explicit impl( runtime& rt ) : device( rt.device() ), gpu( rt.device() ) {}

        // ゲームスレッド
        terrain::height_field field;
        terrain::lod_tree tree;   // field の最小・最大(変わったタイルだけ作り直す)
        u64 tree_revision = 0;    // tree が反映した field の revision()
        terrain::lod_settings lod;
        terrain::terrain_look look;
        terrain::water_look water;
        terrain::grass_look grass;
        terrain::terrain_overlay overlay;
        terrain::cell_paint cells;
        std::array<terrain::cell_paint, terrain::max_covers> covers;
        terrain::cell_paint canopy;
        std::shared_ptr<const terrain::terrain_material> material;
        terrain::waterfall_look falls;
        bool had_field = false;

        struct packet
        {
            terrain::lod_settings lod;
            terrain::terrain_look look;
            terrain::water_look water;
            terrain::grass_look grass;
            terrain::terrain_overlay overlay;
            std::shared_ptr<const terrain::terrain_material> material;
            terrain::waterfall_look falls;
            u64 frame = 0;
            float delta_time = 0.0f;
            float water_scale = 1.0f;
        };
        std::array<packet, frame_packet_count> packets;

        // ゲームスレッド → 描画スレッド
        std::mutex mutex;
        std::vector<terrain_change> changes;
        std::vector<cell_change> cell_changes;
        std::optional<terrain::water_simulation_setup> water_setup;   // 次の地形の変更の後に始め直す(空の setup は計算をやめる)
        std::optional<std::vector<far_layer_data>> far_layers;        // 遠景の層を入れ替える(空なら消す)
        std::atomic<u64> revision = 0;
        float water_scale = 1.0f;                  // ゲームスレッド: 湧く量の倍率
        std::atomic<float> water_warm_up = 0.0f;   // 描画スレッドが書く: 先回しの残りの秒
        std::atomic<bool> report_requested = false;              // ゲームスレッドが頼む: 水の計算のタイルの状態
        std::mutex report_mutex;
        std::unique_ptr<terrain::water_report> report;           // 描画スレッドが書く(ゲームスレッドが受け取る)
        mutable std::mutex snapshot_mutex;
        std::shared_ptr<const terrain::water_snapshot> snapshot;   // 描画スレッドが書く: 計算の水深のスナップショット(ゲームの判定用)

        // 描画スレッド
        rhi::device& device;
        terrain::gpu_terrain gpu;
        std::unique_ptr<terrain::gpu_shallow_water> simulation;
        std::vector<std::unique_ptr<terrain::gpu_terrain>> far;   // 遠景の層(内側から)

        void push( terrain_change change )
        {
            {
                std::lock_guard lock( mutex );
                if( change.reset )
                {
                    changes.clear();   // 前の変更は要らない
                }
                changes.push_back( std::move( change ) );
            }
            revision.fetch_add( 1, std::memory_order_relaxed );
        }

        // tree を field に合わせる(まだ take_changes() していない変更から)
        const terrain::lod_tree& sync_tree()
        {
            if( field.empty() )
            {
                tree = {};
            }
            else if( field.revision() != tree_revision || tree.empty() )
            {
                if( field.pending_reset() || tree.empty() )
                {
                    tree.rebuild( field );
                }
                else
                {
                    tree.update( field, field.pending_tiles() );
                }
            }
            tree_revision = field.revision();
            return tree;
        }

        void push_cells( cell_change change )
        {
            {
                std::lock_guard lock( mutex );
                if( change.reset )
                {
                    std::erase_if( cell_changes, [ & ]( const cell_change& c ) { return c.map == change.map; } );   // 同じ方の前の変更は要らない
                }
                cell_changes.push_back( std::move( change ) );
            }
            revision.fetch_add( 1, std::memory_order_relaxed );
        }

        void collect()
        {
            collect_heights();
            for( u32 map = 0; map < cell_maps; ++map )
            {
                collect_cells( paint( map ), map );
            }
        }

        terrain::cell_paint& paint( u32 map ) noexcept
        {
            return map == 0 ? cells : map == canopy_map ? canopy : covers[ map - 1 ];
        }

        void apply_cells( cell_change& change )
        {
            if( change.reset )
            {
                if( change.map == 0 )
                {
                    gpu.set_cell_grid( change.values.empty() ? terrain::cell_paint_desc{} : change.desc );   // マスの格子は塗りの格子
                    gpu.reset_cells( change.desc, change.values );
                }
                else if( change.map == canopy_map )
                {
                    gpu.reset_canopy( change.desc, change.values );
                }
                else
                {
                    gpu.reset_cover( change.map - 1, change.desc, change.values );
                }
            }
            else if( change.map == 0 )
            {
                gpu.update_cells( std::move( change.rows ) );
            }
            else if( change.map == canopy_map )
            {
                gpu.update_canopy( std::move( change.rows ) );
            }
            else
            {
                gpu.update_cover( change.map - 1, std::move( change.rows ) );
            }
        }

        void collect_cells( terrain::cell_paint& source, u32 map )
        {
            terrain::cell_paint_changes taken = source.take_changes();
            if( taken.reset )
            {
                push_cells( { .map = map, .reset = true, .desc = source.desc(), .values = std::vector<u8>( source.values().begin(), source.values().end() ), .rows = {} } );
            }
            else if( !taken.rows.empty() )
            {
                push_cells( { .map = map, .reset = false, .desc = {}, .values = {}, .rows = terrain::copy_cell_rows( source, taken.rows ) } );
            }
        }

        void collect_heights()
        {
            sync_tree();
            terrain::height_field_changes taken = field.take_changes();
            if( field.empty() )
            {
                if( had_field )
                {
                    had_field = false;
                    push( { .reset = true } );
                }
                return;
            }
            had_field = true;
            if( taken.reset )
            {
                push( { .reset = true,
                        .desc = field.desc(),
                        .heights = std::vector<float>( field.heights().begin(), field.heights().end() ),
                        .surface = std::vector<float>( field.surface().begin(), field.surface().end() ),
                        .patches = {},
                        .tree = std::make_shared<const terrain::lod_tree>( tree ) } );
                return;
            }
            if( taken.tiles.empty() )
            {
                return;
            }
            terrain_change change{ .tree = std::make_shared<const terrain::lod_tree>( tree ) };
            change.patches.reserve( taken.tiles.size() );
            for( const u32 tile : taken.tiles )
            {
                change.patches.push_back( terrain::copy_patch( field, field.tile_samples( tile ) ) );
            }
            push( std::move( change ) );
        }

        // 描画スレッド: 水の計算を始め直す(地形が無い・setup が空なら計算しない)
        void start_simulation( terrain::water_simulation_setup setup )
        {
            simulation.reset();
            if( gpu.empty() || ( setup.sources.empty() && setup.water.empty() ) )
            {
                return;
            }
            const terrain::height_field_desc& desc = gpu.desc();
            simulation = std::make_unique<terrain::gpu_shallow_water>( device, gpu.samples_x(), gpu.samples_z(), desc.spacing, setup.settings );
            simulation->set_origin( desc.origin );
            simulation->set_fixed( std::move( setup.sea ), setup.sea_level );
            simulation->set_edges( setup.edges, setup.edge_distance );
            simulation->set_sources( setup.sources );
            if( !setup.water.empty() )
            {
                simulation->fill_from( setup.ground, setup.water );
            }
            simulation->warm_up( setup.warm_up, setup.warm_up_steps );
        }

        void apply()
        {
            // 地形の変更と水の計算の始め方は一緒に取る(地形を入れ替えた後の setup を、入れ替える前に始めない)
            std::vector<terrain_change> taken;
            std::optional<terrain::water_simulation_setup> setup;
            std::vector<cell_change> cells_taken;
            std::optional<std::vector<far_layer_data>> far_taken;
            {
                std::lock_guard lock( mutex );
                taken.swap( changes );
                setup.swap( water_setup );
                cells_taken.swap( cell_changes );
                far_taken.swap( far_layers );
            }
            if( far_taken )
            {
                far.clear();
                for( far_layer_data& layer : *far_taken )
                {
                    auto added = std::make_unique<terrain::gpu_terrain>( device );
                    added->reset( layer.desc, layer.heights, layer.surface, std::move( layer.tree ) );
                    added->reset_flow( layer.flow );
                    added->set_cell_grid( layer.cover_desc );   // 遠景の層は塗りが無く、マスの格子は覆いの格子
                    for( u32 i = 0; i < terrain::max_covers; ++i )
                    {
                        if( !layer.covers[ i ].empty() )
                        {
                            added->reset_cover( i, layer.cover_desc, layer.covers[ i ] );
                        }
                    }
                    if( !added->empty() )
                    {
                        far.push_back( std::move( added ) );
                    }
                }
            }
            for( terrain_change& change : taken )
            {
                if( change.reset )
                {
                    if( change.heights.empty() )
                    {
                        gpu.reset( {}, {}, {}, {} );   // 高さだけを消す(マスの塗りは cell_change で)
                    }
                    else
                    {
                        gpu.reset( change.desc, change.heights, change.surface, std::move( change.tree ) );
                    }
                }
                else
                {
                    gpu.update( std::move( change.patches ), std::move( change.tree ) );
                }
            }
            if( std::ranges::any_of( taken, []( const terrain_change& change ) { return change.reset; } ) )
            {
                simulation.reset();   // 地形を入れ替えた(ゲームが計算を始め直す)
            }
            if( setup )
            {
                start_simulation( std::move( *setup ) );
            }
            for( cell_change& change : cells_taken )
            {
                apply_cells( change );
            }
        }
    };

    terrain_module::terrain_module( runtime& rt ) : m_impl( std::make_unique<impl>( rt ) ) {}

    terrain_module::~terrain_module() = default;

    terrain::height_field& terrain_module::field() noexcept { return m_impl->field; }
    const terrain::lod_tree& terrain_module::tree() { return m_impl->sync_tree(); }
    terrain::lod_settings& terrain_module::lod() noexcept { return m_impl->lod; }
    terrain::terrain_look& terrain_module::look() noexcept { return m_impl->look; }
    terrain::water_look& terrain_module::water() noexcept { return m_impl->water; }
    terrain::grass_look& terrain_module::grass() noexcept { return m_impl->grass; }
    terrain::terrain_overlay& terrain_module::overlay() noexcept { return m_impl->overlay; }
    terrain::cell_paint& terrain_module::cells() noexcept { return m_impl->cells; }
    terrain::cell_paint& terrain_module::cover( u32 index ) noexcept { return m_impl->covers[ index ]; }
    terrain::cell_paint& terrain_module::canopy() noexcept { return m_impl->canopy; }

    scene::strategy_camera_ground terrain_module::camera_ground()
    {
        return [ this ]( glm::vec2 xz ) {
            const terrain::height_field& f = m_impl->field;
            return f.empty() ? 0.0f : std::max( f.height_at( xz ), f.water_at( xz ) );
        };
    }

    void terrain_module::set_material( terrain::terrain_material material )
    {
        m_impl->material = std::make_shared<const terrain::terrain_material>( std::move( material ) );
        m_impl->revision.fetch_add( 1, std::memory_order_relaxed );   // 描き直す
    }

    terrain::waterfall_look& terrain_module::falls() noexcept { return m_impl->falls; }

    void terrain_module::set_water_inflow_scale( float scale ) noexcept { m_impl->water_scale = std::max( scale, 0.0f ); }
    float terrain_module::water_inflow_scale() const noexcept { return m_impl->water_scale; }
    float terrain_module::water_warm_up_remaining() const noexcept { return m_impl->water_warm_up.load( std::memory_order_relaxed ); }

    void terrain_module::request_water_report() { m_impl->report_requested.store( true, std::memory_order_relaxed ); }

    std::unique_ptr<terrain::water_report> terrain_module::take_water_report()
    {
        std::lock_guard lock( m_impl->report_mutex );
        return std::move( m_impl->report );
    }

    std::shared_ptr<const terrain::water_snapshot> terrain_module::water_snapshot() const
    {
        std::lock_guard lock( m_impl->snapshot_mutex );
        return m_impl->snapshot;
    }

    void terrain_module::set_far_layers( std::vector<terrain::far_layer_source> layers )
    {
        std::vector<far_layer_data> data;
        terrain::height_field_desc inner = m_impl->field.desc();
        for( terrain::far_layer_source& layer : layers )
        {
            if( layer.field.empty() || data.size() == terrain::max_far_layers )
            {
                continue;
            }
            // 境目で頂点がそろうか(そろわなければ、カメラから境目までの距離で使う LOD で、層の間に隙間ができる)
            const float aligned = terrain::far_layer_aligned_spacing( inner, layer.field.desc() );
            const float lod_scale = layer.field.spacing() / std::max( m_impl->field.spacing(), 1e-3f );
            const float needed = needed_alignment( inner, layer.field.desc(), m_impl->lod, lod_scale );
            if( aligned < needed )
            {
                log_warning( "遠景の層 {} の格子が内側の層とそろっていません(頂点が {} m の間隔までしかそろわず、{} m まで要ります。原点・大きさ・間隔の比)。"
                             "層の境目に隙間ができます",
                             data.size(), aligned, needed );
            }
            inner = layer.field.desc();
            auto layer_tree = std::make_shared<terrain::lod_tree>();
            layer_tree->rebuild( layer.field );
            // 覆いの格子は、最初にある覆いの格子(違う格子の覆いは使わない)
            terrain::cell_paint_desc cover_desc;
            std::array<std::vector<u8>, terrain::max_covers> covers;
            bool has_cover = false;
            for( u32 i = 0; i < terrain::max_covers; ++i )
            {
                const terrain::cell_paint& cover = layer.covers[ i ];
                if( cover.empty() )
                {
                    continue;
                }
                const terrain::cell_paint_desc& desc = cover.desc();
                if( !has_cover )
                {
                    cover_desc = desc;
                    has_cover = true;
                }
                else if( desc.cells_x != cover_desc.cells_x || desc.cells_z != cover_desc.cells_z || desc.cell_size != cover_desc.cell_size || desc.origin != cover_desc.origin )
                {
                    log_warning( "遠景の層 {} の覆い {} の格子がほかの覆いと違うので使いません", data.size(), i );
                    continue;
                }
                covers[ i ].assign( cover.values().begin(), cover.values().end() );
            }
            data.push_back( { .desc = layer.field.desc(),
                              .heights = std::vector<float>( layer.field.heights().begin(), layer.field.heights().end() ),
                              .surface = std::vector<float>( layer.field.surface().begin(), layer.field.surface().end() ),
                              .tree = std::move( layer_tree ),
                              .cover_desc = cover_desc,
                              .covers = std::move( covers ),
                              .flow = std::move( layer.flow ) } );
        }
        {
            std::lock_guard lock( m_impl->mutex );
            m_impl->far_layers = std::move( data );
        }
        m_impl->revision.fetch_add( 1, std::memory_order_relaxed );
    }

    void terrain_module::set_water_simulation( terrain::water_simulation_setup setup )
    {
        if( !setup.sources.empty() || !setup.water.empty() )
        {
            m_impl->water_warm_up.store( setup.warm_up, std::memory_order_relaxed );   // 描画スレッドが始めるまでの間も先回し中
        }
        {
            const terrain::height_field& f = m_impl->field;
            if( !setup.water.empty() && setup.ground.empty() )
            {
                setup.ground.assign( f.heights().begin(), f.heights().end() );
            }
            m_impl->collect();   // 地形の変更を先に送る(描画スレッドは地形を入れ替えてから計算を始める)
            std::lock_guard lock( m_impl->mutex );
            m_impl->water_setup = std::move( setup );
        }
        m_impl->revision.fetch_add( 1, std::memory_order_relaxed );
    }

    void terrain_module::extract( const module_extract_context& context )
    {
        m_impl->collect();
        m_impl->packets[ context.packet_index ] = { m_impl->lod,      m_impl->look,    m_impl->water, m_impl->grass,         m_impl->overlay,
                                                    m_impl->material, m_impl->falls, context.frame,
                                                    context.delta_time, m_impl->water_scale };
    }

    void terrain_module::prepare_view( u32 packet_index, render::render_view& view )
    {
        m_impl->apply();
        if( m_impl->gpu.empty() )
        {
            return;
        }
        const impl::packet& in = m_impl->packets[ packet_index ];
        std::shared_ptr<const terrain::water_snapshot> snapshot;
        if( m_impl->simulation )
        {
            m_impl->simulation->set_source_scale( in.water_scale );
            m_impl->water_warm_up.store( m_impl->simulation->warm_up_remaining(), std::memory_order_relaxed );
            snapshot = m_impl->simulation->snapshot();
        }
        if( m_impl->report_requested.exchange( false, std::memory_order_relaxed ) )
        {
            auto report = std::make_unique<terrain::water_report>();
            const terrain::height_field_desc& desc = m_impl->gpu.desc();
            report->tile_size = float( terrain::water_tiles::tile ) * desc.spacing;
            report->origin = desc.origin;
            if( m_impl->simulation )
            {
                const terrain::water_tiles& tiles = m_impl->simulation->tiles();
                report->tiles = m_impl->simulation->report();
                report->tiles_x = tiles.tiles_x();
                report->tiles_z = tiles.tiles_z();
                report->statistics = m_impl->simulation->statistics();
                report->warm_up_remaining = m_impl->simulation->warm_up_remaining();
            }
            std::lock_guard lock( m_impl->report_mutex );
            m_impl->report = std::move( report );
        }
        else
        {
            m_impl->water_warm_up.store( 0.0f, std::memory_order_relaxed );
        }
        {
            std::lock_guard lock( m_impl->snapshot_mutex );
            if( m_impl->snapshot != snapshot )
            {
                m_impl->snapshot = std::move( snapshot );   // 古いスナップショットはここでは解放しない(ゲームが持っていれば、そちらが最後に解放する)
            }
        }
        terrain::terrain_view terrain_view{ .terrain = &m_impl->gpu,
                                                    .lod = in.lod,
                                                    .look = in.look,
                                                    .water = in.water,
                                                    .grass = in.grass,
                                                    .overlay = in.overlay,
                                                    .material = in.material,
                                                    .falls = in.falls,
                                                    .simulation = { .system = m_impl->simulation.get(), .frame = in.frame, .seconds = in.delta_time } };
        // 遠景の層: 穴は 1 つ内側の層の範囲、LOD の倍率は間隔の比
        const terrain::height_field_desc* inner = &m_impl->gpu.desc();
        for( const std::unique_ptr<terrain::gpu_terrain>& layer : m_impl->far )
        {
            const terrain::height_field_desc& desc = layer->desc();
            terrain_view.far[ terrain_view.far_count++ ] = {
                .terrain = layer.get(),
                .hole_min = inner->origin,
                .hole_max = inner->origin + glm::vec2( float( inner->cells_x ), float( inner->cells_z ) ) * inner->spacing,
                .lod_scale = desc.spacing / std::max( m_impl->gpu.desc().spacing, 1e-3f ) };
            inner = &desc;
        }
        view.parameters.set( std::move( terrain_view ) );
    }

    u64 terrain_module::asset_revision() const { return m_impl->revision.load( std::memory_order_relaxed ); }

    void terrain_module::clear_scene()
    {
        set_water_simulation( {} );   // 計算をやめる
        set_far_layers( {} );
        m_impl->field = {};
        for( u32 map = 0; map < cell_maps; ++map )
        {
            terrain::cell_paint& paint = m_impl->paint( map );
            if( !paint.empty() )
            {
                paint = {};
                m_impl->push_cells( { .map = map, .reset = true } );   // 空の塗りを送る
            }
        }
        m_impl->collect();
    }

    void terrain_module::release_scene()
    {
        m_impl->field = {};
        m_impl->material.reset();   // テクスチャのアセットをテクスチャの置き場より先に手放す
        for( impl::packet& p : m_impl->packets )
        {
            p.material.reset();
        }
        m_impl->cells = {};
        m_impl->covers = {};
        m_impl->canopy = {};
        std::lock_guard lock( m_impl->mutex );
        m_impl->changes.clear();
        m_impl->cell_changes.clear();
        m_impl->far_layers = std::vector<far_layer_data>{};   // 描画スレッドの層も次の apply() で消す
    }
}
