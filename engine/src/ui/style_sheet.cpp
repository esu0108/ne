#include "ne/ui/style_sheet.h"

#include "ui/style_parsing.h"

#include "ne/core/log.h"

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <format>
#include <mutex>
#include <unordered_map>
#include <utility>

namespace ne::ui
{
    // --- grid_template ---

    grid_template::grid_template( std::vector<grid_track> track_list )
    {
        if( !track_list.empty() )
        {
            m_data = std::make_shared<const data>( data{ std::move( track_list ) } );
        }
    }

    grid_template::grid_template( std::vector<grid_track> before, grid_repeat repeat_mode, std::vector<grid_track> repeated, std::vector<grid_track> after )
    {
        data d;
        d.repeat_first = before.size();
        d.repeat_count = repeat_mode == grid_repeat::none ? 0 : repeated.size();
        d.repeat = d.repeat_count > 0 ? repeat_mode : grid_repeat::none;
        d.tracks = std::move( before );
        d.tracks.insert( d.tracks.end(), repeated.begin(), repeated.end() );
        d.tracks.insert( d.tracks.end(), after.begin(), after.end() );
        if( !d.tracks.empty() )
        {
            m_data = std::make_shared<const data>( std::move( d ) );
        }
    }

    std::span<const grid_track> grid_template::tracks() const noexcept
    {
        return m_data ? std::span<const grid_track>( m_data->tracks ) : std::span<const grid_track>();
    }

    bool operator==( const grid_template& a, const grid_template& b ) noexcept
    {
        if( a.m_data == b.m_data )
        {
            return true;
        }
        return a.m_data && b.m_data && *a.m_data == *b.m_data;
    }

    // --- 状態とクラスの名前 ---

    std::optional<state_flags> state_from_name( std::string_view name ) noexcept
    {
        struct entry
        {
            std::string_view name;
            state_flags flag;
        };
        static constexpr entry names[] = {
            { "hover", state_bit::hover },       { "pressed", state_bit::pressed },   { "active", state_bit::pressed },
            { "focus", state_bit::focus },       { "focus-visible", state_bit::focus_visible },
            { "focus-within", state_bit::focus_within },
            { "selected", state_bit::selected }, { "checked", state_bit::checked },   { "disabled", state_bit::disabled },
            { "invalid", state_bit::invalid },
        };
        for( const entry& e : names )
        {
            if( e.name == name )
            {
                return e.flag;
            }
        }
        if( name.size() == 6 && name.starts_with( "state" ) && name[ 5 ] >= '0' && name[ 5 ] <= '7' )
        {
            return state_bit::custom( static_cast<u32>( name[ 5 ] - '0' ) );
        }
        return std::nullopt;
    }

    namespace
    {
        // 名前と番号の表(番号は足した順)
        class name_table
        {
        public:
            u32 id_of( std::string_view name )
            {
                std::scoped_lock lock( m_mutex );
                const auto [ it, added ] = m_ids.try_emplace( std::string( name ), static_cast<u32>( m_names.size() ) );
                if( added )
                {
                    m_names.emplace_back( name );
                }
                return it->second;
            }
            std::string name_of( u32 id )
            {
                std::scoped_lock lock( m_mutex );
                return id < m_names.size() ? m_names[ id ] : std::string();
            }

        private:
            std::mutex m_mutex;
            std::unordered_map<std::string, u32> m_ids;
            std::vector<std::string> m_names;
        };

        name_table& classes()
        {
            static name_table table;
            return table;
        }

        name_table& images()
        {
            static name_table table;
            return table;
        }
    }

    u32 class_id( std::string_view name )
    {
        return classes().id_of( name );
    }

    std::string class_name( u32 id )
    {
        return classes().name_of( id );
    }

    image_name::image_name( std::string_view name ) : id( name.empty() ? 0u : images().id_of( name ) + 1u ) {}

    std::string image_name::text() const
    {
        return id == 0 ? std::string() : images().name_of( id - 1u );
    }

    void style_patch::append_images( std::vector<image_name>& out ) const
    {
        for( const auto& [ property, image ] : { std::pair( style_property::background_image, m_visual.background_image.image ),
                                                 std::pair( style_property::border_image_source, m_visual.border_image.image ) } )
        {
            if( has( property ) && image )
            {
                out.push_back( image );
            }
        }
    }

    // --- スタイルの差分 ---

    namespace
    {
        // スタイルの3つの部分(文字の要素でなければ text は nullptr)
        template <class Layout, class Visual, class Text>
        struct style_parts
        {
            Layout& layout;
            Visual& visual;
            Text* text;
        };
        using style_source = style_parts<const layout_style, const visual_style, const text_content>;
        using style_target = style_parts<layout_style, visual_style, text_content>;

