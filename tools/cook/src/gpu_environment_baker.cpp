// GPU の environment_baker(シェーダーは tools/cook/shaders/environment_*.hlsl と brdf_lut.hlsl。定数は environment_bake_interop.h)
//
// bake() は gpu_runner::run() 1 回(compute キューで使えるコマンドだけを記録する):
//   1. パノラマの mip を作る(mip 0 は CPU が半精度にして送り、残りは GPU で 2 × 2 の平均)
//   2. プリフィルタ: mip ごとに全部の面の画素(half4)を texels に書く
//   3. BC6H: mip ごとに texels の 4 × 4 をブロックにして blocks に書く(並びは mip ごと → 面ごと)
//   4. SH: パノラマの格子のグループごとの和を partials に書く
//   5. blocks と partials を読み戻し、キューブマップを .nibl の並び(面ごと → mip ごと)にし、SH を足して照度にする

#include "ne/cook/gpu_environment_baker.h"

#include "ne/asset/brdf_lut_format.h"
#include "ne/asset/environment_format.h"
#include "ne/core/hash.h"
#include "ne/interop/sh.h"
#include "ne/platform/platform.h"
#include "ne/rhi/command_context.h"
#include "ne/rhi/device.h"
#include "ne/rhi/unique_handle.h"

#include "environment_bake_interop.h"

#include <glm/gtc/packing.hpp>

#include <algorithm>
#include <bit>
#include <cstring>
#include <format>
#include <optional>
#include <string>

namespace ne::cook
{
    namespace
    {
        namespace ef = asset::environment_format;
        namespace lut_format = asset::brdf_lut_format;

        constexpr u32 group_size = shader::environment_bake_group_size;
        constexpr u32 min_face_size = 16;
        constexpr u32 max_face_size = 2048;
        constexpr u32 max_sample_count = 65536;
        constexpr u64 max_buffer_address = 0xffffffffull;   // ByteAddressBuffer の番地は 32 ビット
        // SH を求めるパノラマの格子(2:1、約 3 万点)。SH は 2 次までの低い周波数なので、これより細かくしても変わらない。
        // 格子の 1 点がパノラマの 1 画素くらいになる mip を読む(点の間の明るさを取りこぼさない)
        constexpr u32 sh_grid_width = 256;
        constexpr u32 sh_grid_height = 128;

        constexpr u32 groups( u32 count ) noexcept { return ( count + group_size - 1 ) / group_size; }
        constexpr u32 mip_size( u32 size, u32 mip ) noexcept { return std::max( size >> mip, 1u ); }
        constexpr u32 blocks_of( u32 size ) noexcept { return ( size + 3 ) / 4; }

        // 負と NaN は 0、半精度の範囲を超えるものは最大値
        u16 to_half( float value ) noexcept
        {
            return static_cast<u16>( glm::packHalf1x16( value > 0.0f ? std::min( value, 65504.0f ) : 0.0f ) );
        }

        float float_at( const std::byte* data, std::size_t index ) noexcept
        {
            float value = 0.0f;
            std::memcpy( &value, data + index * sizeof( float ), sizeof( float ) );
            return value;
        }

        // --- パノラマ ---

        // パノラマの mip(environment_bake_interop.h の並び)
        struct panorama_layout
        {
            u32 width = 0;
            u32 height = 0;
            u32 mips = 0;
            u64 texel_count = 0;   // 全部の mip

            static panorama_layout of( u32 pixel_width, u32 pixel_height )
            {
                panorama_layout out{ .width = pixel_width, .height = pixel_height };
                out.mips = static_cast<u32>( std::bit_width( std::max( pixel_width, pixel_height ) ) );   // 1 × 1 まで
                for( u32 mip = 0; mip < out.mips; ++mip )
                {
                    out.texel_count += u64{ mip_size( pixel_width, mip ) } * mip_size( pixel_height, mip );
                }
                return out;
            }
        };

