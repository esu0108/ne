#include "pipeline_profile.h"

#include "editor_pipeline.h"

#include <algorithm>
#include <functional>
#include <map>
#include <utility>

namespace ne::editor
{
    namespace
    {
        // 区間の和(並べて重なりを合わせる)
        std::vector<std::pair<float, float>> merged( std::vector<std::pair<float, float>> spans )
        {
            std::ranges::sort( spans );
            std::vector<std::pair<float, float>> out;
            for( const auto& s : spans )
            {
                if( !out.empty() && s.first <= out.back().second )
                {
                    out.back().second = std::max( out.back().second, s.second );
                }
                else
                {
                    out.push_back( s );
                }
            }
            return out;
        }
    }

    pipeline_profile make_pipeline_profile( const app::pipeline_report& report, const std::vector<render::rg_pass_timing>* timings )
    {
        pipeline_profile out;
        out.measured = timings && !timings->empty();
        for( const render::rg_resource_info& r : report.graph.resources )
        {
            out.resources.push_back( r.name );
        }

        std::map<std::pair<std::string, std::string>, std::vector<const render::rg_pass_timing*>> times;
        if( out.measured )
        {
            for( const render::rg_pass_timing& t : *timings )
            {
                times[ { t.scope, t.name } ].push_back( &t );
            }
        }
        std::map<std::pair<std::string, std::string>, std::size_t> used;
        u64 signature = 1469598103934665603ull;
        const auto mix = [ & ]( u64 v ) { signature = ( signature ^ v ) * 1099511628211ull; };
        for( const render::rg_pass_info& p : report.graph.passes )
        {
            if( is_editor_feature_id( p.scope ) )
            {
                continue;
            }
            if( p.culled )
            {
                ++out.culled;
                continue;
            }
            profile_pass item{ .name = p.name, .scope = p.scope, .queue = p.queue, .reads = p.reads, .writes = p.writes };
            if( out.measured )
            {
                const auto key = std::make_pair( p.scope, p.name );
                const auto it = times.find( key );
                std::size_t& n = used[ key ];
                if( it != times.end() && n < it->second.size() )
                {
                    item.start_ms = it->second[ n ]->start_ms;
                    item.ms = it->second[ n ]->milliseconds;
                    item.queue = it->second[ n ]->queue;   // 実際に動いたキュー(非同期の compute を切っていれば graphics)
                }
                ++n;
            }
            else
            {
                item.start_ms = static_cast<float>( out.passes.size() );
                item.ms = 1.0f;
            }
            mix( std::hash<std::string>{}( p.name ) );
            mix( std::hash<std::string>{}( p.scope ) );
            out.passes.push_back( std::move( item ) );
        }
        mix( out.measured ? 1u : 0u );
        out.signature = signature;

        // 数字
        std::vector<std::pair<float, float>> graphics;
        std::vector<std::pair<float, float>> compute;
        bool first = true;
        for( const profile_pass& p : out.passes )
        {
            out.begin_ms = first ? p.start_ms : std::min( out.begin_ms, p.start_ms );
            out.end_ms = first ? p.start_ms + p.ms : std::max( out.end_ms, p.start_ms + p.ms );
            first = false;
            const bool g = p.queue == render::queue_type::graphics;
            ( g ? out.graphics_ms : out.compute_ms ) += p.ms;
            ( g ? graphics : compute ).emplace_back( p.start_ms, p.start_ms + p.ms );
            auto it = std::ranges::find( out.features, p.scope, &profile_feature::scope );
            if( it == out.features.end() )
            {
                out.features.push_back( { .scope = p.scope } );
                it = out.features.end() - 1;
            }
            it->ms += p.ms;
        }
        const auto graphics_union = merged( std::move( graphics ) );
        for( const auto& c : compute )
        {
            for( const auto& g : graphics_union )
            {
                out.overlap_ms += std::max( 0.0f, std::min( c.second, g.second ) - std::max( c.first, g.first ) );
            }
        }
        return out;
    }
}
