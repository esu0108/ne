#include "support/fake_rhi.h"
#include "support/fake_platform.h"

#include <algorithm>
#include <cstring>
#include <format>

namespace ne::rhi
{
    namespace
    {
        constexpr u64 placement_granularity = 65536;

        u64 align_up( u64 value, u64 alignment ) noexcept { return ( value + alignment - 1 ) / alignment * alignment; }

        u64 bytes_per_pixel( format value ) noexcept
        {
            switch( value )
            {
            case format::r16g16b16a16_float: return 8;
            case format::r8_unorm: return 1;
            case format::r16_float: return 2;
            default: return 4;
            }
        }

        const char* load_name( load_op load ) noexcept
        {
            switch( load )
            {
            case load_op::clear: return "(clear)";
            case load_op::discard: return "(discard)";
            case load_op::load: return "(load)";
            }
            return "";
        }
    }

    std::string fake_name( texture_handle texture ) { return std::format( "T{}", texture.value() ); }
    std::string fake_name( buffer_handle buffer ) { return std::format( "B{}", buffer.value() ); }
    std::string fake_name( acceleration_structure_handle structure ) { return std::format( "AS{}", structure.value() ); }

    std::string fake_name( resource_state state )
    {
        static constexpr std::pair<resource_state, const char*> names[] = {
            { resource_state::copy_dest, "copy_dest" },     { resource_state::copy_source, "copy_src" },
            { resource_state::shader_resource, "srv" },     { resource_state::index_buffer, "index" },
            { resource_state::unordered_access, "uav" },    { resource_state::indirect_argument, "indirect" },
            { resource_state::render_target, "rt" },        { resource_state::depth_write, "dw" },
            { resource_state::depth_read, "dr" },           { resource_state::compute_shader_resource, "csr" },
            { resource_state::resolve_source, "rs" },       { resource_state::resolve_dest, "rd" },
        };
        std::string text;
        for( const auto& [ flag, name ] : names )
        {
            if( has_flag( state, flag ) )
            {
                text += text.empty() ? "" : "|";
                text += name;
            }
        }
        return text.empty() ? "common" : text;
    }

    // =========================================================================
    // device::impl: 記録
    // =========================================================================

    void device::impl::record( const command_context::impl& context, std::string line )
    {
        log.push_back( context.compute ? "C " + line : std::move( line ) );
    }

    bool device::impl::has( std::string_view line ) const { return find( line ) != std::string::npos; }

    int device::impl::count( std::string_view prefix ) const
    {
        return static_cast<int>(
            std::count_if( log.begin(), log.end(), [ & ]( const std::string& l ) { return l.starts_with( prefix ); } ) );
    }

    std::size_t device::impl::find( std::string_view line ) const
    {
        const auto it = std::find( log.begin(), log.end(), line );
        return it == log.end() ? std::string::npos : static_cast<std::size_t>( it - log.begin() );
    }

    std::size_t device::impl::find_prefix( std::string_view prefix ) const
    {
        const auto it = std::find_if( log.begin(), log.end(), [ & ]( const std::string& l ) { return l.starts_with( prefix ); } );
        return it == log.end() ? std::string::npos : static_cast<std::size_t>( it - log.begin() );
    }

    std::string device::impl::dump() const
    {
        std::string text;
        for( const std::string& line : log )
        {
            text += "    " + line + "\n";
        }
        return text;
    }

    u32 device::impl::new_handle()
    {
        return next_handle++;
    }

    // =========================================================================
    // device
    // =========================================================================

    result<std::unique_ptr<device>> device::create( const device_desc& )
    {
        auto state = std::make_unique<impl>();
        state->graphics_impl.owner = state.get();
        state->compute_impl.owner = state.get();
        state->compute_impl.compute = true;
        state->caps.adapter_name = "ne fake device";
        return std::unique_ptr<device>( new device( std::move( state ) ) );
    }

    device::device( std::unique_ptr<impl> device_impl ) : m_impl( std::move( device_impl ) ) {}
    device::~device() = default;

    const device_caps& device::caps() const noexcept { return m_impl->caps; }

    result<std::unique_ptr<swap_chain>> device::create_swap_chain( const swap_chain_desc& desc )
    {
        auto state = std::make_unique<swap_chain::impl>();
        state->width = desc.width;
        state->height = desc.height;
        state->view_format = desc.view_format;
        state->vsync = desc.vsync;
        state->hdr_requested = desc.hdr;
        return std::make_unique<swap_chain>( std::move( state ) );
    }

    result<pipeline_handle> device::create_graphics_pipeline( const graphics_pipeline_desc& desc )
    {
        if( desc.vertex_shader.empty() )
        {
            return make_error( "fake rhi: 頂点シェーダーがありません" );
        }
        std::scoped_lock lock( m_impl->mutex );
        ++m_impl->live_pipelines;
        const pipeline_handle handle( m_impl->new_handle(), 0 );
        m_impl->pipeline_names[ handle.value() ] = desc.debug_name;
        m_impl->pipeline_samples[ handle.value() ] = desc.sample_count;
        return handle;
    }

    result<pipeline_handle> device::create_compute_pipeline( const compute_pipeline_desc& desc )
    {
        if( desc.compute_shader.empty() )
        {
            return make_error( "fake rhi: コンピュートシェーダーがありません" );
        }
        std::scoped_lock lock( m_impl->mutex );
        ++m_impl->live_pipelines;
        const pipeline_handle handle( m_impl->new_handle(), 0 );
        m_impl->pipeline_names[ handle.value() ] = desc.debug_name;
        return handle;
    }

