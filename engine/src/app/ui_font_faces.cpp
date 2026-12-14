#include "ne/app/ui_font_faces.h"

#include "ne/asset/asset_database.h"
#include "ne/core/log.h"

#include <algorithm>
#include <utility>

namespace ne::app
{
    ui_font_faces::ui_font_faces( const asset::asset_database& assets, job::scheduler& jobs, const ui::font_library* base )
        : m_assets( assets ), m_fonts( assets, jobs ), m_base( base )
    {
    }

    ui_font_faces::~ui_font_faces() = default;

    void ui_font_faces::request( std::span<const ui::style_sheet* const> sheets, std::string_view owner )
    {
        std::vector<ui::font_face> faces;
        for( const ui::style_sheet* sheet : sheets )
        {
            for( const ui::font_face& face : sheet->font_faces() )
            {
                faces.push_back( face );
                if( std::ranges::find( m_loaded, face.source, &loaded::source ) != m_loaded.end() )
                {
                    continue;
                }
                const asset::asset_entry* entry = m_assets.find_by_source( face.source );
                if( entry == nullptr )
                {
                    log_warning( "{}: @font-face のフォント {} がアセットにありません", owner, face.source );
                }
                // 無いものも覚える(書き直すたびにログに出さない)
                m_loaded.push_back( { .source = face.source, .font = entry != nullptr ? m_fonts.load( entry->id ) : ui::font_asset() } );
            }
        }
        if( faces != m_faces )
        {
            m_faces = std::move( faces );
            m_dirty = true;
        }
    }

    bool ui_font_faces::update()
    {
        m_fonts.update();
        const std::size_t ready =
            static_cast<std::size_t>( std::ranges::count_if( m_loaded, []( const loaded& l ) { return l.font.get() != nullptr; } ) );
        const u64 base_version = m_base != nullptr ? m_base->version() : 0;
        if( !m_dirty && ready == m_ready && base_version == m_base_version )
        {
            return false;
        }
        m_ready = ready;
        m_base_version = base_version;
        m_dirty = false;
        rebuild();
        return true;
    }

    // base をコピー、@font-face の系統を書いた順に足す
    void ui_font_faces::rebuild()
    {
        m_library.clear();
        if( m_base != nullptr )
        {
            m_library.add_from( *m_base );
        }
        for( const ui::font_face& face : m_faces )
        {
            const auto it = std::ranges::find( m_loaded, face.source, &loaded::source );
            if( it != m_loaded.end() && it->font.get() != nullptr )
            {
                m_library.add( face.family, *it->font.get() );
            }
        }
    }
}
