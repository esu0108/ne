#include "editor_project.h"

#include "ne/core/file.h"
#include "ne/core/key_value.h"
#include "ne/core/utf8.h"

#include <string>
#include <string_view>

namespace ne::editor
{
    editor_project read_editor_project( const std::filesystem::path& file )
    {
        editor_project opened_project;
        const std::string text = read_text_file( file ).value_or( std::string() );
        for( const key_value::line& l : key_value::lines( text ) )
        {
            if( l.value.empty() )
            {
                continue;
            }
            const std::filesystem::path value = utf8_to_path( l.value );
            if( l.key == "source_assets" )
            {
                opened_project.source_assets = value;
            }
            else if( l.key == "code" )
            {
                opened_project.code_folders.push_back( value );
            }
        }
        return opened_project;
    }
}