    void device::destroy( pipeline_handle pipeline )
    {
        std::scoped_lock lock( m_impl->mutex );
        --m_impl->live_pipelines;
        m_impl->pipeline_names.erase( pipeline.value() );
        m_impl->pipeline_samples.erase( pipeline.value() );
    }

    result<command_signature_handle> device::create_command_signature( const command_signature_desc& desc )
    {
        std::scoped_lock lock( m_impl->mutex );
        const command_signature_handle handle( m_impl->new_handle(), 0 );
        m_impl->command_signatures[ handle.value() ] = desc.stride;
        return handle;
    }

    void device::destroy( command_signature_handle signature )
    {
        std::scoped_lock lock( m_impl->mutex );
        m_impl->command_signatures.erase( signature.value() );
    }

    result<buffer_handle> device::create_buffer( const buffer_desc& desc, std::span<const std::byte> initial_data )
    {
        if( initial_data.size() > desc.size )
        {
            return make_error( "fake rhi: 初期データがバッファより大きい" );
        }
        std::scoped_lock lock( m_impl->mutex );
        const buffer_handle handle( m_impl->new_handle(), 0 );
        impl::buffer_record& record = m_impl->buffers[ handle.value() ];
        record.size = desc.size;
        record.usage = desc.usage;
        record.memory = desc.memory;
        record.name = desc.debug_name;
        record.state = desc.memory == memory_type::readback ? resource_state::copy_dest : resource_state::common;   // readback はずっと copy_dest
        record.data.assign( desc.size, std::byte{ 0 } );
        std::copy( initial_data.begin(), initial_data.end(), record.data.begin() );
        return handle;
    }

    void device::destroy( buffer_handle buffer )
    {
        std::scoped_lock lock( m_impl->mutex );
        if( m_impl->buffers.erase( buffer.value() ) == 0 )
        {
            m_impl->errors.push_back( std::format( "破棄済みか無効なバッファ {} を destroy した", fake_name( buffer ) ) );
        }
    }

    u32 device::bindless_index( buffer_handle buffer ) const noexcept { return buffer.value(); }
    u32 device::bindless_index( texture_handle texture ) const noexcept { return 1000 + texture.value(); }

    bool device::supports_sample_count( format, u32 count ) const noexcept
    {
        return count == 1 || ( is_valid_sample_count( count ) && count <= m_impl->max_sample_count );
    }

    texture_desc device::texture_description( texture_handle texture ) const noexcept
    {
        std::scoped_lock lock( m_impl->mutex );
        const auto it = m_impl->textures.find( texture.value() );
        return it == m_impl->textures.end() ? texture_desc{} : it->second.desc;
    }

    resource_state device::texture_initial_state( const texture_desc& desc ) noexcept
    {
        if( has_flag( desc.usage, texture_usage::depth_stencil ) )
        {
            return resource_state::depth_write;
        }
        if( has_flag( desc.usage, texture_usage::render_target ) )
        {
            return resource_state::render_target;
        }
        return resource_state::common;
    }

    indirect_index_buffer_view device::index_buffer_view( buffer_handle buffer ) const noexcept
    {
        const u64 address = 0x10000ull * buffer.value();
        return { { static_cast<u32>( address ), static_cast<u32>( address >> 32 ), 4096, 42 } };
    }

    std::byte* device::mapped_data( buffer_handle buffer ) const noexcept
    {
        std::scoped_lock lock( m_impl->mutex );
        const auto it = m_impl->buffers.find( buffer.value() );
        return it == m_impl->buffers.end() ? nullptr : it->second.data.data();
    }

    result<texture_handle> device::create_texture( const texture_desc& desc, std::span<const texture_subresource_data> initial_data )
    {
        const bool cube = desc.dimension == texture_dimension::cube;
        if( cube && ( desc.array_size != 6 || desc.usage != texture_usage::shader_resource ) )
        {
            return make_error( "fake rhi: キューブマップは array_size = 6 で、シェーダーから読むだけ" );
        }
        const std::size_t subresources = std::size_t{ std::max( desc.mip_levels, 1u ) } * std::max( desc.array_size, 1u );
        if( is_block_compressed( desc.texture_format ) && initial_data.size() != subresources )
        {
            return make_error( "fake rhi: ブロック圧縮のテクスチャは全スライス・全 mip の初期データが必要" );
        }
        if( !initial_data.empty() && initial_data.size() != subresources )
        {
            return make_error( "fake rhi: 初期データはスライスごとの全 mip 分" );
        }
        if( const std::optional<std::string_view> error = sample_count_error( desc ) )
        {
            return make_error( std::format( "fake rhi: {}", *error ) );
        }
        if( !supports_sample_count( desc.texture_format, desc.sample_count ) || ( desc.sample_count > 1 && !initial_data.empty() ) )
        {
            return make_error( "fake rhi: 対応していない見本の数か、MSAA のテクスチャに初期データ" );
        }
        std::scoped_lock lock( m_impl->mutex );
        const texture_handle handle( m_impl->new_handle(), 0 );
        impl::texture_record& record = m_impl->textures[ handle.value() ];
        record.desc = desc;
        record.name = desc.debug_name;
        record.desc.debug_name = record.name;
        record.initial_data_count = static_cast<u32>( initial_data.size() );
        record.state = texture_initial_state( desc );
        m_impl->log.push_back( "create " + fake_name( handle ) + ( desc.memory ? std::format( " @{}", desc.memory_offset ) : "" ) );
        return handle;
    }

