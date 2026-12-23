// レンダーグラフの compile(): 使われないパスを外す → 動かすキュー → 寿命と用途 → 状態の遷移 → エイリアシング → 実体を割り当てる。
// 宣言が前のフレームと同じなら、前の結果を使い回す(render_graph_plan.cpp)

#include "render/render_graph_impl.h"

#include <algorithm>
#include <bit>
#include <format>
#include <span>

namespace ne::render
{
    namespace
    {
        constexpr u32 no_index = rg_no_index;

        constexpr u64 align_up( u64 value, u64 alignment ) noexcept
        {
            return alignment > 1 ? ( value + alignment - 1 ) / alignment * alignment : value;
        }

        // compute キューのパスの読み取りは、compute キューで遷移できる状態(NON_PIXEL_SHADER_RESOURCE)にする
        rhi::resource_state to_state( rg_access access, queue_type queue ) noexcept
        {
            switch( access )
            {
            case rg_access::shader_read:
                return queue == queue_type::async_compute ? rhi::resource_state::compute_shader_resource
                                                    : rhi::resource_state::shader_resource;
            case rg_access::indirect_argument: return rhi::resource_state::indirect_argument;
            case rg_access::index_buffer: return rhi::resource_state::index_buffer;
            case rg_access::copy_source: return rhi::resource_state::copy_source;
            case rg_access::depth_read: return rhi::resource_state::depth_read;
            case rg_access::resolve_source: return rhi::resource_state::resolve_source;
            case rg_access::resolve_dest: return rhi::resource_state::resolve_dest;
            // 加速構造は遷移しない(D3D12 ではずっと RAYTRACING_ACCELERATION_STRUCTURE)
            case rg_access::acceleration_structure_read:
            case rg_access::acceleration_structure_build: return rhi::resource_state::common;
            case rg_access::render_target: return rhi::resource_state::render_target;
            case rg_access::depth_write: return rhi::resource_state::depth_write;
            case rg_access::unordered_access: return rhi::resource_state::unordered_access;
            case rg_access::copy_dest: return rhi::resource_state::copy_dest;
            }
            return rhi::resource_state::common;
        }
    }

    void render_graph::impl::cull_passes()
    {
        // 後ろから見て、出力(インポートしたリソース、または必要なパスが読むリソース)に書くパスだけを残す
        for( u32 p = static_cast<u32>( m_passes.size() ); p-- > 0; )
        {
            pass_node& pass = m_passes[ p ];
            bool needed = pass.side_effect;
            for( u32 a = pass.first_access; a < pass.first_access + pass.access_count && !needed; ++a )
            {
                const access_record& access = m_accesses[ a ];
                const resource_node& resource = m_resources[ access.resource ];
                needed = is_write( access.access ) && ( resource.imported || resource.plan.needed );
            }
            pass.plan.culled = !needed;
            if( !needed )
            {
                ++m_statistics.culled_passes;
                continue;
            }
            for( u32 a = pass.first_access; a < pass.first_access + pass.access_count; ++a )
            {
                m_resources[ m_accesses[ a ].resource ].plan.needed = true;
            }
        }
    }