        // mip 0 の画素(half4)
        std::vector<u16> to_rgba16f( std::span<const float> rgb )
        {
            std::vector<u16> out( rgb.size() / 3 * 4 );
            for( std::size_t i = 0; i < rgb.size() / 3; ++i )
            {
                out[ i * 4 + 0 ] = to_half( rgb[ i * 3 + 0 ] );
                out[ i * 4 + 1 ] = to_half( rgb[ i * 3 + 1 ] );
                out[ i * 4 + 2 ] = to_half( rgb[ i * 3 + 2 ] );
                out[ i * 4 + 3 ] = to_half( 1.0f );
            }
            return out;
        }

        // --- キューブマップの並び ---

        // GPU の出力の並び(mip ごと → 面ごと)
        struct cube_layout
        {
            u32 face_size = 0;
            u32 mip_count = 0;
            std::vector<u32> texel_offsets;   // mip ごとの先頭の画素
            std::vector<u32> block_offsets;   // mip ごとの先頭のブロック
            u32 texel_count = 0;
            u32 block_count = 0;

            static cube_layout of( u32 face )
            {
                cube_layout out{ .face_size = face, .mip_count = environment_mip_count( face ) };
                for( u32 mip = 0; mip < out.mip_count; ++mip )
                {
                    out.texel_offsets.push_back( out.texel_count );
                    out.block_offsets.push_back( out.block_count );
                    out.texel_count += out.size( mip ) * out.size( mip ) * ef::face_count;
                    out.block_count += out.blocks( mip ) * out.blocks( mip ) * ef::face_count;
                }
                return out;
            }

            u32 size( u32 mip ) const noexcept { return mip_size( face_size, mip ); }
            u32 blocks( u32 mip ) const noexcept { return blocks_of( size( mip ) ); }
        };

        // GPU の並び(mip ごと → 面ごと)を .nibl の並び(面ごと → mip ごと)にする
        std::vector<std::byte> reorder_cube( const std::byte* blocks, const cube_layout& layout )
        {
            std::vector<std::byte> out( static_cast<std::size_t>( ef::cube_size( layout.face_size, layout.mip_count ) ) );
            std::size_t at = 0;
            for( u32 face = 0; face < ef::face_count; ++face )
            {
                for( u32 mip = 0; mip < layout.mip_count; ++mip )
                {
                    const std::size_t per_face = std::size_t{ layout.blocks( mip ) } * layout.blocks( mip );
                    std::memcpy( out.data() + at, blocks + ( layout.block_offsets[ mip ] + face * per_face ) * 16, per_face * 16 );
                    at += per_face * 16;
                }
            }
            return out;
        }

        // 放射輝度の SH(グループごとの和)を足し、照度 ÷ π にする(Ramamoorthi & Hanrahan 2001。帯ごとに 1、2/3、1/4)
        std::array<std::array<float, 3>, 9> irradiance_sh( const std::byte* partials, u32 group_count )
        {
            constexpr std::array<double, 9> band = { 1.0, 2.0 / 3.0, 2.0 / 3.0, 2.0 / 3.0, 0.25, 0.25, 0.25, 0.25, 0.25 };
            std::array<std::array<float, 3>, 9> out = {};
            for( u32 k = 0; k < shader::sh9_count; ++k )
            {
                for( u32 c = 0; c < 3; ++c )
                {
                    double sum = 0.0;
                    for( u32 g = 0; g < group_count; ++g )
                    {
                        sum += float_at( partials, std::size_t{ g } * shader::environment_sh_floats + k * 3 + c );
                    }
                    out[ k ][ c ] = static_cast<float>( sum * band[ k ] );
                }
            }
            return out;
        }