        // 1 つの項目をコピーする関数の表(style_property の番号の順。一覧のマクロから作るので、項目を足せば表も増える)。
        // 文字の項目は、コピーする先に text があるときだけ呼ぶ
        using copy_property = void ( * )( const style_source&, const style_target& );
        constexpr std::array<copy_property, style_property_count> property_copies = {
#define NE_UI_COPY_LAYOUT( name, path ) []( const style_source& from, const style_target& to ) { to.layout.path = from.layout.path; },
#define NE_UI_COPY_VISUAL( name, path ) []( const style_source& from, const style_target& to ) { to.visual.path = from.visual.path; },
#define NE_UI_COPY_TEXT( name, path ) []( const style_source& from, const style_target& to ) { to.text->path = from.text->path; },
            NE_UI_LAYOUT_PROPERTIES( NE_UI_COPY_LAYOUT ) NE_UI_VISUAL_PROPERTIES( NE_UI_COPY_VISUAL ) NE_UI_TEXT_PROPERTIES( NE_UI_COPY_TEXT )
#undef NE_UI_COPY_LAYOUT
#undef NE_UI_COPY_VISUAL
#undef NE_UI_COPY_TEXT
        };
        static_assert( std::ranges::none_of( property_copies, []( copy_property copy ) { return copy == nullptr; } ) );

        // 文字の項目(一覧の最後)
#define NE_UI_COUNT_PROPERTY( name, path ) +1
        constexpr std::size_t text_property_count = 0 NE_UI_TEXT_PROPERTIES( NE_UI_COUNT_PROPERTY );
#undef NE_UI_COUNT_PROPERTY
        constexpr bool is_text_property( style_property p ) noexcept
        {
            return static_cast<std::size_t>( p ) >= style_property_count - text_property_count;
        }
        static_assert( is_text_property( style_property::font_size ) && !is_text_property( style_property::transform_origin ) );

        const layout_style default_layout{};
        const visual_style default_visual{};
        const text_content default_text{};

        // 条件に合う項目の集合
        template <class Predicate>
        style_property_set properties_where( Predicate&& predicate ) noexcept
        {
            style_property_set set;
            for( std::size_t i = 0; i < style_property_count; ++i )
            {
                if( predicate( static_cast<style_property>( i ) ) )
                {
                    set.insert( static_cast<style_property>( i ) );
                }
            }
            return set;
        }
        // 「無し」で先祖のものを使う項目(文字の色・キャレットと選択範囲の色・カーソル・visibility)
        const style_property_set inherited_optional_properties = properties_where( []( style_property p ) { return is_inherited( p ) && !is_text_property( p ); } );
    }

    // 受け継ぐ文字の項目(is_inherited)を項目ごとにコピーする・比べる(よく呼ぶので表を使わずに書く。項目を足したら数の static_assert が知らせる)
    static_assert( std::ranges::count_if( std::array{
#define NE_UI_TEXT_ENUM( name, path ) style_property::name,
                                              NE_UI_TEXT_PROPERTIES( NE_UI_TEXT_ENUM )
#undef NE_UI_TEXT_ENUM
                                          },
                                          is_inherited ) == 13 );

    void inherit_text( const text_content& parent, text_content& text ) noexcept
    {
        text.size = parent.size;
        text.line_height = parent.line_height;
        text.align = parent.align;
        text.wrap = parent.wrap;
        text.collapse = parent.collapse;
        text.italic = parent.italic;
        text.letter_spacing = parent.letter_spacing;
        text.weight = parent.weight;
        text.family = parent.family;
        text.style.outline = parent.style.outline;
        text.style.outline_width = parent.style.outline_width;
        text.style.glow = parent.style.glow;
        text.style.glow_radius = parent.style.glow_radius;
    }

    bool same_inherited_text( const text_content& a, const text_content& b ) noexcept
    {
        return a.size == b.size && a.line_height == b.line_height && a.align == b.align && a.wrap == b.wrap && a.weight == b.weight &&
               a.collapse == b.collapse && a.italic == b.italic && a.letter_spacing == b.letter_spacing &&
               a.style.outline == b.style.outline && a.style.outline_width == b.style.outline_width && a.style.glow == b.style.glow &&
               a.style.glow_radius == b.style.glow_radius && a.family == b.family;
    }

    std::string_view style_property_name( style_property p ) noexcept
    {
        static constexpr std::string_view names[] = {
#define NE_UI_PROPERTY_NAME( name, path ) #name,
            NE_UI_LAYOUT_PROPERTIES( NE_UI_PROPERTY_NAME ) NE_UI_VISUAL_PROPERTIES( NE_UI_PROPERTY_NAME ) NE_UI_TEXT_PROPERTIES( NE_UI_PROPERTY_NAME )
#undef NE_UI_PROPERTY_NAME
        };
        const auto i = static_cast<std::size_t>( p );
        return i < std::size( names ) ? names[ i ] : std::string_view();
    }