    // async_compute のパスを compute キューで動かすのは、その間に graphics キューが進められるパスがあるときだけにする。
    // 無ければ、どちらかのキューが止まっているだけで、キューの受け渡しの時間が余計にかかる
    void render_graph::impl::choose_queues()
    {
        for( pass_node& pass : m_passes )
        {
            pass.plan.exec_queue = m_async_compute ? pass.queue : queue_type::graphics;
        }
        const u32 count = static_cast<u32>( m_passes.size() );
        const auto runs_on = [ & ]( u32 p, queue_type queue ) { return !m_passes[ p ].plan.culled && m_passes[ p ].plan.exec_queue == queue; };

        std::vector<bool> waits( count, false );   // compute キューの結果を待つ graphics のパス(その前までの graphics を送信する)
        u32 submitted = 0;                         // これより前の graphics のパスは、もう送信してある
        for( u32 p = 0; p < count; ++p )
        {
            if( !runs_on( p, queue_type::async_compute ) )
            {
                submitted = waits[ p ] ? p : submitted;
                continue;
            }
            // 間に graphics のパスを挟まない compute のパスの並び [p, end) を、まとめて決める
            u32 end = p + 1;
            while( end < count && !runs_on( end, queue_type::graphics ) )
            {
                ++end;
            }
            const auto [ previous, next ] = graphics_neighbors( p, end );
            // 待つ相手をここで送信するなら、それより前のパスとは並ばない
            const bool submits_here = previous != no_index && previous >= submitted;
            u32 beside = submits_here ? p : submitted;
            while( beside < next && !runs_on( beside, queue_type::graphics ) )
            {
                ++beside;
            }
            if( beside < next )
            {
                submitted = submits_here ? p : submitted;
                if( next < count )
                {
                    waits[ next ] = true;
                }
            }
            else
            {
                for( u32 i = p; i < end; ++i )
                {
                    m_passes[ i ].plan.exec_queue = queue_type::graphics;
                }
            }
            p = end - 1;
        }
    }

    // compute のパスの並び [first, end) が待つ、直前の graphics のパス(無ければ no_index)と、並びの結果を待つ、
    // 直後の graphics のパス(無ければパスの数)
    std::pair<u32, u32> render_graph::impl::graphics_neighbors( u32 first, u32 end ) const
    {
        const u32 count = static_cast<u32>( m_passes.size() );
        std::vector<bool> used( m_resources.size(), false );
        std::vector<bool> written( m_resources.size(), false );
        for( u32 p = first; p < end; ++p )
        {
            const pass_node& pass = m_passes[ p ];
            for( u32 a = pass.first_access; a < pass.first_access + pass.access_count && !pass.plan.culled; ++a )
            {
                used[ m_accesses[ a ].resource ] = true;
                written[ m_accesses[ a ].resource ] = written[ m_accesses[ a ].resource ] || is_write( m_accesses[ a ].access );
            }
        }
        // 読み取りどうしでも、キューが違うと状態の遷移が要るので待つ(遷移しない加速構造だけは待たない)
        const auto depends = [ & ]( u32 p ) {
            const pass_node& pass = m_passes[ p ];
            if( pass.plan.culled || pass.plan.exec_queue != queue_type::graphics )
            {
                return false;
            }
            const std::span<const access_record> accesses( m_accesses.data() + pass.first_access, pass.access_count );
            return std::ranges::any_of( accesses, [ & ]( const access_record& access ) {
                return used[ access.resource ] && ( access.kind != resource_kind::acceleration_structure ||
                                                    is_write( access.access ) || written[ access.resource ] );
            } );
        };
        u32 previous = first;
        while( previous > 0 && !depends( previous - 1 ) )
        {
            --previous;
        }
        u32 next = end;
        while( next < count && !depends( next ) )
        {
            ++next;
        }
        return { previous > 0 ? previous - 1 : no_index, next };
    }

    void render_graph::impl::compute_lifetimes()
    {
        for( u32 p = 0; p < m_passes.size(); ++p )
        {
            pass_node& pass = m_passes[ p ];
            if( pass.plan.culled )
            {
                continue;
            }
            // 宣言の誤りは、実際に動かすキュー(前後のパスで変わる)でなく、宣言のキューで見る
            if( pass.queue == queue_type::async_compute && ( pass.color_count > 0 || pass.has_depth ) )
            {
                m_errors.push_back( std::format( "{}パス {}: compute キューのパスに描画のターゲットは使えません",
                                                 detail::scope_prefix( pass.scope ), pass.name ) );
            }
            for( u32 a = pass.first_access; a < pass.first_access + pass.access_count; ++a )
            {
                track_lifetime( p, m_accesses[ a ] );
            }
            check_mixed_accesses( pass );
        }
        plan_target_initialization();
    }

