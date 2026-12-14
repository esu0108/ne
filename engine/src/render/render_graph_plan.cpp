// compile() の結果の使い回し: 宣言の署名が前のフレームと同じで、プールの実体の一覧も変わっていなければ、
// 前のフレームの結果(パスの除去、寿命、状態の遷移、エイリアシングの格納先、実体の番号)をそのまま使う。
//
// 署名は node の「計画の入力」(render_graph_impl.h)とグラフの設定を全部並べたもの(バッファの大きさはプールの鍵の丸めた値)。
// 「記録の入力」(名前、インポートした実体のハンドルと状態、描く先のクリアの値など)は入れない。
// ハッシュではなく中身を比べるので、取り違えは起きない

#include "render/render_graph_impl.h"

#include <bit>

namespace ne::render
{
    namespace
    {
        constexpr u32 no_index = rg_no_index;

        constexpr u64 pack( u64 low, u64 high ) noexcept
        {
            return ( low & 0xFFFFFFFFull ) | ( high << 32 );
        }

        // 宣言の node の並びから、compile() の結果の並びをコピーする
        template <class Plan, class Node>
        void copy_plans( const std::vector<Node>& nodes, std::vector<Plan>& plans )
        {
            plans.resize( nodes.size() );
            for( std::size_t i = 0; i < nodes.size(); ++i )
            {
                plans[ i ] = nodes[ i ].plan;
            }
        }

        template <class Plan, class Node>
        void restore_plans( const std::vector<Plan>& plans, std::vector<Node>& nodes )
        {
            for( std::size_t i = 0; i < nodes.size(); ++i )
            {
                nodes[ i ].plan = plans[ i ];
            }
        }
    }

    void render_graph::impl::write_signature( std::vector<u64>& out ) const
    {
        out.clear();
        out.push_back( pack( ( m_async_compute ? 1u : 0u ) | ( m_aliasing ? 2u : 0u ), 0 ) );
        out.push_back( pack( m_resources.size(), m_passes.size() ) );

        for( const resource_node& resource : m_resources )
        {
            out.push_back( pack( static_cast<u32>( resource.kind ) | ( resource.imported ? 1u << 8 : 0u ), static_cast<u32>( resource.persistent_usage ) ) );
            if( resource.imported )
            {
                continue;
            }
            if( resource.kind == resource_kind::texture )
            {
                const rg_texture_desc& d = resource.texture_desc;
                out.push_back( pack( d.width, d.height ) );
                out.push_back( pack( static_cast<u32>( d.format ), d.array_size ) );
                out.push_back( pack( d.mip_levels, std::bit_cast<u32>( d.clear_depth ) ) );
                out.push_back( d.sample_count );
                out.push_back( pack( std::bit_cast<u32>( d.clear_color[ 0 ] ), std::bit_cast<u32>( d.clear_color[ 1 ] ) ) );
                out.push_back( pack( std::bit_cast<u32>( d.clear_color[ 2 ] ), std::bit_cast<u32>( d.clear_color[ 3 ] ) ) );
            }
            else
            {
                // compile() が使うのはプールの鍵の丸めた大きさだけ(中身の量で少しずつ大きさが変わっても使い回せる)
                out.push_back( buffer_kind::make( resource.buffer_desc.size, rhi::buffer_usage::none ).size );
            }
        }

        // アクセスはパスの順に並ぶので、パスごとの数があれば、どのパスのものかが決まる
        for( const pass_node& pass : m_passes )
        {
            const u32 flags = static_cast<u32>( pass.queue ) | ( pass.side_effect ? 1u << 8 : 0u ) | ( pass.color_count << 16 ) |
                              ( pass.has_depth ? 1u << 24 : 0u );
            out.push_back( pack( flags, pass.access_count ) );
            for( u32 c = 0; c < pass.color_count; ++c )
            {
                out.push_back( pack( pass.colors[ c ].texture, static_cast<u32>( pass.colors[ c ].load ) ) );
            }
            if( pass.has_depth )
            {
                out.push_back( pack( pass.depth.texture, static_cast<u32>( pass.depth.load ) ) );
            }
        }
        for( const access_record& access : m_accesses )
        {
            out.push_back( pack( access.resource, static_cast<u32>( access.kind ) | ( static_cast<u32>( access.access ) << 8 ) ) );
        }
    }

    bool render_graph::impl::reuse_plan( const std::vector<u64>& signature )
    {
        const cached_plan& cached = m_cached_plan;
        if( !cached.valid || cached.pool_generation != m_pool.generation() || cached.signature != signature )
        {
            return false;
        }

        restore_plans( cached.passes, m_passes );
        restore_plans( cached.accesses, m_accesses );
        restore_plans( cached.resources, m_resources );
        for( resource_node& resource : m_resources )
        {
            if( !resource.imported && resource.plan.pool_index != no_index )
            {
                reacquire_pooled( resource );
            }
        }
        m_statistics = cached.statistics;
        m_statistics.reused_plan = true;
        return true;
    }

    void render_graph::impl::store_plan( std::vector<u64>& signature )
    {
        cached_plan& cached = m_cached_plan;
        cached.signature.swap( signature );   // 前の署名の容量は、次のフレームの作業領域になる
        cached.pool_generation = m_pool.generation();
        copy_plans( m_passes, cached.passes );
        copy_plans( m_accesses, cached.accesses );
        copy_plans( m_resources, cached.resources );
        cached.statistics = m_statistics;
        cached.valid = true;
    }

    void render_graph::impl::reacquire_pooled( resource_node& resource )
    {
        const resource_plan& plan = resource.plan;
        if( resource.kind == resource_kind::texture )
        {
            resource.texture = m_pool.textures.reacquire( plan.pool_index, m_frame, plan.queues );
        }
        else
        {
            resource.buffer = m_pool.buffers.reacquire( plan.pool_index, m_frame, plan.queues );
        }
    }
}