    void device::destroy( texture_handle texture )
    {
        std::scoped_lock lock( m_impl->mutex );
        if( m_impl->textures.erase( texture.value() ) == 0 )
        {
            m_impl->errors.push_back( std::format( "破棄済みか無効なテクスチャ {} を destroy した", fake_name( texture ) ) );
        }
        m_impl->log.push_back( "destroy " + fake_name( texture ) );
    }

    memory_requirements device::texture_memory_requirements( const texture_desc& desc ) const
    {
        const u64 size = u64{ desc.width } * desc.height * bytes_per_pixel( desc.texture_format ) * std::max( desc.array_size, 1u ) *
                         std::max( desc.sample_count, 1u );
        const bool target = has_flag( desc.usage, texture_usage::render_target ) || has_flag( desc.usage, texture_usage::depth_stencil );
        return { align_up( size, placement_granularity ), placement_granularity,
                 target ? memory_category::render_targets : memory_category::textures };
    }

    memory_requirements device::buffer_memory_requirements( const buffer_desc& desc ) const
    {
        return { align_up( desc.size, placement_granularity ), placement_granularity, memory_category::buffers };
    }

    result<memory_handle> device::create_memory( u64 size, memory_category category, std::string_view )
    {
        std::scoped_lock lock( m_impl->mutex );
        ++m_impl->live_memories;
        m_impl->log.push_back( std::format( "memory {} {}", static_cast<int>( category ), size ) );
        return memory_handle( m_impl->new_handle(), 0 );
    }

    void device::destroy( memory_handle )
    {
        std::scoped_lock lock( m_impl->mutex );
        --m_impl->live_memories;
        m_impl->log.push_back( "destroy memory" );
    }

    // ---- レイトレーシング

    namespace
    {
        u64 fake_structure_size( u64 elements ) noexcept { return 64 * elements + 256; }

        acceleration_structure_sizes fake_sizes( const device_caps& caps, u64 elements ) noexcept
        {
            if( !caps.inline_raytracing() )
            {
                return {};
            }
            return { .structure = fake_structure_size( elements ), .scratch = fake_structure_size( elements ) / 2, .update_scratch = fake_structure_size( elements ) / 4 };
        }

        u64 triangle_count( const blas_desc& desc ) noexcept
        {
            u64 triangles = 0;
            for( const blas_geometry& g : desc.geometries )
            {
                triangles += g.index_count / 3;
            }
            return triangles;
        }
    }

    acceleration_structure_sizes device::blas_sizes( const blas_desc& desc ) const { return fake_sizes( m_impl->caps, triangle_count( desc ) ); }

    acceleration_structure_sizes device::tlas_sizes( u32 instance_count, acceleration_structure_flags ) const
    {
        return fake_sizes( m_impl->caps, instance_count );
    }

    result<acceleration_structure_handle> device::create_acceleration_structure( const acceleration_structure_desc& desc )
    {
        if( !m_impl->caps.inline_raytracing() )
        {
            return make_error( "fake rhi: レイトレーシングに対応していない(caps.raytracing_tier / shader_model)" );
        }
        if( desc.size == 0 )
        {
            return make_error( "fake rhi: 加速構造の大きさが 0" );
        }
        std::scoped_lock lock( m_impl->mutex );
        const acceleration_structure_handle handle( m_impl->new_handle(), 0 );
        m_impl->acceleration_structures[ handle.value() ] = { .kind = desc.kind, .size = desc.size, .name = std::string( desc.debug_name ) };
        return handle;
    }

    void device::destroy( acceleration_structure_handle structure )
    {
        std::scoped_lock lock( m_impl->mutex );
        if( m_impl->acceleration_structures.erase( structure.value() ) == 0 )
        {
            m_impl->errors.push_back( std::format( "破棄済みか無効な加速構造 {} を destroy した", fake_name( structure ) ) );
        }
    }

    u64 device::acceleration_structure_address( acceleration_structure_handle structure ) const noexcept
    {
        std::scoped_lock lock( m_impl->mutex );
        return m_impl->acceleration_structures.contains( structure.value() ) ? u64{ structure.value() } << 32 : 0;
    }

    u32 device::bindless_index( acceleration_structure_handle structure ) const noexcept
    {
        std::scoped_lock lock( m_impl->mutex );
        const auto it = m_impl->acceleration_structures.find( structure.value() );
        return it != m_impl->acceleration_structures.end() && it->second.kind == acceleration_structure_kind::top_level ? 2000 + structure.value()
                                                                                                                         : invalid_bindless_index;
    }

    command_context& device::begin_frame()
    {
        m_impl->in_frame = true;
        m_impl->graphics_impl.bound_constant_buffers = {};
        m_impl->compute_impl.bound_constant_buffers = {};
        m_impl->graphics_impl.view_constants = 0;
        m_impl->compute_impl.view_constants = 0;
        m_impl->uploaded_constants.clear();
        std::ranges::fill( m_impl->pipeline_view_constants, 0u );
        m_impl->timers_used = 0;
        return m_impl->graphics;
    }

