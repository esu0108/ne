// ne.terrain(opaque: GBuffer に描き足す)と ne.terrain_shadows(after_opaque: カスケードに深度)。説明は ne/terrain/render_features.h、シェーダーは terrain.hlsl(共通は terrain_common.hlsli)

#include "ne/terrain/render_features.h"

#include "ne/render/environment_light.h"
#include "ne/render/slots.h"

#include "gbuffer_targets.h"
#include "terrain_draw.h"
#include "virtual_texture.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <format>
#include <span>
#include <utility>
#include <optional>
#include <vector>

namespace ne::terrain
{
    namespace
    {
        using namespace ne::render;
        using namespace detail;

        // -----------------------------------------------------------------------------------------
        // ne.terrain: GBuffer に描き足す
        // -----------------------------------------------------------------------------------------
        class terrain_gbuffer_feature final : public render_feature
        {
        public:
            terrain_gbuffer_feature( rhi::unique_pipeline depth, rhi::unique_pipeline gbuffer, rhi::unique_pipeline gbuffer_equal, rhi::unique_pipeline bake,
                                     rhi::unique_pipeline overlay, virtual_texture vt )
                : m_depth( std::move( depth ) ), m_gbuffer( std::move( gbuffer ) ), m_gbuffer_equal( std::move( gbuffer_equal ) ), m_bake( std::move( bake ) ),
                  m_overlay( std::move( overlay ) ),
                  m_vt( std::move( vt ) )
            {
            }

            void parameters( parameter_list& list ) override
            {
                list.add( "show_lod", m_show_lod );
                list.add( "depth_prepass", m_depth_prepass );
                // 見た目をためたページ(RVT)。プリパスの後の GBuffer だけが読む
                list.add( "virtual_texture", m_virtual_texture );
                list.add( "show_vt", m_show_vt );                                  // ためたページのレベルの色(読まなかった所は黒)
                list.add( "vt_budget", m_vt_settings.budget, 1u, 1024u );         // 1 フレームに作るページの数の上限
                list.add( "vt_refresh", m_vt_settings.refresh, 0u, 256u );       // 1 フレームに作り直す、水際の動いているページの数の上限
                list.add( "vt_slots", m_vt_slots, 0u, 63u );   // アトラスの一辺の枠の数(枠は 2 乗。0 なら画面の大きさから。変わると作り直す)
                // 描く速さを調べるために、ピクセルシェーダーの一部を切る(shader::terrain_debug_*)
                list.add( "flat", m_flat );               // true なら穴の判定だけ(一定の色)
                list.add( "material", m_material );       // false ならマテリアルのレイヤーを読まない
                list.add( "meadow", m_meadow );           // false なら草地の見た目を求めない
                list.add( "rock", m_rock );               // false なら岩の見た目と模様を求めない
                list.add( "water_edge", m_water_edge );   // false なら水際の判定を読まない
                list.add( "covers", m_covers );           // false なら覆いを混ぜない
                list.add( "rock_look", m_rock_look );         // false なら岩の見た目(くぼみと地層の縞)を求めない
                list.add( "rock_big", m_rock_big );           // false なら岩の模様の大きな板を求めない
                list.add( "rock_small", m_rock_small );       // false なら岩の模様の小さな板を求めない
                list.add( "rock_surface", m_rock_surface );   // false なら岩の面の凹凸と雨の筋を求めない
            }

