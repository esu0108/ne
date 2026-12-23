#include "ui/ui_backdrop.h"

#include "ne/render/render_feature.h"
#include "ne/ui/draw_list.h"

#include "interop/ui_backdrop.h"
#include "ne/interop/ui_shapes.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <string_view>
#include <utility>

namespace ne::ui
{
    using namespace ne::render;

    namespace
    {
        constexpr rhi::format blur_format = rhi::format::r16g16b16a16_float;   // 大きくぼかしても縞が出ない精度
        constexpr u32 max_reduction = 64;
        constexpr u32 texture_alignment = 32;   // 要素の大きさが少し変わるたびに、テクスチャを作り直さない
        constexpr float smallest_sigma = 0.3f;  // これより小さいぼかしは見えない

        // 画面のピクセルの σ から、縮める量と、縮めた後の σ を決める
        void set_blur( backdrop_region& region, float sigma )
        {
            if( sigma < smallest_sigma )
            {
                return;
            }
            // 縮めた後の σ が 1.5〜3 ピクセルになるようにする(小さすぎると拡大した跡が見え、大きいと読む点が増える)
            while( region.reduction < max_reduction && sigma >= 3.0f * static_cast<float>( region.reduction ) )
            {
                region.reduction *= 2;
            }
            const float s = std::min( sigma / static_cast<float>( region.reduction ), 3.0f );
            // 縮める平均(分散 1/12)と、描くときの線形の拡大(分散 1/6)の分を引く
            region.sigma = region.reduction > 1 ? std::sqrt( s * s - 0.25f ) : s;
        }

        glm::uvec2 texture_size( glm::uvec2 texels ) noexcept
        {
            return ( texels + texture_alignment - 1u ) / texture_alignment * texture_alignment;
        }

        // 範囲 1 つ分のディスパッチ。Constants は縮小かぼかしのルート定数(source と overlay は、記録するときに番号を入れる)
        template <class Constants>
        struct job
        {
            rg_texture source;
            rg_texture overlay;
            rg_texture out;
            Constants constants;
        };

        // 範囲の数だけ発行するパスを 1 つ足す(範囲が増えても、パスとバリアの数は増えない)。out はここで作る
        template <class Constants>
        void add_pass( render_graph& graph, std::string_view name, rhi::pipeline_handle pipeline, std::vector<job<Constants>>& jobs )
        {
            struct pass_data
            {
                std::vector<job<Constants>> jobs;
            };
            graph.add_pass<pass_data>(
                name, queue_type::graphics,
                [ & ]( rg_builder& builder, pass_data& d ) {
                    for( job<Constants>& j : jobs )
                    {
                        for( const rg_texture read : { j.source, j.overlay } )
                        {
                            if( read )
                            {
                                builder.read( read );
                            }
                        }
                        const glm::uvec2 size = texture_size( j.constants.texels );
                        j.out = builder.write( builder.create_texture( name, { .width = size.x, .height = size.y, .format = blur_format } ) );
                    }
                    d.jobs = jobs;
                },
                [ pipeline ]( const pass_data& d, rg_context& context ) {
                    rhi::command_context& commands = context.commands();
                    commands.set_pipeline( pipeline );
                    for( const job<Constants>& j : d.jobs )
                    {
                        Constants constants = j.constants;
                        constants.source = j.source ? context.bindless( j.source ) : shader::invalid_index;
                        if constexpr( requires { constants.overlay; } )
                        {
                            constants.overlay = j.overlay ? context.bindless( j.overlay ) : shader::invalid_index;
                        }
                        commands.set_constants( constants );
                        const rhi::unordered_access_view out = context.uav( j.out );
                        commands.set_unordered_access( std::span( &out, 1 ) );
                        commands.dispatch( rhi::group_count( constants.texels.x, shader::ui_backdrop_group_size ),
                                           rhi::group_count( constants.texels.y, shader::ui_backdrop_group_size ) );
                    }
                } );
        }

        // 図形 [first, last) のどれかが area に重なる
        bool any_overlaps( const draw_list& list, u32 first, u32 last, const rect& area )
        {
            const std::span<const shader::ui_primitive> between = list.primitives().subspan( first, last - first );
            return std::ranges::any_of( between, [ & ]( const shader::ui_primitive& p ) { return list.bounds_of( p ).overlaps( area ); } );
        }
    }