    style_property_set differing_properties( const layout_style& layout_a, const visual_style& visual_a, const text_content* text_a,
                                             const layout_style& layout_b, const visual_style& visual_b, const text_content* text_b )
    {
        // 部分ごとに丸ごと同じなら飛ばす(作ったままの要素が多い)
        const bool layout_changed = !( layout_a == layout_b );
        const bool visual_changed = !( visual_a == visual_b );
        const bool text_changed = text_a && text_b && !( *text_a == *text_b );
        style_property_set out;
        if( !layout_changed && !visual_changed && !text_changed )
        {
            return out;
        }
        // 項目ごとに比べる(一覧のマクロで並べる)
        const auto check = [ & ]( style_property p, bool differs ) {
            if( differs )
            {
                out.insert( p );
            }
        };
        if( layout_changed )
        {
#define NE_UI_CHECK_LAYOUT( name, path ) check( style_property::name, !( layout_a.path == layout_b.path ) );
            NE_UI_LAYOUT_PROPERTIES( NE_UI_CHECK_LAYOUT )
#undef NE_UI_CHECK_LAYOUT
        }
        if( visual_changed )
        {
#define NE_UI_CHECK_VISUAL( name, path ) check( style_property::name, !( visual_a.path == visual_b.path ) );
            NE_UI_VISUAL_PROPERTIES( NE_UI_CHECK_VISUAL )
#undef NE_UI_CHECK_VISUAL
        }
        if( text_changed )
        {
#define NE_UI_CHECK_TEXT( name, path ) check( style_property::name, !( text_a->path == text_b->path ) );
            NE_UI_TEXT_PROPERTIES( NE_UI_CHECK_TEXT )
#undef NE_UI_CHECK_TEXT
        }
        return out;
    }

    style_property_set written_text_properties( const text_content& base_text )
    {
        const layout_style unused_layout;
        const visual_style unused_visual;
        style_property_set out = differing_properties( unused_layout, unused_visual, &base_text, unused_layout, unused_visual, &default_text );
        return out & inherited_text_properties();
    }

    void apply_text_properties( const style_property_set& properties, const text_content& base_text, text_content& text )
    {
        layout_style unused_layout;
        visual_style unused_visual;
        const style_source from{ default_layout, default_visual, &base_text };
        const style_target to{ unused_layout, unused_visual, &text };
        properties.for_each( [ & ]( style_property p ) {
            if( is_text_property( p ) )
            {
                property_copies[ static_cast<std::size_t>( p ) ]( from, to );
            }
        } );
    }

    const style_property_set& inherited_text_properties() noexcept
    {
        static const style_property_set set = properties_where( []( style_property p ) { return is_inherited( p ) && is_text_property( p ); } );
        return set;
    }

    void style_patch::copy( const style_property_set& which, layout_style& layout, visual_style& visual, text_content* text,
                            const style_context* context ) const
    {
        const style_source own{ m_layout, m_visual, &m_text };
        const style_source parent{ context && context->parent_layout ? *context->parent_layout : default_layout,
                                   context && context->parent_visual ? *context->parent_visual : default_visual,
                                   context && context->parent_text ? context->parent_text : &default_text };
        const style_target to{ layout, visual, text };
        which.for_each( [ & ]( style_property p ) {
            if( text || !is_text_property( p ) )
            {
                // inherit の項目は親から(「無し」で受け継ぐ項目は書いた値の「無し」のまま)
                const bool from_parent = m_inherit.contains( p ) && !inherited_optional_properties.contains( p );
                property_copies[ static_cast<std::size_t>( p ) ]( from_parent ? parent : own, to );
            }
        } );
    }

    bool style_patch::inherits_from_parent() const noexcept
    {
        bool found = false;
        m_inherit.for_each( [ & ]( style_property p ) { found = found || !is_inherited( p ); } );
        return found;
    }

    void style_patch::apply( layout_style& layout, visual_style& visual, text_content* text, const style_context* context ) const
    {
        apply( layout, visual, text, false, context );
        apply( layout, visual, text, true, context );
    }

    void style_patch::apply( layout_style& layout, visual_style& visual, text_content* text, bool important, const style_context* context ) const
    {
        copy( important ? m_important : m_set - m_important, layout, visual, text, context );
        if( context && !m_context_relative.empty() )
        {
            apply_context_relative( important, layout, visual, text, *context );
        }
    }

    bool style_patch::uses_viewport() const noexcept
    {
        return std::ranges::any_of( m_context_relative, &context_relative_declaration::viewport );
    }

