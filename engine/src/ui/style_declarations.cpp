// スタイルの宣言(項目: 値)を読む。項目ごとの読み方は話題ごとの表(style_*_declarations.cpp)にあり、ここは表を引いて当てはめる。
// 読めない値は、CSS では書けるが nss では対応していない物なら理由を付けて知らせ、書き間違いと分ける(style_diagnosis.cpp)。
// initial / inherit / unset はすべての項目で読む(apply_wide_keyword)

#include "ui/style_declarations.h"

#include <algorithm>
#include <format>

namespace ne::ui
{
    namespace detail
    {
        namespace
        {
            // すべての表(エディタの項目の一覧もこの順)
            std::array<std::span<const property_parser>, 5> parser_tables() noexcept
            {
                return { layout_parsers(), background_parsers(), box_parsers(), text_parsers(), motion_parsers() };
            }

            // initial は既定の値に戻し、inherit は親の値にする。unset は受け継ぐ項目(is_inherited)なら inherit、ほかは initial
            bool apply_wide_keyword( style_patch& patch, const property_parser& parser, std::string_view word, style_notes& notes )
            {
                if( iequals( word, "revert" ) || iequals( word, "revert-layer" ) )
                {
                    notes.push_back( unsupported( std::format( "{}(元に戻すレイヤーは無い。initial か inherit を使う)", word ) ) );
                    return false;
                }
                const style_patch sample = initial_patch( parser );
                const style_property_set& properties = sample.properties();
                if( iequals( word, "inherit" ) )
                {
                    patch.inherit( properties );
                }
                else if( iequals( word, "unset" ) )
                {
                    style_property_set inherited;
                    properties.for_each( [ & ]( style_property p ) {
                        if( is_inherited( p ) )
                        {
                            inherited.insert( p );
                        }
                    } );
                    patch.reset( properties - inherited );
                    patch.inherit( inherited );
                }
                else
                {
                    patch.reset( properties );
                }
                if( sample.has_transitions() )
                {
                    patch.no_transition();
                }
                if( sample.has_animations() )
                {
                    patch.no_animation();
                }
                return true;
            }

            bool wide_keyword( std::string_view value ) noexcept
            {
                constexpr std::string_view words[] = { "initial", "inherit", "unset", "revert", "revert-layer" };
                return std::ranges::any_of( words, [ & ]( std::string_view w ) { return iequals( value, w ); } );
            }
        }

        const property_parser* find_parser( std::string_view name ) noexcept
        {
            for( const std::span<const property_parser> table : parser_tables() )
            {
                const auto it = std::ranges::find_if( table, [ & ]( const property_parser& p ) { return iequals( p.name, name ); } );
                if( it != table.end() )
                {
                    return &*it;
                }
            }
            return nullptr;
        }

        style_patch initial_patch( const property_parser& parser )
        {
            style_patch patch;
            style_notes ignored;
            parser.apply( patch, parser.initial, ignored );
            return patch;
        }

        style_property_set written_properties( const property_parser& parser )
        {
            return initial_patch( parser ).properties();
        }

        // 位置の言葉(left / center / right と top / center / bottom)を割合(0〜1)にする
        std::optional<float> position_keyword( std::string_view s, bool vertical ) noexcept
        {
            s = trim( s );
            if( iequals( s, "center" ) )
            {
                return 0.5f;
            }
            if( iequals( s, vertical ? "top" : "left" ) )
            {
                return 0.0f;
            }
            if( iequals( s, vertical ? "bottom" : "right" ) )
            {
                return 1.0f;
            }
            return std::nullopt;
        }

        // 画像の位置(object-position・background-position): 1〜2 個(横 縦。長さ・割合・言葉)。1 個なら、もう一方は真ん中。
        // 言葉だけなら縦を先に書いてもよい(CSS と同じ)
        std::optional<offset_2d> parse_position( std::vector<std::string_view> parts, style_notes& notes )
        {
            if( parts.size() == 4 || parts.size() == 3 )
            {
                notes.push_back( unsupported( "画像の位置の 3 個以上の値(横 縦 の 2 個まで)" ) );
                return std::nullopt;
            }
            if( parts.empty() || parts.size() > 2 )
            {
                return std::nullopt;
            }
            const auto axis_value = []( std::string_view s, bool vertical ) -> std::optional<offset_length> {
                if( const auto word = position_keyword( s, vertical ) )
                {
                    return offset_length::percent( *word * 100.0f );
                }
                return parse_offset( s );
            };
            const std::string_view center = "center";
            if( parts.size() == 1 )
            {
                const bool vertical = !position_keyword( parts[ 0 ], false ) && position_keyword( parts[ 0 ], true );
                parts.insert( vertical ? parts.begin() : parts.end(), center );
            }
            else if( position_keyword( parts[ 0 ], true ) && position_keyword( parts[ 1 ], false ) )
            {
                std::swap( parts[ 0 ], parts[ 1 ] );
            }
            const auto x = axis_value( parts[ 0 ], false );
            const auto y = axis_value( parts[ 1 ], true );
            return x && y ? std::optional<offset_2d>( offset_2d( *x, *y ) ) : std::nullopt;
        }

