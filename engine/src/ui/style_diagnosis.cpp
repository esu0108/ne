// 読めない項目・値の知らせ: CSS では書けるが nss では対応していない物なら理由を付け、書き間違いと分ける

#include "ui/style_declarations.h"

#include <algorithm>
#include <format>

namespace ne::ui::detail
{
    namespace
    {
        // CSS にあって nss に無い、よく使う項目(書き間違いと分けて知らせる)
        constexpr std::string_view css_properties[] = {
            "order", "float", "clear", "word-spacing", "text-shadow", "text-transform", "text-indent",
            "outline", "outline-width", "outline-color", "outline-style", "outline-offset", "overflow-wrap", "word-break",
            "word-wrap", "vertical-align", "list-style", "content", "quotes", "filter", "mix-blend-mode", "clip-path", "mask",
            "background-clip", "background-origin",
            "background-attachment", "background-blend-mode", "border-image-outset", "border-spacing", "border-collapse", "border-top-left-radius",
            "border-top-right-radius", "border-bottom-left-radius", "border-bottom-right-radius", "font-variant", "font-stretch",
            "font-feature-settings", "font-kerning", "font-synthesis", "font-variation-settings", "text-decoration-line", "text-decoration-style",
            "text-decoration-thickness", "text-underline-offset", "text-align-last", "text-rendering", "grid-template-areas", "grid-area", "grid-template",
            "grid", "grid-column-start", "grid-column-end", "grid-row-start", "grid-row-end", "transition-property", "transition-duration",
            "transition-timing-function", "transition-delay", "transition-behavior", "animation-name", "animation-duration", "animation-timing-function",
            "animation-delay", "animation-iteration-count", "animation-direction", "animation-fill-mode", "animation-play-state", "will-change", "contain",
            "content-visibility", "resize", "user-select", "appearance", "accent-color",
            "scroll-behavior", "scrollbar-width", "scrollbar-color", "table-layout", "direction", "writing-mode", "unicode-bidi", "hyphens", "tab-size",
            "text-wrap", "isolation", "perspective", "perspective-origin", "backface-visibility", "transform-style", "transform-box", "inset-inline",
            "inset-block", "margin-inline", "margin-block", "padding-inline", "padding-block", "inline-size", "block-size", "min-inline-size",
            "max-inline-size", "min-block-size", "max-block-size", "columns", "column-count", "column-width", "column-rule", "counter-reset",
            "counter-increment", "image-rendering", "touch-action", "box-decoration-break", "overscroll-behavior", "scroll-snap-type",
            "scroll-snap-align", "scroll-margin", "scroll-padding", "all", "zoom", "justify-tracks", "align-tracks",
        };

        // --- 読めない値の理由(CSS では書けるが nss では対応していない物) ---

        // 項目の言葉のうち CSS にあって nss に無い物(properties と words は空白で区切った並び)
        struct keyword_hint
        {
            std::string_view properties;
            std::string_view words;
            std::string_view hint;
        };
        constexpr keyword_hint keyword_hints[] = {
            { "display", "block inline inline-block inline-flex inline-grid contents table table-row table-cell table-column list-item flow-root run-in ruby",
              "流し込みのレイアウトは無い。flex か grid で書く" },
            { "position", "fixed sticky", "absolute で書く。基準はいつも直接の親" },
            { "overflow", "clip overlay", "visible・hidden・scroll・auto だけ" },
            { "text-align", "justify justify-all match-parent", "start・center・end・left・right だけ" },
            { "white-space", "break-spaces", "normal・nowrap・pre・pre-wrap・pre-line だけ" },
            { "font-weight", "bolder lighter", "相対の太さは無い。数か normal・bold で書く" },
            { "font-size", "xx-small x-small small medium large x-large xx-large xxx-large larger smaller", "px・em・rem・% で書く" },
            { "justify-content align-content place-content", "left right safe unsafe baseline first last", "start・center・end・space-* などで書く" },
            { "align-items align-self", "first last safe unsafe anchor-center", "start・center・end・stretch・baseline で書く" },
            { "justify-items justify-self place-items place-self", "baseline first last safe unsafe left right legacy anchor-center",
              "start・center・end・stretch で書く" },
            { "grid-auto-flow", "dense", "row・column だけ" },
            { "animation", "reverse alternate-reverse paused running", "向きは normal・alternate だけ。止める状態は無い" },
            { "transition animation", "step-start step-end", "曲線は 3 次ベジェだけ" },
            { "cursor",
              "context-menu help progress wait cell crosshair vertical-text alias copy no-drop grab grabbing all-scroll col-resize row-resize zoom-in "
              "zoom-out",
              "platform::cursor_shape にある形だけ" },
            { "flex-basis flex", "content fit-content min-content max-content", "長さ・割合・auto で書く" },
            { "min-width min-height max-width max-height", "min-content max-content fit-content stretch", "長さ・割合・auto で書く。中身の大きさは width・height だけ" },
            { "width height", "stretch", "長さ・割合・auto・fit-content・min-content・max-content で書く" },
            { "text-decoration", "overline wavy dotted dashed double blink", "underline・line-through だけ" },
            { "visibility pointer-events", "visiblepainted visiblefill visiblestroke painted fill stroke all", "auto・none だけ" },
        };