    void device::end_frame()
    {
        for( auto& [ handle, buffer ] : m_impl->buffers )
        {
            if( buffer.memory != memory_type::readback )
            {
                buffer.state = resource_state::common;   // 送信の完了で common に戻る
            }
        }
        ++m_impl->frame_number;
        m_impl->in_frame = false;
    }

    std::map<std::string, std::vector<std::byte>, std::less<>> device::impl::view_constants_by_pipeline() const
    {
        std::map<std::string, std::vector<std::byte>, std::less<>> found;
        for( u32 pipeline = 0; pipeline < pipeline_view_constants.size(); ++pipeline )
        {
            const u32 upload = pipeline_view_constants[ pipeline ];
            const auto named = pipeline_names.find( pipeline );
            if( upload != 0 && upload <= uploaded_constants.size() && named != pipeline_names.end() )
            {
                found[ named->second ] = uploaded_constants[ upload - 1 ];
            }
        }
        return found;
    }

    frame_constants device::upload_constants( std::span<const std::byte> data )
    {
        m_impl->uploaded_constants.emplace_back( data.begin(), data.end() );
        m_impl->view_constant_bytes += data.size();
        return { .address = m_impl->uploaded_constants.size(), .size = static_cast<u32>( data.size() ) };
    }

    command_context& device::compute_context()
    {
        m_impl->log.push_back( "open C" );
        return m_impl->compute;
    }

    u64 device::submit( queue_type queue )
    {
        const bool compute = queue == queue_type::compute;
        for( auto& [ handle, buffer ] : m_impl->buffers )
        {
            if( buffer.compute == compute && buffer.memory != memory_type::readback )
            {
                buffer.state = resource_state::common;
            }
        }
        ( compute ? m_impl->compute_impl : m_impl->graphics_impl ).bound_constant_buffers = {};   // 次は新しいリスト
        m_impl->log.push_back( compute ? "submit C" : "submit G" );
        return ++m_impl->signals[ compute ? 1 : 0 ];
    }

    void device::queue_wait( queue_type waiter, queue_type, u64 value )
    {
        m_impl->log.push_back( std::format( "{} {}", waiter == queue_type::compute ? "wait C<-G" : "wait G<-C", value ) );
    }

    bool device::lost() const noexcept
    {
        return m_impl->lost;
    }

    void* device::native_device() const noexcept { return nullptr; }   // D3D12 のデバイスは無い

    driver_optimization_state device::set_driver_optimization( driver_optimization ) { return driver_optimization_state::unsupported; }

    u64 device::frame_number() const noexcept { return m_impl->frame_number; }

    gpu_timer_results device::timer_results() const noexcept
    {
        const u64 frame = m_impl->frame_number >= frames_in_flight ? m_impl->frame_number - frames_in_flight : ~0ull;
        impl& d = *m_impl;
        if( d.timer_begin_ms.size() == d.timer_milliseconds.size() )
        {
            return { frame, d.timer_milliseconds, d.timer_begin_ms };
        }
        d.computed_begin_ms.assign( d.timer_milliseconds.size(), 0.0f );
        float at = 0.0f;
        for( std::size_t i = 1; i < d.timer_milliseconds.size(); ++i )
        {
            d.computed_begin_ms[ i ] = at;
            at += d.timer_milliseconds[ i ];
        }
        return { frame, d.timer_milliseconds, d.computed_begin_ms };
    }

    double device::gpu_frame_time_ms() const noexcept
    {
        return m_impl->timer_milliseconds.empty() ? 0.0 : m_impl->timer_milliseconds[ 0 ];
    }

    void device::wait_idle() {}

    // =========================================================================
    // swap_chain
    // =========================================================================

    swap_chain::swap_chain( std::unique_ptr<impl> swap_chain_impl ) : m_impl( std::move( swap_chain_impl ) ) {}
    swap_chain::~swap_chain() = default;
    u32 swap_chain::width() const noexcept { return m_impl->width; }
    u32 swap_chain::height() const noexcept { return m_impl->height; }
    format swap_chain::view_format() const noexcept { return m_impl->view_format; }
    u32 swap_chain::bindless_index() const noexcept { return 900; }
    void swap_chain::set_vsync( bool enabled ) noexcept
    {
        m_impl->vsync = enabled;
        m_impl->vsync_changes.push_back( enabled );
    }
    bool swap_chain::vsync() const noexcept { return m_impl->vsync; }
    void swap_chain::set_hdr( bool enabled ) noexcept { m_impl->hdr_requested = enabled; }
    bool swap_chain::hdr_requested() const noexcept { return m_impl->hdr_requested; }
    bool swap_chain::hdr() const noexcept { return m_impl->hdr; }
    result<bool> swap_chain::update_display() { return false; }
    const display_info& swap_chain::display() const noexcept { return m_impl->display; }

    result<void> swap_chain::resize( u32 pixel_width, u32 pixel_height )
    {
        if( m_impl->fail_resize )
        {
            test::allow_message_loop_to_end();   // 描画が止まるので、メインスレッドのループも終える
            return make_error( "偽のスワップチェーン: リサイズに失敗しました" );
        }
        m_impl->width = pixel_width;
        m_impl->height = pixel_height;
        return {};
    }

