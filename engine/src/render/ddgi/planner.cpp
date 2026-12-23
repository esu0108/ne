// render::ddgi_planner: フレームごとに、部品をこの順に呼ぶ
//   1. ボリュームをそろえる(無くなったボリュームを外し、形の変わったボリュームを作り直す。索引のボリュームの並びをこのフレームの順にする)
//   2. 知らされた範囲にマークを付ける(invalidate_region())
//   3. 置くブリックを選び(brick_stream。全体のベイクのブリックが先)、読み終わったブリックの初めの値を決める
//   4. 静的な物の一覧を直し、変化の近くのブリックを比べ直す(static_index、brick_scheduler)
//   5. 初めの値を送り、光の変化を見て、ベイクするプローブを選ぶ(brick_scheduler)
//   6. 全体のベイクの終わったブリックを出し(bake_job)、フェードを進めて、索引を書く(index_layout)

#include "ne/render/ddgi_planner.h"

#include "render/ddgi/bake_job.h"
#include "render/ddgi/brick_cache.h"
#include "render/ddgi/brick_scheduler.h"
#include "render/ddgi/brick_stream.h"
#include "render/ddgi/index_layout.h"
#include "render/ddgi/slot_allocator.h"
#include "render/ddgi/static_index.h"
#include "render/ddgi/volume_state.h"

namespace ne::render
{
    using namespace ddgi_detail;

    struct ddgi_planner::impl
    {
        std::vector<volume_state> volumes;   // 索引のボリュームの並び
        slot_allocator slots;
        index_layout index;
        static_index statics;                // シーンの静的な物
        stale_bricks stale;                  // ファイルの値が古いブリック
        brick_cache cache;                   // 外したブリックの値(CPU)
        std::optional<bake_job> job;
        std::vector<ddgi_region> regions;             // 次の plan() でマークを付ける範囲
        std::vector<std::pair<u64, u32>> delivered;   // 粗い代わりを作り直した(ボリューム、ブリック)。次の plan() で索引に書く
        u64 next_generation = 0;

        // 外して読み戻しを待っているブリック(読み戻したらキャッシュに入れる中身)
        struct pending_eviction
        {
            u64 generation = 0;
            brick_cache::entry contents;   // probes は空
        };
        std::map<std::pair<u64, u32>, pending_eviction> evicting;

        // このフレームの結果
        std::vector<ddgi_eviction> evictions;
        std::vector<ddgi_record> records;
        std::vector<ddgi_upload> uploads;
        std::vector<ddgi_update> updates;
        std::vector<ddgi_bake_brick> bake_out;
        ddgi_statistics statistics;

        volume_state* find( u64 key ) noexcept
        {
            const auto it = std::ranges::find( volumes, key, &volume_state::key );
            return it != volumes.end() ? &*it : nullptr;
        }

        const volume_state* find( u64 key ) const noexcept
        {
            const auto it = std::ranges::find( volumes, key, &volume_state::key );
            return it != volumes.end() ? &*it : nullptr;
        }

        void reset( u32 slot_count )
        {
            volumes.clear();
            slots.reset( slot_count );
            index.invalidate();
            evicting.clear();   // GPU の値が無くなった(CPU のキャッシュは残す)
        }

        void erase( u64 key )
        {
            if( volume_state* v = find( key ) )
            {
                for( auto& [ brick_index, b ] : v->active )
                {
                    slots.release( b.residency.slot );
                }
                slots.forget( key );   // 待機のスロットも空ける(CPU のキャッシュは、同じ形で作り直せば使う)
                std::erase_if( evicting, [ key ]( const auto& e ) { return e.first.first == key; } );
                std::erase_if( volumes, [ key ]( const volume_state& x ) { return x.key == key; } );
                index.invalidate();
            }
        }

