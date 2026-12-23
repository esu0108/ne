// ne.outline(output。ne.tonemap の後、ne.debug_draw の前に置く): 選んだ物の輪郭線
// (outline_mask.hlsl → outline_flood.hlsl → outline_composite.hlsl)。
// view.parameters の selection_outline のエンティティのインスタンスについて、
// - 選んだ物の境界球が画面に写る長方形(線の太さの分だけ広げる)を CPU で求める。以下のテクスチャと処理はこの長方形の中だけ
// - outline.cull_*: 選んだインスタンスだけを、メインのカメラの LOD の選び方でカリングする(描く LOD がメインのパスと同じ)
// - outline.mask → outline.resolve: MSAA(4 見本。対応していなければ 2、無ければ 1)のマスクに描き(物の陰になっている所も見分ける)、
//   resolve して覆う見本の割合にする。その割合で、線と物の境目をなめらかにする(アンチエイリアス。outline_coverage.hlsli)
// - outline.seed → outline.flood ×N: ジャンプフラッドで、各ピクセルから一番近い「選んだ物のピクセル」までのずれを求める
//   (飛ばす幅は 線の太さ + 1 以上の 2 の累乗から半分ずつ 1 まで)
// - outline.composite: 縁までの距離で線を scene_color に重ねる(premultiplied alpha。長方形だけを描く)
// 選んだものが無い(常駐描画シーンに無い・読み込み中・画面の外)フレームはパスを作らない。
// 読むスロット: scene_color、scene_depth
// 書くスロット: scene_color(同じテクスチャに描き足す)

#include "ne/render/builtin_features.h"
#include "render/features/builtin.h"
#include "render/features/common.h"

#include "ne/core/math.h"
#include "ne/render/gpu_scene.h"
#include "ne/render/indirect_renderer.h"
#include "ne/render/outline.h"
#include "ne/render/slots.h"

#include "interop/outline.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

namespace ne::render::features
{
    namespace
    {
        constexpr rhi::format mask_format = rhi::format::r16g16_float;
        constexpr rhi::format seed_format = rhi::format::r16g16_float;
        // マスクの MSAA の見本の数(対応していなければ半分ずつ減らす)。見本のうち選んだ物が覆う割合で、縁の位置を 1 ピクセルより
        // 細かく求め、線と物の境目をなめらかにする(アンチエイリアス)
        constexpr u32 preferred_mask_samples = 4;
        // 長方形の大きさの刻み(ピクセル)。カメラや物が少し動くたびにテクスチャの大きさが変わると、一時テクスチャを
        // 作り直し、レンダーグラフの compile() の結果も使い回せない
        constexpr u32 rect_granularity = 32;

        // [low, high) を、長さを刻みに切り上げて extent に収める(はみ出す分は手前へずらす)。{ 始まり, 長さ }
        std::pair<u32, u32> snap_span( u32 low, u32 high, u32 extent ) noexcept
        {
            const u32 length = std::min( ( high - low + rect_granularity - 1 ) / rect_granularity * rect_granularity, extent );
            return { std::min( low, extent - length ), length };
        }

