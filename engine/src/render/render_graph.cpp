// レンダーグラフの宣言の側: インポート、フレームをまたぐリソース、パスの登録、一時リソースの実体(execute() が使う)。
// パスのツール(rg_context / rg_builder)は render_graph_builder.cpp、compile() は render_graph_compile.cpp(使い回しは render_graph_plan.cpp)、
// execute() は render_graph_executor.cpp、プールは render_graph_pool.cpp

#include "render/render_graph_impl.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <limits>

namespace ne::render
{
    namespace
    {
        constexpr u32 no_index = rg_no_index;

        u64 import_key( u32 kind, u64 value ) noexcept { return ( static_cast<u64>( kind ) << 62 ) ^ value; }

        // 見本の数 samples のテクスチャ(バッファと加速構造は 1)に access を使えるか。MSAA のテクスチャ(見本が 2 つ以上)は
        // 描く先と resolve_source だけ。resolve の書き先は見本の数 1 のテクスチャだけ
        bool allows_samples( bool texture, u32 samples, rg_access access ) noexcept
        {
            switch( access )
            {
            case rg_access::resolve_source: return texture && samples > 1;
            case rg_access::resolve_dest: return texture && samples == 1;
            case rg_access::render_target:
            case rg_access::depth_write:
            case rg_access::depth_read:
            case rg_access::shader_read: return true;   // MSAA は Texture2DMS で見本ごとに読む
            default: return samples == 1;
            }
        }

        // history_texture(): 作り直すか(clear の値も実体の作り方に入る)
        bool same_texture( const rg_texture_desc& a, const rg_texture_desc& b ) noexcept
        {
            return a.width == b.width && a.height == b.height && a.format == b.format && a.clear_color == b.clear_color &&
                   a.clear_depth == b.clear_depth && a.array_size == b.array_size && a.mip_levels == b.mip_levels && a.sample_count == b.sample_count;
        }
    }

    const char* detail::access_name( rg_access access ) noexcept
    {
        switch( access )
        {
        case rg_access::shader_read: return "shader_read";
        case rg_access::indirect_argument: return "indirect_argument";
        case rg_access::index_buffer: return "index_buffer";
        case rg_access::copy_source: return "copy_source";
        case rg_access::depth_read: return "depth_read";
        case rg_access::acceleration_structure_read: return "acceleration_structure_read";
        case rg_access::resolve_source: return "resolve_source";
        case rg_access::resolve_dest: return "resolve_dest";
        case rg_access::render_target: return "render_target";
        case rg_access::depth_write: return "depth_write";
        case rg_access::unordered_access: return "unordered_access";
        case rg_access::copy_dest: return "copy_dest";
        case rg_access::acceleration_structure_build: return "acceleration_structure_build";
        }
        return "?";
    }


    std::string detail::scope_prefix( std::string_view scope )
    {
        return scope.empty() ? std::string() : std::format( "[{}] ", scope );
    }


    // =========================================================================
    // render_graph: 宣言
    // =========================================================================

    render_graph::render_graph( rhi::device& rhi_device, rg_resource_pool& pool ) : m_impl( std::make_unique<impl>( *this, rhi_device, *pool.m_impl ) ) {}

    render_graph::~render_graph()
    {
        m_impl->m_arena.reset();
    }