        // 1. このフレームのボリューム(先頭の max_ddgi_volumes 個)にそろえる。インデックスを読み込み中の新しいボリュームはまだ使わない
        void sync_volumes( std::span<const ddgi_volume> used, float spacing )
        {
            // 無くなったボリュームを先に外す(空いたスロットを、このフレームの新しいブリックが使う)
            std::vector<u64> gone;
            for( const volume_state& x : volumes )
            {
                if( std::ranges::find( used, x.key, &ddgi_volume::key ) == used.end() )
                {
                    gone.push_back( x.key );
                }
            }
            for( const u64 key : gone )
            {
                erase( key );
            }
            std::vector<u64> order;
            for( const ddgi_volume& v : used )
            {
                if( !ddgi_usable_world( v.world ) )
                {
                    erase( v.key );
                    ++statistics.dropped;
                    continue;
                }
                const glm::vec3 box = ddgi_box_size( v.size );
                const glm::uvec3 counts = ddgi_counts( v.world, box, spacing );
                const bool loading = v.probes.state() == asset::asset_state::loading;
                volume_state* state = find( v.key );
                if( state && !loading && !state->same_shape( v, box, counts ) )
                {
                    erase( v.key );   // 配置・大きさ・数・インデックスが変わった: 初めからやり直す
                    state = nullptr;
                }
                if( !state )
                {
                    if( loading )
                    {
                        ++statistics.loading;
                        continue;
                    }
                    volume_state& added = volumes.emplace_back( volume_state::create( v, box, counts, spacing, ++next_generation ) );
                    if( !added.index )
                    {
                        stale.forget( v.key );   // ファイルの値を使わない(古いマークも要らない)
                    }
                    cache.keep_if_same( added.key, added.shape, added.mode );
                    index.invalidate();
                }
                order.push_back( v.key );
            }
            // 索引のボリュームの並びを、このフレームのボリュームの順にする
            for( std::size_t i = 0; i < order.size(); ++i )
            {
                if( volumes[ i ].key != order[ i ] )
                {
                    const auto it = std::ranges::find( volumes, order[ i ], &volume_state::key );
                    std::iter_swap( volumes.begin() + static_cast<std::ptrdiff_t>( i ), it );
                    index.invalidate();
                }
            }
        }

        // 2. 範囲にかかるブリック: 置いているものは近くのプローブにマークを付け、すべてにファイルの値が古いマークを付ける
        void apply_regions( const ddgi_settings& settings )
        {
            for( const ddgi_region& r : regions )
            {
                const float reach = r.radius + settings.influence_distance;
                for( volume_state& v : volumes )
                {
                    v.shape.for_each_brick_near( r.center, reach, [ & ]( u32 brick ) {
                        if( !touches( v.shape.brick_bounds( brick ), r.center, reach ) )
                        {
                            return;
                        }
                        stale.mark( v.key, brick );
                        cache.erase( v.key, brick );
                        evicting.erase( { v.key, brick } );
                        if( const auto it = v.active.find( brick ); it != v.active.end() && it->second.residency.placed )
                        {
                            mark_near( v.shape, it->second, r.center, r.radius, settings );
                        }
                        if( const auto it = v.parked.find( brick ); it != v.parked.end() )
                        {
                            mark_near( v.shape, it->second, r.center, r.radius, settings );   // 戻ったときにベイクし直す
                        }
                    } );
                }
            }
            regions.clear();
        }