        std::optional<std::string> settings_error( const panorama_image& panorama, const environment_bake_settings& settings )
        {
            if( panorama.width == 0 || panorama.height == 0 || panorama.rgb.size() != std::size_t{ panorama.width } * panorama.height * 3 )
            {
                return "パノラマの大きさと画素の数が合いません";
            }
            if( panorama_layout::of( panorama.width, panorama.height ).texel_count * 8 > max_buffer_address )
            {
                return std::format( "パノラマが大きすぎます({}×{})", panorama.width, panorama.height );
            }
            if( !std::has_single_bit( settings.face_size ) || settings.face_size < min_face_size || settings.face_size > max_face_size )
            {
                return std::format( "キューブマップの一辺は 2 の累乗の {}〜{} にしてください({})", min_face_size, max_face_size, settings.face_size );
            }
            if( settings.sample_count == 0 || settings.sample_count > max_sample_count )
            {
                return std::format( "見本の数は 1〜{} にしてください({})", max_sample_count, settings.sample_count );
            }
            return std::nullopt;
        }

        // --- GPU ---

        // GPU のバッファと、その読み戻し先
        struct readable_buffer
        {
            rhi::unique_buffer gpu;
            rhi::unique_buffer readback;   // 無ければ読み戻さない
            u64 size = 0;
        };

        // 1 回のベイクのバッファ
        struct bake_buffers
        {
            readable_buffer panorama;   // half4 の mip
            readable_buffer texels;     // half4
            readable_buffer blocks;     // BC6H
            readable_buffer partials;   // SH のグループごとの和
        };

        // device のフレームを 1 つ使って動かす(送信して GPU の完了を待つ)
        result<void> run_one_frame( rhi::device& device, function_ref<void( rhi::command_context& )> record )
        {
            rhi::command_context& ctx = device.begin_frame();
            record( ctx );
            device.end_frame();
            device.wait_idle();
            if( device.lost() )
            {
                return make_error( "GPU のデバイスが失われました" );
            }
            return {};
        }

        // 渡されたデバイスで動かす runner(デバイスは持たない)
        class frame_runner final : public gpu_runner
        {
        public:
            explicit frame_runner( rhi::device& target ) : m_target( target ) {}
            result<rhi::device*> device() override { return &m_target; }
            result<void> run( function_ref<void( rhi::command_context& )> record ) override { return run_one_frame( m_target, record ); }

        private:
            rhi::device& m_target;
        };

        // 自分のデバイスで動かす runner(初めて使うときにデバイスを作る。ne_cook_cli)
        class device_runner final : public gpu_runner
        {
        public:
            result<rhi::device*> device() override
            {
                if( !m_owned )
                {
                    auto created = rhi::device::create();
                    if( !created )
                    {
                        return make_error( std::format( "GPU のデバイスを作れません: {}", created.error().message ) );
                    }
                    m_owned = std::move( created ).value();
                }
                return m_owned.get();
            }
            result<void> run( function_ref<void( rhi::command_context& )> record ) override { return run_one_frame( *m_owned, record ); }

        private:
            std::unique_ptr<rhi::device> m_owned;
        };

        class gpu_environment_baker final : public environment_baker
        {
        public:
            gpu_environment_baker( std::filesystem::path shader_directory, std::unique_ptr<gpu_runner> runner )
                : m_shader_directory( std::move( shader_directory ) ), m_runner( std::move( runner ) )
            {
            }

            u64 version() override
            {
                if( !m_version )
                {
                    fnv1a64 hash;
                    for( const std::string_view name : { "ne_cook.environment_downsample.cs", "ne_cook.environment_prefilter.cs",
                                                         "ne_cook.environment_bc6h.cs", "ne_cook.environment_sh.cs" } )
                    {
                        const auto code = platform::read_file( m_shader_directory / std::format( "{}.cso", name ) );
                        hash.update( code ? std::span<const std::byte>( code.value() ) : std::span<const std::byte>() );
                    }
                    m_version = hash.value();
                }
                return *m_version;
            }