    // =========================================================================
    // command_context
    // =========================================================================

    namespace
    {
        // テクスチャの見本の数(バックバッファと無効なハンドルは 1)
        u32 samples_of( const device::impl& owner, texture_handle texture )
        {
            const auto it = owner.textures.find( texture.value() );
            return it == owner.textures.end() ? 1u : std::max( it->second.desc.sample_count, 1u );
        }

        // 描く命令: 今のパイプラインの見本の数が、描く先の見本の数と同じか(D3D12 のデバッグレイヤーと同じ確認)
        void check_draw_samples( device::impl& owner, const command_context::impl& context, std::string_view command )
        {
            const auto it = owner.pipeline_samples.find( context.pipeline );
            if( it != owner.pipeline_samples.end() && context.pass_samples != 0 && it->second != context.pass_samples )
            {
                owner.errors.push_back( std::format( "{}: パイプライン {} の見本の数 {} が描く先の {} と違います", command,
                                                     owner.pipeline_names[ context.pipeline ], it->second, context.pass_samples ) );
            }
        }
    }

    void command_context::begin_render_pass( const render_pass_desc& desc )
    {
        device::impl& owner = *m_impl.owner;
        m_impl.pass_samples = 0;
        const auto add_target = [ & ]( u32 samples ) {
            if( m_impl.pass_samples != 0 && m_impl.pass_samples != samples )
            {
                owner.errors.push_back( "begin_render_pass: 描く先の見本の数がそろっていません" );
            }
            m_impl.pass_samples = samples;
        };
        for( const color_attachment& color : desc.colors )
        {
            add_target( color.target.back_buffer_of() ? 1u : samples_of( owner, color.target.texture() ) );
        }
        if( desc.depth.texture )
        {
            add_target( samples_of( owner, desc.depth.texture ) );
        }
        std::string line = "begin";
        for( const color_attachment& color : desc.colors )
        {
            line += " " + ( color.target.back_buffer_of() ? std::string( "BB" ) : fake_name( color.target.texture() ) ) + load_name( color.load ) +
                    ( color.raw_view ? "(raw)" : "" );
        }
        if( desc.depth.texture )
        {
            line += " depth " + fake_name( desc.depth.texture );
            if( desc.depth.array_slice != 0 )
            {
                line += std::format( " slice {}", desc.depth.array_slice );
            }
        }
        m_impl.owner->record( m_impl, std::move( line ) );
    }

    void command_context::end_render_pass()
    {
        m_impl.pass_samples = 0;
        m_impl.owner->record( m_impl, "end" );
    }

    void command_context::set_viewport( const viewport& area )
    {
        m_impl.owner->record( m_impl, std::format( "viewport {} {} {} {}", area.x, area.y, area.width, area.height ) );
    }

    namespace
    {
        // 定数バッファの格納先(0: 描画のパイプライン、1: compute のパイプライン。ルート引数は別々)
        std::size_t constant_slot( const device::impl& owner, u32 pipeline ) { return owner.pipeline_samples.contains( pipeline ) ? 0 : 1; }
    }

    void command_context::set_pipeline( pipeline_handle pipeline )
    {
        m_impl.pipeline = pipeline.value();
        const std::vector<std::byte>& bound = m_impl.bound_constant_buffers[ constant_slot( *m_impl.owner, m_impl.pipeline ) ];
        if( !bound.empty() )
        {
            m_impl.owner->last_constant_buffers[ m_impl.owner->pipeline_names[ m_impl.pipeline ] ] = bound;
        }
        if( m_impl.view_constants != 0 )
        {
            std::vector<u32>& recorded = m_impl.owner->pipeline_view_constants;
            if( recorded.size() <= m_impl.pipeline )
            {
                recorded.resize( m_impl.pipeline + 1, 0u );
            }
            recorded[ m_impl.pipeline ] = m_impl.view_constants;
        }
    }

    void command_context::set_constants( std::span<const u32> values, u32 offset )
    {
        std::vector<u32>& recorded = m_impl.owner->last_constants[ m_impl.owner->pipeline_names[ m_impl.pipeline ] ];
        recorded.assign( offset, 0u );
        recorded.insert( recorded.end(), values.begin(), values.end() );
        m_impl.owner->root_constant_bytes += values.size_bytes();
    }

    void command_context::set_constant_buffer( std::span<const std::byte> data )
    {
        device::impl& owner = *m_impl.owner;
        m_impl.bound_constant_buffers[ constant_slot( owner, m_impl.pipeline ) ].assign( data.begin(), data.end() );
        owner.last_constant_buffers[ owner.pipeline_names[ m_impl.pipeline ] ].assign( data.begin(), data.end() );
        owner.constant_buffer_bytes += data.size();
        ++owner.constant_buffer_sets;
    }

    void command_context::set_view_constants( frame_constants constants )
    {
        device::impl& owner = *m_impl.owner;
        if( constants.address == 0 || constants.address > owner.uploaded_constants.size() )
        {
            owner.errors.push_back( "set_view_constants: このフレームの upload_constants() の値ではありません" );
            return;
        }
        m_impl.view_constants = static_cast<u32>( constants.address );
        ++owner.view_constant_sets;
    }
    void command_context::set_index_buffer( buffer_handle ) {}
    void command_context::set_unordered_access( std::span<const buffer_handle> ) {}
    void command_context::set_unordered_access( std::span<const unordered_access_view> ) {}

