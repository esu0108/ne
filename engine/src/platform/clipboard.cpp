#include "ne/platform/clipboard.h"
#include "ne/core/utf8.h"

#include <windows.h>

#include <cstring>

namespace ne::platform
{
    namespace
    {
        // 開くのに失敗したら少し待ってやり直す(ほかのアプリが一瞬だけ開いていることがある)
        bool open_clipboard()
        {
            for( int attempt = 0; attempt < 5; ++attempt )
            {
                if( OpenClipboard( nullptr ) )
                {
                    return true;
                }
                Sleep( 2 );
            }
            return false;
        }
    }

    std::string clipboard_text()
    {
        if( !IsClipboardFormatAvailable( CF_UNICODETEXT ) || !open_clipboard() )
        {
            return {};
        }
        std::string out;
        if( HANDLE data = GetClipboardData( CF_UNICODETEXT ) )
        {
            if( const auto* text = static_cast<const wchar_t*>( GlobalLock( data ) ) )
            {
                out = wide_to_utf8( text );
                GlobalUnlock( data );
            }
        }
        CloseClipboard();
        return out;
    }

    bool set_clipboard_text( std::string_view utf8 )
    {
        const std::wstring wide = utf8_to_wide( utf8 );
        HGLOBAL memory = GlobalAlloc( GMEM_MOVEABLE, ( wide.size() + 1 ) * sizeof( wchar_t ) );
        if( !memory )
        {
            return false;
        }
        auto* text = static_cast<wchar_t*>( GlobalLock( memory ) );
        std::memcpy( text, wide.c_str(), ( wide.size() + 1 ) * sizeof( wchar_t ) );   // 終わりの '\0' も
        GlobalUnlock( memory );

        if( !open_clipboard() )
        {
            GlobalFree( memory );
            return false;
        }
        EmptyClipboard();
        const bool ok = SetClipboardData( CF_UNICODETEXT, memory ) != nullptr;
        CloseClipboard();
        if( !ok )
        {
            GlobalFree( memory );   // 渡せなかったときだけ自分で解放する
        }
        return ok;
    }
}