        // 4. 静的な物の一覧を直し、変化の近く(と、まだ比べていない・そろってから比べていない)ブリックを比べ直す
        void apply_statics( const scene_state& scene_info, const ddgi_settings& settings )
        {
            std::vector<ddgi_region> changed;
            if( scene_info.statics_reset )
            {
                statics.clear();
            }
            else
            {
                for( const dgf::static_signature& s : scene_info.statics_removed )
                {
                    statics.remove( s );
                    changed.push_back( { center_of( s ), radius_of( s ) } );
                }
            }
            for( const dgf::static_signature& s : scene_info.statics_added )
            {
                statics.add( s );
                if( !scene_info.statics_reset )
                {
                    changed.push_back( { center_of( s ), radius_of( s ) } );
                }
            }
            for( volume_state& v : volumes )
            {
                for( auto& [ brick_index, b ] : v.active )
                {
                    if( !b.residency.placed )
                    {
                        continue;
                    }
                    const ddgi_bounds box = v.shape.brick_bounds( brick_index );
                    const auto close_to = [ & ]( const ddgi_region& r ) { return touches( box, r.center, r.radius + settings.influence_distance ); };
                    if( !b.contents.tracked || scene_info.statics_reset || ( scene_info.statics_settled && !b.contents.settled_checked ) || std::ranges::any_of( changed, close_to ) )
                    {
                        track_statics( statics, v, b, scene_info.statics_settled, settings );
                    }
                }
            }
        }

        // 送り終えたブリックを表に載せ、フェードを進める
        void advance_fades( float delta_time, const ddgi_settings& settings )
        {
            const float step = settings.fade_time > 0.0f ? std::max( delta_time, 0.0f ) / settings.fade_time : 1.0f;
            for( u32 vi = 0; vi < volumes.size(); ++vi )
            {
                volume_state& v = volumes[ vi ];
                for( auto& [ brick_index, b ] : v.active )
                {
                    if( !b.ready() )
                    {
                        continue;
                    }
                    brick_residency& r = b.residency;
                    if( r.fade == 0.0f )
                    {
                        index.write_table( v, brick_index );   // 送り終えた: 使い始める
                    }
                    const float fade = std::min( r.fade + std::max( step, 1e-6f ), 1.0f );
                    if( fade != r.fade )
                    {
                        r.fade = fade;
                        index.write_slot( r.slot, vi, brick_index, fade );
                    }
                }
            }
        }

        // 作り直した粗い代わりを索引に書く(索引を作り直したフレームは、もう入っている)
        void write_delivered()
        {
            for( const auto& [ key, brick ] : delivered )
            {
                const volume_state* v = find( key );
                if( !v )
                {
                    continue;
                }
                if( const auto ambient = v->ambient_override.find( brick ); ambient != v->ambient_override.end() )
                {
                    index.write_ambient( *v, brick, ambient->second );
                }
            }
            delivered.clear();
        }

        // 待機させたブリックの値を読み戻す(取り上げられても CPU から戻せる)
        void request_evictions( std::span<const std::pair<u32, u32>> read_back )
        {
            for( const auto& [ vi, brick ] : read_back )
            {
                const volume_state& v = volumes[ vi ];
                const brick_state& b = v.parked.at( brick );
                evictions.push_back( { .key = v.key, .brick = brick, .slot = b.residency.slot } );
                evicting[ { v.key, brick } ] = { .generation = v.generation, .contents = { .accepted = b.contents.accepted, .lighting = b.contents.lighting } };
            }
        }

        void collect_statistics()
        {
            for( const volume_state& v : volumes )
            {
                records.push_back( { .key = v.key, .counts = v.shape.counts, .world = v.shape.world, .size = v.shape.size, .spacing = v.shape.spacing } );
                ++statistics.volumes;
                statistics.waiting += v.waiting;
                statistics.parked += static_cast<u32>( v.parked.size() );
                for( const auto& [ brick_index, b ] : v.active )
                {
                    if( !b.ready() )
                    {
                        statistics.loading += b.residency.placed ? 1u : 0u;   // まだ GPU へ送っている
                        continue;
                    }
                    ++statistics.bricks;
                    statistics.probes += static_cast<u32>( std::popcount( b.inside ) );
                }
            }
            statistics.updates = static_cast<u32>( updates.size() );
            statistics.cached = cache.size();
        }

