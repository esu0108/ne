// ui::text_system の作成と字の形: グリフのアトラス、グリフのキャッシュ(GPU の輪郭)、輪郭からの距離の表

#include "ui/text_system_impl.h"

#include "ne/core/assert.h"
#include "ne/core/log.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace ne::ui
{
    using detail::glyph_key;
    using detail::cached_glyph;

    // --- glyph_atlas ---

    namespace
    {
        std::atomic<u64> g_next_atlas_id = 1;
    }

    glyph_atlas::glyph_atlas() : m_instance_id( g_next_atlas_id.fetch_add( 1, std::memory_order_relaxed ) ) {}
    glyph_atlas::~glyph_atlas() = default;

    u32 glyph_atlas::append( std::span<const std::byte> data )
    {
        const u64 start = m_size.load( std::memory_order_relaxed );
        NE_ASSERT( start % texel_size == 0 );
        const u64 end = start + ( ( data.size() + texel_size - 1 ) / texel_size ) * texel_size;
        if( end > static_cast<u64>( page_size ) * max_pages )
        {
            log_error( "字の輪郭のデータが上限({} MiB)を超えました", max_pages * page_size >> 20 );
            return full;   // 0 は有効な位置(別の字を描いてしまう)
        }
        u64 offset = start;
        std::size_t read = 0;
        while( offset < end )
        {
            const std::size_t page = static_cast<std::size_t>( offset / page_size );
            const std::size_t in_page = static_cast<std::size_t>( offset % page_size );
            if( !m_pages[ page ] )
            {
                m_pages[ page ] = std::make_unique<std::byte[]>( page_size );
            }
            const std::size_t count = std::min( page_size - in_page, static_cast<std::size_t>( end - offset ) );
            const std::size_t copied = std::min( count, data.size() - std::min( read, data.size() ) );
            if( copied != 0 )
            {
                std::memcpy( m_pages[ page ].get() + in_page, data.data() + read, copied );
            }
            if( copied < count )
            {
                std::memset( m_pages[ page ].get() + in_page + copied, 0, count - copied );   // texel の端数
            }
            read += count;
            offset += count;
        }
        m_size.store( end, std::memory_order_release );   // 書いた中身を読み手に見せる
        return static_cast<u32>( start / texel_size );
    }

    void glyph_atlas::copy( u64 offset, std::span<std::byte> out ) const noexcept
    {
        NE_ASSERT( offset + out.size() <= size() );
        std::size_t written = 0;
        while( written < out.size() )
        {
            const std::size_t page = static_cast<std::size_t>( offset / page_size );
            const std::size_t in_page = static_cast<std::size_t>( offset % page_size );
            const std::size_t count = std::min( page_size - in_page, out.size() - written );
            std::memcpy( out.data() + written, m_pages[ page ].get() + in_page, count );
            written += count;
            offset += count;
        }
    }

    // --- 輪郭からの距離の表 ---

    namespace
    {
        // 輪郭を線分に分ける(HarfBuzz の描く関数。フォントの単位)
        struct outline_segments
        {
            std::vector<glm::vec4> segments;   // (a.x, a.y, b.x, b.y)
            glm::vec2 start = glm::vec2( 0.0f );
            glm::vec2 current = glm::vec2( 0.0f );
            float tolerance = 1.0f;   // 曲線を分ける細かさ(フォントの単位)

            void line( glm::vec2 to )
            {
                if( to != current )
                {
                    segments.emplace_back( current, to );
                }
                current = to;
            }
            u32 pieces( float length ) const noexcept
            {
                return static_cast<u32>( std::clamp( std::ceil( std::sqrt( length / std::max( tolerance, 1e-3f ) ) ), 1.0f, 32.0f ) );
            }
        };

        void outline_move_to( hb_draw_funcs_t*, void* data, hb_draw_state_t*, float x, float y, void* )
        {
            auto& o = *static_cast<outline_segments*>( data );
            o.start = o.current = glm::vec2( x, y );
        }
        void outline_line_to( hb_draw_funcs_t*, void* data, hb_draw_state_t*, float x, float y, void* )
        {
            static_cast<outline_segments*>( data )->line( glm::vec2( x, y ) );
        }
        void outline_quadratic_to( hb_draw_funcs_t*, void* data, hb_draw_state_t*, float cx, float cy, float x, float y, void* )
        {
            auto& o = *static_cast<outline_segments*>( data );
            const glm::vec2 p0 = o.current;
            const glm::vec2 p1( cx, cy );
            const glm::vec2 p2( x, y );
            const u32 n = o.pieces( glm::length( p1 - p0 ) + glm::length( p2 - p1 ) );
            for( u32 i = 1; i <= n; ++i )
            {
                const float t = static_cast<float>( i ) / static_cast<float>( n );
                o.line( ( 1 - t ) * ( 1 - t ) * p0 + 2 * ( 1 - t ) * t * p1 + t * t * p2 );
            }
        }
        void outline_cubic_to( hb_draw_funcs_t*, void* data, hb_draw_state_t*, float c1x, float c1y, float c2x, float c2y, float x, float y, void* )
        {
            auto& o = *static_cast<outline_segments*>( data );
            const glm::vec2 p0 = o.current;
            const glm::vec2 p1( c1x, c1y );
            const glm::vec2 p2( c2x, c2y );
            const glm::vec2 p3( x, y );
            const u32 n = o.pieces( glm::length( p1 - p0 ) + glm::length( p2 - p1 ) + glm::length( p3 - p2 ) );
            for( u32 i = 1; i <= n; ++i )
            {
                const float t = static_cast<float>( i ) / static_cast<float>( n );
                const float u = 1 - t;
                o.line( u * u * u * p0 + 3 * u * u * t * p1 + 3 * u * t * t * p2 + t * t * t * p3 );
            }
        }
        void outline_close_path( hb_draw_funcs_t*, void* data, hb_draw_state_t*, void* )
        {
            auto& o = *static_cast<outline_segments*>( data );
            o.line( o.start );
        }

        hb_draw_funcs_t* outline_funcs()
        {
            static hb_draw_funcs_t* const funcs = [] {
                hb_draw_funcs_t* f = hb_draw_funcs_create();
                hb_draw_funcs_set_move_to_func( f, outline_move_to, nullptr, nullptr );
                hb_draw_funcs_set_line_to_func( f, outline_line_to, nullptr, nullptr );
                hb_draw_funcs_set_quadratic_to_func( f, outline_quadratic_to, nullptr, nullptr );
                hb_draw_funcs_set_cubic_to_func( f, outline_cubic_to, nullptr, nullptr );
                hb_draw_funcs_set_close_path_func( f, outline_close_path, nullptr, nullptr );
                hb_draw_funcs_make_immutable( f );
                return f;
            }();
            return funcs;
        }

        float segment_distance( glm::vec2 p, const glm::vec4& s ) noexcept
        {
            const glm::vec2 a( s.x, s.y );
            const glm::vec2 ab = glm::vec2( s.z, s.w ) - a;
            const float t = std::clamp( glm::dot( p - a, ab ) / std::max( glm::dot( ab, ab ), 1e-12f ), 0.0f, 1.0f );
            return glm::length( p - ( a + ab * t ) );
        }
    }

    // 字の輪郭からの符号付き距離の表を作る(内側が負。点の中心で測る)。
    // 1 点 1 バイト: 128 が輪郭、0 / 255 が内側 / 外側へ distance_field_spread 点。
    // 内側か外側かは、点の行で輪郭と交わる向きを足した数(nonzero)で決める
    std::vector<u8> build_distance_field( std::span<const glm::vec4> segments, glm::vec2 origin, float step, u32 width, u32 height )
    {
        std::vector<u8> out( static_cast<std::size_t>( width ) * height );
        const float spread = static_cast<float>( distance_field_spread );
        const float reach = spread * step;   // これより遠い線分は距離を変えない
        std::vector<std::pair<float, int>> crossings;
        std::vector<const glm::vec4*> near;
        for( u32 j = 0; j < height; ++j )
        {
            const float y = origin.y - ( static_cast<float>( j ) + 0.5f ) * step;   // y は上が正
            crossings.clear();
            near.clear();
            for( const glm::vec4& seg : segments )
            {
                if( ( seg.y <= y ) != ( seg.w <= y ) )
                {
                    const float x = seg.x + ( y - seg.y ) * ( seg.z - seg.x ) / ( seg.w - seg.y );
                    crossings.emplace_back( x, seg.w > seg.y ? 1 : -1 );
                }
                if( std::min( seg.y, seg.w ) - reach <= y && y <= std::max( seg.y, seg.w ) + reach )
                {
                    near.push_back( &seg );
                }
            }
            std::sort( crossings.begin(), crossings.end() );
            std::size_t next = 0;
            int winding = 0;
            for( u32 i = 0; i < width; ++i )
            {
                const glm::vec2 p( origin.x + ( static_cast<float>( i ) + 0.5f ) * step, y );
                while( next < crossings.size() && crossings[ next ].first < p.x )
                {
                    winding += crossings[ next++ ].second;
                }
                float d = reach;
                for( const glm::vec4* seg : near )
                {
                    d = std::min( d, segment_distance( p, *seg ) );
                }
                const float signed_texels = ( winding != 0 ? -d : d ) / step;
                const float v = 128.0f + std::clamp( signed_texels / spread, -1.0f, 1.0f ) * 127.0f;
                out[ static_cast<std::size_t>( j ) * width + i ] = static_cast<u8>( std::lround( v ) );
            }
        }
        return out;
    }

    // --- text_system ---

    text_system::text_system() : m_impl( std::make_unique<impl>() )
    {
        if( !m_impl->encoder )
        {
            log_error( "HarfBuzz の GPU の輪郭の変換を作れませんでした(文字は描かれません)" );
        }
    }

    text_system::~text_system() = default;

    text_statistics text_system::statistics() const noexcept
    {
        return { .cached_glyphs = static_cast<u32>( m_impl->cache.size() ),
                 .atlas_bytes = m_atlas.size(),
                 .distance_fields = m_impl->field_count,
                 .distance_field_bytes = m_impl->field_bytes,
                 .shapings = m_impl->shapings };
    }

    text_layout text_system::layout( std::string_view utf8, std::span<const font* const> fonts, const text_options& options )
    {
        text_layout out;
        layout( out, utf8, fonts, options );
        return out;
    }

    void text_system::layout( text_layout& out, std::string_view utf8, std::span<const font_asset> fonts, const text_options& options )
    {
        constexpr std::size_t max_fonts = 16;
        std::array<const font*, max_fonts> ready{};
        std::size_t count = 0;
        for( const font_asset& f : fonts )
        {
            if( const font* p = f.get(); p && count < max_fonts )
            {
                ready[ count++ ] = p;
            }
        }
        layout( out, utf8, std::span<const font* const>( ready.data(), count ), options );
    }

    detail::cached_glyph& text_system::impl::glyph( glyph_atlas& atlas, const font& f, u16 variant, hb_font_t* hb, u32 glyph_id )
    {
        const glyph_key key{ f.id(), glyph_id, variant };
        if( const auto it = cache.find( key ); it != cache.end() )
        {
            return it->second;
        }
        cached_glyph entry;
        if( encoder )
        {
            hb_gpu_draw_glyph( encoder.get(), hb, glyph_id );
            hb_glyph_extents_t extents{};
            hb_blob_t* blob = hb_gpu_draw_encode( encoder.get(), &extents );
            unsigned length = 0;
            const char* data = blob ? hb_blob_get_data( blob, &length ) : nullptr;
            if( data && length != 0 && extents.width != 0 && extents.height != 0 )
            {
                entry.data = atlas.append( std::as_bytes( std::span( data, length ) ) );
                entry.extents = extents;
                entry.empty = entry.data == glyph_atlas::full;   // 入らなければ描かない
            }
            if( blob )
            {
                hb_gpu_draw_recycle_blob( encoder.get(), blob );
            }
        }
        return cache.emplace( key, entry ).first->second;
    }

    void text_system::impl::distance_field( glyph_atlas& atlas, const font& f, hb_font_t* hb, u32 glyph_id, detail::cached_glyph& g )
    {
        if( g.field_built || g.empty )
        {
            return;
        }
        g.field_built = true;
        const float step = static_cast<float>( f.metrics().units_per_em ) / static_cast<float>( distance_field_resolution );
        outline_segments outline;
        outline.tolerance = step * 0.25f;
        hb_font_draw_glyph( hb, glyph_id, outline_funcs(), &outline );
        if( outline.segments.empty() )
        {
            return;
        }
        const float spread = static_cast<float>( distance_field_spread );
        const hb_glyph_extents_t& e = g.extents;
        const glm::vec2 origin( static_cast<float>( e.x_bearing ) - spread * step, static_cast<float>( e.y_bearing ) + spread * step );
        g.field_width = static_cast<u32>( std::ceil( static_cast<float>( e.width ) / step ) ) + 2 * distance_field_spread;
        g.field_height = static_cast<u32>( std::ceil( static_cast<float>( -e.height ) / step ) ) + 2 * distance_field_spread;
        g.field_em = glm::vec4( origin.x, origin.y, origin.x + static_cast<float>( g.field_width ) * step,
                                origin.y - static_cast<float>( g.field_height ) * step );
        const std::vector<u8> field = build_distance_field( outline.segments, origin, step, g.field_width, g.field_height );
        g.field = atlas.append( std::as_bytes( std::span( field ) ) );
        if( g.field == glyph_atlas::full )
        {
            g.field_width = g.field_height = 0;   // 入らなければ距離場は無し
            return;
        }
        ++field_count;
        field_bytes += field.size();
    }
}