    // D3D12 は、描く先(レンダーターゲット・深度)にできるテクスチャを、クリアか discard(かコピー)で初期化してから使うことを
    // 求める(UAV の書き込みでは足りない)。一時テクスチャの最初のアクセスが描く先としてのクリアか discard でなければ、
    // 使い始めにグラフが discard する(discard_first)。discard は graphics キューでしかできないので、compute キューで
    // 使い始めるものはエラー
    void render_graph::impl::plan_target_initialization()
    {
        for( u32 r = 0; r < m_resources.size(); ++r )
        {
            resource_node& resource = m_resources[ r ];
            if( resource.imported || resource.kind != resource_kind::texture || resource.plan.first_pass == no_index )
            {
                continue;
            }
            const bool target = has_flag( resource.plan.texture_usage, rhi::texture_usage::render_target ) ||
                                has_flag( resource.plan.texture_usage, rhi::texture_usage::depth_stencil );
            if( !target || starts_as_target( r ) )
            {
                continue;
            }
            const pass_node& pass = m_passes[ resource.plan.first_pass ];
            if( pass.queue == queue_type::async_compute )
            {
                m_errors.push_back( std::format( "{}パス {}: {} は描く先として使うので、compute キューで使い始められません"
                                                 "(graphics キューで初期化します。最初のパスを graphics キューにしてください)",
                                                 detail::scope_prefix( pass.scope ), pass.name, describe( resource_kind::texture, r ) ) );
                continue;
            }
            resource.plan.discard_first = true;
        }
    }

    // リソースの最初と最後のパス、使うキュー、実体の用途を足す。一時リソースは最初のアクセスで内容を決めていなければエラー
    void render_graph::impl::track_lifetime( u32 p, const access_record& access )
    {
        const pass_node& pass = m_passes[ p ];
        resource_node& resource = m_resources[ access.resource ];
        if( resource.plan.first_pass == no_index )
        {
            resource.plan.first_pass = p;
            if( !resource.imported && !initializes( pass, access ) )
            {
                m_errors.push_back( std::format( "{}パス {}: {} は書き込まれる前に読まれています"
                                                 "(最初のアクセスは書き込みか、load_op::clear / discard にしてください)",
                                                 detail::scope_prefix( pass.scope ), pass.name, describe( access.kind, access.resource ) ) );
            }
        }
        resource.plan.last_pass = p;
        resource.plan.queues |= detail::queue_bit( pass.plan.exec_queue );
        add_usage( resource, access );
    }

    // 一時リソースの最初のアクセスが内容を決めるか(書き込みで、描く先なら load_op::load でない)
    bool render_graph::impl::initializes( const pass_node& pass, const access_record& access ) noexcept
    {
        bool initialized = is_write( access.access );
        for( u32 c = 0; c < pass.color_count; ++c )
        {
            if( pass.colors[ c ].texture == access.resource && pass.colors[ c ].load == rhi::load_op::load )
            {
                initialized = false;
            }
        }
        if( pass.has_depth && pass.depth.texture == access.resource && pass.depth.load == rhi::load_op::load )
        {
            initialized = false;
        }
        return initialized;
    }

    // アクセスから実体の用途を決める
    void render_graph::impl::add_usage( resource_node& resource, const access_record& access ) noexcept
    {
        if( access.kind == resource_kind::texture )
        {
            switch( access.access )
            {
            case rg_access::shader_read: resource.plan.texture_usage |= rhi::texture_usage::shader_resource; break;
            case rg_access::render_target: resource.plan.texture_usage |= rhi::texture_usage::render_target; break;
            case rg_access::depth_read:
            case rg_access::depth_write: resource.plan.texture_usage |= rhi::texture_usage::depth_stencil; break;
            case rg_access::unordered_access: resource.plan.texture_usage |= rhi::texture_usage::unordered_access; break;
            default: break;
            }
        }
        else if( access.kind == resource_kind::buffer )
        {
            switch( access.access )
            {
            case rg_access::shader_read: resource.plan.buffer_usage |= rhi::buffer_usage::shader_resource; break;
            case rg_access::unordered_access: resource.plan.buffer_usage |= rhi::buffer_usage::unordered_access; break;
            case rg_access::indirect_argument: resource.plan.buffer_usage |= rhi::buffer_usage::indirect_argument; break;
            case rg_access::index_buffer: resource.plan.buffer_usage |= rhi::buffer_usage::index; break;
            default: break;
            }
        }
    }