            // デプスプリパス(gpu.depth): GBuffer と同じ頂点シェーダーで深度だけを書く(穴の中は捨てる)
            void build_depth( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                m_prepared.reset();
                const rg_texture depth = blackboard.find( slots::scene_depth );
                if( !m_depth_prepass || !depth || !prepare( graph, view ) )
                {
                    return;
                }
                const prepared_draws& p = *m_prepared;
                graph.add_pass<pass_data>(
                    "gpu.depth", queue_type::graphics,
                    [ & ]( rg_builder& builder, pass_data& d ) {
                        read_inputs( builder, p, d );
                        builder.depth_target( depth, { .load = rhi::load_op::load } );
                    },
                    [ pipeline = m_depth.get(), p ]( const pass_data& d, rg_context& context ) { draw_layers( context, pipeline, p, d ); } );
                blackboard.set( slots::scene_depth, depth );
                m_prepassed = true;
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const bool prepassed = std::exchange( m_prepassed, false );
                const slot_targets targets = find_targets( graph, blackboard, "ne.terrain" );
                if( !targets )
                {
                    m_prepared.reset();
                    return;   // GBuffer が無い(forward で描くパイプライン)
                }
                if( !m_prepared && !prepare( graph, view ) )
                {
                    return;
                }
                prepared_draws p = *m_prepared;
                m_prepared.reset();
                // 見た目をためたページ(ページを要求するのはプリパスの後の GBuffer だけ。隠れたピクセルの分まで要求しないため)
                if( prepassed && m_virtual_texture )
                {
                    begin_virtual_texture( graph, view, *find_terrain( view ), p );
                }
                const pass_data& drawn = graph.add_pass<pass_data>(
                    "gpu.gbuffer", queue_type::graphics,
                    [ & ]( rg_builder& builder, pass_data& d ) {
                        read_inputs( builder, p, d );
                        for( const rg_texture target : targets.colors )
                        {
                            builder.color_target( target, rhi::load_op::load );
                        }
                        // プリパスを描いたなら深度が等しいピクセルだけ(深度は書かない)
                        builder.depth_target( targets.depth, { .load = rhi::load_op::load, .read_only = prepassed } );
                        if( p.vt )
                        {
                            d.vt_table = builder.read( p.vt.table );
                            for( u32 i = 0; i < virtual_texture::atlas_count; ++i )
                            {
                                d.vt_atlas[ i ] = builder.read( p.vt.atlas[ i ] );
                            }
                            d.vt_requests = builder.write( p.vt.requests );
                        }
                    },
                    [ pipeline = prepassed ? m_gbuffer_equal.get() : m_gbuffer.get(), p ]( const pass_data& d, rg_context& context ) {
                        draw_layers( context, pipeline, p, d );
                    } );
                if( p.vt )
                {
                    virtual_texture::resources vt = p.vt;
                    vt.requests = drawn.vt_requests;
                    add_bake( graph, p, vt, m_vt.add_update( graph, vt, m_dirty ) );
                }
                add_overlay( graph, targets, p.frame.overlay );
                publish_targets( blackboard, targets );
            }

        private:
            // 地面として扱うメッシュ(scene::mesh_renderer::ground)の色に、重ねて描くものを混ぜる(terrain_overlay.hlsl)
            void add_overlay( render_graph& graph, const slot_targets& targets, const shader::terrain_overlay& overlay ) const
            {
                if( overlay.grid_opacity <= 0.0f && overlay.highlight_count == 0 )
                {
                    return;
                }
                struct overlay_data
                {
                    rg_texture depth;
                    rg_texture gbuffer_c;
                };
                const rg_texture_desc& size = graph.desc( targets.depth );
                graph.add_pass<overlay_data>(
                    "gpu.overlay", queue_type::graphics,
                    [ & ]( rg_builder& builder, overlay_data& d ) {
                        d.depth = builder.read( targets.depth );
                        d.gbuffer_c = builder.read( targets.colors[ 2 ] );
                        builder.color_target( targets.colors[ 0 ], rhi::load_op::load );
                    },
                    [ pipeline = m_overlay.get(), overlay, width = size.width, height = size.height ]( const overlay_data& d, rg_context& context ) {
                        rhi::command_context& commands = context.commands();
                        commands.set_pipeline( pipeline );
                        commands.set_constants( shader::terrain_overlay_constants{
                            .depth = context.bindless( d.depth ), .gbuffer_c = context.bindless( d.gbuffer_c ), .width = width, .height = height } );
                        commands.set_constant_buffer( overlay );
                        commands.draw( 3 );
                    } );
            }

            // 選んだノードと取り込んだバッファ(build_depth() と build() で同じものを描く)
            struct prepared_draws
            {
                terrain_layers layers;
                terrain_layer_draws draws;
                terrain_layer_buffers layer_buffers;
                rg_buffer nodes;
                rg_buffer cells;
                rg_buffer cover;
                rg_buffer cover1;
                frame_covers more_covers;
                water_flow_buffers water;
                shader::terrain_frame frame;
                float skirt = 0.0f;
                virtual_texture::resources vt;   // 見た目をためたページ(使わなければ空)
                u32 far_covers = 0xFFFFu;        // ためる遠くの森の色の覆いの番号(terrain_vt::frame::far_covers)
            };
            struct pass_data
            {
                terrain_layer_buffers layers;
                rg_buffer nodes;
                rg_buffer cells;    // マスの塗り(本体の地形だけ。無ければ無効)
                rg_buffer cover;    // マスの覆い(本体の地形だけ。無ければ無効)
                rg_buffer cover1;
                frame_covers more_covers;   // 覆い 2 以降
                water_flow_buffers water;
                rg_buffer vt_table;         // 見た目をためたページ(GBuffer。無ければ無効)
                std::array<rg_texture, virtual_texture::atlas_count> vt_atlas;
                rg_buffer vt_requests;
            };