    backdrop_plan plan_backdrops( const draw_list& list, glm::uvec2 viewport )
    {
        backdrop_plan plan;
        const std::span<const shader::ui_primitive> primitives = list.primitives();
        for( u32 i = 0; i < primitives.size(); ++i )
        {
            const shader::ui_primitive& p = primitives[ i ];
            if( p.kind != shader::ui_kind_backdrop )
            {
                continue;
            }
            const rect area = list.bounds_of( p ).intersection( { glm::vec2( 0.0f ), glm::vec2( viewport ) } );
            if( area.empty() )
            {
                continue;   // 画面と切り抜きの外
            }
            backdrop_region region{ .primitive = i, .origin = glm::uvec2( glm::floor( area.min ) ) };
            region.size = glm::uvec2( glm::ceil( area.max ) ) - region.origin;
            set_blur( region, shader::ui_backdrop_of( p ).sigma );
            if( plan.groups.empty() || any_overlaps( list, plan.groups.back().primitive, i, area ) )
            {
                plan.groups.push_back( { .primitive = i, .first_region = static_cast<u32>( plan.regions.size() ), .region_count = 0 } );
            }
            ++plan.groups.back().region_count;
            plan.regions.push_back( region );
        }
        return plan;
    }

    result<backdrop_blur> backdrop_blur::create( const feature_context& context )
    {
        auto down = context.create_compute_pipeline( "ne.ui_backdrop_down.cs" );
        if( !down )
        {
            return down.error();
        }
        auto blur = context.create_compute_pipeline( "ne.ui_backdrop_blur.cs" );
        if( !blur )
        {
            return blur.error();
        }
        return backdrop_blur( std::move( down ).value(), std::move( blur ).value() );
    }

    std::vector<rg_texture> backdrop_blur::add_passes( render_graph& graph, const backdrop_source& source, std::span<const backdrop_region> regions ) const
    {
        std::vector<rg_texture> results( regions.size() );
        std::vector<u32> done( regions.size(), 0 );   // 何分の 1 まで縮めたか(0 はまだ読んでいない)

        // 縮小: 1 回で 1/4 まで。1/4 の繰り返しで届かない分(1/2)は最初に縮める
        for( u32 step = 0;; ++step )
        {
            std::vector<job<shader::ui_backdrop_down_constants>> jobs;
            std::vector<std::size_t> targets;
            for( std::size_t i = 0; i < regions.size(); ++i )
            {
                const backdrop_region& r = regions[ i ];
                if( done[ i ] == r.reduction )
                {
                    continue;
                }
                const bool first = done[ i ] == 0;
                const u32 before = first ? 1u : done[ i ];
                const bool even = ( std::countr_zero( r.reduction ) & 1 ) == 0;
                const u32 factor = r.reduction == 1 ? 1u : first && !even ? 2u : 4u;
                done[ i ] = before * factor;
                const glm::uvec2 size = ( r.size + before - 1u ) / before;   // 読む範囲(縮めた後のピクセル)
                jobs.push_back( { .source = first ? source.color : results[ i ],
                                  .overlay = first ? source.overlay : rg_texture{},
                                  .out = {},
                                  .constants = { .source = shader::invalid_index,
                                                 .overlay = shader::invalid_index,
                                                 .encoding = first ? source.encoding : shader::ui_backdrop_encoded,
                                                 .factor = factor,
                                                 .origin = first ? glm::vec2( r.origin ) : glm::vec2( 0.0f ),
                                                 .size = glm::vec2( size ),
                                                 .texels = ( size + factor - 1u ) / factor,
                                                 .texel_size = 1.0f / glm::vec2( first ? source.size : texture_size( size ) ),
                                                 .scale = source.scale,
                                                 .maximum = source.maximum } } );
                targets.push_back( i );
            }
            if( jobs.empty() )
            {
                break;
            }
            add_pass( graph, graph.numbered_name( "ui.backdrop.down", step ), m_down.get(), jobs );
            for( std::size_t k = 0; k < jobs.size(); ++k )
            {
                results[ targets[ k ] ] = jobs[ k ].out;
            }
        }

        // ぼかし: 横、縦の順
        for( const u32 vertical : { 0u, 1u } )
        {
            std::vector<job<shader::ui_backdrop_blur_constants>> jobs;
            std::vector<std::size_t> targets;
            for( std::size_t i = 0; i < regions.size(); ++i )
            {
                if( regions[ i ].sigma <= 0.0f )
                {
                    continue;
                }
                const glm::uvec2 texels = regions[ i ].texels();
                jobs.push_back( { .source = results[ i ],
                                  .overlay = {},
                                  .out = {},
                                  .constants = { .source = shader::invalid_index,
                                                 .vertical = vertical,
                                                 .texels = texels,
                                                 .texel_size = 1.0f / glm::vec2( texture_size( texels ) ),
                                                 .sigma = regions[ i ].sigma,
                                                 .reserved = 0 } } );
                targets.push_back( i );
            }
            if( jobs.empty() )
            {
                break;
            }
            add_pass( graph, vertical ? "ui.backdrop.blur_y" : "ui.backdrop.blur_x", m_blur.get(), jobs );
            for( std::size_t k = 0; k < jobs.size(); ++k )
            {
                results[ targets[ k ] ] = jobs[ k ].out;
            }
        }
        return results;
    }
}
