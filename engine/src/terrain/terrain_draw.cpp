// 地形の描画の機能が共有するもの(terrain_draw.h)

#include "terrain_draw.h"

#include "ne/terrain/material.h"

#include "overlay_constants.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace ne::terrain::detail
{
    using namespace ne::render;

    namespace
    {
        static_assert( shader::terrain_patch_quads == patch_quads );
        static_assert( shader::terrain_max_levels == max_lod_levels );
        static_assert( shader::terrain_max_material_layers == max_material_layers );

        u32 bindless_of( const render::texture_asset& texture )
        {
            const render::gpu_texture* t = texture.get();
            return t != nullptr && t->bindless != rhi::invalid_bindless_index ? t->bindless : shader::invalid_index;
        }

        // マテリアルのレイヤー(読み込み中のテクスチャは invalid_index。シェーダーは tint の色で塗る)。
        // 水辺のレイヤーの shore_height は、揺らした後(× (1 + shore_noise))も描く水面の max_depth より小さくする(水から遠い所に出ない)
        void fill_material( shader::terrain_frame& frame, const terrain_material* material, const shore_settings& shore )
        {
            frame.layer_count = 0;
            frame.variation_scale = 180.0f;
            frame.variation = 0.0f;
            frame.sharpness = 4.0f;
            if( material == nullptr )
            {
                return;
            }
            frame.layer_count = static_cast<u32>( std::min<std::size_t>( material->layers.size(), shader::terrain_max_material_layers ) );
            frame.variation_scale = std::max( material->variation_scale, 1.0f );
            frame.variation = material->variation;
            frame.slope_noise = std::max( material->slope_noise, 0.0f );
            frame.height_noise = std::max( material->height_noise, 0.0f );
            frame.height_noise_scale = std::max( material->height_noise_scale, 1.0f );
            frame.height_aspect = material->height_aspect;
            frame.sharpness = std::max( material->sharpness, 1.0f );
            const auto cover_layer_of = [ & ]( const cover_layer& c ) {
                return c.layer >= 0 && static_cast<u32>( c.layer ) < frame.layer_count ? static_cast<u32>( c.layer ) + 1u : 0u;
            };
            frame.cover_layer = cover_layer_of( material->covers[ 0 ] );
            frame.cover1_layer = cover_layer_of( material->covers[ 1 ] );
            frame.cover_occlusion = std::clamp( material->covers[ 0 ].occlusion, 0.0f, 1.0f );
            frame.cover1_occlusion = std::clamp( material->covers[ 1 ].occlusion, 0.0f, 1.0f );
            for( u32 i = shader::terrain_draw_covers; i < max_covers; ++i )
            {
                shader::terrain_frame_cover& c = frame.covers[ i - shader::terrain_draw_covers ];
                c.layer = cover_layer_of( material->covers[ i ] );
                c.occlusion = std::clamp( material->covers[ i ].occlusion, 0.0f, 1.0f );
            }
            frame.wet_tint = std::max( material->wet.darkening, 0.0f ) * glm::max( material->wet.tint, glm::vec3( 0.0f ) );
            frame.wet_height = std::max( material->wet.height, 0.0f );
            frame.wet_roughness = std::clamp( material->wet.roughness, 0.0f, 1.0f );
            frame.shore_noise = std::clamp( material->shore_noise, 0.0f, 0.9f );
            frame.cover_rules = 0;
            for( u32 i = 0; i < max_covers; ++i )
            {
                frame.cover_rules |= material->covers[ i ].rules ? 1u << i : 0u;
            }
            const rock_look& r = material->rock;
            frame.rock = { .ridge_tint = r.ridge_tint,
                           .amount = std::clamp( r.amount, 0.0f, 1.0f ),
                           .gully_tint = r.gully_tint,
                           .curvature_radius = std::max( r.curvature_radius, 0.5f ),
                           .band_tint = r.band_tint,
                           .curvature_depth = std::max( r.curvature_depth, 0.01f ),
                           .band_height = std::max( r.band_height, 0.5f ),
                           .band_amount = std::clamp( r.band_amount, 0.0f, 1.0f ),
                           .slope_start = r.slope_start,
                           .slope_end = std::max( r.slope_end, r.slope_start + 1e-3f ),
                           .detail_amount = std::clamp( r.detail_amount, 0.0f, 1.0f ),
                           .joint_spacing = std::max( r.joint_spacing, 0.1f ),
                           .slab_tilt = std::max( r.slab_tilt, 0.0f ),
                           .step_height = std::max( r.step_height, 0.0f ) };
            static_assert( max_covers == shader::terrain_max_covers );
            for( u32 i = 0; i < max_covers; ++i )
            {
                const cover_layer& c = material->covers[ i ];
                frame.cover_far[ i ] = { .color = c.far_color,
                                         .amount = std::clamp( c.far_amount, 0.0f, 1.0f ),
                                         .start = std::max( c.far_start, 0.0f ),
                                         .end = std::max( c.far_end, c.far_start + 1.0f ),
                                         .padding = {} };
            }
            for( u32 i = 0; i < frame.layer_count; ++i )
            {
                const material_layer& l = material->layers[ i ];
                frame.layers[ i ] = { .albedo = bindless_of( l.albedo ),
                                      .normal = bindless_of( l.normal ),
                                      .orm = bindless_of( l.orm ),
                                      .flags = ( l.triplanar ? shader::terrain_layer_triplanar : 0u ) | ( l.regular ? shader::terrain_layer_regular : 0u ),
                                      .tint = l.tint,
                                      .inverse_tile = 1.0f / std::max( l.tile_size, 0.01f ),
                                      .height_min = l.height_min,
                                      .height_max = l.height_max,
                                      .height_blend = std::max( l.height_blend, 0.01f ),
                                      .roughness = l.roughness,
                                      .slope_min = l.slope_min,
                                      .slope_max = l.slope_max,
                                      .slope_blend = std::max( l.slope_blend, 1e-3f ),
                                      .shore_height = l.shore_height >= 0.0f ? std::min( l.shore_height, shore.max_depth * 0.95f / ( 1.0f + frame.shore_noise ) ) : -1.0f,
                                      .strength = l.strength,
                                      .normal_strength = l.normal_strength,
                                      .specular = std::clamp( l.specular, 0.0f, 1.0f ),
                                      .patches = std::clamp( l.patches, 0.0f, 1.0f ) };
            }
        }

        // 草の見た目(ne.terrain_grass が生やし、ne.terrain が草の生える所の地面を草の色にする)
        void fill_grass( shader::terrain_grass_look& out, const grass_look& g, double time )
        {
            out = {};
            out.enabled = g.enabled && g.rings > 0 && g.spacing > 0.0f ? 1u : 0u;
            out.base_color = g.base_color;
            out.height = g.height;
            out.tip_color = g.tip_color;
            out.time = static_cast<float>( time );
            out.patch_color = g.patch_color;
            out.patch_size = std::max( g.patch_size, 0.1f );
            out.dry_color = g.dry_color;
            out.dry = std::clamp( g.dry, 0.0f, 1.0f );
            out.wind_direction = glm::length( g.wind_direction ) > 1e-4f ? glm::normalize( g.wind_direction ) : glm::vec2( 1.0f, 0.0f );
            out.wind = std::clamp( g.wind, 0.0f, 1.0f );
            out.patch_amount = std::clamp( g.patch_amount, 0.0f, 1.0f );
            out.max_slope = g.max_slope;
            out.min_above_water = g.min_above_water;
            out.snow_height = g.snow_height;
            out.snow_blend = std::max( g.snow_blend, 0.01f );
            out.ground_texture = bindless_of( g.ground_texture );
            out.ground_texture_size = std::max( g.ground_texture_size, 0.1f );
            out.ground_texture_amount = std::clamp( g.ground_texture_amount, 0.0f, 1.0f );
            out.vigor_cover = g.vigor_cover >= 0 && static_cast<u32>( g.vigor_cover ) < max_covers ? static_cast<u32>( g.vigor_cover ) : shader::invalid_index;
            out.vigor_height = glm::max( g.vigor_height, glm::vec2( 0.05f ) );
            out.vigor_dry_tint = glm::max( g.vigor_dry_tint, glm::vec3( 0.0f ) );
            out.vigor_wet_tint = glm::max( g.vigor_wet_tint, glm::vec3( 0.0f ) );
            out.vigor_dry_leaves = std::clamp( g.vigor_dry_leaves, 0.0f, 1.0f );
            out.density = std::clamp( g.density, 0.0f, 1.0f );
            out.cover_density = std::clamp( g.cover_density, 0.0f, 1.0f );
            out.cover_patch_size = std::max( g.cover_patch_size, 0.1f );
            out.cover1_bare = std::clamp( g.bare[ 1 ], 0.0f, 1.0f );
            out.clump_radius = std::max( g.clump_radius, 0.0f );
            out.curl = std::clamp( g.curl, 0.0f, 3.0f );
            out.lodging = std::clamp( g.lodging, 0.0f, 1.0f );
            out.gust = std::clamp( g.gust, 0.0f, 1.0f );
            out.gust_size = std::max( g.gust_size, 0.1f );
            out.gust_speed = g.gust_speed;
            out.ground = std::clamp( g.ground, 0.0f, 1.0f );
            out.near_radius = std::max( g.radius, 0.0f );
            out.canopy_depth = std::max( g.canopy_depth, 0.0f );
            out.variation = std::clamp( g.variation, 0.0f, 1.0f );
        }
    }

    shader::terrain_frame make_frame( const terrain_view& source, const render_view& view, const glm::mat4& view_projection, u32 debug )
    {
        shader::terrain_frame frame{};
        for( u32 i = shader::terrain_draw_covers; i < max_covers; ++i )
        {
            // バッファの番号はパスの中で入れる(bind_frame_covers)
            frame.covers[ i - shader::terrain_draw_covers ] = { .buffer = shader::invalid_index,
                                                                .layer = 0,
                                                                .occlusion = 0.0f,
                                                                .grass_bare = std::clamp( source.grass.bare[ i ], 0.0f, 1.0f ) };
        }
        frame.view_projection = view_projection;
        frame.lod_position = view.camera.position;
        frame.sea_level = source.look.sea_level;
        for( u32 level = 0; level < shader::terrain_max_levels; ++level )
        {
            const lod_range range = lod_range_of( source.lod, level );
            frame.morph[ level ] = { range.morph_start, 1.0f / std::max( range.morph_end - range.morph_start, 1e-3f ), 0.0f, 0.0f };
        }
        frame.sand_color = source.look.sand_color;
        frame.snow_height = source.look.snow_height;
        frame.grass_color = source.look.grass_color;
        frame.rock_slope = source.look.rock_slope;
        frame.rock_color = source.look.rock_color;
        frame.debug = debug;
        frame.snow_color = source.look.snow_color;
        fill_material( frame, source.material.get(), source.terrain != nullptr ? source.terrain->desc().shore : shore_settings{} );
        detail::fill_overlay( frame.overlay, source.overlay );
        fill_grass( frame.grass, source.grass, view.time );
        const shore_settings shore = source.terrain != nullptr ? source.terrain->desc().shore : shore_settings{};
        frame.hole = { 1.0f, 1.0f, -1.0f, -1.0f };   // 穴なし(遠景の層の描画で入れる: set_layer)
        frame.lod_scale = 1.0f;
        frame.skirt_slope = 0.0f;
        frame.inner_heights = shader::invalid_index;   // 遠景の層の描画で入れる(set_inner)
        frame.vt.table = shader::invalid_index;        // 見た目をためたページは ne.terrain の GBuffer だけ(terrain_feature.cpp)
        frame.water = { .tiles = shader::invalid_index,   // 水の計算があればパスの中で入れる(bind_water)
                        .depth = shader::invalid_index,
                        .fixed = shader::invalid_index,
                        .tiles_x = 0,
                        .fixed_level = 0.0f,
                        .shore_range = std::max( source.water.shore_range, 0.0f ),
                        .shore_min_depth = std::max( source.water.shore_gap, 0.0f ),
                        .shore_max_depth = shore.max_depth,
                        .east = shader::invalid_index,
                        .south = shader::invalid_index,
                        .shore = shader::invalid_index,
                        .padding = 0 };
        return frame;
    }

    // 水の計算のバッファ(地形の水面・岸の色・草が水深から水面を作る)。計算が無ければ空
    water_flow_buffers import_water( render_graph& graph, const terrain_view& source )
    {
        return source.simulation.system != nullptr ? source.simulation.system->import_flow( graph ) : water_flow_buffers{};
    }

    void read_water( rg_builder& builder, const water_flow_buffers& water )
    {
        if( !water )
        {
            return;
        }
        for( const rg_buffer b : { water.tiles, water.depth, water.east, water.south, water.shore } )
        {
            builder.read( b );
        }
        if( water.fixed )
        {
            builder.read( water.fixed );
        }
    }

    void bind_water( shader::terrain_frame& frame, const water_flow_buffers& water, rg_context& context )
    {
        if( !water )
        {
            return;
        }
        frame.water.tiles = context.bindless( water.tiles );
        frame.water.depth = context.bindless( water.depth );
        frame.water.fixed = water.fixed ? context.bindless( water.fixed ) : shader::invalid_index;
        frame.water.tiles_x = water.tiles_x;
        frame.water.fixed_level = water.fixed_level;
        frame.water.east = context.bindless( water.east );
        frame.water.south = context.bindless( water.south );
        frame.water.shore = context.bindless( water.shore );
    }

    frame_covers import_frame_covers( render_graph& graph, gpu_terrain& gpu )
    {
        frame_covers covers;
        for( u32 i = 0; i < covers.size(); ++i )
        {
            covers[ i ] = gpu.import_cover( graph, shader::terrain_draw_covers + i );
        }
        return covers;
    }

    frame_covers read_frame_covers( rg_builder& builder, const frame_covers& covers )
    {
        frame_covers read;
        for( u32 i = 0; i < covers.size(); ++i )
        {
            read[ i ] = covers[ i ] ? builder.read( covers[ i ] ) : rg_buffer{};
        }
        return read;
    }

    void bind_frame_covers( shader::terrain_frame& frame, const frame_covers& covers, rg_context& context )
    {
        for( u32 i = 0; i < covers.size(); ++i )
        {
            frame.covers[ i ].buffer = covers[ i ] ? context.bindless( covers[ i ] ) : shader::invalid_index;
        }
    }

    // バインドレスの番号はパスの中で入れる
    shader::terrain_draw_constants draw_constants( const gpu_terrain& gpu, u32 first_node )
    {
        const cell_paint_desc& cells = gpu.cell_grid();
        return { .heights = shader::invalid_index,
                 .nodes = shader::invalid_index,
                 .first_node = first_node,
                 .samples_x = gpu.samples_x(),
                 .samples_z = gpu.samples_z(),
                 .spacing = gpu.desc().spacing,
                 .origin = gpu.desc().origin,
                 .cells = shader::invalid_index,
                 .cells_x = cells.cells_x,
                 .cells_z = cells.cells_z,
                 .cell_size = std::max( cells.cell_size, 1e-3f ),
                 .cell_origin = cells.origin,
                 .cover = shader::invalid_index,
                 .cover1 = shader::invalid_index };
    }

    // ノードの並びをこのフレームの一時バッファへ送る
    rg_buffer upload_nodes( render_graph& graph, std::span<const lod_node> nodes, std::string_view name )
    {
        std::vector<shader::terrain_node> gpu;
        gpu.reserve( nodes.size() );
        for( const lod_node& node : nodes )
        {
            gpu.push_back( { node.origin, node.size, node.level } );
        }
        struct upload_data
        {
            rg_buffer nodes;
        };
        const u64 size = gpu.size() * sizeof( shader::terrain_node );
        return graph
            .add_pass<upload_data>(
                std::format( "{}.upload", name ), queue_type::graphics,
                [ & ]( rg_builder& builder, upload_data& d ) { d.nodes = builder.write( builder.create_buffer( name, { size } ), rg_access::copy_dest ); },
                [ gpu = std::move( gpu ) ]( const upload_data& d, rg_context& context ) {
                    context.commands().update_buffer( context.buffer( d.nodes ), 0, std::as_bytes( std::span( gpu ) ) );
                } )
            .nodes;
    }

    // 本体の地形と、使える遠景の層(内側から続いている分。途中に空の層があれば、その先は内側の層が分からないので使わない)
    terrain_layers layers_of( const terrain_view& source )
    {
        terrain_layers table;
        table.layers[ table.count++ ] = { .terrain = source.terrain };
        for( u32 i = 0; i < std::min( source.far_count, max_far_layers ); ++i )
        {
            const terrain_far_layer& far = source.far[ i ];
            if( far.terrain == nullptr || far.terrain->empty() )
            {
                break;
            }
            table.layers[ table.count++ ] = { .terrain = far.terrain, .hole_min = far.hole_min, .hole_max = far.hole_max, .lod_scale = std::max( far.lod_scale, 1e-3f ) };
        }
        return table;
    }

    // 高さは全部の層、覆いは covers なら遠景の層だけ
    terrain_layer_buffers import_layers( render_graph& graph, const terrain_layers& layers, layer_extra extra )
    {
        terrain_layer_buffers buffers;
        for( u32 id = 0; id < layers.count; ++id )
        {
            gpu_terrain& gpu = *layers.layers[ id ].terrain;
            buffers.heights[ id ] = gpu.import( graph );
            if( id > 0 && extra == layer_extra::covers )
            {
                buffers.covers[ id ] = gpu.import_cover( graph, 0 );
                buffers.more_covers[ id ] = import_frame_covers( graph, gpu );
            }
            if( id > 0 && extra == layer_extra::flows )
            {
                buffers.flows[ id ] = gpu.import_flow( graph );
            }
        }
        return buffers;
    }

    terrain_layer_buffers read_layers( rg_builder& builder, const terrain_layer_buffers& buffers, u32 count )
    {
        terrain_layer_buffers read;
        for( u32 id = 0; id < count; ++id )
        {
            read.heights[ id ] = builder.read( buffers.heights[ id ] );
            if( buffers.covers[ id ] )
            {
                read.covers[ id ] = builder.read( buffers.covers[ id ] );
            }
            read.more_covers[ id ] = read_frame_covers( builder, buffers.more_covers[ id ] );
            if( buffers.flows[ id ] )
            {
                read.flows[ id ] = builder.read( buffers.flows[ id ] );
            }
        }
        return read;
    }

    // 層ごとにノードを選んで nodes に足す(ノードの無い層は描かない)。water なら水のあるノード(extra_water は本体の地形だけ)
    terrain_layer_draws select_layers( const terrain_layers& layers, const lod_settings& lod, const render_view& view, bool water,
                                       const water_node_mask* extra_water, std::vector<lod_node>& nodes )
    {
        terrain_layer_draws draws;
        const math::frustum frustum = math::extract_frustum( view.camera.view_projection );
        for( u32 id = 0; id < layers.count; ++id )
        {
            const terrain_layer& layer = layers.layers[ id ];
            lod_settings settings = lod;
            settings.detail_distance *= layer.lod_scale;
            const std::size_t first = nodes.size();
            layer.terrain->tree().select( { .lod_position = view.camera.position,
                                            .frustum = frustum,
                                            .settings = settings,
                                            .water = water,
                                            .extra_water = id == 0 ? extra_water : nullptr,
                                            .hole_min = layer.hole_min,
                                            .hole_max = layer.hole_max },
                                          nodes );
            if( nodes.size() > first )
            {
                draws.draws[ draws.count++ ] = { .id = id, .first_node = static_cast<u32>( first ), .node_count = static_cast<u32>( nodes.size() - first ) };
            }
        }
        return draws;
    }

    // 層 id の穴・LOD の倍率と、内側の層の高さを frame に入れる(本体の地形は穴なし)。パスの中で(バインドレスの番号)
    void set_layer( shader::terrain_frame& frame, const terrain_layers& layers, u32 id, const terrain_layer_buffers& buffers, float skirt_slope,
                    rg_context& context )
    {
        const terrain_layer& layer = layers.layers[ id ];
        frame.lod_scale = layer.lod_scale;
        if( id == 0 )
        {
            return;
        }
        frame.hole = { layer.hole_min, layer.hole_max };
        frame.skirt_slope = skirt_slope;
        const gpu_terrain& inner = *layers.layers[ id - 1 ].terrain;
        frame.inner_heights = context.bindless( buffers.heights[ id - 1 ] );
        frame.inner_samples_x = inner.samples_x();
        frame.inner_samples_z = inner.samples_z();
        frame.inner_spacing = inner.desc().spacing;
        frame.inner_origin = inner.desc().origin;
    }

    const terrain_view* find_terrain( const render_view& view )
    {
        const terrain_view* source = view.parameters.find<terrain_view>();
        if( source == nullptr || source->terrain == nullptr || source->terrain->empty() )
        {
            return nullptr;
        }
        return source;
    }
}
