#include "ne/render/indirect_renderer.h"

#include "ne/platform/platform.h"

#include "interop/instance_cull.h"

#include <algorithm>
#include <span>
#include <format>
#include <cstddef>
#include <vector>

namespace ne::render
{
    namespace
    {
        // 普通の組の中の、マテリアルの種類ごとの範囲の先頭(種類の順に並ぶ。cull_constants::class_first)
        shader::uint4 class_first( const std::array<u32, shader::material_class_count>& counts ) noexcept
        {
            static_assert( shader::material_class_count == 4 );
            return { 0u, counts[ 0 ], counts[ 0 ] + counts[ 1 ], counts[ 0 ] + counts[ 1 ] + counts[ 2 ] };
        }

        // 引数バッファの1コマンド(shader::draw_command)が、command_signature の引数の並びと合うこと
        using shader::draw_command;
        static_assert( sizeof( draw_command ) == indirect_renderer::command_stride );
        static_assert( sizeof( draw_command::index_buffer ) == sizeof( rhi::indirect_index_buffer_view ) );
        static_assert( offsetof( draw_command, draw_id ) == sizeof( rhi::indirect_index_buffer_view ) );
        static_assert( offsetof( draw_command, index_count ) == offsetof( draw_command, draw_id ) + sizeof( u32 ) );
        static_assert( offsetof( draw_command, instance_count ) == shader::draw_command_instance_count_offset );
        static_assert( sizeof( draw_command ) - offsetof( draw_command, index_count ) == sizeof( rhi::indirect_draw_indexed ) );
        static_assert( indirect_renderer::max_views == shader::max_cull_views );

        // 1 つの視点の視錐台・条件・LOD の選び方(lod_write と fade_step は、視点が1つのメインのパスだけ)
        shader::cull_view make_view( const cull_view_desc& desc, bool lod_write, bool fade ) noexcept
        {
            const glm::vec4 always_inside( 0.0f, 0.0f, 0.0f, 1.0f );   // 常に内側になる平面
            const cull_options& options = desc.options;
            shader::cull_view view = {};
            std::ranges::copy( desc.frustum.planes, view.planes );
            view.lod_camera = options.lod.camera;
            view.lod_factor = options.lod.factor;
            view.required_flags = options.required_flags;
            view.lod_forced = options.lod.factor > 0.0f ? options.lod.forced : 0u;   // 選び方が無ければ 1 段目
            view.lod_offset = options.lod.offset;
            view.lod_write = lod_write ? 1u : 0u;
            view.lod_fade_step = fade ? options.lod.fade_step : 0.0f;
            view.excluded_flags = options.excluded_flags;
            if( options.ignore_near_plane )
            {
                view.planes[ 4 ] = always_inside;
            }
            return view;
        }

        // 1 回のカリングのバッファの並び(視点ごとに command_count 個のコマンド、visible_stride 個の可視の番号)
        struct cull_layout
        {
            u32 view_count = 0;
            u32 normal_groups = 0;
            u32 fade_groups = 0;      // 切り替えのフェードの組(フェードしなければ 0)
            std::array<u32, shader::material_class_count> class_group_counts = {};   // 普通の組のうち種類ごとの組(フェード中の組も同じ)
            u32 command_count = 0;    // 1 つの視点の分
            u32 visible_stride = 0;
            bool lod_write = false;   // LOD の段を書く(視点が1つのメインのパスだけ)
            bool fade = false;