    void command_context::barriers( std::span<const resource_barrier> list )
    {
        device::impl& owner = *m_impl.owner;
        for( const resource_barrier& b : list )
        {
            const std::string name = b.resource.back_buffer_of() ? std::string( "BB" )
                                     : b.resource.texture()      ? fake_name( b.resource.texture() )
                                                                 : fake_name( b.resource.buffer() );
            if( b.kind == resource_barrier::type::uav )
            {
                owner.record( m_impl, "uav " + name );
                continue;
            }
            if( b.kind == resource_barrier::type::aliasing )
            {
                owner.record( m_impl, "alias " + name );
                continue;
            }
            owner.record( m_impl, std::format( "barrier {} {}->{}", name, fake_name( b.before ), fake_name( b.after ) ) );

            // 遷移前の状態が、今の状態と一致するか(D3D12 のデバッグレイヤーと同じ確認)
            resource_state* state = nullptr;
            if( swap_chain* back_buffer = b.resource.back_buffer_of() )
            {
                state = &back_buffer->internal().state;
            }
            else if( const texture_handle texture = b.resource.texture() )
            {
                const auto it = owner.textures.find( texture.value() );
                state = it != owner.textures.end() ? &it->second.state : nullptr;
            }
            else if( const auto it = owner.buffers.find( b.resource.buffer().value() ); it != owner.buffers.end() )
            {
                state = &it->second.state;
                it->second.compute = m_impl.compute;
            }
            if( !state )
            {
                owner.errors.push_back( std::format( "存在しないリソース {} のバリア", name ) );
                continue;
            }
            if( *state != b.before )
            {
                owner.errors.push_back( std::format( "{} の遷移前の状態が {} ですが、今の状態は {} です", name, fake_name( b.before ),
                                                     fake_name( *state ) ) );
            }
            if( m_impl.compute && ( !is_compute_queue_state( b.before ) || !is_compute_queue_state( b.after ) ) )
            {
                owner.errors.push_back( std::format( "compute キューで {} を {}->{} に遷移した(compute キューでは使えない状態)", name,
                                                     fake_name( b.before ), fake_name( b.after ) ) );
            }
            *state = b.after;
        }
    }

    void command_context::barrier( buffer_handle buffer, resource_state before, resource_state after )
    {
        const resource_barrier b = resource_barrier::transition( buffer, before, after );
        barriers( std::span( &b, 1 ) );
    }

    void command_context::uav_barrier( buffer_handle buffer )
    {
        const resource_barrier b = resource_barrier::uav( buffer );
        barriers( std::span( &b, 1 ) );
    }

    void command_context::discard( texture_handle texture ) { m_impl.owner->record( m_impl, "discard " + fake_name( texture ) ); }

    void command_context::resolve( texture_handle dst, texture_handle src )
    {
        device::impl& owner = *m_impl.owner;
        owner.record( m_impl, std::format( "resolve {} <- {}", fake_name( dst ), fake_name( src ) ) );
        const auto destination = owner.textures.find( dst.value() );
        const auto source = owner.textures.find( src.value() );
        if( destination == owner.textures.end() || source == owner.textures.end() )
        {
            owner.errors.push_back( std::format( "resolve: 無効なテクスチャ {} <- {}", fake_name( dst ), fake_name( src ) ) );
            return;
        }
        const texture_desc& d = destination->second.desc;
        const texture_desc& s = source->second.desc;
        if( s.sample_count < 2 || d.sample_count != 1 || s.texture_format != d.texture_format || s.width != d.width || s.height != d.height )
        {
            owner.errors.push_back( std::format( "resolve: {} <- {} の見本の数・形式・大きさが合いません", fake_name( dst ), fake_name( src ) ) );
        }
        if( source->second.state != resource_state::resolve_source || destination->second.state != resource_state::resolve_dest )
        {
            owner.errors.push_back( std::format( "resolve: 状態が resolve_source / resolve_dest ではありません({} / {})",
                                                 fake_name( source->second.state ), fake_name( destination->second.state ) ) );
        }
    }

    namespace
    {
        // 加速構造を作るときの入力(シェーダーから読む状態)
        bool readable_input( const device::impl& owner, buffer_handle buffer ) noexcept
        {
            const auto it = owner.buffers.find( buffer.value() );
            return it != owner.buffers.end() &&
                   ( has_flag( it->second.state, resource_state::shader_resource ) || has_flag( it->second.state, resource_state::compute_shader_resource ) );
        }

        // 作業用のバッファ(unordered_access の状態で、大きさが足りる)
        bool usable_scratch( const device::impl& owner, buffer_handle buffer, u64 offset, u64 size ) noexcept
        {
            const auto it = owner.buffers.find( buffer.value() );
            return it != owner.buffers.end() && has_flag( it->second.usage, buffer_usage::unordered_access ) && it->second.state == resource_state::unordered_access &&
                   offset % acceleration_structure_alignment == 0 && offset + size <= it->second.size;
        }
    }

    void command_context::uav_barrier( acceleration_structure_handle structure )
    {
        device::impl& owner = *m_impl.owner;
        if( !owner.acceleration_structures.contains( structure.value() ) )
        {
            owner.errors.push_back( std::format( "uav_barrier: 無効な加速構造 {}", fake_name( structure ) ) );
        }
        owner.record( m_impl, "uav " + fake_name( structure ) );
    }