    // 同じパスで同じリソースに、書き込みと別の種類のアクセスを混ぜない
    void render_graph::impl::check_mixed_accesses( const pass_node& pass )
    {
        for( u32 a = pass.first_access; a < pass.first_access + pass.access_count; ++a )
        {
            for( u32 b = a + 1; b < pass.first_access + pass.access_count; ++b )
            {
                const access_record& x = m_accesses[ a ];
                const access_record& y = m_accesses[ b ];
                if( x.resource == y.resource && x.access != y.access && ( is_write( x.access ) || is_write( y.access ) ) )
                {
                    m_errors.push_back( std::format( "{}パス {}: {} に {} と {} を同時に指定しています", detail::scope_prefix( pass.scope ),
                                                     pass.name, describe( x.kind, x.resource ), detail::access_name( x.access ),
                                                     detail::access_name( y.access ) ) );
                }
            }
        }
    }

    void render_graph::impl::plan_states()
    {
        // リソースごとにアクセスを順に見て、連続する読み取りは1つの状態(読み取りの OR)にまとめる。
        // こうすると「SRV → SRV|間接引数」のような読み取りどうしの遷移が起きない
        std::vector<u32> order;
        order.reserve( m_accesses.size() );
        for( u32 p = 0; p < m_passes.size(); ++p )
        {
            const pass_node& pass = m_passes[ p ];
            if( pass.plan.culled )
            {
                continue;
            }
            for( u32 a = pass.first_access; a < pass.first_access + pass.access_count; ++a )
            {
                order.push_back( a );
            }
        }
        std::stable_sort( order.begin(), order.end(),
                          [ & ]( u32 a, u32 b ) { return m_accesses[ a ].resource < m_accesses[ b ].resource; } );

        std::size_t i = 0;
        while( i < order.size() )
        {
            const u32 resource = m_accesses[ order[ i ] ].resource;
            std::size_t end = i;
            while( end < order.size() && m_accesses[ order[ end ] ].resource == resource )
            {
                ++end;
            }
            // [i, end) がこのリソースのアクセス(パスの順)
            for( std::size_t k = i; k + 1 < end; ++k )
            {
                m_accesses[ order[ k ] ].plan.next = order[ k + 1 ];
            }
            const auto queue_of = [ & ]( std::size_t k ) { return m_passes[ m_accesses[ order[ k ] ].pass ].plan.exec_queue; };
            std::size_t run = i;
            while( run < end )
            {
                access_record& first = m_accesses[ order[ run ] ];
                if( is_write( first.access ) )
                {
                    first.plan.state = to_state( first.access, queue_of( run ) );
                    ++run;
                    continue;
                }
                // 連続する読み取りのうち、同じキューのものをまとめる(compute キューはピクセルシェーダーの読み取りを含む状態の
                // リソースを使えないので、キューをまたいではまとめない)
                const queue_type run_queue = queue_of( run );
                std::size_t run_end = run;
                rhi::resource_state merged = rhi::resource_state::common;
                while( run_end < end && !is_write( m_accesses[ order[ run_end ] ].access ) && queue_of( run_end ) == run_queue )
                {
                    merged |= to_state( m_accesses[ order[ run_end ] ].access, queue_of( run_end ) );
                    ++run_end;
                }
                for( std::size_t k = run; k < run_end; ++k )
                {
                    m_accesses[ order[ k ] ].plan.state = merged;
                }
                run = run_end;
            }
            i = end;
        }
    }