        // 全体のベイクが使えるスロットの数(残りはカメラの近くの表示に使う)
        u32 job_slots( const ddgi_settings& settings ) const noexcept
        {
            const float ratio = std::isfinite( settings.bake_slot_ratio ) ? std::clamp( settings.bake_slot_ratio, 0.05f, 1.0f ) : 0.75f;
            const u32 n = static_cast<u32>( std::ceil( static_cast<float>( slots.capacity() ) * ratio ) );
            return std::clamp( n, 1u, std::max( slots.capacity(), 1u ) );
        }
    };

    ddgi_planner::ddgi_planner() : m_impl( std::make_unique<impl>() ) {}

    ddgi_planner::~ddgi_planner() = default;

    void ddgi_planner::plan( std::span<const ddgi_volume> volumes, const scene_state& scene_info, const ddgi_settings& settings )
    {
        impl& s = *m_impl;
        s.records.clear();
        s.uploads.clear();
        s.updates.clear();
        s.bake_out.clear();
        s.evictions.clear();
        s.statistics = {};
        s.index.begin_frame( settings );
        if( s.job && s.job->finished() )
        {
            s.job.reset();   // 前のフレームに終わったことを知らせた
        }
        if( s.slots.capacity() != settings.slot_count() )
        {
            s.reset( settings.slot_count() );   // バッファを作り直した
        }
        s.slots.begin_frame();
        s.cache.set_budget( settings.cache_bytes );

        const std::span<const ddgi_volume> used = volumes.first( std::min<std::size_t>( volumes.size(), max_ddgi_volumes ) );
        const float spacing = ddgi_spacing( used, settings );
        s.statistics.spacing = spacing;
        s.sync_volumes( used, spacing );
        s.apply_regions( settings );

        const std::vector<std::pair<u32, u32>> forced = s.job ? s.job->fill( s.volumes, s.job_slots( settings ) ) : std::vector<std::pair<u32, u32>>{};
        const stream_result streamed = stream_bricks(
            s.volumes, s.slots, s.index, { .camera = scene_info.camera, .loader = scene_info.bricks, .forced = forced, .read_back = settings.cache_bytes > 0 }, settings );
        s.request_evictions( streamed.read_back );
        if( s.job )
        {
            s.job->attach( s.volumes, forced, settings );
        }
        s.statistics.loading += place_bricks( s.volumes, s.stale, s.cache, settings );
        s.apply_statics( scene_info, settings );

        const std::vector<brick_ref> placed = placed_bricks( s.volumes );
        upload_bricks( placed, settings, s.uploads );
        if( scene_info.lighting )
        {
            track_lighting( placed, *scene_info.lighting, settings );
            if( s.job )
            {
                s.job->limit( s.volumes );
            }
            s.statistics.pending += select_updates( placed, settings, s.updates );
            s.statistics.refreshing += refresh_updates( placed, settings, s.updates );
        }
        else
        {
            for( const brick_ref& r : placed )
            {
                s.statistics.pending += r.brick->bake.schedule.pending();   // 光が決まるまで待つ
            }
        }
        if( s.job )
        {
            s.job->report( s.volumes, settings, s.bake_out );
        }
        s.advance_fades( scene_info.delta_time, settings );
        if( s.index.dirty() )
        {
            s.index.build( s.volumes, s.slots.capacity(), settings );
            s.delivered.clear();   // 作り直した索引に入っている
        }
        s.write_delivered();
        s.index.finish();
        s.collect_statistics();
    }

    void ddgi_planner::invalidate() noexcept
    {
        m_impl->reset( m_impl->slots.capacity() );
        if( m_impl->job )
        {
            m_impl->job->fail();   // 置いていた値が無くなった
        }
    }

    void ddgi_planner::invalidate_region( glm::vec3 center, float radius )
    {
        m_impl->regions.push_back( { center, std::max( radius, 0.0f ) } );
    }

    // ---- ddgi_full_bake

    void ddgi_full_bake::start( u64 request, u64 key )
    {
        m_planner.m_impl->job.emplace( request, key );
    }

    std::span<const ddgi_bake_brick> ddgi_full_bake::bricks() const noexcept { return m_planner.m_impl->bake_out; }