            bool prepare( render_graph& graph, const render_view& view )
            {
                const terrain_view* source = find_terrain( view );
                if( source == nullptr )
                {
                    return false;
                }
                gpu_terrain& gpu = *source->terrain;
                const terrain_layers layers = layers_of( *source );
                m_nodes.clear();
                const terrain_layer_draws draws = select_layers( layers, source->lod, view, false, nullptr, m_nodes );
                if( m_nodes.empty() )
                {
                    return false;
                }
                m_prepared = prepared_draws{ .layers = layers,
                                             .draws = draws,
                                             .layer_buffers = import_layers( graph, layers, layer_extra::covers ),
                                             .nodes = upload_nodes( graph, m_nodes, "gpu.nodes" ),
                                             .cells = gpu.has_cells() ? gpu.import_cells( graph ) : rg_buffer{},
                                             .cover = gpu.import_cover( graph, 0 ),
                                             .cover1 = gpu.import_cover( graph, 1 ),
                                             .more_covers = import_frame_covers( graph, gpu ),
                                             .water = import_water( graph, *source ),   // 水辺の色(計算の水から)
                                             .frame = make_frame( *source, view, glm::mat4( 1.0f ), debug_flags() ),
                                             .skirt = source->skirt_slope };
                return true;
            }

            static void read_inputs( rg_builder& builder, const prepared_draws& p, pass_data& d )
            {
                d.layers = read_layers( builder, p.layer_buffers, p.layers.count );
                d.nodes = builder.read( p.nodes );
                if( p.cells )
                {
                    d.cells = builder.read( p.cells );
                }
                if( p.cover )
                {
                    d.cover = builder.read( p.cover );
                }
                if( p.cover1 )
                {
                    d.cover1 = builder.read( p.cover1 );
                }
                d.more_covers = read_frame_covers( builder, p.more_covers );
                d.water = p.water;
                read_water( builder, p.water );
            }

            static void draw_layers( rg_context& context, rhi::pipeline_handle pipeline, const prepared_draws& p, const pass_data& d )
            {
                rhi::command_context& commands = context.commands();
                commands.set_pipeline( pipeline );
                if( d.vt_requests )
                {
                    const std::array uavs = { context.uav( d.vt_requests ) };   // ページの要求(u0)
                    commands.set_unordered_access( uavs );
                }
                for( u32 i = 0; i < p.draws.count; ++i )
                {
                    const terrain_layer_draw& draw = p.draws.draws[ i ];
                    shader::terrain_draw_constants bound = draw_constants( *p.layers.layers[ draw.id ].terrain, draw.first_node );
                    bound.heights = context.bindless( d.layers.heights[ draw.id ] );
                    bound.nodes = context.bindless( d.nodes );
                    shader::terrain_frame bound_frame = p.frame;
                    set_layer( bound_frame, p.layers, draw.id, d.layers, p.skirt, context );
                    if( draw.id == 0 )   // マスの塗り・覆い 1・2・水の計算は本体の地形だけ
                    {
                        bound.cells = d.cells ? context.bindless( d.cells ) : shader::invalid_index;
                        bound.cover = d.cover ? context.bindless( d.cover ) : shader::invalid_index;
                        bound.cover1 = d.cover1 ? context.bindless( d.cover1 ) : shader::invalid_index;
                        bind_frame_covers( bound_frame, d.more_covers, context );
                        bind_water( bound_frame, d.water, context );
                    }
                    else   // 遠景の層の覆い(0 と 2 以降。森の色・砂浜など)
                    {
                        bound.cover = d.layers.covers[ draw.id ] ? context.bindless( d.layers.covers[ draw.id ] ) : shader::invalid_index;
                        bind_frame_covers( bound_frame, d.layers.more_covers[ draw.id ], context );
                    }
                    bound_frame.vt.table = shader::invalid_index;
                    if( draw.id == 0 && d.vt_table )   // ためたページは本体の地形だけ
                    {
                        bound_frame.vt = virtual_texture::frame( p.vt, context, d.vt_table, d.vt_atlas, {}, p.far_covers );
                    }
                    commands.set_constants( bound );
                    commands.set_constant_buffer( bound_frame );
                    commands.draw( shader::terrain_patch_vertices, draw.node_count );
                }
            }