        bool strip_important( std::string_view& value ) noexcept
        {
            std::string_view v = trim( value );
            if( !iends_with( v, "important" ) )
            {
                return false;
            }
            const std::string_view rest = trim( v.substr( 0, v.size() - 9 ) );
            if( !rest.ends_with( '!' ) )
            {
                return false;
            }
            value = trim( rest.substr( 0, rest.size() - 1 ) );
            return true;
        }

        // 1 つの宣言を patch に書く。知らせは「項目: 理由」の形で messages に足す
        bool apply_declaration( style_patch& patch, std::string_view name_text, std::string_view value_text, std::vector<std::string>& messages )
        {
            const std::string name = to_lower( trim( name_text ) );
            const std::string_view value = trim( value_text );
            const property_parser* parser = find_parser( name );
            if( !parser )
            {
                messages.push_back( unknown_property( name ) );
                return false;
            }
            style_notes notes;
            take_context_relative();
            const bool applied = wide_keyword( value ) ? apply_wide_keyword( patch, *parser, value, notes ) : parser->apply( patch, value, notes );
            if( const context_use use = take_context_relative(); use.any && applied )
            {
                patch.add_context_relative( name, value, use.viewport );   // 重ねるときに、そのときの大きさで読み直す
            }
            for( const std::string& note : notes )
            {
                messages.push_back( std::format( "{}: {}", name, note ) );
            }
            if( applied || !notes.empty() )
            {
                return applied;
            }
            if( const auto why = diagnose_value( name, value ) )
            {
                messages.push_back( std::format( "{}: {}{}", name, unsupported_prefix, *why ) );
                return false;
            }
            messages.push_back( std::format( "{} の値 \"{}\" を読めません", name, value ) );
            return false;
        }
    }

    std::span<const style_property_info> style_properties() noexcept
    {
        static const std::vector<style_property_info> infos = [] {
            std::vector<style_property_info> out;
            for( const std::span<const detail::property_parser> table : detail::parser_tables() )
            {
                for( const detail::property_parser& p : table )
                {
                    out.push_back( { .name = p.name, .kind = p.kind, .keywords = p.keywords } );
                }
            }
            return out;
        }();
        return infos;
    }

    const style_property_info* find_style_property( std::string_view name ) noexcept
    {
        const std::span<const style_property_info> infos = style_properties();
        const auto it = std::ranges::find( infos, name, &style_property_info::name );
        return it != infos.end() ? &*it : nullptr;
    }

    std::vector<std::string> parse_style_declarations( std::string_view text, style_patch& patch )
    {
        std::vector<std::string> errors;
        for( const std::string_view declaration : detail::split( text, ';' ) )
        {
            if( detail::trim( declaration ).empty() )
            {
                continue;
            }
            const std::size_t colon = declaration.find( ':' );
            if( colon == std::string_view::npos )
            {
                errors.push_back( std::format( "\"{}\" は 項目: 値 の形ではありません", detail::trim( declaration ) ) );
                continue;
            }
            const std::string_view name = detail::trim( declaration.substr( 0, colon ) );
            std::string_view value = declaration.substr( colon + 1 );
            const bool important = detail::strip_important( value );
            style_patch one;
            if( !detail::apply_declaration( one, name, value, errors ) )
            {
                continue;
            }
            if( important )
            {
                one.make_important();
            }
            if( one.has_transitions() || one.has_animations() )
            {
                errors.push_back( std::format( "{} はここには書けません(規則に書きます)", name ) );
                continue;
            }
            patch.merge( one );
        }
        return errors;
    }

    std::optional<color> parse_style_color( std::string_view text ) noexcept
    {
        return detail::parse_color( text );
    }
}