        // 関数のうち CSS にあって nss に無い物(properties の項目では書ける)
        constexpr keyword_hint function_hints[] = {
            { "", "calc min max clamp",
              "式を読めない。+ と - の前後は空ける。割合は、割合を書ける項目だけ。割合を含むものどうしの min・max・clamp と、位置の割合の min・max・clamp は無い" },
            { "", "round mod rem abs sign", "式は calc・min・max・clamp だけ" },
            { "", "var env attr", "nss の変数は $名前" },
            { "background background-image border-image border-image-source", "url", "画像は background-image・border-image・@font-face に書く" },
            { "", "image-set image cross-fade element",
              "この塗りは無い" },
            { "", "color-mix lab lch oklab oklch hwb color light-dark device-cmyk", "色は #・rgb()・hsl()・名前で書く" },
            { "", "steps", "曲線は 3 次ベジェだけ" },
            { "", "skew skewx skewy matrix matrix3d translate3d translatez scale3d scalez rotatex rotatey rotatez rotate3d perspective",
              "変形は translate・scale・rotate だけ" },
            { "", "fit-content", "長さ・割合・auto で書く" },
            { "", "contrast hue-rotate invert sepia opacity drop-shadow", "後ろに掛けられるのは blur・brightness・saturate・grayscale だけ" },
        };

        // 単位のうち CSS にあって nss に無い物
        constexpr keyword_hint unit_hints[] = {
            { "", "ex ch ic cap lh rlh", "字の大きさの単位は em と rem だけ" },
            { "", "vi vb svw svh lvw lvh dvw dvh cqw cqh cqi cqb cqmin cqmax", "画面の大きさの単位は vw・vh・vmin・vmax だけ" },
            { "", "cm mm q in pt pc", "px で書く" },
        };

        bool in_list( std::string_view list, std::string_view word ) noexcept
        {
            for( const std::string_view w : split( list, ' ' ) )
            {
                if( iequals( w, word ) )
                {
                    return true;
                }
            }
            return false;
        }

        // 割合を書ける項目か(読ませてみて確かめる。ほかの項目の % は対応していない)
        bool accepts_percent( std::string_view name )
        {
            const property_parser* parser = find_parser( name );
            style_patch ignored_patch;
            style_notes ignored_notes;
            const bool accepts = parser && parser->apply( ignored_patch, "50%", ignored_notes );
            take_context_relative();   // 読ませたことで付いた「字の大きさに依る」のマークを消す
            return accepts;
        }

        // 値を語に分ける(空白・カンマ・/・括弧で区切る)。関数の名前は ( の前の語。top は括弧の外の語か
        struct value_word
        {
            std::string_view text;
            bool function = false;
            bool top = false;
        };
        std::vector<value_word> value_words( std::string_view value )
        {
            std::vector<value_word> words;
            int depth = 0;
            std::size_t begin = 0;
            for( std::size_t i = 0; i <= value.size(); ++i )
            {
                const char c = i < value.size() ? value[ i ] : ' ';
                if( c == ' ' || c == '\t' || c == ',' || c == '/' || c == '(' || c == ')' )
                {
                    if( i > begin )
                    {
                        words.push_back( { value.substr( begin, i - begin ), c == '(', depth == 0 } );
                    }
                    depth += c == '(' ? 1 : c == ')' ? -1 : 0;
                    begin = i + 1;
                }
            }
            return words;
        }
    }

    std::string unsupported( std::string_view what )
    {
        return std::string( unsupported_prefix ) + std::string( what );
    }

    bool css_property( std::string_view name ) noexcept
    {
        return std::ranges::any_of( css_properties, [ & ]( std::string_view p ) { return iequals( p, name ); } ) || name.starts_with( "-" );
    }

    // 知らない項目の知らせ(CSS の項目なら対応していないと分けて書く)
    std::string unknown_property( std::string_view name )
    {
        if( name.starts_with( "--" ) )
        {
            return unsupported( std::format( "CSS 変数 {}(nss の変数は $名前: 値; と書き、$名前 で使う)", name ) );
        }
        if( name.starts_with( "-" ) )
        {
            return unsupported( std::format( "ベンダー接頭辞の付いた項目 {}", name ) );
        }
        if( css_property( name ) )
        {
            return unsupported( std::format( "項目 {}", name ) );
        }
        return std::format( "知らない項目 {}", name );
    }

    // 読めなかった値の、CSS では書けるが nss では対応していない理由(無ければ書き間違い)
    std::optional<std::string> diagnose_value( std::string_view name, std::string_view value )
    {
        const std::vector<value_word> words = value_words( value );
        for( const value_word& w : words )
        {
            if( w.function )
            {
                for( const keyword_hint& h : function_hints )
                {
                    if( in_list( h.words, w.text ) && !in_list( h.properties, name ) )
                    {
                        return std::format( "関数 {}()({})", w.text, h.hint );
                    }
                }
                continue;
            }
            if( iequals( w.text, "currentcolor" ) )
            {
                return std::string( "currentColor(色を書く)" );
            }
            for( const keyword_hint& h : keyword_hints )
            {
                if( in_list( h.properties, name ) && in_list( h.words, w.text ) )
                {
                    return std::format( "{}: {}({})", name, w.text, h.hint );
                }
            }
            // 数と単位
            std::size_t digits = w.text.find_first_not_of( "+-0123456789." );
            if( digits == 0 || digits == std::string_view::npos || !parse_number( w.text.substr( 0, digits ) ) )
            {
                continue;
            }
            const std::string_view unit = w.text.substr( digits );
            for( const keyword_hint& h : unit_hints )
            {
                if( in_list( h.words, unit ) )
                {
                    return std::format( "単位 {}({})", unit, h.hint );
                }
            }
            if( unit == "%" && w.top && !accepts_percent( name ) )
            {
                return std::format( "{} の割合 {}(px で書く)", name, w.text );
            }
            if( name == "transform-origin" && parse_pixels( w.text ) )
            {
                return std::format( "transform-origin の長さ {}(割合と left・center・right などの言葉だけ)", w.text );
            }
        }
        return std::nullopt;
    }
}