    // 寿命が重ならない一時リソースを同じメモリに置く: 候補を集める → 区分とキューの組ごとに格納先を決める → 組を並べて確保する → 実体を置く
    void render_graph::impl::plan_aliasing()
    {
        std::vector<alias_candidate> candidates = collect_alias_candidates();
        if( candidates.empty() )
        {
            return;
        }
        const alias_groups size = place_alias_candidates( candidates );
        alias_groups base = {};
        std::array<bool, rhi::memory_category_count> reserved = {};
        reserve_alias_memory( size, base, reserved );
        for( const alias_candidate& c : candidates )
        {
            if( reserved[ c.group / 2 ] )   // 確保できなければ、エイリアシングせずに置く
            {
                place_aliased( c, base[ c.group ] + c.offset );
            }
        }
    }

    // 対象: 1 つのキューだけで使う一時リソース(描く先にできるテクスチャは、使い始めにクリアか discard で初期化される)
    std::vector<render_graph::impl::alias_candidate> render_graph::impl::collect_alias_candidates()
    {
        std::vector<alias_candidate> candidates;
        for( u32 r = 0; r < m_resources.size(); ++r )
        {
            const resource_node& resource = m_resources[ r ];
            if( resource.imported || resource.plan.first_pass == no_index || !std::has_single_bit( static_cast<u32>( resource.plan.queues ) ) )
            {
                continue;
            }
            rhi::memory_requirements requirements;
            if( resource.kind == resource_kind::texture )
            {
                requirements = m_pool.textures.requirements( m_device, { resource.texture_desc, resource.plan.texture_usage } );
            }
            else
            {
                requirements = m_pool.buffers.requirements( m_device, buffer_kind::make( resource.buffer_desc.size, resource.plan.buffer_usage ) );
            }
            if( requirements.size == 0 )
            {
                continue;
            }
            const u32 queue = resource.plan.queues == detail::queue_bit( queue_type::async_compute ) ? 1u : 0u;
            candidates.push_back( { r, requirements, static_cast<u32>( requirements.category ) * 2 + queue } );
        }
        return candidates;
    }

    // 最初のパスで、描く先(レンダーターゲットか深度の書き込み)として使う
    bool render_graph::impl::starts_as_target( u32 r ) const noexcept
    {
        const pass_node& pass = m_passes[ m_resources[ r ].plan.first_pass ];
        for( u32 a = pass.first_access; a < pass.first_access + pass.access_count; ++a )
        {
            if( m_accesses[ a ].resource == r && ( m_accesses[ a ].access == rg_access::render_target || m_accesses[ a ].access == rg_access::depth_write ) )
            {
                return true;
            }
        }
        return false;
    }

    // 大きいものから、寿命が重なるものとメモリが重ならない、いちばん低い場所に置く。組ごとの大きさを返す
    render_graph::impl::alias_groups render_graph::impl::place_alias_candidates( std::vector<alias_candidate>& candidates ) const
    {
        std::sort( candidates.begin(), candidates.end(), [ & ]( const alias_candidate& a, const alias_candidate& b ) {
            if( a.requirements.size != b.requirements.size )
            {
                return a.requirements.size > b.requirements.size;
            }
            return m_resources[ a.resource ].plan.first_pass < m_resources[ b.resource ].plan.first_pass;
        } );
        const auto conflicts = [ & ]( const alias_candidate& a, const alias_candidate& b ) {
            const resource_node& x = m_resources[ a.resource ];
            const resource_node& y = m_resources[ b.resource ];
            return a.group == b.group && x.plan.first_pass <= y.plan.last_pass && y.plan.first_pass <= x.plan.last_pass;
        };
        alias_groups size = {};
        std::vector<u64> offsets;
        for( std::size_t i = 0; i < candidates.size(); ++i )
        {
            alias_candidate& c = candidates[ i ];
            // 置ける場所の候補: 先頭と、寿命が重なるものの直後
            offsets.assign( 1, 0 );
            for( std::size_t j = 0; j < i; ++j )
            {
                if( conflicts( c, candidates[ j ] ) )
                {
                    offsets.push_back( align_up( candidates[ j ].offset + candidates[ j ].requirements.size, c.requirements.alignment ) );
                }
            }
            std::sort( offsets.begin(), offsets.end() );
            for( const u64 offset : offsets )
            {
                const bool fits = std::none_of( candidates.begin(), candidates.begin() + static_cast<std::ptrdiff_t>( i ), [ & ]( const alias_candidate& other ) {
                    return conflicts( c, other ) && offset < other.offset + other.requirements.size && other.offset < offset + c.requirements.size;
                } );
                if( fits )
                {
                    c.offset = offset;
                    break;
                }
            }
            size[ c.group ] = std::max( size[ c.group ], c.offset + c.requirements.size );
        }
        return size;
    }

