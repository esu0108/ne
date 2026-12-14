#include "render/light_probes/brick_stream.h"

namespace ne::render::light_probe_detail
{
    namespace
    {
        struct candidate
        {
            float distance;   // 頼まれたもの(forced)は −1
            u32 volume;
            u32 brick;
        };

        // 置きたいブリック(頼まれたものと、カメラから reach の中。置いてあるものは keep の中)を近い順に
        std::vector<candidate> gather_candidates( std::span<volume_state> volumes, const stream_request& request, const light_probe_settings& settings )
        {
            const glm::vec3 camera = request.camera;
            const std::span<const std::pair<u32, u32>> forced = request.forced;
            std::vector<candidate> candidates;
            for( const auto& [ vi, brick ] : forced )
            {
                candidates.push_back( { -1.0f, vi, brick } );
            }
            const auto is_forced = [ & ]( u32 vi, u32 brick ) { return std::ranges::binary_search( forced, std::pair<u32, u32>( vi, brick ) ); };
            const float reach = std::isfinite( settings.stream_distance ) ? std::max( settings.stream_distance, 0.0f ) : 1e6f;
            const float keep = reach * std::max( settings.unload_ratio, 1.0f );
            for( u32 vi = 0; vi < volumes.size(); ++vi )
            {
                volume_state& v = volumes[ vi ];
                v.shape.for_each_brick_near( camera, keep, [ & ]( u32 brick ) {
                    const light_probe_bounds box = v.shape.brick_bounds( brick );
                    const float distance = glm::length( glm::max( glm::max( box.min - camera, camera - box.max ), glm::vec3( 0.0f ) ) );
                    const bool resident = v.active.contains( brick );
                    if( ( distance <= reach || ( resident && distance <= keep ) ) && !is_forced( vi, brick ) )
                    {
                        candidates.push_back( { distance, vi, brick } );
                    }
                } );
            }
            std::ranges::sort( candidates, []( const candidate& a, const candidate& b ) {
                return std::tie( a.distance, a.volume, a.brick ) < std::tie( b.distance, b.volume, b.brick );
            } );
            return candidates;
        }

        // ボリュームごとの置くブリック(並べて)。スロットに入りきらない分はボリュームの waiting に数える
        std::vector<std::vector<u32>> wanted_bricks( std::span<volume_state> volumes, std::span<const candidate> candidates, std::size_t chosen )
        {
            std::vector<std::vector<u32>> wanted( volumes.size() );
            for( volume_state& v : volumes )
            {
                v.waiting = 0;
            }
            for( std::size_t i = 0; i < candidates.size(); ++i )
            {
                if( i < chosen )
                {
                    wanted[ candidates[ i ].volume ].push_back( candidates[ i ].brick );
                }
                else
                {
                    ++volumes[ candidates[ i ].volume ].waiting;
                }
            }
            for( std::vector<u32>& bricks : wanted )
            {
                std::ranges::sort( bricks );
            }
            return wanted;
        }

        // 要らなくなったものを外す(空いたスロットを新しいブリックが使う)。送り終えたブリックは、値をスロットに残して待機させる
        void unload_unwanted( std::span<volume_state> volumes, std::span<const std::vector<u32>> wanted, slot_allocator& allocator, index_layout& index,
                              bool read_back, stream_result& out )
        {
            for( u32 vi = 0; vi < volumes.size(); ++vi )
            {
                volume_state& v = volumes[ vi ];
                for( auto it = v.active.begin(); it != v.active.end(); )
                {
                    if( std::ranges::binary_search( wanted[ vi ], it->first ) )
                    {
                        ++it;
                        continue;
                    }
                    const u32 brick = it->first;
                    brick_state& b = it->second;
                    index.clear_slot( b.residency.slot );
                    if( b.ready() )
                    {
                        const bool keep_values = read_back && b.contents.modified && b.clean();
                        allocator.park( b.residency.slot, v.key, brick, keep_values );
                        b.residency.fade = 0.0f;
                        b.contents.tracked = false;   // 戻ったときに、今の静的な物と比べ直す
                        if( keep_values )
                        {
                            out.read_back.push_back( { vi, brick } );
                        }
                        v.parked.insert( v.active.extract( it++ ) );
                    }
                    else
                    {
                        allocator.release( b.residency.slot );
                        it = v.active.erase( it );
                    }
                    index.write_table( v, brick );
                }
            }
        }

        // 待機していたブリックを戻す(新しいブリックより先に。戻すものを取り上げさせない)
        void restore_parked( std::span<volume_state> volumes, std::span<const candidate> chosen, slot_allocator& allocator, index_layout& index )
        {
            for( const candidate& c : chosen )
            {
                volume_state& v = volumes[ c.volume ];
                if( const auto parked = v.parked.find( c.brick ); parked != v.parked.end() && !v.active.contains( c.brick ) )
                {
                    const std::optional<u32> slot = allocator.unpark( v.key, c.brick );
                    parked->second.residency.slot = *slot;
                    index.write_slot( *slot, c.volume, c.brick, 0.0f );   // 表には、フェードを始めるときに載せる
                    v.active.insert( v.parked.extract( parked ) );
                }
            }
        }

