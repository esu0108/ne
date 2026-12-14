#pragma once

// エディタのパネルが使う小さな関数: 並べ方(ui::layout_style)・四角の判定・要素の親子・検索の小文字

#include "ne/ui/document.h"

#include <glm/glm.hpp>

#include <string>
#include <string_view>

namespace ne::editor
{
    // 横に並べ、縦は中央。縮めない
    inline ui::layout_style row_layout()
    {
        ui::layout_style l;
        l.direction = ui::flex_direction::row;
        l.align_items = ui::align::center;
        l.flex_shrink = 0.0f;
        return l;
    }

    // 同じく、高さを決める(論理ピクセル)
    inline ui::layout_style row_layout( float height )
    {
        ui::layout_style l = row_layout();
        l.height = ui::length::px( height );
        return l;
    }

    // 縦に並べ、横いっぱい。縮めない
    inline ui::layout_style column_layout()
    {
        ui::layout_style l;
        l.direction = ui::flex_direction::column;
        l.align_items = ui::align::stretch;
        l.flex_shrink = 0.0f;
        return l;
    }

    // 残りの幅を分け合う(中身より狭くなれる)
    inline ui::layout_style grow_layout()
    {
        ui::layout_style l;
        l.flex_grow = 1.0f;
        l.flex_basis = ui::length::px( 0.0f );
        l.min_width = ui::length::px( 0.0f );
        return l;
    }

    // 決まった大きさの正方形(アイコンなど。縮めない)
    inline ui::layout_style fixed_size( float size )
    {
        ui::layout_style l;
        l.width = ui::length::px( size );
        l.height = ui::length::px( size );
        l.flex_shrink = 0.0f;
        return l;
    }

    // 同じく、中身を真ん中に(アイコンのボタン)
    inline ui::layout_style square_layout( float size )
    {
        ui::layout_style l = fixed_size( size );
        l.justify_content = ui::justify::center;
        l.align_items = ui::align::center;
        return l;
    }

    // 縦に並べてスクロールする(外の大きさに合わせて縮む)
    inline ui::layout_style scroll_column()
    {
        ui::layout_style l;
        l.direction = ui::flex_direction::column;
        l.min_height = ui::length::px( 0.0f );
        l.min_width = ui::length::px( 0.0f );
        l.overflow = ui::overflow::scroll;
        l.scrollbar_gutter = true;   // 選んだ行の背景をスクロールバーと重ねない
        return l;
    }

    // 英字だけ小文字に(UTF-8 の多バイトの字はそのまま。検索の比べ方)
    inline std::string ascii_lower( std::string_view text )
    {
        std::string out( text );
        for( char& c : out )
        {
            if( c >= 'A' && c <= 'Z' )
            {
                c = static_cast<char>( c - 'A' + 'a' );
            }
        }
        return out;
    }

    // parent の子をすべて消す(parent は残す)
    inline void destroy_children( ui::document& doc, ui::node parent )
    {
        ui::node child = doc.first_child( parent );
        while( child.valid() )
        {
            const ui::node next = doc.next_sibling( child );
            doc.destroy( child );
            child = next;
        }
    }
}
