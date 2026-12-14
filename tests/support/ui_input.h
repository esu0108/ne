#pragma once

// UI のテストで使うキー・文字・右クリック・ダブルクリックの入力と、クリップボードの代わり(エディタのパネルのテストが使う)

#include "ne/platform/input.h"
#include "ne/ui/document.h"
#include "ne/ui/context_menu.h"
#include "ne/ui/text_field.h"
#include "support/pointer_input.h"

#include <functional>
#include <string>
#include <string_view>

namespace ne::test
{
    // キーを押した(keys_pressed と text_events の両方。入力フィールドは text_events を読む)
    inline platform::input_state with_key( platform::input_state s, platform::key k )
    {
        s.keys_pressed.set( static_cast<u8>( k ) );
        s.keys_down.set( static_cast<u8>( k ) );
        s.text_events.push_back( { .type = platform::text_event::kind::key, .pressed_key = k } );
        return s;
    }

    // 文字を打った
    inline platform::input_state with_text( platform::input_state s, std::string text )
    {
        s.text_events.push_back( { .type = platform::text_event::kind::text, .text = std::move( text ) } );
        return s;
    }

    // 1 フレームの中で右のボタンを押して離した
    inline platform::input_state right_click_at( glm::vec2 p )
    {
        platform::input_state s = at( p );
        s.pointer_events.push_back( { platform::mouse_button::right, true, p } );
        s.pointer_events.push_back( { platform::mouse_button::right, false, p } );
        return s;
    }

    // 1 フレームの中で 2 回クリックした
    inline platform::input_state double_click_at( glm::vec2 p )
    {
        platform::input_state s = click_at( p );
        s.pointer_events.push_back( { platform::mouse_button::left, true, p } );
        s.pointer_events.push_back( { platform::mouse_button::left, false, p } );
        return s;
    }

    // 開いているメニューの level 段目で、文字が label の行(無ければ空)。番号で選ぶと項目を足すたびにテストが壊れるので、文字で探す
    inline ui::node menu_row_labeled( const ui::context_menu& menu, std::size_t level, std::string_view label )
    {
        const ui::document& doc = menu.doc();
        const std::function<bool( ui::node )> has_label = [ & ]( ui::node n ) {
            if( doc.text( n ) == label )
            {
                return true;
            }
            for( ui::node c = doc.first_child( n ); c.valid(); c = doc.next_sibling( c ) )
            {
                if( has_label( c ) )
                {
                    return true;
                }
            }
            return false;
        };
        for( std::size_t i = 0; i < 64; ++i )
        {
            const ui::node n = menu.row( level, i );
            if( n.valid() && has_label( n ) )
            {
                return n;
            }
        }
        return {};
    }

    // メニューの行の真ん中(物理ピクセル)
    inline glm::vec2 menu_row_center( const ui::context_menu& menu, ui::node row )
    {
        const ui::rect r = menu.doc().bounds( row );
        return ( r.min + r.max ) * 0.5f;
    }

    // 書いた文字を覚えておくだけのクリップボード
    class fake_clipboard final : public ui::clipboard
    {
    public:
        std::string text() override { return value; }
        void set_text( std::string_view utf8 ) override { value = std::string( utf8 ); }
        std::string value;
    };

    // n か子孫の文字の要素に wanted と同じ文字がある
    inline bool shows_text( const ui::document& doc, ui::node n, std::string_view wanted )
    {
        if( doc.text( n ) == wanted && !wanted.empty() )
        {
            return true;
        }
        for( ui::node c = doc.first_child( n ); c.valid(); c = doc.next_sibling( c ) )
        {
            if( shows_text( doc, c, wanted ) )
            {
                return true;
            }
        }
        return false;
    }
}