            result<baked_environment> bake( const panorama_image& panorama, const environment_bake_settings& settings ) override
            {
                if( const auto e = settings_error( panorama, settings ) )
                {
                    return make_error( *e );
                }
                if( auto r = prepare(); !r )
                {
                    return r.error();
                }
                const panorama_layout levels = panorama_layout::of( panorama.width, panorama.height );
                const cube_layout layout = cube_layout::of( settings.face_size );
                const u32 sh_groups = groups( sh_grid_width ) * groups( sh_grid_height );
                auto buffers = create_buffers( panorama, levels, layout, sh_groups );
                if( !buffers )
                {
                    return buffers.error();
                }
                const bake_buffers& b = buffers.value();
                const shader::environment_panorama source{ .buffer = m_device->bindless_index( b.panorama.gpu.get() ),
                                                           .width = levels.width,
                                                           .height = levels.height,
                                                           .mips = levels.mips };

                const auto ran = m_runner->run( [ & ]( rhi::command_context& ctx ) {
                    for( const readable_buffer* buffer : { &b.panorama, &b.texels, &b.blocks, &b.partials } )
                    {
                        ctx.barrier( buffer->gpu.get(), rhi::resource_state::common, rhi::resource_state::unordered_access );
                    }
                    record_downsample( ctx, b, source );
                    ctx.barrier( b.panorama.gpu.get(), rhi::resource_state::unordered_access, rhi::resource_state::compute_shader_resource );
                    record_prefilter( ctx, b, source, layout, settings.sample_count );
                    ctx.uav_barrier( b.texels.gpu.get() );
                    record_bc6h( ctx, b, layout, settings.high_quality );
                    record_sh( ctx, b, source );
                    read_back( ctx, b.blocks );
                    read_back( ctx, b.partials );
                } );
                if( !ran )
                {
                    return ran.error();
                }

                baked_environment out{ .face_size = layout.face_size, .mip_count = layout.mip_count };
                out.cube = reorder_cube( m_device->mapped_data( b.blocks.readback.get() ), layout );
                out.sh = irradiance_sh( m_device->mapped_data( b.partials.readback.get() ), sh_groups );
                return out;
            }

            result<std::vector<std::byte>> bake_brdf_lut() override
            {
                if( auto r = prepare(); !r )
                {
                    return r.error();
                }
                constexpr u32 size = lut_format::size;
                auto table = make_buffer( u64{ size } * size * 2 * sizeof( float ), true, "ne_cook.brdf_lut" );   // float2
                if( !table )
                {
                    return table.error();
                }
                const auto ran = m_runner->run( [ & ]( rhi::command_context& ctx ) {
                    const rhi::buffer_handle outputs[] = { table->gpu.get() };
                    ctx.barrier( table->gpu.get(), rhi::resource_state::common, rhi::resource_state::unordered_access );
                    ctx.set_pipeline( m_brdf_lut.get() );
                    ctx.set_constants( shader::brdf_lut_constants{ .size = size, .sample_count = lut_format::sample_count } );
                    ctx.set_unordered_access( outputs );
                    ctx.dispatch( groups( size ), groups( size ) );
                    read_back( ctx, table.value() );
                } );
                if( !ran )
                {
                    return ran.error();
                }

                const std::byte* source = m_device->mapped_data( table->readback.get() );
                std::vector<std::byte> out( lut_format::file_size );
                for( std::size_t i = 0; i < std::size_t{ size } * size * 2; ++i )
                {
                    const u16 half = to_half( float_at( source, i ) );
                    std::memcpy( out.data() + i * sizeof( u16 ), &half, sizeof( u16 ) );
                }
                return out;
            }