        // instances の境界球が画面に写る長方形(ピクセル)を margin だけ広げ、大きさを rect_granularity に切り上げて画面に
        // 収めたもの。写らなければ無し。境界球を囲む箱の 8 つの角を画面に投影して囲む(箱がカメラの後ろにかかれば画面全体)
        std::optional<rhi::viewport> screen_rect( const gpu_scene& gpu, std::span<const u32> instances, const glm::mat4& view_projection,
                                                  u32 width, u32 height, float margin )
        {
            const glm::vec2 size( static_cast<float>( width ), static_cast<float>( height ) );
            glm::vec2 low( 1e30f );
            glm::vec2 high( -1e30f );
            for( const u32 index : instances )
            {
                const shader::instance& instance = gpu.instance_data()[ index ];
                const math::box bounds{ instance.bounds_center - glm::vec3( instance.bounds_radius ), instance.bounds_center + glm::vec3( instance.bounds_radius ) };
                for( u32 corner_index = 0; corner_index < 8; ++corner_index )
                {
                    const glm::vec4 clip = view_projection * glm::vec4( bounds.corner( corner_index ), 1.0f );
                    if( clip.w <= 1e-4f )
                    {
                        return rhi::viewport{ .x = 0, .y = 0, .width = width, .height = height };
                    }
                    const glm::vec2 ndc = glm::vec2( clip ) / clip.w;
                    const glm::vec2 pixel( ( ndc.x * 0.5f + 0.5f ) * size.x, ( 0.5f - ndc.y * 0.5f ) * size.y );
                    low = glm::min( low, pixel );
                    high = glm::max( high, pixel );
                }
            }
            low = glm::max( glm::floor( low - margin ), glm::vec2( 0.0f ) );
            high = glm::min( glm::ceil( high + margin ), size );
            if( !( low.x < high.x && low.y < high.y ) )
            {
                return std::nullopt;   // 画面の外
            }
            const auto [ x, rect_width ] = snap_span( static_cast<u32>( low.x ), static_cast<u32>( high.x ), width );
            const auto [ y, rect_height ] = snap_span( static_cast<u32>( low.y ), static_cast<u32>( high.y ), height );
            return rhi::viewport{ .x = x, .y = y, .width = rect_width, .height = rect_height };
        }

        class outline_feature final : public render_feature
        {
        public:
            outline_feature( rhi::unique_pipeline mask, u32 mask_samples, rhi::unique_pipeline seed, rhi::unique_pipeline flood, format_pipelines composite )
                : m_mask( std::move( mask ) ),
                  m_mask_samples( mask_samples ),
                  m_seed( std::move( seed ) ),
                  m_flood( std::move( flood ) ),
                  m_composite( std::move( composite ) )
            {
            }

            void parameters( parameter_list& list ) override
            {
                list.add( "width", m_width, 1.0f, static_cast<float>( shader::max_outline_width ) );   // 線の太さ(物理ピクセル)
                list.add( "color", m_color, 0.0f, 64.0f );                                             // 線の色(線形)
                list.add( "hidden_opacity", m_hidden_opacity, 0.0f, 1.0f );                            // 物の陰の部分の濃さ
                list.add( "fill_opacity", m_fill_opacity, 0.0f, 1.0f );                                // 中を塗る濃さ
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const selection_outline* selection = view.parameters.find<selection_outline>();
                const scene_source source = view.parameters.get<scene_source>();
                const rg_texture color = blackboard.get( slots::scene_color );
                const rg_texture depth = blackboard.get( slots::scene_depth );
                if( selection == nullptr || selection->entities.empty() || !source.scene || !source.indirect || !color || !depth )
                {
                    return;
                }
                std::vector<u32> instances;
                for( const entt::entity entity : selection->entities )
                {
                    if( const std::optional<u32> instance = source.scene->find_instance( entity ) )
                    {
                        instances.push_back( *instance );
                    }
                }
                const rg_texture_desc& color_desc = graph.desc( color );
                const glm::mat4& view_projection = view.camera.unjittered_view_projection;
                const std::optional<rhi::viewport> rect =
                    screen_rect( *source.scene, instances, view_projection, color_desc.width, color_desc.height, std::ceil( m_width ) + 2.0f );
                if( !rect )
                {
                    return;
                }
                // 選んだインスタンスだけを、メインのカメラの LOD の選び方でカリングする
                const indirect_draw_list list = source.indirect->add_cull_passes(
                    graph, *source.scene, math::extract_frustum( view_projection ), "outline", { .lod = lod_selection::from( view ) }, instances );
                if( !list )
                {
                    return;
                }
                const rg_texture mask = add_mask_pass( graph, view, source, list, depth, *rect );
                const rg_texture seeds = add_flood_passes( graph, mask, *rect );
                add_composite_pass( graph, color, mask, seeds, *rect );
            }