    // 公開の関数は中身(impl)へ渡すだけ
    void render_graph::reset() { m_impl->reset(); }
    rg_texture render_graph::import_texture( std::string_view debug_name, rhi::texture_handle texture, rhi::resource_state current,
                                             rhi::resource_state final_state )
    {
        return m_impl->import_texture( debug_name, texture, current, final_state );
    }
    rg_buffer render_graph::import_buffer( std::string_view debug_name, rhi::buffer_handle buffer, rhi::resource_state current )
    {
        return m_impl->import_buffer( debug_name, buffer, current );
    }
    rg_texture render_graph::import_back_buffer( std::string_view debug_name, rhi::swap_chain& target ) { return m_impl->import_back_buffer( debug_name, target ); }
    rg_acceleration_structure render_graph::import_acceleration_structure( std::string_view debug_name, rhi::acceleration_structure_handle structure )
    {
        return m_impl->import_acceleration_structure( debug_name, structure );
    }
    rg_texture_history render_graph::history_texture( std::string_view debug_name, const rg_texture_desc& texture_desc, rhi::texture_usage usage )
    {
        return m_impl->history_texture( debug_name, texture_desc, usage );
    }
    rg_persistent_texture render_graph::persistent_texture( std::string_view debug_name, const rg_texture_desc& texture_desc, rhi::texture_usage usage )
    {
        return m_impl->persistent_texture( debug_name, texture_desc, usage );
    }
    rg_persistent_buffer render_graph::persistent_buffer( std::string_view debug_name, const rg_buffer_desc& buffer_desc )
    {
        return m_impl->persistent_buffer( debug_name, buffer_desc );
    }
    void render_graph::invalidate_history() noexcept { m_impl->m_history_invalid = true; }
    const rg_texture_desc& render_graph::desc( rg_texture texture ) const { return m_impl->desc( texture ); }
    const rg_buffer_desc& render_graph::desc( rg_buffer buffer ) const { return m_impl->desc( buffer ); }
    std::string_view render_graph::name( rg_texture texture ) const { return m_impl->name( texture ); }
    bool render_graph::is_back_buffer( rg_texture texture ) const noexcept
    {
        return m_impl->valid( impl::resource_kind::texture, texture.index ) && m_impl->m_resources[ texture.index ].back_buffer != nullptr;
    }
    void render_graph::set_scope( std::string_view scope_name ) { m_impl->set_scope( scope_name ); }
    std::string_view render_graph::scope() const noexcept { return m_impl->m_scope; }
    void render_graph::error( std::string_view message ) { m_impl->error( message ); }
    result<void> render_graph::compile() { return m_impl->compile(); }
    void render_graph::execute( rhi::command_context& commands ) { m_impl->execute( commands ); }
    void render_graph::set_view_constants( const shader::view_constants& constants ) { m_impl->m_view_constants = constants; }
    void render_graph::set_async_compute( bool enabled ) noexcept { m_impl->m_async_compute = enabled; }
    void render_graph::set_aliasing( bool enabled ) noexcept { m_impl->m_aliasing = enabled; }
    void render_graph::set_plan_cache( bool enabled ) noexcept { m_impl->m_plan_cache_enabled = enabled; }
    void render_graph::set_pass_timing( bool enabled ) noexcept { m_impl->m_pass_timing = enabled; }
    std::span<const rg_pass_timing> render_graph::pass_timings() const noexcept { return m_impl->m_pass_timings; }
    const rg_statistics& render_graph::statistics() const noexcept { return m_impl->m_statistics; }
    rg_description render_graph::describe() const
    {
        const impl& g = *m_impl;
        rg_description out;
        out.resources.reserve( g.m_resources.size() );
        for( const impl::resource_node& r : g.m_resources )
        {
            out.resources.push_back( { .name = std::string( r.name ), .imported = r.imported, .texture = r.kind == impl::resource_kind::texture } );
        }
        out.passes.reserve( g.m_passes.size() );
        for( const impl::pass_node& p : g.m_passes )
        {
            rg_pass_info info{ .name = std::string( p.name ),
                               .scope = std::string( p.scope ),
                               .queue = p.plan.exec_queue,   // compile() の前は既定(graphics)
                               .culled = p.plan.culled };
            for( u32 i = p.first_access; i < p.first_access + p.access_count && i < g.m_accesses.size(); ++i )
            {
                const impl::access_record& a = g.m_accesses[ i ];
                std::vector<u32>& list = is_write( a.access ) ? info.writes : info.reads;
                if( std::ranges::find( list, a.resource ) == list.end() )
                {
                    list.push_back( a.resource );
                }
            }
            out.passes.push_back( std::move( info ) );
        }
        return out;
    }

    frame_arena& render_graph::arena() noexcept { return m_impl->m_arena; }

    std::string_view render_graph::numbered_name( std::string_view prefix, u32 number )
    {
        std::array<char, 10> digits{};
        const std::to_chars_result written = std::to_chars( digits.data(), digits.data() + digits.size(), number );
        return m_impl->m_arena.join( { prefix, std::string_view( digits.data(), static_cast<std::size_t>( written.ptr - digits.data() ) ) } );
    }
    rhi::device& render_graph::device() noexcept { return m_impl->m_device; }
    u32 render_graph::begin_pass( std::string_view debug_name, queue_type queue ) { return m_impl->begin_pass( debug_name, queue ); }