            static cull_layout of( std::span<const cull_view_desc> views, const gpu_scene::draw_tables& tables, bool subset ) noexcept
            {
                NE_ASSERT( views.size() == 1 || std::ranges::none_of( views, []( const cull_view_desc& v ) { return v.options.lod.write; } ) );
                cull_layout l;
                l.view_count = static_cast<u32>( views.size() );
                l.lod_write = !subset && views.size() == 1 && views[ 0 ].options.lod.write && tables.next_lod_states;
                l.fade = l.lod_write && views[ 0 ].options.lod.fade_step > 0.0f && tables.group_count > tables.normal_group_count;
                l.normal_groups = tables.normal_group_count;
                l.fade_groups = l.fade ? tables.normal_group_count : 0;
                l.class_group_counts = tables.class_group_counts;
                l.command_count = l.normal_groups + l.fade_groups;
                l.visible_stride = tables.normal_visible_capacity * ( l.fade ? 2u : 1u );
                return l;
            }
            u64 command_bytes() const noexcept { return u64{ command_count } * view_count * indirect_renderer::command_stride; }
        };

        // 常駐描画シーンから読むバッファ(描画の一覧の共通の部分と、カリングだけが読むもの)
        struct cull_inputs
        {
            indirect_draw_list list;
            rg_buffer mesh_draws;
            rg_buffer lod_states;        // 無ければ空
            rg_buffer next_lod_states;   // LOD の段を書くときだけ
            rg_buffer instance_list;     // 絞ったカリングのときだけ(add_instance_list_pass())
        };

        cull_inputs import_cull_inputs( render_graph& graph, const gpu_scene::draw_tables& tables, const cull_layout& layout )
        {
            cull_inputs in;
            indirect_draw_list& list = in.list;
            list.normal_groups = layout.normal_groups;
            list.fade_groups = layout.fade_groups;
            list.class_group_counts = layout.class_group_counts;
            list.instances = graph.import_buffer( "gpu_scene.instances", tables.instances );
            list.previous_worlds = graph.import_buffer( "gpu_scene.previous_worlds", tables.previous_worlds );
            list.groups = graph.import_buffer( "gpu_scene.groups", tables.groups );
            list.instance_meshes = graph.import_buffer( "gpu_scene.instance_meshes", tables.instance_meshes );
            list.instance_deforms = graph.import_buffer( "gpu_scene.instance_deforms", tables.instance_deforms );
            if( tables.deformed_positions )
            {
                list.deformed_positions = graph.import_buffer( "gpu_scene.deformed_positions", tables.deformed_positions );
                list.deformed_previous_positions = graph.import_buffer( "gpu_scene.deformed_previous_positions", tables.deformed_previous_positions );
                list.deformed_attributes = graph.import_buffer( "gpu_scene.deformed_attributes", tables.deformed_attributes );
            }
            in.mesh_draws = graph.import_buffer( "gpu_scene.mesh_draws", tables.mesh_draws );
            if( tables.lod_states )
            {
                in.lod_states = graph.import_buffer( "gpu_scene.lod_states", tables.lod_states );
            }
            if( layout.lod_write )
            {
                in.next_lod_states = graph.import_buffer( "gpu_scene.next_lod_states", tables.next_lod_states );
            }
            return in;
        }

        // 絞ったカリングの番号のうち、範囲の中のもの
        std::vector<u32> cull_subset( std::span<const u32> instances, u32 instance_count )
        {
            std::vector<u32> subset;
            for( const u32 index : instances )
            {
                if( index < instance_count )
                {
                    subset.push_back( index );
                }
            }
            return subset;
        }

        // 絞ったカリングのインスタンスの番号を送る
        rg_buffer add_instance_list_pass( render_graph& graph, std::string_view name, std::vector<u32> subset )
        {
            struct upload_data
            {
                rg_buffer list;
            };
            const u64 list_bytes = subset.size() * sizeof( u32 );   // 送る並びは execute へ移すので、大きさは先に求める
            return graph
                .add_pass<upload_data>(
                    graph.arena().join( { name, ".cull_instances" } ), queue_type::graphics,
                    [ & ]( rg_builder& builder, upload_data& data ) {
                        data.list = builder.write( builder.create_buffer( graph.arena().join( { name, ".instances" } ), { list_bytes } ), rg_access::copy_dest );
                    },
                    [ subset = std::move( subset ) ]( const upload_data& data, rg_context& context ) {
                        context.commands().update_buffer( context.buffer( data.list ), 0, std::as_bytes( std::span( subset ) ) );
                    } )
                .list;
        }