        // 新しいブリックにスロットを渡し、読み込みを頼む
        void load_new( std::span<volume_state> volumes, std::span<const candidate> chosen, slot_allocator& allocator, index_layout& index,
                       const stream_request& request )
        {
            for( const candidate& c : chosen )
            {
                volume_state& v = volumes[ c.volume ];
                bool added = false;
                brick_state& b = v.place( c.brick, added );
                b.residency.distance = c.distance;
                if( !added )
                {
                    continue;
                }
                const std::optional<slot_allocator::acquired> slot = allocator.acquire();
                if( !slot )
                {
                    v.active.erase( b.index );   // 待機に入ったばかりのスロットしか無い(次のフレームに置く)
                    ++v.waiting;
                    continue;
                }
                if( slot->reclaimed )
                {
                    // 待機を取り上げた: そのブリックの値はスロットから消える
                    const auto owner = std::ranges::find( volumes, slot->reclaimed->key, &volume_state::key );
                    if( owner != volumes.end() )
                    {
                        owner->parked.erase( slot->reclaimed->brick );
                    }
                }
                b.residency.slot = slot->slot;
                index.write_slot( b.residency.slot, c.volume, b.index, 0.0f );
                const lpf::brick_entry* entry = v.entry( b.index );
                if( entry && request.loader )
                {
                    b.residency.asset = request.loader->load( entry->brick );
                }
            }
        }
    }

    stream_result stream_bricks( std::span<volume_state> volumes, slot_allocator& allocator, index_layout& index, const stream_request& request,
                                 const light_probe_settings& settings )
    {
        const std::vector<candidate> candidates = gather_candidates( volumes, request, settings );
        const std::size_t count = std::min<std::size_t>( candidates.size(), allocator.capacity() );
        const std::span<const candidate> chosen( candidates.data(), count );
        const std::vector<std::vector<u32>> wanted = wanted_bricks( volumes, candidates, count );
        stream_result out;
        unload_unwanted( volumes, wanted, allocator, index, request.read_back, out );
        restore_parked( volumes, chosen, allocator, index );
        load_new( volumes, chosen, allocator, index, request );
        return out;
    }

    u32 place_bricks( std::span<volume_state> volumes, const stale_bricks& stale, brick_cache& cache, const light_probe_settings& settings )
    {
        u32 loading = 0;
        for( volume_state& v : volumes )
        {
            for( auto& [ brick_index, b ] : v.active )
            {
                brick_residency& r = b.residency;
                if( r.placed )
                {
                    continue;
                }
                std::optional<brick_cache::entry> cached = b.job.preset ? std::nullopt : cache.take( v.key, brick_index );
                if( cached && cached->probes.size() != lpf::brick_bytes )
                {
                    cached.reset();
                }
                if( !b.job.preset && !cached && r.asset.state() == asset::asset_state::loading )
                {
                    ++loading;
                    continue;
                }
                const light_probe_brick* data = r.asset.get();
                if( b.job.preset )
                {
                    // 全体のベイクの 2 巡目: 1 巡目の値から、残りの bounces を(動かさずに)
                    r.initial = std::move( *b.job.preset );
                    b.job.preset.reset();
                    r.initial.resize( lpf::brick_bytes );
                    rebake( b, settings, false );
                    b.bake.schedule.set_repeats( settings.bounces > 1 ? settings.bounces - 2 : 0 );
                }
                else if( cached )
                {
                    // 外したときに読み戻した値(ファイルより新しい)
                    r.initial = std::move( cached->probes );
                    b.contents.accepted = std::move( cached->accepted );
                    b.contents.lighting = cached->lighting;
                    b.contents.modified = true;
                }
                else if( data && data->index == brick_index && data->probes.size() == lpf::brick_bytes )
                {
                    r.initial = data->probes;
                    b.contents.accepted = data->statics;
                    std::ranges::sort( b.contents.accepted, signature_less );
                    if( data->lighting )
                    {
                        b.contents.lighting = light_probe_lighting::from( *data->lighting );
                    }
                    if( stale.contains( v.key, brick_index ) )
                    {
                        rebake( b, settings, true );   // ファイルの値は invalidate_region() より前のもの
                    }
                }
                else
                {
                    r.initial.assign( lpf::brick_bytes, std::byte{ 0 } );   // 状態 0(まだ値が無い)
                    rebake( b, settings, true );
                }
                r.asset = {};
                r.placed = true;
            }
        }
        return loading;
    }

    std::vector<brick_ref> placed_bricks( std::span<volume_state> volumes )
    {
        std::vector<brick_ref> out;
        for( volume_state& v : volumes )
        {
            for( auto& [ brick_index, b ] : v.active )
            {
                if( b.residency.placed )
                {
                    out.push_back( { &v, &b } );
                }
            }
        }
        std::ranges::stable_sort( out, []( const brick_ref& a, const brick_ref& b ) { return a.brick->residency.distance < b.brick->residency.distance; } );
        return out;
    }

    void upload_bricks( std::span<const brick_ref> bricks, const light_probe_settings& settings, std::vector<light_probe_upload>& out )
    {
        u64 budget = std::max<u64>( settings.max_upload_bytes, lpf::probe_bytes );
        for( const brick_ref& r : bricks )
        {
            brick_residency& b = r.brick->residency;
            if( b.ready() || budget < lpf::probe_bytes )
            {
                continue;
            }
            const u32 n = static_cast<u32>( std::min<u64>( brick_probes - b.uploaded, budget / lpf::probe_bytes ) );
            const auto begin = b.initial.begin() + static_cast<std::ptrdiff_t>( u64{ b.uploaded } * lpf::probe_bytes );
            out.push_back( { .first_probe = b.slot * brick_probes + b.uploaded,
                             .bytes = std::vector<std::byte>( begin, begin + static_cast<std::ptrdiff_t>( u64{ n } * lpf::probe_bytes ) ) } );
            b.uploaded += n;
            budget -= u64{ n } * lpf::probe_bytes;
        }
    }
}
