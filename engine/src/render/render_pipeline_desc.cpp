#include "ne/render/render_pipeline.h"

#include "ne/core/ascii.h"

#include <algorithm>
#include <array>
#include <format>

// render_pipeline_desc の読み書きとフェーズの名前(描画のほかの部分に依らない。ne_cook が定義を確認するのに使う)

namespace ne::render
{
    namespace
    {
        constexpr std::array<std::string_view, render_phase_count> phase_names = {
            "prepare", "opaque", "after_opaque", "lighting", "after_lighting",
            "transparent", "post_process", "output", "after_output", "compose",
        };
    }

    std::string_view to_string( render_phase phase ) noexcept
    {
        const auto index = static_cast<std::size_t>( phase );
        return index < phase_names.size() ? phase_names[ index ] : std::string_view( "?" );
    }

    std::optional<render_phase> parse_render_phase( std::string_view text ) noexcept
    {
        for( std::size_t i = 0; i < phase_names.size(); ++i )
        {
            if( phase_names[ i ] == text )
            {
                return static_cast<render_phase>( i );
            }
        }
        return std::nullopt;
    }

    namespace
    {

        // 空白で区切った語を1つ取り出す
        std::string_view next_word( std::string_view& text ) noexcept
        {
            text = ascii::trim_line( text );
            std::size_t end = 0;
            while( end < text.size() && !ascii::is_line_space( text[ end ] ) )
            {
                ++end;
            }
            const std::string_view word = text.substr( 0, end );
            text.remove_prefix( end );
            return word;
        }
    }

    // =========================================================================
    // render_pipeline_desc
    // =========================================================================

    std::string render_pipeline_desc::to_text() const
    {
        std::string text = "# ne render pipeline: <フェーズ> <id> <種類> [<パラメータ>=<値> ...]\n";
        for( const entry& e : entries )
        {
            text += std::format( "{} {} {}", to_string( e.phase ), e.id, e.type );
            for( const parameter_setting& p : e.parameters )
            {
                text += std::format( " {}={}", p.name, p.value );
            }
            text += '\n';
        }
        return text;
    }

    result<render_pipeline_desc> render_pipeline_desc::parse( std::string_view text )
    {
        render_pipeline_desc desc;
        u32 line_number = 0;
        while( !text.empty() )
        {
            ++line_number;
            const std::size_t newline = text.find( '\n' );
            std::string_view line = text.substr( 0, newline );
            text.remove_prefix( newline == std::string_view::npos ? text.size() : newline + 1 );

            line = ascii::trim_line( line.substr( 0, line.find( '#' ) ) );
            if( line.empty() )
            {
                continue;
            }

            const std::string_view phase_text = next_word( line );
            entry e;
            e.id = next_word( line );
            e.type = next_word( line );
            if( e.type.empty() )
            {
                return make_error( std::format( "{} 行目: 「<フェーズ> <id> <種類> [<パラメータ>=<値> ...]」の形ではありません",
                                                line_number ) );
            }
            const std::optional<render_phase> phase = parse_render_phase( phase_text );
            if( !phase )
            {
                return make_error( std::format( "{} 行目: 不明なフェーズ {}", line_number, phase_text ) );
            }
            e.phase = *phase;
            if( std::any_of( desc.entries.begin(), desc.entries.end(), [ & ]( const entry& other ) { return other.id == e.id; } ) )
            {
                return make_error( std::format( "{} 行目: id {} が重複しています", line_number, e.id ) );
            }

            for( std::string_view word = next_word( line ); !word.empty(); word = next_word( line ) )
            {
                const std::size_t equal = word.find( '=' );
                if( equal == 0 || equal == std::string_view::npos || equal + 1 == word.size() )
                {
                    return make_error( std::format( "{} 行目: {} は「<パラメータ>=<値>」の形ではありません", line_number, word ) );
                }
                e.parameters.push_back( { std::string( word.substr( 0, equal ) ), std::string( word.substr( equal + 1 ) ) } );
            }
            desc.entries.push_back( std::move( e ) );
        }
        return desc;
    }
}