        // カリングの 3 つのパスが共通に使うもの
        struct cull_pass_context
        {
            render_graph& graph;
            std::string_view name;
            const shader::cull_constants& constants;
            const cull_layout& layout;
        };

        // カリングのパスが書くバッファ(compact は commands と counts だけ)
        struct cull_buffers
        {
            rg_buffer commands;
            rg_buffer visible;
            rg_buffer counts;
        };

        // 1. コマンドをインスタンス数 0 で書き、範囲ごとの数を 0 にする
        cull_buffers add_reset_pass( const cull_pass_context& pass, rhi::pipeline_handle pipeline, rg_buffer groups )
        {
            const std::string_view name = pass.name;
            const cull_layout& layout = pass.layout;
            const u32 view_count = layout.view_count;
            return pass.graph.add_pass<cull_buffers>(
                pass.graph.arena().join( { name, ".cull_reset" } ), queue_type::graphics,
                [ & ]( rg_builder& builder, cull_buffers& data ) {
                    data.commands = builder.write( builder.create_buffer( pass.graph.arena().join( { name, ".raw_commands" } ), { layout.command_bytes() } ) );
                    data.visible = builder.write( builder.create_buffer(
                        pass.graph.arena().join( { name, ".visible" } ), { std::max<u64>( u64{ layout.visible_stride } * view_count, 1 ) * sizeof( u32 ) } ) );
                    data.counts = builder.write(
                        builder.create_buffer( pass.graph.arena().join( { name, ".counts" } ), { u64{ shader::cull_range_count } * view_count * sizeof( u32 ) } ) );
                    builder.read( groups );
                },
                [ pipeline, constants = pass.constants, view_count ]( const cull_buffers& data, rg_context& context ) {
                    rhi::command_context& commands = context.commands();
                    const rhi::buffer_handle uavs[] = { context.buffer( data.commands ), context.buffer( data.visible ), context.buffer( data.counts ) };
                    commands.set_pipeline( pipeline );
                    commands.set_constants( constants );
                    commands.set_unordered_access( uavs );
                    commands.dispatch( rhi::group_count( std::max( constants.group_count, shader::cull_range_count ), shader::cull_group_size ), view_count );
                } );
        }

        // 2. 視点ごとに視錐台カリングして、見えるインスタンスをその視点の可視リストに追加する
        void add_cull_pass( const cull_pass_context& pass, rhi::pipeline_handle pipeline, std::vector<shader::cull_view> cull_views,
                            const cull_buffers& raw, const cull_inputs& in )
        {
            struct cull_data
            {
            };
            pass.graph.add_pass<cull_data>(
                pass.graph.arena().join( { pass.name, ".cull" } ), queue_type::graphics,
                [ & ]( rg_builder& builder, cull_data& ) {
                    builder.write( raw.commands );
                    builder.write( raw.visible );
                    for( const rg_buffer read :
                         { in.list.instances, in.list.instance_meshes, in.mesh_draws, in.list.groups, in.instance_list, in.lod_states } )
                    {
                        if( read )
                        {
                            builder.read( read );
                        }
                    }
                    if( in.next_lod_states )
                    {
                        builder.write( in.next_lod_states );
                    }
                },
                [ pipeline, constants = pass.constants, cull_views = std::move( cull_views ), raw, lod_states = in.lod_states,
                  next_lod_states = in.next_lod_states, instance_list = in.instance_list, view_count = pass.layout.view_count ]( const cull_data&, rg_context& context ) {
                    if( constants.instance_count == 0 )
                    {
                        return;
                    }
                    rhi::command_context& commands = context.commands();
                    // u2: このフレームの段(書かないパスは、書かないので commands を置いておく)
                    const rhi::buffer_handle uavs[] = { context.buffer( raw.commands ), context.buffer( raw.visible ),
                                                        context.buffer( next_lod_states ? next_lod_states : raw.commands ) };
                    shader::cull_constants c = constants;
                    c.lod_states = lod_states ? context.bindless( lod_states ) : shader::invalid_index;
                    c.instance_list = instance_list ? context.bindless( instance_list ) : shader::invalid_index;
                    commands.set_pipeline( pipeline );
                    commands.set_constants( c );
                    commands.set_constant_buffer( std::as_bytes( std::span( cull_views ) ) );
                    commands.set_unordered_access( uavs );
                    commands.dispatch( rhi::group_count( constants.instance_count, shader::cull_group_size ), view_count );
                } );
        }