    void command_context::build_blas( acceleration_structure_handle dst, const blas_desc& desc, buffer_handle scratch, u64 scratch_offset )
    {
        device::impl& owner = *m_impl.owner;
        const auto it = owner.acceleration_structures.find( dst.value() );
        if( it == owner.acceleration_structures.end() || it->second.kind != acceleration_structure_kind::bottom_level || desc.geometries.empty() )
        {
            owner.errors.push_back( std::format( "build_blas: {} が BLAS でないか、三角形の組が空", fake_name( dst ) ) );
            return;
        }
        for( const blas_geometry& g : desc.geometries )
        {
            const auto vertices = owner.buffers.find( g.vertices.value() );
            const auto indices = owner.buffers.find( g.indices.value() );
            if( vertices == owner.buffers.end() || indices == owner.buffers.end() || g.index_count == 0 || g.index_count % 3 != 0 ||
                g.vertex_offset + u64{ g.vertex_count } * g.vertex_stride > vertices->second.size || g.index_offset + u64{ g.index_count } * 4 > indices->second.size )
            {
                owner.errors.push_back( std::format( "build_blas: {} の三角形の組が無効か範囲の外", it->second.name ) );
                return;
            }
            if( !readable_input( owner, g.vertices ) || !readable_input( owner, g.indices ) )
            {
                owner.errors.push_back( std::format( "build_blas: {} の頂点かインデックスが shader_resource ではない", it->second.name ) );
            }
        }
        const u64 triangles = triangle_count( desc );
        if( fake_structure_size( triangles ) > it->second.size || !usable_scratch( owner, scratch, scratch_offset, fake_structure_size( triangles ) / 2 ) )
        {
            owner.errors.push_back( std::format( "build_blas: {} か作業用のバッファが小さい(作業用は unordered_access の状態)", it->second.name ) );
        }
        it->second.built = true;
        it->second.geometries = static_cast<u32>( desc.geometries.size() );
        it->second.non_opaque = static_cast<u32>( std::ranges::count_if( desc.geometries, []( const blas_geometry& g ) { return !g.opaque; } ) );
        owner.record( m_impl, std::format( "build_blas {} {}", it->second.name, desc.geometries.size() ) );
    }

    void command_context::update_blas( acceleration_structure_handle dst, const blas_desc& desc, buffer_handle scratch, u64 scratch_offset )
    {
        device::impl& owner = *m_impl.owner;
        const auto it = owner.acceleration_structures.find( dst.value() );
        if( it == owner.acceleration_structures.end() || it->second.kind != acceleration_structure_kind::bottom_level || desc.geometries.empty() ||
            !it->second.built || !has_flag( desc.flags, acceleration_structure_flags::allow_update ) )
        {
            owner.errors.push_back( std::format( "update_blas: {} が作った BLAS でないか、三角形の組が空か、allow_update でない", fake_name( dst ) ) );
            return;
        }
        for( const blas_geometry& g : desc.geometries )
        {
            const auto vertices = owner.buffers.find( g.vertices.value() );
            if( vertices == owner.buffers.end() || g.vertex_offset + u64{ g.vertex_count } * g.vertex_stride > vertices->second.size )
            {
                owner.errors.push_back( std::format( "update_blas: {} の頂点が無効か範囲の外", it->second.name ) );
                return;
            }
            if( !readable_input( owner, g.vertices ) || !readable_input( owner, g.indices ) )
            {
                owner.errors.push_back( std::format( "update_blas: {} の頂点かインデックスが shader_resource ではない", it->second.name ) );
            }
        }
        if( !usable_scratch( owner, scratch, scratch_offset, fake_structure_size( triangle_count( desc ) ) / 4 ) )
        {
            owner.errors.push_back( std::format( "update_blas: {} の作業用のバッファが小さい(作業用は unordered_access の状態)", it->second.name ) );
        }
        owner.record( m_impl, std::format( "update_blas {} {}", it->second.name, desc.geometries.size() ) );
    }

    void command_context::build_tlas( acceleration_structure_handle dst, buffer_handle instances, u64 instance_offset, u32 instance_count,
                                      buffer_handle scratch, u64 scratch_offset, acceleration_structure_flags )
    {
        device::impl& owner = *m_impl.owner;
        const auto it = owner.acceleration_structures.find( dst.value() );
        const auto buffer = owner.buffers.find( instances.value() );
        if( it == owner.acceleration_structures.end() || it->second.kind != acceleration_structure_kind::top_level || buffer == owner.buffers.end() ||
            instance_offset % raytracing_instance_alignment != 0 || instance_offset + u64{ instance_count } * sizeof( raytracing_instance ) > buffer->second.size )
        {
            owner.errors.push_back( std::format( "build_tlas: {} が TLAS でないか、インスタンスの並びが範囲の外", fake_name( dst ) ) );
            return;
        }
        if( !readable_input( owner, instances ) )
        {
            owner.errors.push_back( std::format( "build_tlas: {} のインスタンスの並びが shader_resource ではない", it->second.name ) );
        }
        // インスタンスは作った BLAS を指すこと
        for( u32 i = 0; i < instance_count; ++i )
        {
            raytracing_instance instance;
            std::memcpy( &instance, buffer->second.data.data() + instance_offset + i * sizeof( raytracing_instance ), sizeof( instance ) );
            const auto blas = owner.acceleration_structures.find( static_cast<u32>( instance.blas_address >> 32 ) );
            if( ( instance.blas_address & 0xFFFFFFFFull ) != 0 || blas == owner.acceleration_structures.end() ||
                blas->second.kind != acceleration_structure_kind::bottom_level || !blas->second.built )
            {
                owner.errors.push_back( std::format( "build_tlas: {} のインスタンス {} が作った BLAS を指していない", it->second.name, i ) );
            }
        }
        if( fake_structure_size( instance_count ) > it->second.size || !usable_scratch( owner, scratch, scratch_offset, fake_structure_size( instance_count ) / 2 ) )
        {
            owner.errors.push_back( std::format( "build_tlas: {} か作業用のバッファが小さい(作業用は unordered_access の状態)", it->second.name ) );
        }
        it->second.built = true;
        it->second.instances = instance_count;
        owner.record( m_impl, std::format( "build_tlas {} {}", it->second.name, instance_count ) );
    }