    // 区分ごとに、graphics の組 → compute の組の順に並べて1つのメモリを確保する
    void render_graph::impl::reserve_alias_memory( const alias_groups& size, alias_groups& base, std::array<bool, rhi::memory_category_count>& reserved )
    {
        constexpr u64 group_alignment = 64 * 1024;
        for( u32 category = 0; category < rhi::memory_category_count; ++category )
        {
            base[ category * 2 ] = 0;
            base[ category * 2 + 1 ] = align_up( size[ category * 2 ], group_alignment );
            const u64 total = base[ category * 2 + 1 ] + size[ category * 2 + 1 ];
            reserved[ category ] = m_pool.reserve_memory( static_cast<rhi::memory_category>( category ), total );
            if( reserved[ category ] )
            {
                m_statistics.aliased_memory += total;
            }
        }
    }

    // 決まった場所に実体を置く。格納先はこの計画で決まっていて、寿命が重なるものとは重ならないので、すぐに返してよい
    // (同じ場所・同じ定義の、寿命が重ならない別のリソースは同じ実体を使う)
    void render_graph::impl::place_aliased( const alias_candidate& c, u64 offset )
    {
        resource_node& resource = m_resources[ c.resource ];
        pool_placement place;
        place.category = c.requirements.category;
        place.offset = offset;
        place.size = c.requirements.size;
        if( !acquire_pooled( resource, &place ) )
        {
            return;
        }
        pooled( resource ).in_use = false;
        resource.plan.placed = true;
        m_statistics.unaliased_memory += c.requirements.size;
    }

    void render_graph::impl::allocate_resources()
    {
        if( m_aliasing )
        {
            plan_aliasing();
        }

        // 残り(エイリアシングしないもの): 寿命の順に確保・返却し、寿命が重ならない一時リソースは同じ実体を使い回す
        std::vector<u32> by_start;
        std::vector<u32> by_end;
        for( u32 r = 0; r < m_resources.size(); ++r )
        {
            const resource_node& resource = m_resources[ r ];
            if( !resource.imported && !resource.plan.placed && resource.plan.first_pass != no_index )
            {
                by_start.push_back( r );
                by_end.push_back( r );
            }
        }
        std::sort( by_start.begin(), by_start.end(),
                   [ & ]( u32 a, u32 b ) { return m_resources[ a ].plan.first_pass < m_resources[ b ].plan.first_pass; } );
        std::sort( by_end.begin(), by_end.end(),
                   [ & ]( u32 a, u32 b ) { return m_resources[ a ].plan.last_pass < m_resources[ b ].plan.last_pass; } );

        std::size_t next_start = 0;
        std::size_t next_end = 0;
        for( u32 p = 0; p < m_passes.size(); ++p )
        {
            for( ; next_start < by_start.size() && m_resources[ by_start[ next_start ] ].plan.first_pass == p; ++next_start )
            {
                resource_node& resource = m_resources[ by_start[ next_start ] ];
                if( !acquire_pooled( resource, nullptr ) )
                {
                    m_errors.push_back( std::format( "{} を確保できません", describe( resource.kind, by_start[ next_start ] ) ) );
                }
            }
            for( ; next_end < by_end.size() && m_resources[ by_end[ next_end ] ].plan.last_pass == p; ++next_end )
            {
                const resource_node& resource = m_resources[ by_end[ next_end ] ];
                if( resource.plan.pool_index != no_index )
                {
                    pooled( resource ).in_use = false;
                }
            }
        }
    }

