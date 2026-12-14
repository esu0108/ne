#include "style_cascade.h"

#include <algorithm>

namespace ne::editor
{
    namespace
    {
        // 宣言が書く項目(読めなければ空。transition・animation は空で、名前で比べる)
        ui::style_property_set properties_of( const nss_source& source, const nss_declaration& d, bool& invalid )
        {
            invalid = false;
            if( d.name == "transition" || d.name == "animation" )
            {
                return {};
            }
            ui::style_patch patch;
            const std::vector<std::string> errors = ui::parse_style_declarations( d.name + ": " + source.expand( d.value ), patch );
            invalid = !errors.empty();
            return patch.properties();
        }

        bool covers( const ui::style_property_set& covered, const ui::style_property_set& set )
        {
            bool all = !set.empty();
            set.for_each( [ & ]( ui::style_property p ) { all = all && covered.contains( p ); } );
            return all;
        }
    }

    std::vector<matched_declaration> check_declarations( const nss_source& source, const nss_rule& rule, cascade_state& state )
    {
        std::vector<matched_declaration> out( rule.declarations.size() );
        for( u32 k = static_cast<u32>( rule.declarations.size() ); k-- > 0; )
        {
            const nss_declaration& d = rule.declarations[ k ];
            matched_declaration& md = out[ k ];
            md.index = k;
            bool invalid = false;
            const ui::style_property_set set = properties_of( source, d, invalid );
            md.invalid = invalid;
            if( d.name == "transition" || d.name == "animation" )
            {
                md.overridden = std::ranges::find( state.named, d.name ) != state.named.end();
                state.named.push_back( d.name );
                continue;
            }
            md.overridden = !invalid && covers( state.covered, set );
            state.covered |= set;
        }
        return out;
    }

    std::vector<matched_rule> match_style_rules( const ui::document& doc, ui::node n, std::span<const nss_source* const> sources, ui::state_flags extra )
    {
        std::vector<matched_rule> out;
        for( u32 s = 0; s < sources.size(); ++s )
        {
            const nss_source& source = *sources[ s ];
            for( u32 r = 0; r < source.rules.size(); ++r )
            {
                std::optional<matched_rule> best;
                for( const std::string& text : source.rules[ r ].selectors() )
                {
                    const std::optional<ui::selector> parsed = ui::parse_selector( text );
                    if( parsed && doc.matches( *parsed, n, extra ) && ( !best || parsed->specificity > best->specificity ) )
                    {
                        best = matched_rule{ .sheet = s, .rule = r, .selector = text, .specificity = parsed->specificity };
                    }
                }
                if( best )
                {
                    out.push_back( std::move( *best ) );
                }
            }
        }
        // 強い順: 詳しさの大きい順、同じなら後のもの
        std::ranges::stable_sort( out, []( const matched_rule& a, const matched_rule& b ) {
            if( a.specificity != b.specificity )
            {
                return a.specificity > b.specificity;
            }
            return a.sheet != b.sheet ? a.sheet > b.sheet : a.rule > b.rule;
        } );
        // 上書き: 強い規則から、規則の中は後の宣言から
        cascade_state state;
        for( matched_rule& m : out )
        {
            m.declarations = check_declarations( *sources[ m.sheet ], sources[ m.sheet ]->rules[ m.rule ], state );
        }
        return out;
    }
}