    void render_graph::end_pass( u32 pass, void* execute_object, const void* data, pass_function invoke )
    {
        impl::pass_node& node = m_impl->m_passes[ pass ];
        node.access_count = static_cast<u32>( m_impl->m_accesses.size() ) - node.first_access;
        node.execute_object = execute_object;
        node.data = data;
        node.invoke = invoke;
        m_impl->m_in_setup = false;
    }

    void render_graph::impl::reset()
    {
        if( m_frame > 0 )
        {
            m_pool.collect( m_frame );   // 前のフレームの使用状況で解放する(構築に失敗したフレームも含む)
        }
        m_arena.reset();
        m_view_constants.reset();
        m_resources.clear();
        m_passes.clear();
        m_accesses.clear();
        m_imported.clear();
        m_persistent.clear();
        m_history_invalid = false;
        m_errors.clear();
        m_scope = {};
        m_in_setup = false;
        m_compiled = false;
        m_statistics = {};
        ++m_frame;
        m_pool.begin_frame();
    }

    render_graph::impl::timing_record& render_graph::impl::begin_timing()
    {
        // 同じ記録の場所を前回使ったフレームの結果が、ちょうど rhi から届いている
        const rhi::gpu_timer_results results = m_device.timer_results();
        timing_record& record = m_timing_records[ m_device.frame_number() % rhi::frames_in_flight ];
        record.passes.resize( record.used );   // 記録したパスだけ(使い回しの残りを捨てる)
        if( record.frame_number == results.frame_number && !results.milliseconds.empty() )
        {
            float first = std::numeric_limits<float>::max();
            for( std::size_t i = 0; i < record.passes.size(); ++i )
            {
                const rhi::gpu_timer timer = record.timers[ i ];
                rg_pass_timing& p = record.passes[ i ];
                p.milliseconds = timer.index < results.milliseconds.size() ? results.milliseconds[ timer.index ] : 0.0f;
                p.start_ms = timer.index < results.begin_ms.size() ? results.begin_ms[ timer.index ] : 0.0f;
                first = std::min( first, p.start_ms );
            }
            for( rg_pass_timing& p : record.passes )   // このグラフの最初のパスを 0 に
            {
                p.start_ms -= first;
            }
            std::swap( m_pass_timings, record.passes );
        }
        record.frame_number = m_device.frame_number();
        record.used = 0;   // passes の要素は次の記録で書き直す
        record.timers.clear();
        return record;
    }

    void render_graph::impl::set_scope( std::string_view scope )
    {
        m_scope = m_arena.join( { scope } );
    }

    void render_graph::impl::error( std::string_view message )
    {
        if( m_scope.empty() )
        {
            m_errors.emplace_back( message );
        }
        else
        {
            m_errors.push_back( std::format( "[{}] {}", m_scope, message ) );
        }
    }

    u32 render_graph::impl::add_resource( resource_node&& node )
    {
        m_resources.push_back( std::move( node ) );
        return static_cast<u32>( m_resources.size() - 1 );
    }

    bool render_graph::impl::valid( resource_kind kind, u32 index ) const noexcept
    {
        return index < m_resources.size() && m_resources[ index ].kind == kind;
    }

    rg_texture render_graph::impl::import_texture( std::string_view debug_name, rhi::texture_handle texture, rhi::resource_state current,
                                             rhi::resource_state final_state )
    {
        const u64 key = import_key( 0, texture.value() );
        if( const u32 found = find_imported( key ); found != no_index )
        {
            return { found };
        }
        const rhi::texture_desc d = m_device.texture_description( texture );
        resource_node node;
        node.kind = resource_kind::texture;
        node.name = m_arena.join( { debug_name } );
        node.imported = true;
        node.texture = texture;
        node.texture_desc = { d.width, d.height, d.texture_format, {}, 0.0f, d.array_size, d.mip_levels, d.sample_count };
        node.state = current;
        node.final_state = final_state;
        node.has_final_state = true;
        const u32 index = add_resource( std::move( node ) );
        m_imported.emplace_back( key, index );
        return { index };
    }

    std::string_view render_graph::impl::persistent_key( std::string_view debug_name )
    {
        return m_scope.empty() ? m_arena.join( { debug_name } ) : m_arena.join( { m_scope, ".", debug_name } );
    }

    u32 render_graph::impl::find_imported( u64 key ) const noexcept
    {
        for( const auto& [ imported, index ] : m_imported )
        {
            if( imported == key )
            {
                return index;
            }
        }
        return no_index;
    }

