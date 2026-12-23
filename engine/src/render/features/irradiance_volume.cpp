// ne.irradiance_volume(after_opaque。ne.lighting より前): 照度のボリューム(ne/render/irradiance_volume.h)を GPU に置く。
// view.parameters の irradiance_volumes のうち読み終わったものを、値(irradiance_volume_data::serial)ごとに 1 回だけアトラス
// (RGBA16F の 3 枚)と参照の表・葉のブリックのバッファにし、ベイクしたときの配置と合わせた表(irradiance_volume_header +
// irradiance_volume_gpu)をフレームごとに作る。描かなくなった値の GPU のリソースは捨てる。
// 読むスロット: 無し。書くスロット: irradiance_volumes(ボリュームが 1 つも無ければ書かない)

#include "ne/core/log.h"
#include "ne/render/builtin_features.h"
#include "ne/render/irradiance_volume.h"
#include "ne/render/slots.h"
#include "render/features/builtin.h"
#include "render/features/common.h"

#include "ne/interop/irradiance_volume.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <span>
#include <vector>

namespace ne::render::features
{
    namespace
    {
        namespace ivf = asset::irradiance_volume_format;

        // 値(serial)ごとの GPU のリソース
        struct gpu_volume
        {
            u64 serial = 0;
            std::array<rhi::unique_texture, 3> atlas;
            std::array<u32, 3> atlas_bindless = {};
            irradiance_atlas_layout atlas_layout;
            rhi::unique_buffer tree;
            rhi::unique_buffer bricks;
            u32 tree_bindless = 0;
            u32 bricks_bindless = 0;
            bool used = false;
        };

        result<rhi::unique_buffer> make_table( rhi::device& device, std::span<const u32> values, const char* name )
        {
            const std::vector<u32> padded = values.empty() ? std::vector<u32>{ ivf::entry_empty } : std::vector<u32>( values.begin(), values.end() );
            auto created = device.create_buffer( { .size = padded.size() * sizeof( u32 ), .usage = rhi::buffer_usage::shader_resource, .debug_name = name },
                                                 std::as_bytes( std::span( padded ) ) );
            if( !created )
            {
                return created.error();
            }
            return rhi::unique_buffer( device, created.value() );
        }

        result<gpu_volume> make_gpu_volume( rhi::device& device, const irradiance_volume_data& data )
        {
            gpu_volume made;
            made.serial = data.serial;
            made.atlas_layout = irradiance_atlas_layout_of( static_cast<u32>( data.layout.bricks.size() ) );
            const std::array<std::vector<u16>, 3> texels = irradiance_atlas_texels( data, made.atlas_layout );
            constexpr std::array<const char*, 3> names = { "ne.irradiance_volume.atlas0", "ne.irradiance_volume.atlas1", "ne.irradiance_volume.atlas2" };
            for( u32 plane = 0; plane < 3; ++plane )
            {
                const rhi::texture_subresource_data initial{ .data = std::as_bytes( std::span( texels[ plane ] ) ),
                                                             .row_pitch = made.atlas_layout.width * 8,
                                                             .rows = made.atlas_layout.height };
                auto created = device.create_texture( { .width = made.atlas_layout.width,
                                                        .height = made.atlas_layout.height,
                                                        .texture_format = rhi::format::r16g16b16a16_float,
                                                        .usage = rhi::texture_usage::shader_resource,
                                                        .debug_name = names[ plane ] },
                                                      std::span( &initial, 1 ) );
                if( !created )
                {
                    return created.error();
                }
                made.atlas[ plane ] = rhi::unique_texture( device, created.value() );
                made.atlas_bindless[ plane ] = device.bindless_index( made.atlas[ plane ].get() );
            }
            auto tree = make_table( device, irradiance_tree_of( data.layout ), "ne.irradiance_volume.tree" );
            if( !tree )
            {
                return tree.error();
            }
            auto bricks = make_table( device, irradiance_bricks_of( data.layout ), "ne.irradiance_volume.bricks" );
            if( !bricks )
            {
                return bricks.error();
            }
            made.tree = std::move( tree ).value();
            made.bricks = std::move( bricks ).value();
            made.tree_bindless = device.bindless_index( made.tree.get() );
            made.bricks_bindless = device.bindless_index( made.bricks.get() );
            return made;
        }

