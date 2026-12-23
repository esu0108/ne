#include "ne/ui/font.h"

#include "ne/asset/font_format.h"

#include "ui/harfbuzz.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

namespace ne::ui
{
    namespace
    {
        // file の [offset, offset + size) をフォントとして開く
        // 太さを決めないときの可変フォントの太さ: 400(CSS の normal)。軸の範囲に無ければ軸の既定。
        // 軸の既定はフォントによって違う(Noto Sans の CJK は 100 の Thin)ので、それに頼らない
        float default_weight( const hb_ot_var_axis_info_t& axis ) noexcept
        {
            constexpr float normal = 400.0f;
            return axis.min_value <= normal && normal <= axis.max_value ? normal : axis.default_value;
        }

        result<std::unique_ptr<font::impl>> open( std::vector<std::byte> file, std::size_t offset, std::size_t size, u32 face_index, float weight )
        {
            auto state = std::make_unique<font::impl>();
            state->file = std::move( file );
            if( size == 0 || size > static_cast<std::size_t>( UINT32_MAX ) )
            {
                return make_error( "フォントのデータが空か、大きすぎます" );
            }
            // blob は state->file を指すだけ(file は impl と一緒に生きている。vector を動かしても中身の位置は変わらない)
            harfbuzz::unique_blob blob( hb_blob_create( reinterpret_cast<const char*>( state->file.data() + offset ), static_cast<unsigned>( size ),
                                                        HB_MEMORY_MODE_READONLY, nullptr, nullptr ) );
            if( face_index >= hb_face_count( blob.get() ) )
            {
                return make_error( std::format( "フォントの番号 {} がありません(ファイルの中に {} 個)", face_index, hb_face_count( blob.get() ) ) );
            }
            state->face.reset( hb_face_create( blob.get(), face_index ) );
            if( hb_face_get_glyph_count( state->face.get() ) == 0 )
            {
                return make_error( "TrueType / OpenType のフォントとして読めません" );
            }
            hb_face_make_immutable( state->face.get() );
            state->font.reset( hb_font_create( state->face.get() ) );   // 大きさは既定で units_per_em
            hb_ot_var_axis_info_t axis{};
            state->variable = hb_ot_var_find_axis_info( state->face.get(), HB_OT_TAG_VAR_AXIS_WEIGHT, &axis ) != 0;
            if( state->variable )
            {
                state->base_weight = weight > 0.0f ? std::clamp( weight, axis.min_value, axis.max_value ) : default_weight( axis );
                hb_font_set_variation( state->font.get(), HB_OT_TAG_VAR_AXIS_WEIGHT, state->base_weight );
            }
            else
            {
                const float style_weight = hb_style_get_value( state->font.get(), HB_STYLE_TAG_WEIGHT );   // OS/2 の太さ
                state->base_weight = style_weight > 0.0f ? style_weight : 400.0f;
            }
            hb_font_make_immutable( state->font.get() );
            return state;
        }
    }

    result<font> font::load( std::vector<std::byte> file, const guid& font_id )
    {
        auto view = asset::chunk_file::view::open( file, asset::font_format::magic, asset::font_format::version, "フォント" );
        if( !view )
        {
            return view.error();
        }
        const auto info = view->chunk<asset::font_format::font_info>( asset::font_format::chunk_info );
        const std::span<const std::byte> data = view->bytes( asset::font_format::chunk_data );
        if( info.size() != 1 || data.empty() )
        {
            return make_error( "フォントのファイルのチャンクが足りません" );
        }
        const std::size_t offset = static_cast<std::size_t>( data.data() - file.data() );
        const u32 face_index = info[ 0 ].face_index;
        const float weight = info[ 0 ].weight;
        const std::size_t size = data.size();
        auto opened = open( std::move( file ), offset, size, face_index, weight );
        if( !opened )
        {
            return opened.error();
        }
        return font( std::move( opened ).value(), font_id );
    }

    result<font> font::from_font_file( std::vector<std::byte> font_file, const font_file_options& options )
    {
        const std::size_t size = font_file.size();
        auto opened = open( std::move( font_file ), 0, size, options.face_index, options.weight );
        if( !opened )
        {
            return opened.error();
        }
        return font( std::move( opened ).value(), options.id.valid() ? options.id : guid::generate() );
    }

    namespace
    {
        // 斜体にする: 斜体の軸(ital、slnt)があれば使い、無ければ輪郭を傾ける(CSS の oblique の既定と同じ 14 度)
        void make_italic( hb_face_t* face, hb_font_t* f )
        {
            constexpr float degrees = 14.0f;
            constexpr float slant = 0.24933f;   // tan( 14° )
            hb_ot_var_axis_info_t axis{};
            if( hb_ot_var_find_axis_info( face, HB_OT_TAG_VAR_AXIS_ITALIC, &axis ) )
            {
                hb_font_set_variation( f, HB_OT_TAG_VAR_AXIS_ITALIC, axis.max_value );
            }
            else if( hb_ot_var_find_axis_info( face, HB_OT_TAG_VAR_AXIS_SLANT, &axis ) && axis.min_value < 0.0f )
            {
                hb_font_set_variation( f, HB_OT_TAG_VAR_AXIS_SLANT, std::max( axis.min_value, -degrees ) );   // 右へ傾けるのが負
            }
            else
            {
                hb_font_set_synthetic_slant( f, slant );
            }
        }
    }