        private:
            // デバイスとパイプライン
            result<void> prepare()
            {
                if( m_downsample )
                {
                    return {};
                }
                auto acquired = m_runner->device();
                if( !acquired )
                {
                    return acquired.error();
                }
                m_device = acquired.value();
                const struct
                {
                    rhi::unique_pipeline* pipeline;
                    std::string_view name;
                } shaders[] = { { &m_downsample, "ne_cook.environment_downsample.cs" },
                                { &m_prefilter, "ne_cook.environment_prefilter.cs" },
                                { &m_bc6h, "ne_cook.environment_bc6h.cs" },
                                { &m_sh, "ne_cook.environment_sh.cs" },
                                { &m_brdf_lut, "ne_cook.brdf_lut.cs" } };
                for( const auto& s : shaders )
                {
                    auto code = platform::read_file( m_shader_directory / std::format( "{}.cso", s.name ) );
                    if( !code )
                    {
                        return make_error( std::format( "環境のベイクのシェーダーを読めません: {}", code.error().message ) );
                    }
                    auto pipeline = rhi::adopt( *m_device, m_device->create_compute_pipeline( { .compute_shader = code.value(), .debug_name = s.name } ) );
                    if( !pipeline )
                    {
                        return pipeline.error();
                    }
                    *s.pipeline = std::move( pipeline ).value();
                }
                return {};
            }

            // シェーダーが書くバッファ(readable なら読み戻し先も。initial は先頭に送る中身)
            result<readable_buffer> make_buffer( u64 size, bool readable, std::string_view name, rhi::buffer_usage usage = rhi::buffer_usage::unordered_access,
                                                 std::span<const std::byte> initial = {} )
            {
                readable_buffer out{ .size = size };
                auto gpu = rhi::adopt( *m_device, m_device->create_buffer( { .size = size, .usage = usage, .debug_name = name }, initial ) );
                if( !gpu )
                {
                    return gpu.error();
                }
                out.gpu = std::move( gpu ).value();
                if( readable )
                {
                    const std::string readback_name = std::format( "{}.readback", name );
                    auto readback = rhi::adopt( *m_device, m_device->create_buffer( { .size = size,
                                                                                     .usage = rhi::buffer_usage::none,
                                                                                     .memory = rhi::memory_type::readback,
                                                                                     .debug_name = readback_name } ) );
                    if( !readback )
                    {
                        return readback.error();
                    }
                    out.readback = std::move( readback ).value();
                }
                return out;
            }

            result<bake_buffers> create_buffers( const panorama_image& source, const panorama_layout& panorama, const cube_layout& layout, u32 sh_groups )
            {
                const std::vector<u16> mip0 = to_rgba16f( source.rgb );
                auto levels = make_buffer( panorama.texel_count * 8, false, "ne_cook.environment.panorama",
                                           rhi::buffer_usage::unordered_access | rhi::buffer_usage::shader_resource, std::as_bytes( std::span( mip0 ) ) );
                auto texels = make_buffer( u64{ layout.texel_count } * 8, false, "ne_cook.environment.texels" );
                auto blocks = make_buffer( u64{ layout.block_count } * 16, true, "ne_cook.environment.blocks" );
                auto partials = make_buffer( u64{ sh_groups } * shader::environment_sh_floats * sizeof( float ), true, "ne_cook.environment.sh" );
                for( const auto* made : { &levels, &texels, &blocks, &partials } )
                {
                    if( !*made )
                    {
                        return made->error();
                    }
                }
                return bake_buffers{ .panorama = std::move( levels ).value(),
                                     .texels = std::move( texels ).value(),
                                     .blocks = std::move( blocks ).value(),
                                     .partials = std::move( partials ).value() };
            }

            // mip 1 から順に、1 つ前の mip から作る
            void record_downsample( rhi::command_context& ctx, const bake_buffers& b, const shader::environment_panorama& source )
            {
                const rhi::buffer_handle outputs[] = { b.panorama.gpu.get() };
                ctx.set_pipeline( m_downsample.get() );
                for( u32 mip = 1; mip < source.mips; ++mip )
                {
                    ctx.set_constants( shader::environment_downsample_constants{ .panorama = source, .mip = mip } );
                    ctx.set_unordered_access( outputs );
                    ctx.dispatch( groups( mip_size( source.width, mip ) ), groups( mip_size( source.height, mip ) ) );
                    ctx.uav_barrier( b.panorama.gpu.get() );
                }
            }