        class irradiance_volume_feature final : public render_feature
        {
        public:
            explicit irradiance_volume_feature( rhi::device& device ) : m_device( device ) {}

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                for( gpu_volume& v : m_volumes )
                {
                    v.used = false;
                }
                std::vector<shader::irradiance_volume_gpu> table;
                if( const irradiance_volumes* volumes = view.parameters.find<irradiance_volumes>() )
                {
                    for( const irradiance_volume_asset& volume : volumes->volumes )
                    {
                        if( table.size() >= shader::max_irradiance_volumes )
                        {
                            break;
                        }
                        const irradiance_volume_data* data = volume.get();
                        if( data == nullptr || data->layout.bricks.empty() )
                        {
                            continue;   // 読み込み中・失敗・値が無い
                        }
                        if( const gpu_volume* gpu = find_or_make( *data ) )
                        {
                            table.push_back( entry_of( *data, *gpu ) );
                        }
                    }
                }
                std::erase_if( m_volumes, []( const gpu_volume& v ) { return !v.used; } );   // GPU が使い終わってから解放される
                if( table.empty() )
                {
                    return;
                }

                const shader::irradiance_volume_header header{ .count = static_cast<u32>( table.size() ), .padding0 = 0, .padding1 = 0, .padding2 = 0 };
                std::vector<std::byte> bytes( sizeof( header ) + table.size() * sizeof( shader::irradiance_volume_gpu ) );
                std::memcpy( bytes.data(), &header, sizeof( header ) );
                std::memcpy( bytes.data() + sizeof( header ), table.data(), table.size() * sizeof( shader::irradiance_volume_gpu ) );
                struct upload_data
                {
                    rg_buffer table;
                };
                const u64 size = bytes.size();   // bytes は実行の関数へ移すので、先に大きさを取る
                const upload_data& uploaded = graph.add_pass<upload_data>(
                    "irradiance_volume.upload", queue_type::graphics,
                    [ & ]( rg_builder& builder, upload_data& d ) {
                        d.table = builder.write( builder.create_buffer( "irradiance_volumes", { .size = size } ), rg_access::copy_dest );
                    },
                    [ copy = std::move( bytes ) ]( const upload_data& d, rg_context& context ) {
                        context.commands().update_buffer( context.buffer( d.table ), 0, copy );
                    } );
                blackboard.set( slots::irradiance_volumes, uploaded.table );
            }

        private:
            const gpu_volume* find_or_make( const irradiance_volume_data& data )
            {
                const auto found = std::ranges::find_if( m_volumes, [ & ]( const gpu_volume& v ) { return v.serial == data.serial; } );
                if( found != m_volumes.end() )
                {
                    found->used = true;
                    return &*found;
                }
                auto made = make_gpu_volume( m_device, data );
                if( !made )
                {
                    log_error( "照度のボリュームを GPU に置けません: {}", made.error().message );
                    return nullptr;
                }
                made->used = true;
                m_volumes.push_back( std::move( made ).value() );
                return &m_volumes.back();
            }

            static shader::irradiance_volume_gpu entry_of( const irradiance_volume_data& data, const gpu_volume& gpu )
            {
                const irradiance_volume_layout& layout = data.layout;
                return { .to_local = math::to_affine_rows( glm::inverse( data.world ) ),
                         .size = layout.size,
                         .coarse_spacing = layout.coarse_spacing,
                         .top_counts = layout.top_counts,
                         .levels = layout.levels,
                         .tree = gpu.tree_bindless,
                         .node_offset = static_cast<u32>( layout.top.size() ),
                         .bricks = gpu.bricks_bindless,
                         .atlas_row_bricks = gpu.atlas_layout.row_bricks,
                         .atlas0 = gpu.atlas_bindless[ 0 ],
                         .atlas1 = gpu.atlas_bindless[ 1 ],
                         .atlas2 = gpu.atlas_bindless[ 2 ],
                         .bias = layout.normal_bias(),
                         .atlas_inverse_size = glm::vec2( 1.0f / static_cast<float>( gpu.atlas_layout.width ),
                                                          1.0f / static_cast<float>( gpu.atlas_layout.height ) ),
                         .fade = layout.fade_width(),
                         .padding0 = 0 };
            }

            rhi::device& m_device;
            std::vector<gpu_volume> m_volumes;
        };
    }

    static feature_result create_irradiance_volume( const feature_context& context )
    {
        return std::make_unique<irradiance_volume_feature>( context.device );
    }
}

namespace ne::render
{
    const feature_type builtin::irradiance_volume{ "ne.irradiance_volume", &features::create_irradiance_volume, { render_phase::after_opaque } };
}