    bool render_graph::impl::used_this_frame( u64 last_used_frame, std::string_view key )
    {
        if( last_used_frame != m_frame )
        {
            return false;
        }
        m_errors.push_back( std::format( "フレームをまたぐリソース {} を1フレームに2回取り出しました", key ) );
        return true;
    }

    bool render_graph::impl::create_persistent_texture( persistent_texture_slot& slot, std::string_view debug_name, std::string_view key,
                                                        const rg_texture_desc& graph_desc, rhi::texture_usage usage )
    {
        const rhi::texture_desc texture_desc = {
            .width = graph_desc.width,
            .height = graph_desc.height,
            .texture_format = graph_desc.format,
            .usage = usage,
            .clear_color = graph_desc.clear_color,
            .clear_depth = graph_desc.clear_depth,
            .array_size = graph_desc.array_size,
            .mip_levels = graph_desc.mip_levels,
            .sample_count = graph_desc.sample_count,
            .debug_name = debug_name,
        };
        auto created = rhi::adopt( m_device, m_device.create_texture( texture_desc ) );
        if( !created )
        {
            m_errors.push_back( std::format( "フレームをまたぐテクスチャ {} を作成できません: {}", key, created.error().message ) );
            return false;
        }
        slot = { std::move( created ).value(), rhi::device::texture_initial_state( texture_desc ) };
        return true;
    }

    rg_texture_history render_graph::impl::history_texture( std::string_view debug_name, const rg_texture_desc& texture_desc, rhi::texture_usage usage )
    {
        const std::string_view key = persistent_key( debug_name );
        history_texture_entry& entry = persistent_entry( m_pool.history_textures, key );
        if( used_this_frame( entry.last_used_frame, key ) )
        {
            return {};
        }
        entry.last_used_frame = m_frame;
        if( !entry.slots[ 0 ].texture || !same_texture( entry.desc, texture_desc ) || entry.usage != usage )
        {
            entry = { .desc = texture_desc, .usage = usage, .last_used_frame = m_frame };
            for( u32 i = 0; i < 2; ++i )
            {
                if( !create_persistent_texture( entry.slots[ i ], std::format( "rg.{}.{}", key, i ), key, texture_desc, usage ) )
                {
                    entry.slots = {};
                    return {};
                }
            }
        }

        persistent_texture_slot& previous = entry.slots[ entry.latest ];
        persistent_texture_slot& current = entry.slots[ 1 - entry.latest ];
        const rg_texture_history history = {
            .previous = import_texture( m_arena.join( { key, ".previous" } ), previous.texture.get(), previous.state, rhi::resource_state::shader_resource ),
            .current = import_texture( key, current.texture.get(), current.state, rhi::resource_state::shader_resource ),
            .valid = entry.valid && !m_history_invalid,
        };
        m_resources[ history.previous.index ].persistent_usage = usage;
        m_resources[ history.current.index ].persistent_usage = usage;
        m_persistent.push_back( { .history = &entry, .written = history.current.index } );
        return history;
    }

    rg_persistent_texture render_graph::impl::persistent_texture( std::string_view debug_name, const rg_texture_desc& texture_desc, rhi::texture_usage usage )
    {
        const std::string_view key = persistent_key( debug_name );
        persistent_texture_entry& entry = persistent_entry( m_pool.persistent_textures, key );
        if( used_this_frame( entry.last_used_frame, key ) )
        {
            return {};
        }
        entry.last_used_frame = m_frame;
        if( !entry.slot.texture || !same_texture( entry.desc, texture_desc ) || entry.usage != usage )
        {
            entry = { .desc = texture_desc, .usage = usage, .last_used_frame = m_frame };
            if( !create_persistent_texture( entry.slot, std::format( "rg.{}.0", key ), key, texture_desc, usage ) )
            {
                return {};
            }
        }
        const rg_persistent_texture persistent = {
            .texture = import_texture( key, entry.slot.texture.get(), entry.slot.state, rhi::resource_state::shader_resource ),
            .valid = entry.valid && !m_history_invalid,
            .writes = entry.writes,
        };
        m_resources[ persistent.texture.index ].persistent_usage = usage;
        m_persistent.push_back( { .texture = &entry, .written = persistent.texture.index } );
        return persistent;
    }