    hb_font_t* font::impl::variant( u16 key ) const
    {
        if( key == 0 )
        {
            return font.get();
        }
        const std::scoped_lock lock( variants_mutex );
        for( const auto& [ k, f ] : variants )
        {
            if( k == key )
            {
                return f.get();
            }
        }
        // face から作る(hb_font_create_sub_font の子では wght を変えても輪郭・送り幅が変わらない)
        harfbuzz::unique_font sub( hb_font_create( face.get() ) );
        const u16 weight = key & static_cast<u16>( ~font_variant_italic );
        if( variable )
        {
            hb_font_set_variation( sub.get(), HB_OT_TAG_VAR_AXIS_WEIGHT, weight != 0 ? static_cast<float>( weight ) : base_weight );
        }
        else if( weight != 0 )
        {
            // 合成の太字: 300 太くするごとに 1/24 em(送り幅も広げる)
            const float strength = std::clamp( ( static_cast<float>( weight ) - base_weight ) / 300.0f / 24.0f, 0.0f, 0.1f );
            hb_font_set_synthetic_bold( sub.get(), strength, strength, false );
        }
        if( ( key & font_variant_italic ) != 0 )
        {
            make_italic( face.get(), sub.get() );
        }
        hb_font_make_immutable( sub.get() );
        hb_font_t* const out = sub.get();
        variants.emplace_back( key, std::move( sub ) );
        return out;
    }

    u16 font_variant_key( const font& f, float weight, bool italic ) noexcept
    {
        const u16 slope = italic ? font_variant_italic : u16( 0 );
        if( !( weight > 0.0f ) )
        {
            return slope;
        }
        const font_weight_range& range = f.weight_range();
        const float w = range.variable ? std::clamp( weight, range.min, range.max ) : std::min( weight, 1000.0f );
        if( !range.variable && w <= range.base )
        {
            return slope;   // 軸の無いフォントは細くできない
        }
        const long key = std::lround( w );
        return key == std::lround( range.base ) ? slope : static_cast<u16>( static_cast<u16>( key ) | slope );
    }

    font::font( std::unique_ptr<impl> state, const guid& font_id ) : m_impl( std::move( state ) ), m_id( font_id )
    {
        m_weights.base = m_impl->base_weight;
        m_weights.min = m_weights.max = m_weights.base;
        m_weights.variable = m_impl->variable;
        if( hb_ot_var_axis_info_t axis{}; m_impl->variable && hb_ot_var_find_axis_info( m_impl->face.get(), HB_OT_TAG_VAR_AXIS_WEIGHT, &axis ) )
        {
            m_weights.min = axis.min_value;
            m_weights.max = axis.max_value;
        }
        hb_font_extents_t extents{};
        hb_font_get_h_extents( m_impl->font.get(), &extents );
        m_metrics.units_per_em = std::max( hb_face_get_upem( m_impl->face.get() ), 1u );
        m_metrics.ascender = static_cast<float>( extents.ascender );
        m_metrics.descender = static_cast<float>( extents.descender );
        m_metrics.line_gap = static_cast<float>( extents.line_gap );
        if( m_metrics.ascender <= m_metrics.descender )
        {
            m_metrics.ascender = static_cast<float>( m_metrics.units_per_em ) * 0.8f;
            m_metrics.descender = -static_cast<float>( m_metrics.units_per_em ) * 0.2f;
        }
        const float em = static_cast<float>( m_metrics.units_per_em );
        const auto position = [ & ]( hb_ot_metrics_tag_t tag, float fallback ) {
            hb_position_t value = 0;
            return hb_ot_metrics_get_position( m_impl->font.get(), tag, &value ) && value != 0 ? static_cast<float>( value ) : fallback;
        };
        m_metrics.underline_offset = position( HB_OT_METRICS_TAG_UNDERLINE_OFFSET, -0.1f * em );
        m_metrics.underline_thickness = std::abs( position( HB_OT_METRICS_TAG_UNDERLINE_SIZE, 0.05f * em ) );
        m_metrics.strikeout_offset = position( HB_OT_METRICS_TAG_STRIKEOUT_OFFSET, 0.3f * em );
        m_metrics.strikeout_thickness = std::abs( position( HB_OT_METRICS_TAG_STRIKEOUT_SIZE, m_metrics.underline_thickness ) );
    }

    font::font( font&& ) noexcept = default;
    font& font::operator=( font&& ) noexcept = default;
    font::~font() = default;

    u32 font::glyph_count() const noexcept
    {
        return hb_face_get_glyph_count( m_impl->face.get() );
    }

    bool font::has_glyph( char32_t codepoint ) const noexcept
    {
        hb_codepoint_t glyph = 0;
        return hb_font_get_nominal_glyph( m_impl->font.get(), codepoint, &glyph ) != 0;
    }
}