        // 3. インスタンスのあるコマンドだけを、視点と範囲ごとに前へ詰め、数を数える
        cull_buffers add_compact_pass( const cull_pass_context& pass, rhi::pipeline_handle pipeline, const cull_buffers& raw, rg_buffer groups )
        {
            const std::string_view name = pass.name;
            const cull_layout& layout = pass.layout;
            const u32 view_count = layout.view_count;
            return pass.graph.add_pass<cull_buffers>(
                pass.graph.arena().join( { name, ".cull_compact" } ), queue_type::graphics,
                [ & ]( rg_builder& builder, cull_buffers& data ) {
                    builder.read( raw.commands );
                    builder.read( groups );   // 組のフラグ(両面か)で範囲を分ける
                    data.commands = builder.write( builder.create_buffer( pass.graph.arena().join( { name, ".commands" } ), { layout.command_bytes() } ) );
                    data.counts = builder.write( raw.counts );
                },
                [ pipeline, constants = pass.constants, raw_commands = raw.commands, view_count ]( const cull_buffers& data, rg_context& context ) {
                    rhi::command_context& commands = context.commands();
                    // 読むだけのコマンドも u0(RWByteAddressBuffer)に置く(同じルートシグネチャ)
                    const rhi::buffer_handle uavs[] = { context.buffer( raw_commands ), context.buffer( data.commands ), context.buffer( data.counts ) };
                    commands.set_pipeline( pipeline );
                    commands.set_constants( constants );
                    commands.set_unordered_access( uavs );
                    commands.dispatch( rhi::group_count( constants.group_count, shader::cull_group_size ), view_count );
                } );
        }
    }

    result<std::unique_ptr<indirect_renderer>> indirect_renderer::create( rhi::device& device,
                                                                          const std::filesystem::path& shader_directory )
    {
        std::unique_ptr<indirect_renderer> renderer( new indirect_renderer( device ) );

        const auto load = [ & ]( std::string_view shader_name, rhi::unique_pipeline& out ) -> result<void> {
            auto code = platform::read_file( shader_directory / std::format( "{}.cso", shader_name ) );
            if( !code )
            {
                return code.error();
            }
            rhi::compute_pipeline_desc desc;
            desc.compute_shader = code.value();
            desc.debug_name = shader_name;
            auto pipeline = rhi::adopt( device, device.create_compute_pipeline( desc ) );
            if( !pipeline )
            {
                return pipeline.error();
            }
            out = std::move( pipeline ).value();
            return {};
        };
        if( auto r = load( "ne.instance_reset.cs", renderer->m_reset_pipeline ); !r )
        {
            return r.error();
        }
        if( auto r = load( "ne.instance_cull.cs", renderer->m_cull_pipeline ); !r )
        {
            return r.error();
        }
        if( auto r = load( "ne.instance_compact.cs", renderer->m_compact_pipeline ); !r )
        {
            return r.error();
        }

        const rhi::indirect_argument arguments[] = {
            { rhi::indirect_argument_type::index_buffer },
            { rhi::indirect_argument_type::constants, 0, 1 },   // shader::draw_constants::draw_id
            { rhi::indirect_argument_type::draw_indexed },
        };
        rhi::command_signature_desc signature_desc;
        signature_desc.arguments = arguments;
        signature_desc.stride = command_stride;
        signature_desc.debug_name = "ne.indirect_renderer.signature";
        auto signature = rhi::adopt( device, device.create_command_signature( signature_desc ) );
        if( !signature )
        {
            return signature.error();
        }
        renderer->m_signature = std::move( signature ).value();
        return renderer;
    }