    rg_persistent_buffer render_graph::impl::persistent_buffer( std::string_view resource_name, const rg_buffer_desc& graph_desc )
    {
        const std::string_view key = persistent_key( resource_name );
        persistent_buffer_entry& entry = persistent_entry( m_pool.persistent_buffers, key );
        if( used_this_frame( entry.last_used_frame, key ) )
        {
            return {};
        }
        entry.last_used_frame = m_frame;
        if( !entry.buffer || entry.desc.size != graph_desc.size )
        {
            entry = { .desc = graph_desc, .last_used_frame = m_frame };
            const std::string debug_name = std::format( "rg.{}", key );
            rhi::buffer_desc buffer_desc;
            buffer_desc.size = graph_desc.size;
            buffer_desc.usage = rhi::buffer_usage::shader_resource | rhi::buffer_usage::unordered_access;
            buffer_desc.debug_name = debug_name;
            auto created = rhi::adopt( m_device, m_device.create_buffer( buffer_desc ) );
            if( !created )
            {
                m_errors.push_back( std::format( "フレームをまたぐバッファ {} を作成できません: {}", key, created.error().message ) );
                return {};
            }
            entry.buffer = std::move( created ).value();
        }

        // バッファは ExecuteCommandLists の後に common に戻るので、状態は覚えなくてよい
        const rg_persistent_buffer persistent = {
            .buffer = import_buffer( key, entry.buffer.get(), rhi::resource_state::common ),
            .valid = entry.valid && !m_history_invalid,
        };
        m_persistent.push_back( { .buffer = &entry, .written = persistent.buffer.index } );
        return persistent;
    }

    rg_buffer render_graph::impl::import_buffer( std::string_view debug_name, rhi::buffer_handle buffer, rhi::resource_state current )
    {
        const u64 key = import_key( 1, buffer.value() );
        if( const u32 found = find_imported( key ); found != no_index )
        {
            return { found };
        }
        resource_node node;
        node.kind = resource_kind::buffer;
        node.name = m_arena.join( { debug_name } );
        node.imported = true;
        node.buffer = buffer;
        node.state = current;
        node.has_final_state = false;   // バッファは ExecuteCommandLists の後に common に戻る
        const u32 index = add_resource( std::move( node ) );
        m_imported.emplace_back( key, index );
        return { index };
    }

    rg_texture render_graph::impl::import_back_buffer( std::string_view debug_name, rhi::swap_chain& target )
    {
        const u64 key = import_key( 2, reinterpret_cast<std::uintptr_t>( &target ) );
        if( const u32 found = find_imported( key ); found != no_index )
        {
            return { found };
        }
        resource_node node;
        node.kind = resource_kind::texture;
        node.name = m_arena.join( { debug_name } );
        node.imported = true;
        node.back_buffer = &target;
        node.texture_desc = { target.width(), target.height(), target.view_format(), {}, 0.0f, 1 };
        node.state = rhi::resource_state::present;
        node.final_state = rhi::resource_state::present;
        node.has_final_state = true;
        const u32 index = add_resource( std::move( node ) );
        m_imported.emplace_back( key, index );
        return { index };
    }

    rg_acceleration_structure render_graph::impl::import_acceleration_structure( std::string_view debug_name, rhi::acceleration_structure_handle structure )
    {
        const u64 key = import_key( 3, structure.value() );
        if( const u32 found = find_imported( key ); found != no_index )
        {
            return { found };
        }
        if( !structure )
        {
            error( std::format( "加速構造 {} のハンドルが無効です", debug_name ) );
            return {};
        }
        resource_node node;
        node.kind = resource_kind::acceleration_structure;
        node.name = m_arena.join( { debug_name } );
        node.imported = true;
        node.acceleration_structure = structure;
        const u32 index = add_resource( std::move( node ) );
        m_imported.emplace_back( key, index );
        return { index };
    }

    const rg_texture_desc& render_graph::impl::desc( rg_texture texture ) const
    {
        static const rg_texture_desc empty;
        return valid( resource_kind::texture, texture.index ) ? m_resources[ texture.index ].texture_desc : empty;
    }

    const rg_buffer_desc& render_graph::impl::desc( rg_buffer buffer ) const
    {
        static const rg_buffer_desc empty;
        return valid( resource_kind::buffer, buffer.index ) ? m_resources[ buffer.index ].buffer_desc : empty;
    }

    std::string_view render_graph::impl::name( rg_texture texture ) const
    {
        return valid( resource_kind::texture, texture.index ) ? m_resources[ texture.index ].name : std::string_view( "(invalid)" );
    }