    std::optional<ddgi_bake_status> ddgi_full_bake::status() const noexcept
    {
        const auto& bake = m_planner.m_impl->job;
        return bake ? std::optional( bake->status() ) : std::nullopt;
    }

    void ddgi_full_bake::deliver( u64 request, u64 key, u32 brick, std::span<const std::byte> probes )
    {
        ddgi_planner::impl& s = *m_planner.m_impl;
        if( !s.job || !s.job->deliver( request, key, brick, probes ) )
        {
            return;
        }
        volume_state* v = s.find( key );
        const std::optional<std::array<glm::vec3, 6>> ambient = v ? ddgi_ambient( probes ) : std::nullopt;
        if( ambient )
        {
            v->ambient_override[ brick ] = pack_ambient( *ambient );
            s.delivered.push_back( { key, brick } );
        }
    }

    std::span<const ddgi_eviction> ddgi_planner::evictions() const noexcept { return m_impl->evictions; }

    void ddgi_planner::store_evicted( u64 key, u32 brick, std::span<const std::byte> probes )
    {
        impl& s = *m_impl;
        const auto pending = s.evicting.find( { key, brick } );
        if( pending == s.evicting.end() )
        {
            return;   // 待つ間に範囲を知らされた・作り直した
        }
        brick_cache::entry contents = std::move( pending->second.contents );
        const u64 generation = pending->second.generation;
        s.evicting.erase( pending );
        volume_state* v = s.find( key );
        if( !v || v->generation != generation || probes.size() != dgf::brick_bytes )
        {
            return;
        }
        if( const std::optional<std::array<glm::vec3, 6>> ambient = ddgi_ambient( probes ) )
        {
            v->ambient_override[ brick ] = pack_ambient( *ambient );   // 遠くからも、ベイクした色で照らす
            s.delivered.push_back( { key, brick } );
        }
        contents.probes.assign( probes.begin(), probes.end() );
        s.cache.put( key, v->shape, v->mode, brick, std::move( contents ) );
    }

    std::span<const ddgi_record> ddgi_planner::records() const noexcept { return m_impl->records; }
    std::span<const ddgi_upload> ddgi_planner::uploads() const noexcept { return m_impl->uploads; }
    std::span<const ddgi_update> ddgi_planner::updates() const noexcept { return m_impl->updates; }
    const ddgi_statistics& ddgi_planner::statistics() const noexcept { return m_impl->statistics; }
    std::span<const std::byte> ddgi_planner::index() const noexcept { return m_impl->index.bytes(); }
    std::span<const ddgi_index_write> ddgi_planner::index_writes() const noexcept { return m_impl->index.writes(); }
    bool ddgi_planner::index_rewrite() const noexcept { return m_impl->index.rewrite(); }

    std::optional<ddgi_bounds> ddgi_planner::resident_bounds() const noexcept
    {
        std::optional<ddgi_bounds> out;
        for( const volume_state& v : m_impl->volumes )
        {
            for( const auto& [ brick_index, b ] : v.active )
            {
                if( b.residency.placed )
                {
                    merge( out, v.shape.brick_bounds( brick_index ) );
                }
            }
        }
        return out;
    }

    std::vector<ddgi_resident_brick> ddgi_planner::resident( u64 key ) const
    {
        std::vector<ddgi_resident_brick> out;
        if( const volume_state* v = m_impl->find( key ) )
        {
            for( const auto& [ brick_index, b ] : v->active )
            {
                if( b.ready() )
                {
                    out.push_back( { .index = brick_index, .slot = b.residency.slot, .complete = b.clean(), .accepted = b.contents.accepted, .lighting = b.contents.lighting } );
                }
            }
        }
        return out;
    }

    bool ddgi_planner::complete( u64 key ) const noexcept
    {
        const volume_state* v = m_impl->find( key );
        return v && v->waiting == 0 && std::ranges::all_of( v->active, []( const auto& entry ) { return entry.second.finished(); } );
    }
}