            // 本体の地形の定数(ページを作るパス)。draw_layers() の層 0 と同じ
            static std::pair<shader::terrain_draw_constants, shader::terrain_frame> main_constants( const prepared_draws& p, const pass_data& d,
                                                                                                   rg_context& context )
            {
                shader::terrain_draw_constants bound = draw_constants( *p.layers.layers[ 0 ].terrain, 0 );
                bound.heights = context.bindless( d.layers.heights[ 0 ] );
                bound.nodes = shader::invalid_index;
                bound.cells = d.cells ? context.bindless( d.cells ) : shader::invalid_index;
                bound.cover = d.cover ? context.bindless( d.cover ) : shader::invalid_index;
                bound.cover1 = d.cover1 ? context.bindless( d.cover1 ) : shader::invalid_index;
                shader::terrain_frame frame = p.frame;
                set_layer( frame, p.layers, 0, d.layers, p.skirt, context );
                bind_frame_covers( frame, d.more_covers, context );
                bind_water( frame, d.water, context );
                return { bound, frame };
            }

            // 見た目をためたページのリソースを取り込む(p.vt)。書き換えた所の表(m_dirty)を作る:
            // - 地形・マスの塗り・覆いを GPU へ送った所(gpu_terrain::changes())はすぐ作り直す。全部入れ替えたときは全部作り直す
            // - 水際が見た目に出るだけ動いた水のタイル(gpu_shallow_water::shore_moved_since())は、順に少しずつ作り直す
            void begin_virtual_texture( render_graph& graph, const render_view& view, const terrain_view& source, prepared_draws& p )
            {
                const gpu_terrain& gpu = *p.layers.layers[ 0 ].terrain;
                const glm::vec2 low = gpu.desc().origin;
                const glm::vec2 high = low + glm::vec2( gpu.desc().cells_x, gpu.desc().cells_z ) * gpu.desc().spacing;
                if( m_vt_terrain != &gpu )
                {
                    m_vt_terrain = &gpu;
                    m_vt_cursor = 0;   // 初めて読む: 全部
                }
                m_changed.clear();
                const bool rebuild = !gpu.changes().since( m_vt_cursor, m_changed );
                m_dirty.reset( low, high, vt_dirty_tile );
                if( !rebuild )
                {
                    for( const world_rect& rect : m_changed )
                    {
                        m_dirty.mark( rect, vt_dirty_margin, shader::terrain_vt::stale_now );
                    }
                }
                if( source.simulation.system != nullptr )
                {
                    const water_tiles& tiles = source.simulation.system->tiles();
                    const float size = float( water_tiles::tile ) * gpu.desc().spacing;
                    m_shore_moved.clear();
                    source.simulation.system->shore_moved_since( m_shore_cursor, m_shore_moved );
                    for( const u32 t : m_shore_moved )
                    {
                        const glm::vec2 corner = low + glm::vec2( t % tiles.tiles_x(), t / tiles.tiles_x() ) * size;
                        m_dirty.mark( { .min = corner, .max = corner + size }, vt_dirty_margin, shader::terrain_vt::stale_slow );
                    }
                }
                virtual_texture_settings settings = m_vt_settings;
                settings.slots_x = m_vt_slots != 0 ? std::max( m_vt_slots, 8u ) : vt_slots_for( view.width, view.height );
                p.vt = m_vt.begin( graph, settings, { view.camera.position.x, view.camera.position.z }, low, high, vt_settings_hash( p.frame ),
                                   rebuild );
                // 遠くの森の色を混ぜる覆い(2 つまで)
                u32 packed = 0xFFFFu;
                u32 count = 0;
                for( u32 i = 0; i < max_covers && count < shader::terrain_vt::max_far_covers; ++i )
                {
                    if( p.frame.cover_far[ i ].amount > 0.0f )
                    {
                        packed = ( packed & ~( 0xFFu << ( count * 8u ) ) ) | ( i << ( count * 8u ) );
                        ++count;
                    }
                }
                p.far_covers = packed;
            }

