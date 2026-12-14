#include "ne/app/ui_fonts.h"

#include "ne/app/runtime.h"
#include "ne/core/language_catalog.h"

#include <algorithm>
#include <format>

namespace ne::app
{
    ui_fonts::ui_fonts( const asset::asset_database& assets, job::scheduler& jobs, std::string_view family )
        : m_fonts( assets, jobs ), m_family( family )
    {
        for( const catalog_font& source : catalog_fonts() )
        {
            if( const asset::asset_entry* entry = assets.find_by_source( std::format( "fonts/{}", source.file ) ) )
            {
                m_loading.push_back( { .font = m_fonts.load( entry->id ), .languages = source.languages } );
            }
        }
    }

    ui_fonts::ui_fonts( runtime& rt, std::string_view family ) : ui_fonts( rt.assets(), rt.jobs(), family ) {}

    ui_fonts::~ui_fonts() = default;

    void ui_fonts::update()
    {
        m_fonts.update();
        for( loading& l : m_loading )   // 読み終わったものから足す(読めないフォントがあっても、ほかは使える)
        {
            if( !l.added && l.font.get() != nullptr )
            {
                m_library.add( m_family, *l.font.get(), l.languages );
                l.added = true;
            }
        }
    }

    bool ui_fonts::ready() const noexcept
    {
        return std::ranges::all_of( m_loading, []( const loading& l ) { return l.added; } );
    }
}