        private:
            // 選んだインスタンスを、長方形の大きさの MSAA のマスクに max で描き、resolve する(crop は長方形を描く先いっぱいに広げる)
            rg_texture add_mask_pass( render_graph& graph, const render_view& view, const scene_source& source, const indirect_draw_list& list,
                                      rg_texture depth, const rhi::viewport& rect )
            {
                const glm::vec2 viewport( static_cast<float>( view.width ), static_cast<float>( view.height ) );
                const glm::mat4 crop = math::crop_matrix( glm::vec2( static_cast<float>( rect.x ), static_cast<float>( rect.y ) ),
                                                          glm::vec2( static_cast<float>( rect.width ), static_cast<float>( rect.height ) ), viewport );
                const shader::outline_mask_frame frame = { .view_projection = crop * view.camera.unjittered_view_projection,
                                                           .depth = shader::invalid_index,   // execute で決める
                                                           .origin_x = rect.x,
                                                           .origin_y = rect.y };
                struct mask_data
                {
                    rg_texture mask, depth;
                };
                const mask_data& mask = graph.add_pass<mask_data>(
                    "outline.mask", queue_type::graphics,
                    [ & ]( rg_builder& builder, mask_data& d ) {
                        d.mask = builder.create_texture(
                            "outline.mask", { .width = rect.width, .height = rect.height, .format = mask_format, .sample_count = m_mask_samples } );
                        builder.color_target( d.mask, rhi::load_op::clear );
                        d.depth = builder.read( depth );
                        source.indirect->read( builder, list );
                    },
                    [ pipeline = m_mask.get(), list, indirect = source.indirect, frame ]( const mask_data& d, rg_context& context ) {
                        shader::outline_mask_frame f = frame;
                        f.depth = context.bindless( d.depth );
                        context.commands().set_pipeline( pipeline );
                        context.commands().set_constant_buffer( f );
                        indirect->draw( context, list );
                    } );
                if( m_mask_samples == 1 )
                {
                    return mask.mask;   // MSAA に対応していない(覆う割合は 0 か 1)
                }
                return graph.add_resolve_pass( "outline.resolve", mask.mask );   // 覆う見本の割合
            }

            // ジャンプフラッド: 種を置き、飛ばす幅を半分ずつにして伝える。最後のずれのテクスチャを返す
            rg_texture add_flood_passes( render_graph& graph, rg_texture mask, const rhi::viewport& rect )
            {
                const rg_texture_desc seed_desc = { .width = rect.width, .height = rect.height, .format = seed_format };
                const shader::outline_flood_constants constants = {
                    .mask = shader::invalid_index, .seeds = shader::invalid_index, .width = rect.width, .height = rect.height, .step = 0 };

                struct seed_data
                {
                    rg_texture mask, out;
                };
                const seed_data& seed = graph.add_pass<seed_data>(
                    "outline.seed", queue_type::graphics,
                    [ & ]( rg_builder& builder, seed_data& d ) {
                        d.mask = builder.read( mask );
                        d.out = builder.write( builder.create_texture( "outline.seeds", seed_desc ) );
                    },
                    [ pipeline = m_seed.get(), constants ]( const seed_data& d, rg_context& context ) {
                        shader::outline_flood_constants c = constants;
                        c.mask = context.bindless( d.mask );
                        dispatch_pixels( bind_compute( context, pipeline, c, { context.uav( d.out ) } ), c.width, c.height,
                                         shader::outline_group_size );
                    } );

                rg_texture seeds = seed.out;
                // 線の太さと、なめらかにする 1 ピクセルの分まで届く幅から始める
                const u32 reach = static_cast<u32>( std::ceil( m_width ) ) + 1;
                for( u32 step = std::bit_ceil( reach ); step > 0; step /= 2 )
                {
                    struct flood_data
                    {
                        rg_texture seeds, out;
                    };
                    const flood_data& flood = graph.add_pass<flood_data>(
                        "outline.flood", queue_type::graphics,
                        [ & ]( rg_builder& builder, flood_data& d ) {
                            d.seeds = builder.read( seeds );
                            d.out = builder.write( builder.create_texture( "outline.seeds", seed_desc ) );
                        },
                        [ pipeline = m_flood.get(), constants, step ]( const flood_data& d, rg_context& context ) {
                            shader::outline_flood_constants c = constants;
                            c.seeds = context.bindless( d.seeds );
                            c.step = step;
                            dispatch_pixels( bind_compute( context, pipeline, c, { context.uav( d.out ) } ), c.width, c.height,
                                             shader::outline_group_size );
                        } );
                    seeds = flood.out;
                }
                return seeds;
            }