    // 字の大きさか画面の大きさに依る宣言を、context の大きさで読み直して上書きする(font-size の em と % は親の字の大きさ、ほかは自分の字の大きさが基準)
    void style_patch::apply_context_relative( bool important, layout_style& layout, visual_style& visual, text_content* text, const style_context& context ) const
    {
        for( const context_relative_declaration& d : m_context_relative )
        {
            if( d.important != important || d.properties.empty() )
            {
                continue;
            }
            const bool sizes_font = d.properties.contains( style_property::font_size );
            const detail::length_base_scope scope( { .em = sizes_font ? context.parent_font_size : context.font_size, .rem = context.root_font_size,
                                                    .viewport = context.viewport } );
            style_patch resolved;
            std::vector<std::string> ignored;
            if( detail::apply_declaration( resolved, d.name, d.value, ignored ) )
            {
                resolved.copy( resolved.m_set & d.properties, layout, visual, text, nullptr );
            }
        }
    }

    void style_patch::add_context_relative( std::string_view name, std::string_view value, bool viewport )
    {
        m_context_relative.push_back( { .name = std::string( name ), .value = std::string( value ), .properties = m_set, .important = false, .viewport = viewport } );
    }

    void style_patch::take( const style_property_set& which )
    {
        for( context_relative_declaration& d : m_context_relative )
        {
            d.properties -= which;
        }
        std::erase_if( m_context_relative, []( const context_relative_declaration& d ) { return d.properties.empty(); } );
    }

    void style_patch::merge( const style_patch& other )
    {
        // important の項目は、important でない項目で上書きしない
        const style_property_set taken = other.m_set - ( m_important - other.m_important );
        other.copy( taken, m_layout, m_visual, &m_text, nullptr );
        take( taken );
        m_set |= other.m_set;
        m_important -= taken;
        m_important |= other.m_important & taken;
        m_inherit -= taken;
        m_inherit |= other.m_inherit & taken;
        for( const context_relative_declaration& d : other.m_context_relative )
        {
            context_relative_declaration& added = m_context_relative.emplace_back( d );
            added.properties &= taken;
        }
        std::erase_if( m_context_relative, []( const context_relative_declaration& d ) { return d.properties.empty(); } );
        if( other.m_transitions_set && ( other.m_transitions_important || !m_transitions_important ) )
        {
            m_transitions = other.m_transitions;
            m_transitions_set = true;
            m_transitions_important = other.m_transitions_important;
        }
        if( other.m_animations_set && ( other.m_animations_important || !m_animations_important ) )
        {
            m_animations = other.m_animations;
            m_animations_set = true;
            m_animations_important = other.m_animations_important;
        }
    }

    style_patch& style_patch::reset( const style_property_set& which )
    {
        const style_source from{ default_layout, default_visual, &default_text };
        const style_target to{ m_layout, m_visual, &m_text };
        which.for_each( [ & ]( style_property p ) { property_copies[ static_cast<std::size_t>( p ) ]( from, to ); } );
        take( which );
        m_set |= which;
        m_important -= which;
        m_inherit -= which;
        return *this;
    }

    style_patch& style_patch::inherit( const style_property_set& which )
    {
        reset( which );   // 値は既定(「無し」で受け継ぐ項目はそれが受け継ぐマーク)。重ねるときに親からコピーする
        m_inherit |= which;
        return *this;
    }

    style_patch& style_patch::make_important()
    {
        m_important = m_set;
        m_transitions_important = m_transitions_set;
        m_animations_important = m_animations_set;
        for( context_relative_declaration& d : m_context_relative )
        {
            d.important = true;
        }
        return *this;
    }

    style_patch& style_patch::animation( animation_spec spec )
    {
        spec.duration = std::max( spec.duration, 0.0f );
        spec.iterations = std::max( spec.iterations, 0.0f );
        m_animations.push_back( std::move( spec ) );
        m_animations_set = true;
        return *this;
    }

    style_patch& style_patch::no_animation()
    {
        m_animations.clear();
        m_animations_set = true;
        return *this;
    }

    // --- キーフレーム ---

    style_patch& keyframes::at( float offset )
    {
        offset = std::clamp( offset, 0.0f, 1.0f );
        for( frame& f : m_frames )
        {
            if( f.offset == offset )
            {
                return f.patch;
            }
        }
        m_frames.push_back( { offset, {} } );
        m_order.push_back( static_cast<u32>( m_frames.size() - 1 ) );
        std::stable_sort( m_order.begin(), m_order.end(), [ & ]( u32 a, u32 b ) { return m_frames[ a ].offset < m_frames[ b ].offset; } );
        return m_frames.back().patch;
    }

    void keyframes::clear()
    {
        m_frames.clear();
        m_order.clear();
    }