            // mip どうしは別の場所に書くので、間にバリアは要らない
            void record_prefilter( rhi::command_context& ctx, const bake_buffers& b, const shader::environment_panorama& source,
                                   const cube_layout& layout, u32 sample_count )
            {
                const rhi::buffer_handle outputs[] = { b.texels.gpu.get() };
                ctx.set_pipeline( m_prefilter.get() );
                for( u32 mip = 0; mip < layout.mip_count; ++mip )
                {
                    ctx.set_constants( shader::environment_prefilter_constants{ .panorama = source,
                                                                                .face_size = layout.size( mip ),
                                                                                .mip = mip,
                                                                                .mip_count = layout.mip_count,
                                                                                .sample_count = sample_count,
                                                                                .texel_offset = layout.texel_offsets[ mip ] } );
                    ctx.set_unordered_access( outputs );
                    ctx.dispatch( groups( layout.size( mip ) ), groups( layout.size( mip ) ), ef::face_count );
                }
            }

            void record_bc6h( rhi::command_context& ctx, const bake_buffers& b, const cube_layout& layout, bool high_quality )
            {
                const rhi::buffer_handle outputs[] = { b.texels.gpu.get(), b.blocks.gpu.get() };
                ctx.set_pipeline( m_bc6h.get() );
                for( u32 mip = 0; mip < layout.mip_count; ++mip )
                {
                    ctx.set_constants( shader::environment_bc6h_constants{ .face_size = layout.size( mip ),
                                                                           .texel_offset = layout.texel_offsets[ mip ],
                                                                           .block_offset = layout.block_offsets[ mip ],
                                                                           .quality = high_quality ? 1u : 0u } );
                    ctx.set_unordered_access( outputs );
                    ctx.dispatch( groups( layout.blocks( mip ) ), groups( layout.blocks( mip ) ), ef::face_count );
                }
            }

            void record_sh( rhi::command_context& ctx, const bake_buffers& b, const shader::environment_panorama& source )
            {
                const u32 grid_mip = std::min( static_cast<u32>( std::bit_width( std::max( source.width / sh_grid_width, 1u ) ) ) - 1, source.mips - 1 );
                const rhi::buffer_handle outputs[] = { b.partials.gpu.get() };
                ctx.set_pipeline( m_sh.get() );
                ctx.set_constants(
                    shader::environment_sh_constants{ .panorama = source, .grid_width = sh_grid_width, .grid_height = sh_grid_height, .grid_mip = grid_mip } );
                ctx.set_unordered_access( outputs );
                ctx.dispatch( groups( sh_grid_width ), groups( sh_grid_height ) );
            }

            static void read_back( rhi::command_context& ctx, const readable_buffer& buffer )
            {
                ctx.barrier( buffer.gpu.get(), rhi::resource_state::unordered_access, rhi::resource_state::copy_source );
                ctx.copy_buffer( buffer.readback.get(), 0, buffer.gpu.get(), 0, buffer.size );
            }

            std::filesystem::path m_shader_directory;
            std::optional<u64> m_version;
            std::unique_ptr<gpu_runner> m_runner;   // デバイスを持つことがあるので、パイプラインより先に作り、後に壊す
            rhi::device* m_device = nullptr;
            rhi::unique_pipeline m_downsample;
            rhi::unique_pipeline m_prefilter;
            rhi::unique_pipeline m_bc6h;
            rhi::unique_pipeline m_sh;
            rhi::unique_pipeline m_brdf_lut;
        };
    }

    std::unique_ptr<environment_baker> make_gpu_environment_baker( std::filesystem::path shader_directory, std::unique_ptr<gpu_runner> runner )
    {
        if( !runner )
        {
            runner = std::make_unique<device_runner>();
        }
        return std::make_unique<gpu_environment_baker>( std::move( shader_directory ), std::move( runner ) );
    }

    std::unique_ptr<gpu_runner> make_frame_runner( rhi::device& device ) { return std::make_unique<frame_runner>( device ); }
}
