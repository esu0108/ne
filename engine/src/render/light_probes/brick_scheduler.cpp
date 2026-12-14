#include "render/light_probes/brick_scheduler.h"

namespace ne::render::light_probe_detail
{
    namespace
    {
        constexpr float max_hysteresis = 0.99f;
        constexpr float refresh_residual = 0.05f;   // 前の値の残りがこれを下回ったら撮り直しをやめる

        float hysteresis_of( const light_probe_settings& settings ) noexcept { return std::clamp( settings.hysteresis, 0.0f, max_hysteresis ); }
    }

    void track_statics( const static_index& statics, const volume_state& v, brick_state& b, bool settled, const light_probe_settings& settings )
    {
        brick_contents& c = b.contents;
        std::vector<lpf::static_signature> current = statics.query( v.shape.brick_bounds( b.index ), settings.influence_distance );
        const std::vector<lpf::static_signature> added = difference( current, c.accepted );
        std::vector<lpf::static_signature> removed = difference( c.accepted, current );
        if( !settled )
        {
            // そろう前は、前に見えていて今は無いものだけ(まだ現れていないものは消えたことにしない)
            const std::vector<lpf::static_signature> vanished = difference( c.observed, current );
            std::vector<lpf::static_signature> seen;
            std::ranges::set_intersection( vanished, removed, std::back_inserter( seen ), signature_less );
            removed = std::move( seen );
        }
        for( const lpf::static_signature& s : added )
        {
            mark_near( v.shape, b, s, settings );
        }
        for( const lpf::static_signature& s : removed )
        {
            mark_near( v.shape, b, s, settings );
        }
        if( !added.empty() || !removed.empty() )
        {
            std::vector<lpf::static_signature> next = difference( c.accepted, removed );
            next.insert( next.end(), added.begin(), added.end() );
            std::ranges::sort( next, signature_less );
            c.accepted = std::move( next );
        }
        c.observed = std::move( current );
        c.tracked = true;
        c.settled_checked = settled;
    }

    void track_lighting( std::span<const brick_ref> bricks, const light_probe_lighting& lighting, const light_probe_settings& settings )
    {
        for( const brick_ref& r : bricks )
        {
            brick_state& b = *r.brick;
            std::optional<light_probe_lighting>& baked = b.contents.lighting;
            const bool changed = baked && !baked->matches( lighting );
            if( changed && r.volume->mode == light_probe_mode::dynamic )
            {
                b.bake.refresh_cycles = refresh_cycles_of( settings );
            }
            else if( changed )
            {
                rebake( b, settings, false );   // 形は同じなので動かさない
            }
            if( !baked || changed )
            {
                baked = lighting;   // dynamic は少しずつ変わる光を、0.5 度・1% ずつの段で追う
            }
        }
    }

    u32 select_updates( std::span<const brick_ref> bricks, const light_probe_settings& settings, std::vector<light_probe_update>& out )
    {
        u32 pending = 0;
        for( const brick_ref& r : bricks )
        {
            brick_state& b = *r.brick;
            const volume_state& v = *r.volume;
            b.bake.selected = false;
            if( b.ready() )
            {
                const u32 limit = settings.max_updates - std::min( settings.max_updates, static_cast<u32>( out.size() ) );
                b.bake.selected = b.bake.schedule.sweep( b.inside, limit, [ & ]( probe_pass pass ) {
                    out.push_back( b.update_of( v.shape, pass.local, pass.relocate ) );
                } ) > 0;
                b.contents.modified = b.contents.modified || b.bake.selected;
            }
            pending += b.bake.schedule.pending();
        }
        return pending;
    }

    u32 refresh_updates( std::span<const brick_ref> bricks, const light_probe_settings& settings, std::vector<light_probe_update>& out )
    {
        const float blend = 1.0f - hysteresis_of( settings );
        u32 refreshing = 0;
        for( const brick_ref& r : bricks )
        {
            brick_state& b = *r.brick;
            brick_bake& bake = b.bake;
            const volume_state& v = *r.volume;
            if( v.mode != light_probe_mode::dynamic || bake.refresh_cycles == 0 || !b.finished() || bake.selected )
            {
                continue;
            }
            ++refreshing;
            for( u32 n = 0; n < brick_probes && bake.refresh_cycles > 0 && out.size() < settings.max_updates; ++n )
            {
                const u32 i = bake.refresh_cursor;
                bake.refresh_cursor = ( bake.refresh_cursor + 1 ) % brick_probes;
                if( bake.refresh_cursor == 0 )
                {
                    --bake.refresh_cycles;   // 1 巡した
                }
                if( ( b.inside >> i ) & 1u )
                {
                    light_probe_update u = b.update_of( v.shape, i, false );
                    u.blend = blend;
                    out.push_back( u );
                    b.contents.modified = true;
                }
            }
        }
        return refreshing;
    }

    u32 refresh_cycles_of( const light_probe_settings& settings ) noexcept
    {
        const float h = hysteresis_of( settings );
        return h <= 0.0f ? 1u : static_cast<u32>( std::ceil( std::log( refresh_residual ) / std::log( h ) ) );
    }
}