            // 仕事のページを作る(terrain_vt.bake。テクセルごとに地面の値を求めてアトラスへ書く)
            void add_bake( render_graph& graph, const prepared_draws& p, const virtual_texture::resources& vt, rg_buffer jobs )
            {
                struct bake_data
                {
                    pass_data inputs;
                    rg_buffer jobs;
                    std::array<rg_texture, virtual_texture::atlas_count> atlas;
                };
                graph.add_pass<bake_data>(
                    "terrain_vt.bake", queue_type::graphics,
                    [ & ]( rg_builder& builder, bake_data& d ) {
                        read_inputs( builder, p, d.inputs );
                        d.jobs = builder.read( jobs );
                        for( u32 i = 0; i < virtual_texture::atlas_count; ++i )
                        {
                            d.atlas[ i ] = builder.write( vt.atlas[ i ] );
                        }
                    },
                    [ pipeline = m_bake.get(), p, vt ]( const bake_data& d, rg_context& context ) {
                        auto [ bound, frame ] = main_constants( p, d.inputs, context );
                        frame.vt = virtual_texture::frame( vt, context, {}, {}, d.jobs, p.far_covers );
                        rhi::command_context& commands = context.commands();
                        commands.set_pipeline( pipeline );
                        commands.set_constants( bound );
                        commands.set_constant_buffer( frame );
                        std::array<rhi::unordered_access_view, virtual_texture::atlas_count> uavs;
                        for( u32 i = 0; i < virtual_texture::atlas_count; ++i )
                        {
                            uavs[ i ] = context.uav( d.atlas[ i ] );
                        }
                        commands.set_unordered_access( uavs );
                        const u32 groups = rhi::group_count( shader::terrain_vt::slot_texels, shader::terrain_vt::group );
                        commands.dispatch( groups, groups, std::max( vt.settings.budget, 1u ) );   // z が仕事(数より先は何もしない)
                    } );
            }

            u32 debug_flags() const noexcept
            {
                return ( m_show_lod ? shader::terrain_debug_show_lod : 0u ) | ( m_flat ? shader::terrain_debug_flat : 0u ) |
                       ( m_material ? 0u : shader::terrain_debug_no_material ) | ( m_meadow ? 0u : shader::terrain_debug_no_meadow ) |
                       ( m_rock ? 0u : shader::terrain_debug_no_rock ) | ( m_water_edge ? 0u : shader::terrain_debug_no_water ) |
                       ( m_covers ? 0u : shader::terrain_debug_no_covers ) | ( m_rock_look ? 0u : shader::terrain_debug_no_rock_look ) |
                       ( m_rock_big ? 0u : shader::terrain_debug_no_rock_big ) | ( m_rock_small ? 0u : shader::terrain_debug_no_rock_small ) |
                       ( m_rock_surface ? 0u : shader::terrain_debug_no_rock_surface ) | ( m_show_vt ? shader::terrain_debug_show_vt : 0u );
            }

            rhi::unique_pipeline m_depth;           // プリパス(深度だけ)
            rhi::unique_pipeline m_gbuffer;         // プリパスなし(深度も書く)
            rhi::unique_pipeline m_gbuffer_equal;   // プリパスの後(深度が等しいピクセルだけ。深度は書かない。ためたページを読む)
            rhi::unique_pipeline m_bake;            // ためるページを作る(terrain_vt.bake)
            rhi::unique_pipeline m_overlay;         // 地面として扱うメッシュに重ねて描く
            virtual_texture m_vt;
            virtual_texture_settings m_vt_settings;
            u32 m_vt_slots = 0;                     // 0 なら画面の大きさから(vt_slots_for())
            const gpu_terrain* m_vt_terrain = nullptr;   // 書き換えの記録を読んでいる地形
            u64 m_vt_cursor = 0;                    // gpu_terrain::changes() を読んだ所
            std::vector<world_rect> m_changed;
            u64 m_shore_cursor = 0;                 // 水際の動いたタイルを読んだ所(gpu_shallow_water::shore_moved_since())
            std::vector<u32> m_shore_moved;
            vt_dirty_tiles m_dirty;
            // 書き換えた所の表のタイルの一辺と、書き換えた所を広げる幅(地面の見た目は周りも読む: 塗り分けの傾き 3 m、岩のくぼみ 12 m、法線)
            static constexpr float vt_dirty_tile = 32.0f;
            static constexpr float vt_dirty_margin = 16.0f;
            std::vector<lod_node> m_nodes;
            std::optional<prepared_draws> m_prepared;
            bool m_prepassed = false;
            bool m_show_lod = false;
            bool m_depth_prepass = true;
            bool m_flat = false;
            bool m_material = true;
            bool m_meadow = true;
            bool m_rock = true;
            bool m_water_edge = true;
            bool m_covers = true;
            bool m_rock_look = true;
            bool m_rock_big = true;
            bool m_rock_small = true;
            bool m_rock_surface = true;
            bool m_virtual_texture = true;
            bool m_show_vt = false;
        };

