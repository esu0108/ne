#include "ne/ui/font_library.h"

#include "ne/core/language.h"

#include <algorithm>
#include <limits>

namespace ne::ui
{
    void font_library::add( std::string_view family, const font& f, std::initializer_list<std::string_view> languages )
    {
        add( family, f, std::span<const std::string_view>( languages.begin(), languages.size() ) );
    }

    void font_library::add( std::string_view family, const font& f, std::span<const std::string_view> languages )
    {
        font_entry e{ .face = &f, .languages = {} };
        for( const std::string_view tag : languages )
        {
            if( auto tags = language_fallbacks( tag ); !tags.empty() )
            {
                e.languages.push_back( std::move( tags.front() ) );   // 正規の形(小文字、-)
            }
        }
        family_fonts& target = find_or_add( family );
        target.entries.push_back( std::move( e ) );
        if( &target == &m_families.front() )   // 既定の系統: ほかの系統の最後の頼りも変わる
        {
            for( family_fonts& each : m_families )
            {
                order( each );
                each.by_language.clear();
            }
        }
        else
        {
            order( target );
            target.by_language.clear();
        }
        ++m_version;
    }

    void font_library::add_from( const font_library& other )
    {
        for( const family_fonts& from : other.m_families )
        {
            family_fonts& to = find_or_add( from.name );
            to.entries.insert( to.entries.end(), from.entries.begin(), from.entries.end() );
        }
        set_language( other.language() );   // 並びを作り直す(version も増える)
        for( family_fonts& f : m_families )
        {
            f.by_language.clear();
        }
    }

    void font_library::clear()
    {
        m_families.clear();
        ++m_version;
    }

    void font_library::set_language( std::string_view tag )
    {
        m_language = std::string( tag );
        m_language_tags = language_fallbacks( tag );
        for( family_fonts& f : m_families )
        {
            order( f );
        }
        ++m_version;
    }

    std::span<const font* const> font_library::fonts( std::string_view family ) const noexcept
    {
        const family_fonts* f = find_or_default( family );
        return f ? std::span<const font* const>( f->ordered ) : std::span<const font* const>();
    }

    std::span<const font* const> font_library::fonts( std::string_view family, std::string_view tag ) const
    {
        const family_fonts* f = find_or_default( family );
        if( !f || tag.empty() )
        {
            return fonts( family );
        }
        auto found = std::ranges::find( f->by_language, tag, &language_order::language );
        if( found == f->by_language.end() )
        {
            const std::vector<std::string> tags = language_fallbacks( tag );
            f->by_language.push_back( { .language = std::string( tag ), .ordered = with_fallback( *f, tags ) } );
            found = f->by_language.end() - 1;
        }
        return found->ordered;   // 並びの中身はヒープにあるので、by_language が伸びても動かない
    }

    bool font_library::contains( std::string_view family ) const noexcept
    {
        return find( family ) != nullptr;
    }

    const std::string& font_library::default_family() const noexcept
    {
        static const std::string none;
        return m_families.empty() ? none : m_families.front().name;
    }

    font_library::family_fonts& font_library::find_or_add( std::string_view name )
    {
        auto found = std::ranges::find( m_families, name, &family_fonts::name );
        if( found != m_families.end() )
        {
            return *found;
        }
        m_families.push_back( { .name = std::string( name ), .entries = {}, .ordered = {} } );
        return m_families.back();
    }

    const font_library::family_fonts* font_library::find_or_default( std::string_view name ) const noexcept
    {
        if( const family_fonts* f = find( name ) )
        {
            return f;
        }
        return m_families.empty() ? nullptr : &m_families.front();
    }

    const font_library::family_fonts* font_library::find( std::string_view name ) const noexcept
    {
        if( name.empty() )
        {
            return nullptr;
        }
        auto found = std::ranges::find( m_families, name, &family_fonts::name );
        return found == m_families.end() ? nullptr : &*found;
    }

    void font_library::order( family_fonts& f ) const
    {
        f.ordered = with_fallback( f, m_language_tags );
    }

    // 既定の系統でなければ、最後に既定の系統のフォント(字の無いときの頼り。重ならないもの)
    std::vector<const font*> font_library::with_fallback( const family_fonts& f, std::span<const std::string> tags ) const
    {
        std::vector<const font*> ordered = ordered_fonts( f.entries, tags );
        if( !m_families.empty() && &f != &m_families.front() )
        {
            for( const font* face : ordered_fonts( m_families.front().entries, tags ) )
            {
                if( std::ranges::find( ordered, face ) == ordered.end() )
                {
                    ordered.push_back( face );
                }
            }
        }
        return ordered;
    }

    // 言語(tags。詳しいものから)に合うもの → 言語を付けないもの → 残り。同じ組の中は足した順
    std::vector<const font*> font_library::ordered_fonts( std::span<const font_entry> entries, std::span<const std::string> tags )
    {
        constexpr std::size_t no_language = std::numeric_limits<std::size_t>::max() - 1;
        constexpr std::size_t other_language = std::numeric_limits<std::size_t>::max();
        const auto rank = [ & ]( const font_entry& e ) {
            if( e.languages.empty() )
            {
                return no_language;
            }
            for( std::size_t i = 0; i < tags.size(); ++i )
            {
                if( std::ranges::find( e.languages, tags[ i ] ) != e.languages.end() )
                {
                    return i;
                }
            }
            return other_language;
        };
        std::vector<const font_entry*> sorted;
        for( const font_entry& e : entries )
        {
            sorted.push_back( &e );
        }
        std::ranges::stable_sort( sorted, {}, [ & ]( const font_entry* e ) { return rank( *e ); } );
        std::vector<const font*> ordered;
        ordered.reserve( sorted.size() );
        for( const font_entry* e : sorted )
        {
            ordered.push_back( e->face );
        }
        return ordered;
    }
}