    keyframes& style_sheet::keyframes( std::string_view name )
    {
        for( ui::keyframes& k : m_keyframes )
        {
            if( k.name() == name )
            {
                return k;
            }
        }
        ++m_version;
        return m_keyframes.emplace_back( std::string( name ) );
    }

    const keyframes* style_sheet::find_keyframes( std::string_view name ) const noexcept
    {
        for( const ui::keyframes& k : m_keyframes )
        {
            if( k.name() == name )
            {
                return &k;
            }
        }
        return nullptr;
    }

    style_patch& style_patch::transition( style_property property, float duration, easing curve, float delay )
    {
        m_transitions.push_back( { property, std::max( duration, 0.0f ), std::max( delay, 0.0f ), curve } );
        m_transitions_set = true;
        return *this;
    }

    style_patch& style_patch::transition_all( float duration, easing curve, float delay )
    {
        return transition( style_property::count, duration, curve, delay );
    }

    style_patch& style_patch::no_transition()
    {
        m_transitions.clear();
        m_transitions_set = true;
        return *this;
    }

    // --- 曲線 ---

    float easing::operator()( float t ) const noexcept
    {
        t = std::clamp( t, 0.0f, 1.0f );
        if( x1 == y1 && x2 == y2 )
        {
            return t;   // 直線
        }
        // x(s) = t となる s をニュートン法で求め(だめなら二分法)、y(s) を返す
        const auto bezier = []( float a, float b, float s ) {
            const float u = 1.0f - s;
            return 3.0f * u * u * s * a + 3.0f * u * s * s * b + s * s * s;
        };
        const auto slope = []( float a, float b, float s ) {
            const float u = 1.0f - s;
            return 3.0f * u * u * a + 6.0f * u * s * ( b - a ) + 3.0f * s * s * ( 1.0f - b );
        };
        float s = t;
        for( int i = 0; i < 8; ++i )
        {
            const float error = bezier( x1, x2, s ) - t;
            if( std::abs( error ) < 1e-5f )
            {
                return bezier( y1, y2, s );
            }
            const float d = slope( x1, x2, s );
            if( std::abs( d ) < 1e-6f )
            {
                break;
            }
            s = std::clamp( s - error / d, 0.0f, 1.0f );
        }
        float low = 0.0f;
        float high = 1.0f;
        s = t;
        for( int i = 0; i < 30; ++i )
        {
            ( bezier( x1, x2, s ) < t ? low : high ) = s;
            s = ( low + high ) * 0.5f;
        }
        return bezier( y1, y2, s );
    }

    // --- セレクター ---

    namespace
    {
        bool selector_name_char( char c ) noexcept
        {
            return ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) || ( c >= '0' && c <= '9' ) || c == '-' || c == '_' ||
                   static_cast<unsigned char>( c ) >= 0x80;
        }

        using detail::unsupported;

        // CSS にあって nss に無い擬似クラス(書き間違いと分けて知らせる)
        bool css_pseudo_class( std::string_view name ) noexcept
        {
            static constexpr std::string_view names[] = {
                "first-of-type", "last-of-type",
                "only-of-type",  "nth-of-type",   "nth-last-of-type", "empty",     "root",           "is",                "where",
                "has",           "link",         "visited",      "any-link",       "target",            "scope",
                "placeholder-shown", "read-only", "read-write",   "required",     "optional",       "default",           "indeterminate",
                "valid",         "in-range",      "out-of-range", "lang",         "dir",            "defined",           "autofill",
                "fullscreen",    "modal",         "user-invalid", "user-valid",   "popover-open",   "host",              "target-within",
            };
            return std::ranges::find( names, name ) != std::end( names );
        }

        // 古い書き方の擬似要素(:before など。:: と同じ)
        bool legacy_pseudo_element( std::string_view name ) noexcept
        {
            return name == "before" || name == "after" || name == "first-line" || name == "first-letter";
        }

        std::string_view read_name( std::string_view text, std::size_t& i ) noexcept
        {
            const std::size_t begin = i;
            while( i < text.size() && selector_name_char( text[ i ] ) )
            {
                ++i;
            }
            return text.substr( begin, i - begin );
        }

        // ( から対応する ) までの中身を読む(i は ( の位置。) の次へ進める)。閉じていなければ nullopt
        std::optional<std::string_view> read_parentheses( std::string_view text, std::size_t& i ) noexcept
        {
            int depth = 0;
            const std::size_t open = i;
            for( ; i < text.size(); ++i )
            {
                depth += text[ i ] == '(' ? 1 : text[ i ] == ')' ? -1 : 0;
                if( depth == 0 )
                {
                    ++i;
                    return text.substr( open + 1, i - open - 2 );
                }
            }
            return std::nullopt;
        }