        // -----------------------------------------------------------------------------------------
        // ne.terrain_shadows: 平行光源のカスケードに描き足す
        // -----------------------------------------------------------------------------------------
        class terrain_shadows_feature_impl final : public render_feature
        {
        public:
            terrain_shadows_feature_impl( rhi::device& device, graphics_shaders shaders ) : m_device( device ), m_shaders( std::move( shaders ) ) {}

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const terrain_view* source = find_terrain( view );
                const directional_shadow_views* views = blackboard.find( slots::directional_shadow_views );
                const rg_texture map = blackboard.find( slots::directional_shadow );
                if( source == nullptr || views == nullptr || !map )
                {
                    return;
                }
                const rhi::pipeline_handle pipeline = update_pipeline( graph, *views );
                if( !pipeline )
                {
                    return;
                }

                // カスケードごとに選ぶ(LOD はメインのカメラの位置で選ぶ。影と地形の形を合わせる)
                gpu_terrain& gpu = *source->terrain;
                m_nodes.clear();
                std::array<u32, max_shadow_cascades + 1> first{};
                for( u32 i = 0; i < views->set.count; ++i )
                {
                    first[ i ] = static_cast<u32>( m_nodes.size() );
                    math::frustum frustum = math::extract_frustum( views->set.cascades[ i ].view_projection );
                    frustum.planes[ 4 ] = { 0.0f, 0.0f, 0.0f, 1.0f };   // 光源の手前の物も影を落とす(深度クリップなしで押し込む)
                    gpu.tree().select( { .lod_position = view.camera.position, .frustum = frustum, .settings = source->lod }, m_nodes );
                }
                first[ views->set.count ] = static_cast<u32>( m_nodes.size() );
                if( m_nodes.empty() )
                {
                    return;
                }

                const rg_buffer heights = gpu.import( graph );
                const rg_buffer nodes = upload_nodes( graph, m_nodes, "gpu.shadow_nodes" );
                struct pass_data
                {
                    rg_buffer heights;
                    rg_buffer nodes;
                };
                for( u32 i = 0; i < views->set.count; ++i )
                {
                    const u32 count = first[ i + 1 ] - first[ i ];
                    if( count == 0 )
                    {
                        continue;
                    }
                    graph.add_pass<pass_data>(
                        std::format( "gpu.shadow{}", i ), queue_type::graphics,
                        [ & ]( rg_builder& builder, pass_data& d ) {
                            d.heights = builder.read( heights );
                            d.nodes = builder.read( nodes );
                            builder.depth_target( map, { .load = rhi::load_op::load, .array_slice = i } );
                        },
                        [ pipeline, frame = make_frame( *source, view, views->set.cascades[ i ].view_projection, 0u ),
                          constants = draw_constants( gpu, first[ i ] ), count ]( const pass_data& d, rg_context& context ) {
                            rhi::command_context& commands = context.commands();
                            commands.set_pipeline( pipeline );
                            shader::terrain_draw_constants bound = constants;
                            bound.heights = context.bindless( d.heights );
                            bound.nodes = context.bindless( d.nodes );
                            commands.set_constants( bound );
                            commands.set_constant_buffer( frame );
                            commands.draw( shader::terrain_patch_vertices, count );
                        } );
                }
                blackboard.set( slots::directional_shadow, map );
            }

