#include "ne/terrain/foliage.h"

#include "ne/core/assert.h"
#include "ne/core/log.h"
#include "ne/rhi/device.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <numbers>

namespace ne::terrain
{
    gpu_foliage_instance pack_foliage( const foliage_instance& instance ) noexcept
    {
        constexpr float two_pi = 2.0f * std::numbers::pi_v<float>;
        float turn = std::fmod( instance.yaw, two_pi );
        if( turn < 0.0f )
        {
            turn += two_pi;
        }
        const u32 yaw = static_cast<u32>( std::lround( turn / two_pi * 65536.0f ) ) & 0xFFFFu;
        const u32 scale = static_cast<u32>( std::clamp( std::lround( instance.scale * 32.0f ), 0l, 255l ) );
        const u32 kind = std::min( instance.kind, 255u );
        return { instance.position, yaw | ( scale << 16 ) | ( kind << 24 ) };
    }

    void foliage_set::assign( std::vector<foliage_instance> new_instances, std::vector<u32> chunk_starts )
    {
        if( new_instances.size() > max_foliage_instances )
        {
            log_warning( "植物が多すぎます({} 本。{} 本まで)", new_instances.size(), max_foliage_instances );
            new_instances.resize( max_foliage_instances );
        }
        const u32 count = static_cast<u32>( new_instances.size() );
        if( chunk_starts.empty() || chunk_starts.front() != 0 )
        {
            chunk_starts.insert( chunk_starts.begin(), 0u );
        }
        for( u32& start : chunk_starts )
        {
            start = std::min( start, count );
        }
        if( chunk_starts.back() != count )
        {
            chunk_starts.push_back( count );
        }
        NE_ASSERT( std::ranges::is_sorted( chunk_starts ) );
        m_instances = std::move( new_instances );
        m_chunk_starts = std::move( chunk_starts );
        m_dirty.assign( chunk_count(), 0 );
        m_dirty_chunks.clear();
        m_reset = true;
    }

    void foliage_set::clear()
    {
        m_instances.clear();
        m_chunk_starts.clear();
        m_dirty.clear();
        m_dirty_chunks.clear();
        m_reset = true;
    }

    std::span<const foliage_instance> foliage_set::chunk( u32 index ) const noexcept
    {
        if( index >= chunk_count() )
        {
            return {};
        }
        return std::span( m_instances ).subspan( m_chunk_starts[ index ], m_chunk_starts[ index + 1 ] - m_chunk_starts[ index ] );
    }

    void foliage_set::mark( u32 index )
    {
        if( m_reset || m_dirty[ index ] )
        {
            return;   // 全部を送るか、もう送る並びに入っている
        }
        m_dirty[ index ] = 1;
        m_dirty_chunks.push_back( index );
    }

    foliage_changes foliage_set::take_changes()
    {
        foliage_changes changes;
        changes.reset = m_reset;
        if( !m_reset )
        {
            changes.chunks = std::move( m_dirty_chunks );
            std::ranges::sort( changes.chunks );
        }
        for( const u32 index : changes.chunks )
        {
            m_dirty[ index ] = 0;
        }
        m_dirty_chunks.clear();
        m_reset = false;
        return changes;
    }

    namespace
    {
        // 塊の植物を囲む球と倍率の最大(倍率 0 のものは数えない)
        void set_bounds( gpu_foliage::chunk& c, std::span<const gpu_foliage_instance> instances )
        {
            glm::vec3 low( std::numeric_limits<float>::max() );
            glm::vec3 high( std::numeric_limits<float>::lowest() );
            u32 scale = 0;
            for( const gpu_foliage_instance& t : instances )
            {
                const u32 s = ( t.packed >> 16 ) & 0xFFu;
                if( s != 0 )
                {
                    low = glm::min( low, t.position );
                    high = glm::max( high, t.position );
                    scale = std::max( scale, s );
                }
            }
            c.max_scale = static_cast<float>( scale ) / 32.0f;
            c.center = scale != 0 ? ( low + high ) * 0.5f : glm::vec3( 0.0f );
            c.radius = scale != 0 ? glm::length( high - low ) * 0.5f : 0.0f;
        }
    }

