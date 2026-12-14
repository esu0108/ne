// レンダーグラフの一時リソースの実体のプール(rg_resource_pool)。種類ごとの違い(texture_kind / buffer_kind)と、
// メモリの区分・エイリアシング・解放。探す・使い回す処理は render_graph_impl.h の pool_items。

#include "render/render_graph_impl.h"

#include <type_traits>

namespace ne::render
{
    // =========================================================================
    // 種類ごとの違い
    // =========================================================================

    namespace
    {
        rhi::texture_desc to_rhi( const texture_kind::key& k )
        {
            rhi::texture_desc texture;
            texture.width = k.desc.width;
            texture.height = k.desc.height;
            texture.texture_format = k.desc.format;
            texture.usage = k.usage;
            texture.clear_color = k.desc.clear_color;
            texture.clear_depth = k.desc.clear_depth;
            texture.array_size = k.desc.array_size;
            texture.mip_levels = k.desc.mip_levels;
            texture.sample_count = k.desc.sample_count;
            return texture;
        }

        rhi::buffer_desc to_rhi( const buffer_kind::key& k )
        {
            rhi::buffer_desc buffer;
            buffer.size = k.size;
            buffer.usage = k.usage;
            buffer.memory = rhi::memory_type::gpu;
            return buffer;
        }
    }

    bool texture_kind::same( const key& a, const key& b ) noexcept
    {
        return a.usage == b.usage && a.desc.width == b.desc.width && a.desc.height == b.desc.height && a.desc.format == b.desc.format &&
               a.desc.clear_color == b.desc.clear_color && a.desc.clear_depth == b.desc.clear_depth && a.desc.array_size == b.desc.array_size &&
               a.desc.mip_levels == b.desc.mip_levels && a.desc.sample_count == b.desc.sample_count;
    }

    bool texture_kind::resized( const key& used, const key& old ) noexcept
    {
        return used.usage == old.usage && used.desc.format == old.desc.format && used.desc.sample_count == old.desc.sample_count &&
               ( used.desc.width != old.desc.width || used.desc.height != old.desc.height );
    }

    result<rhi::texture_handle> texture_kind::create( rhi::device& device, const key& k, std::string_view debug_name, rhi::memory_handle memory,
                                                      u64 offset, rhi::resource_state& state )
    {
        rhi::texture_desc texture = to_rhi( k );
        texture.memory = memory;
        texture.memory_offset = offset;
        texture.debug_name = debug_name;
        state = rhi::device::texture_initial_state( texture );
        return device.create_texture( texture );
    }

    rhi::memory_requirements texture_kind::requirements( rhi::device& device, const key& k )
    {
        return device.texture_memory_requirements( to_rhi( k ) );
    }

    buffer_kind::key buffer_kind::make( u64 size, rhi::buffer_usage usage ) noexcept
    {
        u64 rounded = 256;
        while( rounded < size )
        {
            rounded *= 2;
        }
        return { rounded, usage };
    }

    result<rhi::buffer_handle> buffer_kind::create( rhi::device& device, const key& k, std::string_view debug_name, rhi::memory_handle memory,
                                                    u64 offset, rhi::resource_state& state )
    {
        rhi::buffer_desc buffer = to_rhi( k );
        buffer.placement = memory;
        buffer.placement_offset = offset;
        buffer.debug_name = debug_name;
        state = rhi::resource_state::common;
        return device.create_buffer( buffer );
    }

    rhi::memory_requirements buffer_kind::requirements( rhi::device& device, const key& k )
    {
        return device.buffer_memory_requirements( to_rhi( k ) );
    }

    // =========================================================================
    // rg_resource_pool
    // =========================================================================

    rg_resource_pool::rg_resource_pool( rhi::device& device ) : m_impl( std::make_unique<impl>( device ) ) {}

    rg_resource_pool::~rg_resource_pool() = default;   // 実体とメモリは、GPU の使用が終わってから rhi が解放する

    void rg_resource_pool::set_max_idle_frames( u32 frames ) noexcept
    {
        m_impl->max_idle_frames = frames;
    }

    u32 rg_resource_pool::texture_count() const noexcept
    {
        return static_cast<u32>( m_impl->textures.items.size() );
    }