    lod_selection lod_selection::from( const render_view& view, u32 byte_offset, bool writable ) noexcept
    {
        const lod_settings& lod = view.parameters.get<lod_settings>();
        lod_selection s;
        s.camera = view.camera.position;
        const float projection = std::abs( view.camera.unjittered_projection[ 1 ][ 1 ] );   // 1 / tan( 縦の画角の半分 )
        s.factor = projection * static_cast<float>( view.height ) * 0.5f / std::max( lod.pixel_error, 1e-3f );
        s.forced = lod.forced >= 0 ? static_cast<u32>( lod.forced ) : ~0u;
        s.offset = byte_offset;
        s.slot = view.parameters.get<scene_source>().lod_slot;
        s.write = writable && lod.keep_state;   // 残すビューだけ
        s.fade_step = s.write && lod.fade_time > 0.0f ? std::clamp( view.delta_time / lod.fade_time, 0.0f, 1.0f ) : 0.0f;
        if( s.write && lod.fade_time > 0.0f && s.fade_step == 0.0f )
        {
            s.fade_step = 1e-6f;   // delta_time が 0 のフレームも、フェードを続ける(止まらないよう最小の量)
        }
        return s;
    }

    indirect_draw_list indirect_renderer::add_cull_passes( render_graph& graph, const gpu_scene& gpu,
                                                           const math::frustum& frustum, std::string_view name,
                                                           const cull_options& options, std::optional<std::span<const u32>> instances )
    {
        const cull_view_desc view{ frustum, options };
        return add_cull_passes( graph, gpu, std::span( &view, 1 ), name, instances ).front();
    }

    std::vector<indirect_draw_list> indirect_renderer::add_cull_passes( render_graph& graph, const gpu_scene& gpu,
                                                                        std::span<const cull_view_desc> views, std::string_view name,
                                                                        std::optional<std::span<const u32>> instances )
    {
        std::vector<indirect_draw_list> lists( views.size() );
        const gpu_scene::draw_tables tables = gpu.tables( views.empty() ? 0 : views.front().options.lod.slot );
        if( views.empty() || tables.group_count == 0 || !tables.instances || !tables.groups )
        {
            return lists;
        }
        if( views.size() > max_views )
        {
            graph.error( std::format( "{}: 1回のカリングの視点が {} 個あります(上限 {})", name, views.size(), max_views ) );
            return lists;
        }
        std::vector<u32> subset;
        if( instances )
        {
            NE_ASSERT( std::ranges::none_of( views, []( const cull_view_desc& v ) { return v.options.lod.write; } ) );
            subset = cull_subset( *instances, tables.instance_count );
            if( subset.empty() )
            {
                return lists;   // 絞ったカリングで何も残らなければ描くものは無い
            }
        }
        const cull_layout layout = cull_layout::of( views, tables, instances.has_value() );
        cull_inputs inputs = import_cull_inputs( graph, tables, layout );
        const shader::cull_constants constants = {
            .class_first = class_first( layout.class_group_counts ),
            .instance_count = instances ? static_cast<u32>( subset.size() ) : tables.instance_count,
            .group_count = layout.command_count,
            .normal_group_count = layout.normal_groups,
            .instances = m_device.bindless_index( tables.instances ),
            .instance_meshes = m_device.bindless_index( tables.instance_meshes ),
            .mesh_draws = m_device.bindless_index( tables.mesh_draws ),
            .groups = m_device.bindless_index( tables.groups ),
            .visible_stride = layout.visible_stride,
            .lod_states = shader::invalid_index,   // execute で決める
            .instance_list = shader::invalid_index,
        };
        if( instances )
        {
            inputs.instance_list = add_instance_list_pass( graph, name, std::move( subset ) );
        }
        std::vector<shader::cull_view> cull_views( layout.view_count );
        for( u32 v = 0; v < layout.view_count; ++v )
        {
            cull_views[ v ] = make_view( views[ v ], layout.lod_write, layout.fade );
        }

        // 1. コマンドを 0 にする → 2. 視点ごとにカリング → 3. インスタンスのあるコマンドを前へ詰める
        const cull_pass_context pass{ .graph = graph, .name = name, .constants = constants, .layout = layout };
        const cull_buffers raw = add_reset_pass( pass, m_reset_pipeline.get(), inputs.list.groups );
        add_cull_pass( pass, m_cull_pipeline.get(), std::move( cull_views ), raw, inputs );
        const cull_buffers compacted = add_compact_pass( pass, m_compact_pipeline.get(), raw, inputs.list.groups );

        indirect_draw_list shared = inputs.list;
        shared.commands = compacted.commands;
        shared.counts = compacted.counts;
        shared.visible = raw.visible;
        for( u32 v = 0; v < layout.view_count; ++v )
        {
            lists[ v ] = shared;
            lists[ v ].command_offset = v * layout.command_count;
            lists[ v ].count_offset = v * shader::cull_range_count;
            lists[ v ].visible_offset = v * layout.visible_stride;
        }
        return lists;
    }

