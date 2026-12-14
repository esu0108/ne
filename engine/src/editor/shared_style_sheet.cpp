#include "shared_style_sheet.h"

#include "editor_theme.h"

#include "ne/ui/style_sheet.h"

#include <algorithm>
#include <string>

namespace ne::editor
{
    struct shared_style_sheet::entry
    {
        ui::document* doc = nullptr;
        std::string name;
        ui::style_sheet sheet;

        ~entry() { doc->remove_style_sheet( sheet ); }
    };

    std::vector<std::weak_ptr<shared_style_sheet::entry>>& shared_style_sheet::registry()
    {
        static std::vector<std::weak_ptr<entry>> entries;
        return entries;
    }

    shared_style_sheet::shared_style_sheet( ui::document& doc, std::string_view name, std::string_view style )
    {
        std::vector<std::weak_ptr<entry>>& entries = registry();
        std::erase_if( entries, []( const std::weak_ptr<entry>& e ) { return e.expired(); } );
        for( const std::weak_ptr<entry>& known : entries )
        {
            if( std::shared_ptr<entry> same = known.lock(); same && same->doc == &doc && same->name == name )
            {
                m_entry = std::move( same );
                return;
            }
        }
        m_entry = std::make_shared<entry>();
        m_entry->doc = &doc;
        m_entry->name = std::string( name );
        ui::parse_style_sheet( themed( style ), m_entry->sheet, name );
        doc.add_style_sheet( m_entry->sheet );
        entries.push_back( m_entry );
    }

    std::size_t shared_style_sheet::live_count() noexcept
    {
        return static_cast<std::size_t>( std::ranges::count_if( registry(), []( const std::weak_ptr<entry>& e ) { return !e.expired(); } ) );
    }
}