            // scene_color の長方形の中に、線を重ねる
            void add_composite_pass( render_graph& graph, rg_texture color, rg_texture mask, rg_texture seeds, const rhi::viewport& rect )
            {
                const rhi::pipeline_handle pipeline = m_composite.get( graph, graph.desc( color ).format );
                if( !pipeline )
                {
                    return;   // エラーは graph にある
                }
                const shader::outline_composite_constants constants = { .mask = shader::invalid_index,   // execute で決める
                                                                        .seeds = shader::invalid_index,
                                                                        .origin_x = rect.x,
                                                                        .origin_y = rect.y,
                                                                        .line_width = m_width,
                                                                        .hidden_opacity = m_hidden_opacity,
                                                                        .fill_opacity = m_fill_opacity,
                                                                        .padding0 = 0,
                                                                        .line_color = m_color,
                                                                        .padding1 = 0 };
                struct composite_data
                {
                    rg_texture mask, seeds;
                };
                graph.add_pass<composite_data>(
                    "outline.composite", queue_type::graphics,
                    [ & ]( rg_builder& builder, composite_data& d ) {
                        d.mask = builder.read( mask );
                        d.seeds = builder.read( seeds );
                        builder.color_target( color, rhi::load_op::load );
                    },
                    [ pipeline, constants, rect ]( const composite_data& d, rg_context& context ) {
                        shader::outline_composite_constants c = constants;
                        c.mask = context.bindless( d.mask );
                        c.seeds = context.bindless( d.seeds );
                        rhi::command_context& commands = context.commands();
                        commands.set_viewport( rect );
                        commands.set_pipeline( pipeline );
                        commands.set_constants( c );
                        commands.draw( 3 );
                    } );
            }

            rhi::unique_pipeline m_mask;
            u32 m_mask_samples = 1;         // マスクの見本の数(MSAA)
            rhi::unique_pipeline m_seed;
            rhi::unique_pipeline m_flood;
            format_pipelines m_composite;   // 描く先は scene_color(形式はパイプラインの構成で変わる)
            float m_width = 3.0f;
            glm::vec3 m_color = glm::vec3( 1.0f, 0.45f, 0.05f );
            float m_hidden_opacity = 0.35f;
            float m_fill_opacity = 0.0f;
        };
    }

    static feature_result create_outline( const feature_context& context )
    {
        // マスクの見本の数: 4、対応していなければ 2、それも無ければ 1
        u32 samples = preferred_mask_samples;
        while( samples > 1 && !context.device.supports_sample_count( mask_format, samples ) )
        {
            samples /= 2;
        }
        auto mask = context.create_graphics_pipeline( "ne.outline_mask.vs", "ne.outline_mask.ps",
                                                      { .render_target_formats = { mask_format },
                                                        .blend = rhi::blend_mode::max,
                                                        .sample_count = samples,
                                                        .debug_name = "ne.outline.mask" } );
        if( !mask )
        {
            return mask.error();
        }
        auto flood = create_compute_pipelines( context, "ne.outline_seed.cs", "ne.outline_flood.cs" );
        if( !flood )
        {
            return flood.error();
        }
        auto composite = context.load_graphics_shaders( "ne.outline_composite.vs", "ne.outline_composite.ps" );
        if( !composite )
        {
            return composite.error();
        }
        auto& [ seed, spread ] = *flood;
        return std::make_unique<outline_feature>(
            std::move( mask ).value(), samples, std::move( seed ), std::move( spread ),
            format_pipelines( context.device, std::move( composite ).value(),
                              { .cull = rhi::cull_mode::none, .blend = rhi::blend_mode::premultiplied_alpha, .debug_name = "ne.outline.composite" } ) );
    }
}

namespace ne::render
{
    const feature_type builtin::outline{ "ne.outline", &features::create_outline, { render_phase::output } };
}