    bool rg_resource_pool::impl::reserve_memory( rhi::memory_category category, u64 size )
    {
        memory_block& block = blocks[ static_cast<u32>( category ) ];
        if( size == 0 || block.size >= size )
        {
            return true;
        }
        // 作り直す(中の実体も作り直す。古いものは GPU の使用が終わってから rhi が解放する)
        const auto in_category = [ & ]( const pool_slot& slot ) { return slot.place.placed && slot.place.category == category; };
        textures.discard_if( in_category );
        buffers.discard_if( in_category );
        block = {};
        ++memory_changes;

        constexpr u64 granularity = 1ull << 20;
        const u64 reserved = ( size + size / 4 + granularity - 1 ) / granularity * granularity;   // 少し余裕を持つ
        constexpr const char* names[] = { "rg.memory.buffers", "rg.memory.textures", "rg.memory.render_targets" };
        auto created = device.create_memory( reserved, category, names[ static_cast<u32>( category ) ] );
        if( !created )
        {
            log_error( "レンダーグラフのメモリ({} バイト)を確保できません: {}", reserved, created.error().message );
            return false;
        }
        block.memory = rhi::unique_memory( device, created.value() );
        block.size = reserved;
        return true;
    }

    bool rg_resource_pool::impl::activate( pool_placement& place )
    {
        // 同じ場所に重なる別の実体が、この実体より後に使われていれば、中身が壊れているので aliasing バリアが要る
        bool clobbered = false;
        for_each_slot( [ & ]( const pool_slot& slot ) {
            const pool_placement& other = slot.place;
            if( &other != &place && other.placed && other.category == place.category && other.activation > place.activation &&
                other.offset < place.offset + place.size && place.offset < other.offset + other.size )
            {
                clobbered = true;
            }
        } );
        place.activation = ++activation;
        return clobbered;
    }

    void rg_resource_pool::impl::release_all() noexcept
    {
        for( auto& item : textures.items )
        {
            item.in_use = false;
        }
        for( auto& item : buffers.items )
        {
            item.in_use = false;
        }
    }

    void rg_resource_pool::impl::begin_frame() noexcept
    {
        for( auto& item : buffers.items )
        {
            item.state = rhi::resource_state::common;
        }
    }

    void rg_resource_pool::impl::collect( u64 frame )
    {
        // エイリアシングで置いた実体のうち、このフレームで使われず、このフレームで使われた実体と場所が重なるもの
        // (置き方が変わって、もう使われない)
        const auto stale_placement = [ & ]( const pool_placement& old ) {
            if( !old.placed )
            {
                return false;
            }
            bool stale = false;
            for_each_slot( [ & ]( const pool_slot& slot ) {
                const pool_placement& place = slot.place;
                stale = stale || ( slot.last_used_frame == frame && place.placed && place.category == old.category &&
                                   place.offset < old.offset + old.size && old.offset < place.offset + place.size );
            } );
            return stale;
        };

        // 捨てる(GPU の使用が終わってから rhi が解放する)もの:
        // 1. しばらく(max_idle_frames)使われなかったもの
        // 2. このフレームで使われず、大きさだけが違う同じ用途の実体がこのフレームで使われたもの。
        //    ウィンドウのリサイズ中は毎フレーム新しいサイズになるので、古いサイズを残すとディスクリプタやメモリが尽きる
        // 3. 置き方が変わって使われなくなったもの(上)
        // 捨てるものを先に全部決める(捨てている途中の一覧で判定しない)
        const auto unused = [ & ]( auto& set, std::vector<bool>& discard ) {
            using kind = typename std::remove_cvref_t<decltype( set )>::kind_type;
            discard.assign( set.items.size(), false );   // 作業領域はフレームをまたいで使い回す
            for( std::size_t i = 0; i < set.items.size(); ++i )
            {
                const auto& item = set.items[ i ];
                if( item.in_use || item.last_used_frame == frame )
                {
                    continue;
                }
                const bool replaced = !item.place.placed && std::any_of( set.items.begin(), set.items.end(), [ & ]( const auto& other ) {
                    return other.last_used_frame == frame && kind::resized( other.key, item.key );
                } );
                discard[ i ] = frame - item.last_used_frame > max_idle_frames || replaced || stale_placement( item.place );
            }
        };
        unused( textures, texture_discard );
        unused( buffers, buffer_discard );

        textures.discard_marked( texture_discard );
        buffers.discard_marked( buffer_discard );

        // フレームをまたぐリソースは、しばらく使われなかったら捨てる(パイプラインからフィーチャーを外したときなど)
        const auto idle = [ & ]( const auto& entry ) { return frame - entry.second.last_used_frame > max_idle_frames; };
        std::erase_if( history_textures, idle );
        std::erase_if( persistent_textures, idle );
        std::erase_if( persistent_buffers, idle );
    }
}