    gpu_foliage::gpu_foliage( rhi::device& device ) : m_device( device ) {}

    gpu_foliage::~gpu_foliage() = default;

    void gpu_foliage::reset( std::span<const foliage_instance> instances, std::span<const u32> chunk_starts )
    {
        clear();
        if( instances.empty() )
        {
            return;
        }
        std::vector<gpu_foliage_instance> packed( instances.size() );
        std::ranges::transform( instances, packed.begin(), pack_foliage );
        auto created = m_device.create_buffer( { .size = packed.size() * sizeof( gpu_foliage_instance ), .usage = rhi::buffer_usage::shader_resource,
                                                 .debug_name = "ne.foliage.instances" },
                                               std::as_bytes( std::span( packed ) ) );
        if( !created )
        {
            log_error( "植物のバッファを作成できません: {}", created.error().message );
            return;
        }
        m_buffer = rhi::unique_buffer( m_device, created.value() );
        m_count = static_cast<u32>( packed.size() );
        // 塊の並びに抜けがあっても、全部の植物をどれかの塊に入れる
        u32 first = 0;
        const auto add_chunk = [ & ]( u32 last ) {
            if( first < last )
            {
                chunk& c = m_chunks.emplace_back();
                c.first = first;
                c.count = last - first;
                set_bounds( c, std::span( packed ).subspan( c.first, c.count ) );
                first = last;
            }
        };
        for( const u32 start : chunk_starts )
        {
            add_chunk( std::min( start, m_count ) );
        }
        add_chunk( m_count );
    }

    void gpu_foliage::update( foliage_patch patch )
    {
        if( empty() || patch.instances.empty() || u64( patch.first ) + patch.instances.size() > m_count )
        {
            return;
        }
        // 塊の範囲: 塊をまるごと書き換えるなら作り直し、一部なら広げる(前の植物の分は残す)
        const u32 end = patch.first + static_cast<u32>( patch.instances.size() );
        auto c = std::ranges::upper_bound( m_chunks, patch.first, {}, &chunk::first );
        c = c == m_chunks.begin() ? c : std::prev( c );
        for( ; c != m_chunks.end() && c->first < end; ++c )
        {
            const u32 low = std::max( c->first, patch.first );
            const u32 high = std::min( c->first + c->count, end );
            if( low >= high )
            {
                continue;
            }
            chunk part;
            part.first = c->first;
            part.count = c->count;
            set_bounds( part, std::span<const gpu_foliage_instance>( patch.instances ).subspan( low - patch.first, high - low ) );
            if( high - low == c->count || c->max_scale <= 0.0f )
            {
                *c = part;
            }
            else if( part.max_scale > 0.0f )
            {
                c->radius = std::max( c->radius, glm::distance( c->center, part.center ) + part.radius );
                c->max_scale = std::max( c->max_scale, part.max_scale );
            }
        }
        m_pending.push_back( std::move( patch ) );
    }

    void gpu_foliage::clear()
    {
        m_buffer.reset();
        m_count = 0;
        m_chunks.clear();
        m_pending.clear();
    }

    render::rg_buffer gpu_foliage::import( render::render_graph& graph )
    {
        const render::rg_buffer buffer = graph.import_buffer( "foliage.instances", m_buffer.get() );
        if( m_pending.empty() )
        {
            return buffer;
        }
        std::vector<foliage_patch> patches( std::make_move_iterator( m_pending.begin() ), std::make_move_iterator( m_pending.end() ) );
        m_pending.clear();
        struct upload_data
        {
            render::rg_buffer instances;
        };
        return graph
            .add_pass<upload_data>(
                "foliage.upload", render::queue_type::graphics,
                [ & ]( render::rg_builder& builder, upload_data& d ) { d.instances = builder.write( buffer, render::rg_access::copy_dest ); },
                [ patches = std::move( patches ) ]( const upload_data& d, render::rg_context& context ) {
                    const rhi::buffer_handle target = context.buffer( d.instances );
                    for( const foliage_patch& patch : patches )
                    {
                        context.commands().update_buffer( target, u64( patch.first ) * sizeof( gpu_foliage_instance ),
                                                          std::as_bytes( std::span( patch.instances ) ) );
                    }
                } )
            .instances;
    }
}
