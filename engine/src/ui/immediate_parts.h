#pragma once

// ui::immediate の中身(src/ui だけが読む)。
// 作成・フレーム・ID・並べ方・ウィンドウは immediate.cpp、ウィジェットは immediate_widgets.cpp、グラフと進み具合は immediate_plots.cpp、
// 右クリックのメニューは immediate_menus.cpp。

#include "ne/ui/immediate.h"

#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace ne::ui::detail
{
    const style_sheet& immediate_style();   // 組み込みのスタイルシート(デバッグ用の見た目。immediate.cpp)

    // ID は FNV-1a で混ぜる(コンテナの ID → ラベル・番号)
    inline constexpr widget_id id_seed = 0xcbf29ce484222325ull;
    inline constexpr widget_id id_prime = 0x100000001b3ull;

    inline widget_id mix_id( widget_id seed, std::string_view s ) noexcept
    {
        widget_id h = seed;
        for( const char c : s )
        {
            h = ( h ^ static_cast<u8>( c ) ) * id_prime;
        }
        return h;
    }

    inline widget_id mix_id( widget_id seed, u64 v ) noexcept
    {
        widget_id h = seed;
        for( int i = 0; i < 8; ++i )
        {
            h = ( h ^ ( ( v >> ( i * 8 ) ) & 0xFF ) ) * id_prime;
        }
        return h;
    }

    inline layout_style row_layout( float gap = 6.0f )
    {
        layout_style l;
        l.direction = flex_direction::row;
        l.align_items = align::center;
        l.gap = glm::vec2( gap );
        return l;
    }

    inline layout_style fixed_size( float w, float h )
    {
        layout_style l;
        l.width = length::px( w );
        l.height = length::px( h );
        l.flex_shrink = 0.0f;
        return l;
    }
}

namespace ne::ui
{
    // 選択肢の一覧(ui_root のポップアップのレイヤーに出す。開いている間のポインタ・キーはポップアップのレイヤーだけ、外を押したら ui_root が閉じる)
    class immediate::combo_popup final : public ui_popup
    {
    public:
        explicit combo_popup( ui_root& root ) : m_root( root ), m_doc( root.popup_document() )
        {
            m_root.add_popup( *this );
            m_doc.add_style_sheet( detail::immediate_style(), style_layer::component );
        }
        ~combo_popup()
        {
            close();
            m_root.remove_popup( *this );
        }
        combo_popup( const combo_popup& ) = delete;
        combo_popup& operator=( const combo_popup& ) = delete;

        void open( widget_id owner_id )
        {
            close();
            layout_style l;
            l.position = position::absolute;
            l.direction = flex_direction::column;
            l.align_items = align::stretch;
            l.overflow = overflow::scroll;
            l.max_height = length::px( 240.0f );
            m_box = m_doc.create( m_doc.root(), "popup", l );
            m_owner = owner_id;
        }
        void close()
        {
            m_doc.destroy( m_box );
            m_box = {};
            m_rows.clear();
            m_owner = 0;
        }
        widget_id owner() const noexcept { return m_box.valid() ? m_owner : 0; }
        bool open_for( widget_id owner_id ) const noexcept { return m_box.valid() && m_owner == owner_id; }
        // このフレームに外を押して閉じた(同じ箱を押して閉じたなら開き直さない)。end_frame() で消す
        bool dismissed() const noexcept { return m_dismissed; }
        void clear_dismissed() noexcept { m_dismissed = false; }

        // 行を合わせ(数と文字、選んでいる行)、箱(物理ピクセル)の下に置く
        void update( std::span<const std::string_view> items, int index, const rect& below, float scale )
        {
            while( m_rows.size() > items.size() )
            {
                m_doc.destroy( m_rows.back() );
                m_rows.pop_back();
            }
            while( m_rows.size() < items.size() )
            {
                const node row_node = m_doc.create( m_box, "popup-item", detail::row_layout() );
                m_doc.set_classes( m_doc.create_text( row_node, "" ), "t" );
                m_rows.push_back( row_node );
            }
            for( std::size_t k = 0; k < items.size(); ++k )
            {
                m_doc.set_text( m_doc.first_child( m_rows[ k ] ), items[ k ] );
                m_doc.set_state( m_rows[ k ], state_bit::selected, static_cast<int>( k ) == index );
            }
            const glm::vec2 position = glm::vec2( below.min.x, below.max.y ) / scale + glm::vec2( 0.0f, 2.0f );
            const float width = std::max( below.width() / scale, 80.0f );
            const layout_style& now = m_doc.layout( m_box );
            if( now.inset.left != position.x || now.inset.top != position.y || now.width != length::px( width ) )
            {
                layout_style& l = m_doc.edit_layout( m_box );
                l.inset = { position.x, position.y, 0.0f, 0.0f };
                l.width = length::px( width );
            }
        }

        // このフレームに押した行(ポップアップのレイヤーの interaction)
        std::optional<std::size_t> clicked() const noexcept
        {
            for( std::size_t k = 0; k < m_rows.size(); ++k )
            {
                if( m_root.popup_interaction().clicked( m_rows[ k ] ) )
                {
                    return k;
                }
            }
            return std::nullopt;
        }
        bool escape() const noexcept
        {
            for( const platform::text_event& e : m_root.input( m_root.popup_layer() ).text_events )
            {
                if( e.type == platform::text_event::kind::key && e.pressed_key == platform::key::escape )
                {
                    return true;
                }
            }
            return false;
        }

        node box() const noexcept { return m_box; }
        node row( std::size_t index ) const noexcept { return index < m_rows.size() ? m_rows[ index ] : node{}; }

        // ui_popup
        bool popup_open() const noexcept override { return m_box.valid(); }
        void popup_dismiss() override
        {
            close();
            m_dismissed = true;
        }

    private:
        ui_root& m_root;
        document& m_doc;
        node m_box;
        std::vector<node> m_rows;
        widget_id m_owner = 0;
        bool m_dismissed = false;
    };

    // ウィジェットを探し(無ければ make で作り)、今のコンテナに置く。置けなければ nullptr
    template <class Make>
    immediate::widget* immediate::use( widget_id id, kind type, Make&& make )
    {
        bool created = false;
        widget* w = find_or_create( id, type, created );
        if( !w )
        {
            return nullptr;
        }
        if( created )
        {
            make( *w, m_containers.back().parent );
            ++m_created;
        }
        put( w->root );
        apply_font_family( *w );
        return w;
    }
}
