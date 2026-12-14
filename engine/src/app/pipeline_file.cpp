#include "ne/app/pipeline_file.h"

#include "ne/core/file.h"
#include "ne/core/utf8.h"
#include "ne/render/render_pipeline.h"

#include <format>

namespace ne::app
{
    namespace
    {
        result<std::string> read_checked( const std::filesystem::path& file )
        {
            result<std::string> text = read_text_file( file );
            if( !text )
            {
                return text.error();
            }
            if( auto parsed = render::render_pipeline_desc::parse( *text ); !parsed )
            {
                return make_error( std::format( "{}: {}", path_to_utf8( file.filename() ), parsed.error().message ) );
            }
            return text;
        }
    }

    result<std::string> read_pipeline_file( const std::filesystem::path& file ) { return read_checked( file ); }

    result<void> write_pipeline_file( const std::filesystem::path& file, std::string_view text ) { return write_file_atomically( file, text ); }
}