        private:
            // 深度バイアスは ne.directional_shadows と同じにする(変わったら作り直す)
            rhi::pipeline_handle update_pipeline( render_graph& graph, const directional_shadow_views& views )
            {
                if( m_pipeline && m_depth_bias == views.depth_bias && m_slope_scaled_depth_bias == views.slope_scaled_depth_bias )
                {
                    return m_pipeline.get();
                }
                auto created = m_shaders.create_pipeline( m_device, { .depth_format = rhi::format::d32_float,
                                                                      .cull = rhi::cull_mode::none,   // 山の縁から光が漏れないように裏も描く
                                                                      .depth_test = true,
                                                                      .depth_write = true,
                                                                      .depth_clip = false,
                                                                      .depth_bias = views.depth_bias,
                                                                      .slope_scaled_depth_bias = views.slope_scaled_depth_bias,
                                                                      .debug_name = "ne.terrain_shadows" } );
                if( !created )
                {
                    graph.error( created.error().message );
                    return {};
                }
                m_pipeline = std::move( created ).value();
                m_depth_bias = views.depth_bias;
                m_slope_scaled_depth_bias = views.slope_scaled_depth_bias;
                return m_pipeline.get();
            }

            rhi::device& m_device;
            graphics_shaders m_shaders;
            rhi::unique_pipeline m_pipeline;
            i32 m_depth_bias = 0;
            float m_slope_scaled_depth_bias = 0.0f;
            std::vector<lod_node> m_nodes;
        };

        result<std::unique_ptr<render_feature>> create_terrain( const feature_context& context )
        {
            // プリパスと GBuffer は同じ頂点シェーダー(深度が同じ値になり、等しいかで比べられる)
            auto depth = context.create_graphics_pipeline( "ne.terrain_gbuffer.vs", "ne.terrain_depth.ps",
                                                           { .depth_format = rhi::format::d32_float,
                                                             .cull = rhi::cull_mode::back,
                                                             .depth_test = true,
                                                             .depth_write = true,
                                                             .debug_name = "ne.terrain_depth" } );
            if( !depth )
            {
                return depth.error();
            }
            rhi::graphics_pipeline_desc desc{ .depth_format = rhi::format::d32_float,
                                              .cull = rhi::cull_mode::back,
                                              .depth_test = true,
                                              .depth_write = true,
                                              .debug_name = "ne.terrain" };
            std::ranges::copy( gbuffer_formats, desc.render_target_formats.begin() );
            auto gbuffer = context.create_graphics_pipeline( "ne.terrain_gbuffer.vs", "ne.terrain_gbuffer.ps", desc );
            if( !gbuffer )
            {
                return gbuffer.error();
            }
            desc.depth_compare = rhi::compare_op::equal;
            desc.depth_write = false;
            desc.debug_name = "ne.terrain_equal";
            auto gbuffer_equal = context.create_graphics_pipeline( "ne.terrain_gbuffer.vs", "ne.terrain_gbuffer_vt.ps", desc );
            if( !gbuffer_equal )
            {
                return gbuffer_equal.error();
            }
            auto bake = context.create_compute_pipeline( "ne.terrain_vt_bake.cs" );
            if( !bake )
            {
                return bake.error();
            }
            auto overlay = context.create_graphics_pipeline( "ne.terrain_overlay.vs", "ne.terrain_overlay.ps",
                                                             { .render_target_formats = { gbuffer_formats[ 0 ] },
                                                               .cull = rhi::cull_mode::none,
                                                               .blend = rhi::blend_mode::premultiplied_alpha,
                                                               .debug_name = "ne.terrain_overlay" } );
            if( !overlay )
            {
                return overlay.error();
            }
            auto vt = virtual_texture::create( context );
            if( !vt )
            {
                return vt.error();
            }
            return std::make_unique<terrain_gbuffer_feature>( std::move( depth ).value(), std::move( gbuffer ).value(), std::move( gbuffer_equal ).value(),
                                                              std::move( bake ).value(), std::move( overlay ).value(), std::move( vt ).value() );
        }

        result<std::unique_ptr<render_feature>> create_terrain_shadows( const feature_context& context )
        {
            auto shaders = context.load_graphics_shaders( "ne.terrain_shadow.vs" );
            if( !shaders )
            {
                return shaders.error();
            }
            return std::make_unique<terrain_shadows_feature_impl>( context.device, std::move( shaders ).value() );
        }
    }

    const render::feature_type terrain_feature{ "ne.terrain", &create_terrain, { render::render_phase::opaque } };
    const render::feature_type terrain_shadows_feature{ "ne.terrain_shadows", &create_terrain_shadows, { render::render_phase::after_opaque } };
}