    void command_context::update_buffer( buffer_handle dst, u64 dst_offset, std::span<const std::byte> data )
    {
        device::impl& owner = *m_impl.owner;
        const auto it = owner.buffers.find( dst.value() );
        if( it == owner.buffers.end() || dst_offset + data.size() > it->second.data.size() )
        {
            owner.errors.push_back( std::format( "update_buffer: {} の範囲外", fake_name( dst ) ) );
            return;
        }
        if( it->second.state != resource_state::copy_dest )
        {
            owner.errors.push_back( std::format( "update_buffer: {} が copy_dest ではありません({})", fake_name( dst ),
                                                 fake_name( it->second.state ) ) );
        }
        if( !data.empty() )
        {
            std::memcpy( it->second.data.data() + dst_offset, data.data(), data.size() );
        }
        owner.uploaded_bytes += data.size();
        owner.record( m_impl, "update " + fake_name( dst ) );
    }

    void command_context::copy_buffer( buffer_handle dst, u64 dst_offset, buffer_handle src, u64 src_offset, u64 size )
    {
        device::impl& owner = *m_impl.owner;
        const auto destination = owner.buffers.find( dst.value() );
        const auto source = owner.buffers.find( src.value() );
        if( destination == owner.buffers.end() || source == owner.buffers.end() ||
            dst_offset + size > destination->second.data.size() || src_offset + size > source->second.data.size() )
        {
            owner.errors.push_back( std::format( "copy_buffer: {} ← {} の範囲外", fake_name( dst ), fake_name( src ) ) );
            return;
        }
        if( destination->second.state != resource_state::copy_dest )
        {
            owner.errors.push_back( std::format( "copy_buffer: {} が copy_dest ではありません({})", fake_name( dst ),
                                                 fake_name( destination->second.state ) ) );
        }
        // 読み取りの状態は組み合わせられる(同じバージョンを別のパスがシェーダーからも読むと copy_source | shader_resource)
        if( source->second.memory == memory_type::gpu && !has_flag( source->second.state, resource_state::copy_source ) )
        {
            owner.errors.push_back( std::format( "copy_buffer: {} が copy_source ではありません({})", fake_name( src ),
                                                 fake_name( source->second.state ) ) );
        }
        if( size != 0 )
        {
            std::memcpy( destination->second.data.data() + dst_offset, source->second.data.data() + src_offset, size );
        }
        owner.record( m_impl, std::format( "copy {} <- {} {}", fake_name( dst ), fake_name( src ), size ) );
    }

    void command_context::draw( u32 vertex_count, u32 instance_count, u32, u32 )
    {
        check_draw_samples( *m_impl.owner, m_impl, "draw" );
        m_impl.owner->record( m_impl, instance_count == 1 ? std::format( "draw {}", vertex_count )
                                                          : std::format( "draw {} x {}", vertex_count, instance_count ) );
    }

    void command_context::draw_indexed( u32 index_count, u32, u32, u32 )
    {
        check_draw_samples( *m_impl.owner, m_impl, "draw_indexed" );
        m_impl.owner->record( m_impl, std::format( "draw_indexed {}", index_count ) );
    }

    void command_context::dispatch( u32 x, u32 y, u32 z )
    {
        m_impl.owner->record( m_impl, std::format( "dispatch {} {} {}", x, y, z ) );
    }

    void command_context::execute_indirect( command_signature_handle, u32 max_count, buffer_handle, u64 arguments_offset, buffer_handle count_buffer,
                                            u64 count_offset )
    {
        check_draw_samples( *m_impl.owner, m_impl, "execute_indirect" );
        m_impl.owner->record( m_impl, count_buffer ? std::format( "execute_indirect {} {} count {}", max_count, arguments_offset, count_offset )
                                                   : std::format( "execute_indirect {} {}", max_count, arguments_offset ) );
    }

    gpu_timer command_context::begin_timer()
    {
        device::impl& owner = *m_impl.owner;
        return owner.timers_used < max_gpu_timers ? gpu_timer{ owner.timers_used++ } : gpu_timer{};
    }

    void command_context::end_timer( gpu_timer ) {}
}

namespace ne::test
{
    std::unique_ptr<rhi::device> create_fake_device()
    {
        return std::move( rhi::device::create() ).value();
    }
}