        // 型・#id・属性・擬似要素など、nss に無いセレクターの理由(無ければ空)
        std::string unsupported_selector_part( std::string_view text, std::size_t i )
        {
            const char c = text[ i ];
            if( c == '#' )
            {
                ++i;
                return unsupported( std::format( "#id のセレクター #{}(要素の id では選べない。クラスで書く)", read_name( text, i ) ) );
            }
            if( c == '[' )
            {
                return unsupported( "属性セレクター [ … ](クラスか :state0〜7 で書く)" );
            }
            if( c == '+' || c == '~' )
            {
                return unsupported( std::format( "兄弟の結合子 {}", c ) );
            }
            if( ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) )
            {
                return unsupported( std::format( "型セレクター {}(要素の型では選べない。クラスで書く)", read_name( text, i ) ) );
            }
            if( text.substr( i, 2 ) == "::" )
            {
                i += 2;
                return unsupported( std::format( "擬似要素 ::{}(中身は要素を足して書く)", read_name( text, i ) ) );
            }
            return {};
        }

        // :nth-child() の中: 番号・odd・even・an + b(空白はどこに入れてもよい)
        std::optional<child_order> parse_order( std::string_view text, child_order::origin from )
        {
            std::string s;
            for( const char c : text )
            {
                if( c != ' ' && c != '\t' )
                {
                    s.push_back( c >= 'A' && c <= 'Z' ? static_cast<char>( c - 'A' + 'a' ) : c );
                }
            }
            if( s == "odd" || s == "even" )
            {
                return child_order{ .from = from, .step = 2, .offset = s == "odd" ? 1 : 0 };
            }
            // 符号の付いた整数。数字の無い符号だけ("-n" の "-" など)は empty_value
            const auto integer = []( std::string_view t, std::optional<int> empty_value ) -> std::optional<int> {
                const bool negative = t.starts_with( '-' );
                if( negative || t.starts_with( '+' ) )
                {
                    t.remove_prefix( 1 );
                }
                int value = 0;
                if( t.empty() )
                {
                    if( !empty_value )
                    {
                        return std::nullopt;
                    }
                    value = *empty_value;
                }
                else if( const auto [ end, error ] = std::from_chars( t.data(), t.data() + t.size(), value );
                         error != std::errc() || end != t.data() + t.size() || value < 0 )
                {
                    return std::nullopt;
                }
                return negative ? -value : value;
            };
            const std::string_view view = s;
            const std::size_t n = view.find( 'n' );
            if( n == std::string_view::npos )
            {
                const std::optional<int> number = integer( view, std::nullopt );
                return number ? std::optional( child_order{ .from = from, .step = 0, .offset = *number } ) : std::nullopt;
            }
            const std::string_view rest = view.substr( n + 1 );
            const std::optional<int> step = integer( view.substr( 0, n ), 1 );
            const std::optional<int> offset = rest.empty() ? 0 : rest.front() == '+' || rest.front() == '-' ? integer( rest, std::nullopt ) : std::nullopt;
            return step && offset ? std::optional( child_order{ .from = from, .step = *step, .offset = *offset } ) : std::nullopt;
        }

        // 順番の条件(:first-child など。i は名前の次の位置。括弧があれば読み進める)。順番の条件の名前でなければ空
        struct read_order
        {
            std::optional<child_order> order;
            bool failed = false;   // 順番の条件だが読めない(why に理由)
        };
        read_order parse_child_order( std::string_view name, std::string_view text, std::size_t& i, std::string& why )
        {
            using origin = child_order::origin;
            if( name == "first-child" || name == "last-child" || name == "only-child" )
            {
                return { child_order{ .from = name == "first-child" ? origin::first : name == "last-child" ? origin::last : origin::only } };
            }
            if( name != "nth-child" && name != "nth-last-child" )
            {
                return {};
            }
            const std::optional<std::string_view> inside = i < text.size() && text[ i ] == '(' ? read_parentheses( text, i ) : std::nullopt;
            const std::optional<child_order> order = inside ? parse_order( *inside, name == "nth-child" ? origin::first : origin::last ) : std::nullopt;
            if( !order )
            {
                why = inside && inside->find( " of " ) != std::string_view::npos
                          ? unsupported( std::format( ":{}() の of(条件に合う子だけを数えること)", name ) )
                          : std::format( ":{}( … ) は番号・odd・even・2n + 1 の形で書きます", name );
                return { .failed = true };
            }
            return { order };
        }

        // :not( … ) の中(単純なセレクター .クラス か :状態 をカンマで並べたもの)を part の「無いこと」の条件に足す
        bool parse_negation( std::string_view inside, selector::part& part, std::string& why )
        {
            for( std::string_view one : detail::split( inside, ',' ) )
            {
                one = detail::trim( one );
                if( one.empty() )
                {
                    why = ":not() の中が空です";
                    return false;
                }
                std::size_t i = 1;
                const std::string_view name = one.front() == '.' || one.front() == ':' ? read_name( one, i ) : std::string_view();
                if( name.empty() )
                {
                    why = unsupported_selector_part( one, 0 );
                    if( why.empty() )
                    {
                        why = std::format( ":not() の中の \"{}\" を読めません", one );
                    }
                    return false;
                }
                const read_order read = one.front() == ':' ? parse_child_order( name, one, i, why ) : read_order{};
                if( read.failed )
                {
                    return false;
                }
                if( i < one.size() )
                {
                    why = unsupported( std::format( ":not() の中の複合・複雑なセレクター \"{}\"(.クラス か :状態 を 1 つずつ書く)", one ) );
                    return false;
                }
                if( one.front() == '.' )
                {
                    part.excluded_classes.push_back( class_id( name ) );
                }
                else if( read.order )
                {
                    part.excluded_orders.push_back( *read.order );
                }
                else if( name == "enabled" )
                {
                    part.states |= state_bit::disabled;   // :not( :enabled ) は :disabled
                }
                else if( const auto flag = state_from_name( name ) )
                {
                    part.excluded_states |= *flag;
                }
                else
                {
                    why = css_pseudo_class( name ) ? unsupported( std::format( ":not() の中の :{}", name ) ) : "知らない状態 :" + std::string( name );
                    return false;
                }
            }
            return true;
        }

        // 1 つの要素の条件(* と .クラス と :状態 と :not() を並べたもの)を i から読み、詳しさを specificity に足す。
        // 書けないものがあれば why に理由を書いて nullopt
        std::optional<selector::part> parse_compound( std::string_view text, std::size_t& i, u32& specificity, std::string& why )
        {
            selector::part part;
            bool any = false;
            if( text[ i ] == '*' )
            {
                any = true;
                ++i;
            }
            while( i < text.size() )
            {
                if( text[ i ] != '.' && text[ i ] != ':' )
                {
                    why = unsupported_selector_part( text, i );
                    if( !why.empty() )
                    {
                        return std::nullopt;
                    }
                    break;
                }
                if( text.substr( i, 2 ) == "::" )
                {
                    why = unsupported_selector_part( text, i );
                    return std::nullopt;
                }
                const char kind = text[ i++ ];
                const std::string_view name = read_name( text, i );
                if( name.empty() )
                {
                    why = "名前がありません";
                    return std::nullopt;
                }
                any = true;
                if( kind == '.' )
                {
                    part.classes.push_back( class_id( name ) );
                    ++specificity;
                    continue;
                }
                const read_order read = parse_child_order( name, text, i, why );
                if( read.failed )
                {
                    return std::nullopt;
                }
                if( read.order )
                {
                    part.orders.push_back( *read.order );
                    ++specificity;
                    continue;
                }
                if( i < text.size() && text[ i ] == '(' )
                {
                    const std::optional<std::string_view> inside = read_parentheses( text, i );
                    if( !inside )
                    {
                        why = std::format( ":{}( の ) がありません", name );
                        return std::nullopt;
                    }
                    if( name != "not" )
                    {
                        why = css_pseudo_class( name ) ? unsupported( std::format( "擬似クラス :{}()", name ) ) : "知らない状態 :" + std::string( name ) + "()";
                        return std::nullopt;
                    }
                    if( !parse_negation( *inside, part, why ) )
                    {
                        return std::nullopt;
                    }
                    ++specificity;   // :not() は中の一番詳しいもの(どれも 1)
                    continue;
                }
                if( name == "enabled" )
                {
                    part.excluded_states |= state_bit::disabled;   // :not( :disabled ) と同じ
                    ++specificity;
                }
                else if( const auto flag = state_from_name( name ) )
                {
                    part.states |= *flag;
                    ++specificity;
                }
                else if( legacy_pseudo_element( name ) )
                {
                    why = unsupported( std::format( "擬似要素 :{}(中身は要素を足して書く)", name ) );
                    return std::nullopt;
                }
                else
                {
                    why = css_pseudo_class( name ) ? unsupported( std::format( "擬似クラス :{}", name ) ) : "知らない状態 :" + std::string( name );
                    return std::nullopt;
                }
            }
            if( !any || ( i < text.size() && text[ i ] != ' ' && text[ i ] != '\t' && text[ i ] != '>' ) )
            {
                why = "セレクターは .クラス と :状態 と :not() と空白(先祖)と >(親)だけを書けます";
                return std::nullopt;
            }
            return part;
        }
    }

    std::optional<selector> parse_selector( std::string_view text, std::string* error )
    {
        const auto fail = [ & ]( std::string_view why ) -> std::optional<selector> {
            if( error )
            {
                *error = std::string( why );
            }
            return std::nullopt;
        };

        selector out;
        std::size_t i = 0;
        bool child = false;   // 直前に > があった
        while( i < text.size() )
        {
            while( i < text.size() && ( text[ i ] == ' ' || text[ i ] == '\t' ) )
            {
                ++i;
            }
            if( i >= text.size() )
            {
                break;
            }
            if( text[ i ] == '>' )
            {
                if( out.parts.empty() || child )
                {
                    return fail( "> の前にセレクターがありません" );
                }
                child = true;
                out.parts.back().direct = true;
                ++i;
                continue;
            }
            child = false;
            std::string why;
            std::optional<selector::part> part = parse_compound( text, i, out.specificity, why );
            if( !part )
            {
                return fail( why );
            }
            out.parts.push_back( std::move( *part ) );
        }
        if( out.parts.empty() )
        {
            return fail( "セレクターが空です" );
        }
        if( child )
        {
            return fail( "> の後にセレクターがありません" );
        }
        return out;
    }

    bool child_order::matches( u32 number, u32 count ) const noexcept
    {
        if( from == origin::only )
        {
            return count == 1;
        }
        const int distance = static_cast<int>( from == origin::first ? number : count - number + 1 ) - offset;
        return step == 0 ? distance == 0 : distance % step == 0 && distance / step >= 0;
    }

    // --- 規則が依る状態・クラス ---

    void style_dependencies::add( const selector& s )
    {
        if( s.parts.empty() )
        {
            return;
        }
        target_states |= s.parts.back().states | s.parts.back().excluded_states;
        const std::size_t ancestors = s.parts.size() - 1;
        ancestor_conditions = ancestor_conditions || ancestors > 0;
        target_orders = target_orders || s.parts.back().ordered();
        const auto add_class = [ & ]( u32 c ) {
            const auto at = std::lower_bound( ancestor_classes.begin(), ancestor_classes.end(), c );
            if( at == ancestor_classes.end() || *at != c )
            {
                ancestor_classes.insert( at, c );
            }
        };
        for( std::size_t k = 0; k < ancestors; ++k )
        {
            const selector::part& part = s.parts[ k ];
            // 対象のすぐ左の > なら子だけ、ほかは子孫のどこか
            ( k + 1 == ancestors && part.direct ? parent_states : ancestor_states ) |= part.states | part.excluded_states;
            std::ranges::for_each( part.classes, add_class );
            std::ranges::for_each( part.excluded_classes, add_class );
            ancestor_orders = ancestor_orders || part.ordered();
        }
    }

    bool style_dependencies::has_ancestor_class( u32 id ) const noexcept
    {
        return std::binary_search( ancestor_classes.begin(), ancestor_classes.end(), id );
    }

    // --- 規則 ---

    style_patch& style_sheet::rule( std::string_view text, std::string_view origin )
    {
        std::string error;
        std::optional<ui::selector> parsed = parse_selector( text, &error );
        const u32 index = static_cast<u32>( m_rules.size() );
        rule_entry& r = m_rules.emplace_back();
        r.order = index;
        r.text = std::string( detail::trim( text ) );
        r.origin = std::string( origin );
        ++m_version;
        if( !parsed )
        {
            log_warning( "スタイルシート: セレクター \"{}\" を読めません({})", text, error );
            return r.patch;   // どの一覧にも入れないので、どの要素にも合わない
        }
        r.selector = std::move( *parsed );
        m_dependencies.add( r.selector );
        const selector::part& target = r.selector.parts.back();
        if( target.classes.empty() )
        {
            m_universal.push_back( index );
        }
        else
        {
            const u32 key = target.classes.front();
            auto it = std::lower_bound( m_by_class.begin(), m_by_class.end(), key, []( const auto& e, u32 k ) { return e.first < k; } );
            if( it == m_by_class.end() || it->first != key )
            {
                it = m_by_class.insert( it, { key, {} } );
            }
            it->second.push_back( index );
        }
        return r.patch;
    }

    void style_sheet::clear()
    {
        m_rules.clear();
        m_by_class.clear();
        m_universal.clear();
        m_keyframes.clear();
        m_font_faces.clear();
        m_dependencies = {};
        ++m_version;
    }

    void style_sheet::add_font_face( font_face face )
    {
        m_font_faces.push_back( std::move( face ) );
        ++m_version;
    }

    std::span<const u32> style_sheet::rules_with_class( u32 id ) const noexcept
    {
        const auto it = std::lower_bound( m_by_class.begin(), m_by_class.end(), id, []( const auto& e, u32 k ) { return e.first < k; } );
        if( it == m_by_class.end() || it->first != id )
        {
            return {};
        }
        return it->second;
    }
}