    bool render_graph::impl::acquire_pooled( resource_node& resource, const pool_placement* place )
    {
        resource_plan& plan = resource.plan;
        // 置く場所があればエイリアシングのメモリに、無ければ空いている実体を使い回す
        const auto take = [ & ]<class Kind>( pool_items<Kind>& items, const typename Kind::key& key ) -> typename Kind::handle {
            const pool_request<typename Kind::key> request{ key, resource.name, m_frame };
            const pool_acquired got = place ? items.acquire_placed( m_device, request, *place, m_pool.memory( place->category ) )
                                            : items.acquire( m_device, request, plan.queues );
            plan.pool_index = got.index;
            plan.first_user = got.first_user;
            return got.index != no_index ? items.items[ got.index ].handle.get() : typename Kind::handle{};
        };
        const bool texture = resource.kind == resource_kind::texture;
        if( texture )
        {
            resource.texture = take( m_pool.textures, texture_kind::key{ resource.texture_desc, plan.texture_usage } );
        }
        else
        {
            resource.buffer = take( m_pool.buffers, buffer_kind::make( resource.buffer_desc.size, plan.buffer_usage ) );
        }
        if( plan.pool_index == no_index )
        {
            return false;
        }
        ++( texture ? m_statistics.transient_textures : m_statistics.transient_buffers );
        return true;
    }

    // history_texture() / persistent_texture() の実体は作るときに用途を決めるので、それを超える使い方はエラーにする
    void render_graph::impl::check_persistent_usage()
    {
        for( u32 r = 0; r < m_resources.size(); ++r )
        {
            const resource_node& resource = m_resources[ r ];
            const u32 allowed = static_cast<u32>( resource.persistent_usage );
            if( allowed != 0 && ( static_cast<u32>( resource.plan.texture_usage ) & ~allowed ) != 0 )
            {
                m_errors.push_back( std::format( "{} の使い方が、作ったときの usage(history_texture() / persistent_texture())にありません", describe( resource.kind, r ) ) );
            }
        }
    }

    pool_slot& render_graph::impl::pooled( const resource_node& resource )
    {
        NE_ASSERT( !resource.imported && resource.plan.pool_index != no_index );
        if( resource.kind == resource_kind::texture )
        {
            return m_pool.textures.items[ resource.plan.pool_index ];
        }
        return m_pool.buffers.items[ resource.plan.pool_index ];
    }

    result<void> render_graph::impl::compile()
    {
        if( m_compiled )
        {
            return make_error( "compile() は1フレームに1回だけ呼べます" );
        }
        if( !m_errors.empty() )
        {
            return fail_compile();
        }
        if( m_plan_cache_enabled )
        {
            write_signature( m_signature );
            if( reuse_plan( m_signature ) )
            {
                m_compiled = true;
                return {};
            }
        }
        cull_passes();
        choose_queues();
        compute_lifetimes();
        check_persistent_usage();
        if( m_errors.empty() )
        {
            plan_states();
            allocate_resources();
        }
        if( !m_errors.empty() )
        {
            return fail_compile();
        }
        m_statistics.passes = static_cast<u32>( m_passes.size() ) - m_statistics.culled_passes;
        if( m_plan_cache_enabled )
        {
            store_plan( m_signature );
        }
        else
        {
            m_cached_plan.valid = false;
        }
        m_compiled = true;
        return {};
    }

    result<void> render_graph::impl::fail_compile()
    {
        std::string message = "レンダーグラフの構築に失敗しました:";
        for( const std::string& e : m_errors )
        {
            message += "\n  ";
            message += e;
        }
        m_pool.release_all();
        m_cached_plan.valid = false;
        return make_error( std::move( message ) );
    }
}