    u32 render_graph::impl::begin_pass( std::string_view debug_name, queue_type queue )
    {
        if( m_in_setup )
        {
            NE_ASSERT_FAIL( "setup の中で add_pass() を呼ぶことはできません" );
        }
        pass_node node;
        node.name = m_arena.join( { debug_name } );
        node.scope = m_scope;
        node.queue = queue;
        node.first_access = static_cast<u32>( m_accesses.size() );
        m_passes.push_back( std::move( node ) );
        m_in_setup = true;   // 読み書きの数は end_pass() で決まる
        return static_cast<u32>( m_passes.size() - 1 );
    }

    void render_graph::impl::record_access( u32 pass, resource_kind kind, u32 resource, rg_access access )
    {
        if( !valid( kind, resource ) )
        {
            error( std::format( "パス {} が無効な{}を使っています", m_passes[ pass ].name, kind_name( kind ) ) );
            return;
        }
        // 加速構造のアクセスは加速構造にだけ使える
        const bool structure_access = access == rg_access::acceleration_structure_read || access == rg_access::acceleration_structure_build;
        if( structure_access != ( kind == resource_kind::acceleration_structure ) )
        {
            error( std::format( "パス {}: {} に {} は使えません", m_passes[ pass ].name, describe( kind, resource ), detail::access_name( access ) ) );
            return;
        }
        const u32 samples = kind == resource_kind::texture ? m_resources[ resource ].texture_desc.sample_count : 1u;
        if( !allows_samples( kind == resource_kind::texture, samples, access ) )
        {
            error( std::format( "パス {}: {}(見本の数 {})に {} は使えません", m_passes[ pass ].name, describe( kind, resource ), samples,
                                detail::access_name( access ) ) );
            return;
        }
        m_accesses.push_back( { kind, resource, access, pass } );
    }

    const char* render_graph::impl::kind_name( resource_kind kind ) noexcept
    {
        switch( kind )
        {
        case resource_kind::texture: return "テクスチャ";
        case resource_kind::buffer: return "バッファ";
        case resource_kind::acceleration_structure: return "加速構造";
        }
        return "?";
    }

    std::string render_graph::impl::describe( resource_kind kind, u32 index ) const
    {
        return std::format( "{} {}", kind_name( kind ), m_resources[ index ].name );
    }

    // =========================================================================
    // render_graph: 一時リソースの実体(execute() が使う)
    // =========================================================================

    rhi::resource_state& render_graph::impl::pooled_state( const resource_node& resource )
    {
        return pooled( resource ).state;
    }

    bool render_graph::impl::activate_placement( const resource_node& resource )
    {
        NE_ASSERT( resource.plan.placed );
        return m_pool.activate( pooled( resource ).place );
    }

    rg_texture render_graph::add_resolve_pass( std::string_view debug_name, rg_texture source )
    {
        rg_texture_desc texture_desc = this->desc( source );
        texture_desc.sample_count = 1;
        struct resolve_data
        {
            rg_texture source, out;
        };
        const resolve_data& data = add_pass<resolve_data>(
            debug_name, queue_type::graphics,
            [ & ]( rg_builder& builder, resolve_data& d ) {
                d.source = builder.read( source, rg_access::resolve_source );
                d.out = builder.write( builder.create_texture( debug_name, texture_desc ), rg_access::resolve_dest );
            },
            []( const resolve_data& d, rg_context& context ) { context.commands().resolve( context.texture( d.out ), context.texture( d.source ) ); } );
        return data.out;
    }

    float frame_span_ms( std::span<const rg_pass_timing> timings ) noexcept
    {
        if( timings.empty() )
        {
            return 0.0f;
        }
        float begin = std::numeric_limits<float>::max();
        float end = std::numeric_limits<float>::lowest();
        for( const rg_pass_timing& t : timings )
        {
            begin = std::min( begin, t.start_ms );
            end = std::max( end, t.start_ms + t.milliseconds );
        }
        return end - begin;
    }

    std::size_t median_frame( std::span<const std::vector<rg_pass_timing>> frames )
    {
        if( frames.empty() )
        {
            return 0;
        }
        std::vector<std::pair<float, std::size_t>> totals;
        totals.reserve( frames.size() );
        for( std::size_t i = 0; i < frames.size(); ++i )
        {
            totals.emplace_back( frame_span_ms( frames[ i ] ), i );
        }
        const auto middle = totals.begin() + static_cast<std::ptrdiff_t>( ( totals.size() - 1 ) / 2 );
        std::ranges::nth_element( totals, middle );
        return middle->second;
    }
}