    void indirect_renderer::read( rg_builder& builder, const indirect_draw_list& list ) const
    {
        if( !list )
        {
            return;
        }
        builder.read( list.commands, rg_access::indirect_argument );
        builder.read( list.counts, rg_access::indirect_argument );
        builder.read( list.visible );
        builder.read( list.instances );
        builder.read( list.previous_worlds );
        builder.read( list.instance_meshes );
        builder.read( list.groups );
        builder.read( list.instance_deforms );
        for( const rg_buffer skin : { list.deformed_positions, list.deformed_previous_positions, list.deformed_attributes } )
        {
            if( skin )
            {
                builder.read( skin );   // 変形の compute shader が書いたもの
            }
        }
    }

    void indirect_renderer::draw( rg_context& context, const indirect_draw_list& list, draw_set set ) const
    {
        if( !list )
        {
            return;
        }
        context.commands().set_constants( shader::draw_constants{
            .draw_id = 0,   // ExecuteIndirect がコマンドごとに書き換える
            .instances = context.bindless( list.instances ),
            .visible = context.bindless( list.visible ),
            .groups = context.bindless( list.groups ),
            .instance_meshes = context.bindless( list.instance_meshes ),
            .previous_worlds = context.bindless( list.previous_worlds ),
            .instance_deforms = context.bindless( list.instance_deforms ),
            .visible_offset = list.visible_offset } );
        const shader::uint4 first_of_class = class_first( list.class_group_counts );
        // 範囲ごとに、詰めたコマンドを数のバッファの数だけ描く(範囲の大きさは、その種類の組の数。フェード中の組も同じ並び)
        for( const bool fade : { false, true } )
        {
            const u8 classes = fade ? set.fade : set.normal;
            if( fade && list.fade_groups == 0 )
            {
                continue;
            }
            for( u32 k = 0; k < shader::material_class_count; ++k )
            {
                const u32 max_count = list.class_group_counts[ k ];
                if( max_count > 0 && ( classes & draw_set::class_bit( k ) ) != 0 )
                {
                    const u32 range = shader::cull_range_of( fade, k );
                    const u32 first = shader::cull_range_first( range, list.normal_groups, first_of_class );   // compact と同じ並び
                    context.commands().execute_indirect( m_signature.get(), max_count, context.buffer( list.commands ),
                                                         static_cast<u64>( list.command_offset + first ) * command_stride, context.buffer( list.counts ),
                                                         static_cast<u64>( list.count_offset + range ) * sizeof( u32 ) );
                }
            }
        }
    }
}
