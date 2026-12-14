#include "text_file_document.h"


#include "ne/core/file.h"
#include "ne/core/utf8.h"
#include "ne/platform/platform.h"

#include <utility>

namespace ne::editor
{
    text_file_document::text_file_document( std::filesystem::path path, cook_request saved )
        : file_document( std::move( path ) ),
          m_watch( this->file() ),
          m_cook( std::move( saved ) ),
          m_history( [ this ] { return m_text; }, [ this ]( std::string_view state ) { set_text( std::string( state ) ); } )
    {
    }

    std::string text_file_document::title() const { return path_to_utf8( file().filename() ); }

    void text_file_document::open()
    {
        (void)load();
        m_history.reset();
    }

    bool text_file_document::load()
    {
        m_watch.seen();
        auto bytes = platform::read_file( file() );
        m_on_disk = bytes.has_value();
        if( !bytes )
        {
            return read_failed( bytes.error().message );
        }
        m_saved.assign( reinterpret_cast<const char*>( bytes->data() ), bytes->size() );
        set_text( m_saved );
        return true;
    }

    result<void> text_file_document::save()
    {
        if( auto written = write_file_atomically( file(), m_text ); !written )
        {
            return written;
        }
        m_saved = m_text;
        m_on_disk = true;
        m_watch.seen();   // 自分で書いたものは読み直さない
        m_history.mark_saved();
        after_save();
        if( m_cook )
        {
            (void)m_cook( file() );   // 変換し直す(し終えたら assets_cooked())
        }
        return {};
    }

    void text_file_document::revert()
    {
        if( load() )
        {
            m_history.reset();
        }
    }

    void text_file_document::update( float delta_time )
    {
        if( m_poll.due( delta_time ) && !modified() && m_watch.changed() && load() )
        {
            m_history.reset();
        }
    }

    void text_file_document::file_moved( const std::filesystem::path& to )
    {
        file_document::file_moved( to );
        m_watch.move_to( to );
    }

    void text_file_document::set_text( std::string next )
    {
        m_text = std::move( next );
        text_changed();
    }

    void text_file_document::change( std::string next, std::string_view undo_name )
    {
        set_text( std::move( next ) );
        m_history.changed( undo_name );
    }

    void text_file_document::replace_text( std::string next, std::string_view undo_name )
    {
        m_text = std::move( next );
        m_history.changed( undo_name );
    }

    void text_file_document::clear_text()
    {
        m_saved.clear();
        set_text( {} );
    }
}
