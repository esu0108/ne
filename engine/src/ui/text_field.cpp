#include "ne/ui/text_field.h"

#include "ne/ui/style_sheet.h"
#include "ne/ui/widgets.h"

#include <cmath>

namespace ne::ui
{
    using platform::key;
    using platform::text_event;

    namespace
    {
        constexpr std::size_t max_undo = 100;
        constexpr color default_selection = color::rgba( 0x7F5AF080 );
        constexpr float composition_alpha = 0.8f;   // 変換中の下線の、文字の色に掛ける不透明度

        corner_radii scaled_radii( const corner_radii& r, float s ) noexcept
        {
            return { r.top_left * s, r.top_right * s, r.bottom_right * s, r.bottom_left * s };
        }

        bool continuation( char c ) noexcept
        {
            return ( static_cast<unsigned char>( c ) & 0xC0 ) == 0x80;
        }

        // 1 つ前・後の文字の境目
        u32 previous_boundary( std::string_view text, u32 position ) noexcept
        {
            if( position == 0 )
            {
                return 0;
            }
            --position;
            while( position > 0 && continuation( text[ position ] ) )
            {
                --position;
            }
            return position;
        }

        u32 next_boundary( std::string_view text, u32 position ) noexcept
        {
            const u32 size = static_cast<u32>( text.size() );
            if( position >= size )
            {
                return size;
            }
            ++position;
            while( position < size && continuation( text[ position ] ) )
            {
                ++position;
            }
            return position;
        }

        char32_t decode_at( std::string_view text, u32 position ) noexcept
        {
            const auto* s = reinterpret_cast<const unsigned char*>( text.data() );
            const std::size_t n = text.size();
            if( position >= n )
            {
                return 0;
            }
            const unsigned char c = s[ position ];
            const auto tail = [ & ]( std::size_t i ) { return position + i < n ? static_cast<char32_t>( s[ position + i ] & 0x3F ) : 0u; };
            if( c < 0x80 )
            {
                return c;
            }
            if( ( c & 0xE0 ) == 0xC0 )
            {
                return ( static_cast<char32_t>( c & 0x1F ) << 6 ) | tail( 1 );
            }
            if( ( c & 0xF0 ) == 0xE0 )
            {
                return ( static_cast<char32_t>( c & 0x0F ) << 12 ) | ( tail( 1 ) << 6 ) | tail( 2 );
            }
            return ( static_cast<char32_t>( c & 0x07 ) << 18 ) | ( tail( 1 ) << 12 ) | ( tail( 2 ) << 6 ) | tail( 3 );
        }

        // 単語の区切りに使う文字の種類
        enum class char_class : u8
        {
            space,
            punctuation,
            word,
        };

        char_class classify( char32_t c ) noexcept
        {
            if( c == U' ' || c == U'\t' || c == U'\n' || c == U'　' )
            {
                return char_class::space;
            }
            if( ( c < 0x80 && !( ( c >= U'0' && c <= U'9' ) || ( c >= U'a' && c <= U'z' ) || ( c >= U'A' && c <= U'Z' ) || c == U'_' ) ) ||
                ( c >= 0x3000 && c <= 0x303F ) || ( c >= 0xFF01 && c <= 0xFF0F ) || ( c >= 0xFF1A && c <= 0xFF20 ) )
            {
                return char_class::punctuation;   // ASCII の記号、全角の句読点・括弧
            }
            return char_class::word;
        }

        // Ctrl + ← : 空白を飛ばし、同じ種類の文字の続きの初めへ
        u32 previous_word( std::string_view text, u32 position ) noexcept
        {
            while( position > 0 && classify( decode_at( text, previous_boundary( text, position ) ) ) == char_class::space )
            {
                position = previous_boundary( text, position );
            }
            if( position == 0 )
            {
                return 0;
            }
            const char_class kind = classify( decode_at( text, previous_boundary( text, position ) ) );
            while( position > 0 && classify( decode_at( text, previous_boundary( text, position ) ) ) == kind )
            {
                position = previous_boundary( text, position );
            }
            return position;
        }

        // Ctrl + → : 同じ種類の文字の続きを越え、その後の空白も越える
        u32 next_word( std::string_view text, u32 position ) noexcept
        {
            const u32 size = static_cast<u32>( text.size() );
            if( position >= size )
            {
                return size;
            }
            const char_class kind = classify( decode_at( text, position ) );
            if( kind != char_class::space )
            {
                while( position < size && classify( decode_at( text, position ) ) == kind )
                {
                    position = next_boundary( text, position );
                }
            }
            while( position < size && classify( decode_at( text, position ) ) == char_class::space )
            {
                position = next_boundary( text, position );
            }
            return position;
        }

        u32 count_codepoints( std::string_view text ) noexcept
        {
            u32 count = 0;
            for( const char c : text )
            {
                count += continuation( c ) ? 0 : 1;
            }
            return count;
        }

        // 文字の境目に合わせる(途中なら前の境目へ)
        u32 snap( std::string_view text, u32 position ) noexcept
        {
            position = std::min( position, static_cast<u32>( text.size() ) );
            while( position > 0 && position < text.size() && continuation( text[ position ] ) )
            {
                --position;
            }
            return position;
        }
    }

    text_field::text_field( document& doc, interaction& input, node parent, const text_field_options& options, const layout_style& box_style,
                            const visual_style& look )
        : m_doc( doc ), m_input( input ), m_options( options )
    {
        layout_style box_layout = box_style;
        box_layout.overflow = overflow::scroll;
        box_layout.direction = options.multiline ? flex_direction::column : flex_direction::row;
        if( !options.multiline )
        {
            box_layout.align_items = align::center;
        }
        visual_style box_look = look;
        box_look.focusable = true;
        box_look.text_input = true;
        box_look.cursor = platform::cursor_shape::text;
        box_look.scrollbar.visible = options.multiline && look.scrollbar.visible;
        m_doc.add_style_sheet( widgets_style(), style_layer::component );
        m_box = doc.create( parent, "ne-text-field", box_layout, box_look );

        text_content content = options.text;
        content.wrap = options.multiline;
        // 文字とプレースホルダーを、グリッドの同じセルに重ねて置く要素
        layout_style stack_style;
        stack_style.display = display::grid;
        stack_style.flex_shrink = 0.0f;   // 1 行なら枠より長くなってよい(枠の中をスクロールする)
        const node stack = doc.create( m_box, stack_style );
        const auto create_part = [ & ]( std::string_view class_names, const std::optional<color>& fill ) {
            layout_style part_style;
            part_style.grid_column = grid_placement::at( 1 );
            part_style.grid_row = grid_placement::at( 1 );
            const node part = doc.create_text( stack, "", content, part_style );
            doc.set_classes( part, class_names );
            if( fill )
            {
                style_patch written;   // スタイルシートの規則より強いインラインの宣言
                written.text_color( *fill );
                doc.set_inline_style( part, written );
            }
            return part;
        };
        m_text_node = create_part( "ne-text-field-text", options.text_color );
        m_placeholder = create_part( "ne-text-field-placeholder", options.placeholder_color );
        set_placeholder( options.placeholder );
        refresh_display();
        m_doc.add_component( *this );
    }

    text_field::~text_field()
    {
        m_doc.remove_component( *this );
        m_doc.destroy( m_box );
    }

    // --- 状態 ---

    bool text_field::enabled() const noexcept
    {
        return m_doc.enabled( m_box );
    }

    void text_field::set_enabled( bool on )
    {
        if( on == enabled() )
        {
            return;
        }
        m_doc.set_enabled( m_box, on );
        visual_style& look = m_doc.edit_visual( m_box );
        look.text_input = on;   // 止めている間は、キーを受け取るフィールドとして扱わない
        look.cursor = on ? platform::cursor_shape::text : platform::cursor_shape::arrow;
    }

    std::string_view text_field::selected_text() const noexcept
    {
        return std::string_view( m_text ).substr( selection_begin(), selection_end() - selection_begin() );
    }

    void text_field::set_text( std::string_view content )
    {
        m_text.assign( content );
        m_caret = m_anchor = static_cast<u32>( m_text.size() );
        m_undo.clear();
        m_redo.clear();
        m_last_edit = edit_kind::none;
        m_reveal = true;
        refresh_display();
    }

    void text_field::select( u32 anchor_index, u32 caret_index )
    {
        m_anchor = snap( m_text, anchor_index );
        m_caret = snap( m_text, caret_index );
        m_last_edit = edit_kind::none;
        m_reveal = true;
        restart_blink();
    }

    void text_field::select_all()
    {
        select( 0, static_cast<u32>( m_text.size() ) );
    }

    u32 text_field::to_display( u32 position ) const noexcept
    {
        return m_composition.active() && position > m_caret ? position + static_cast<u32>( m_composition.text.size() ) : position;
    }

    void text_field::set_placeholder( std::string_view placeholder )
    {
        m_doc.set_text( m_placeholder, placeholder );
    }

    // 表示する文字列(変換中ならキャレットの位置に差し込む)。空の間は枠に .empty を付ける(プレースホルダーが出る)
    void text_field::refresh_display()
    {
        m_doc.toggle_class( m_box, "empty", m_text.empty() && !m_composition.active() );
        if( m_composition.active() )
        {
            std::string display = m_text.substr( 0, m_caret );
            display += m_composition.text;
            display += std::string_view( m_text ).substr( m_caret );
            m_doc.set_text( m_text_node, display );
        }
        else
        {
            m_doc.set_text( m_text_node, m_text );
        }
    }

    // --- 編集 ---

    void text_field::remember( edit_kind kind )
    {
        // 続けて入力・削除したものは1回で元に戻す
        if( kind == edit_kind::none || kind != m_last_edit || m_undo.empty() )
        {
            m_undo.push_back( { m_text, m_caret, m_anchor } );
            if( m_undo.size() > max_undo )
            {
                m_undo.erase( m_undo.begin() );
            }
        }
        m_redo.clear();
        m_last_edit = kind;
    }

    void text_field::restore( std::vector<snapshot>& from, std::vector<snapshot>& to )
    {
        if( from.empty() )
        {
            return;
        }
        to.push_back( { m_text, m_caret, m_anchor } );
        snapshot s = std::move( from.back() );
        from.pop_back();
        m_text = std::move( s.text );
        m_caret = s.caret;
        m_anchor = s.anchor;
        m_last_edit = edit_kind::none;
        m_changed = true;
        m_reveal = true;
    }

    void text_field::insert( std::string_view content, edit_kind kind )
    {
        // 改行は複数行のときだけ(1 行なら空白にする)。ほかの制御文字は除く
        std::string clean;
        clean.reserve( content.size() );
        for( std::size_t i = 0; i < content.size(); ++i )
        {
            const char c = content[ i ];
            if( c == '\r' )
            {
                if( i + 1 < content.size() && content[ i + 1 ] == '\n' )
                {
                    continue;
                }
                clean += m_options.multiline ? '\n' : ' ';
            }
            else if( c == '\n' )
            {
                clean += m_options.multiline ? '\n' : ' ';
            }
            else if( c == '\t' )
            {
                clean += ' ';
            }
            else if( static_cast<unsigned char>( c ) >= 0x20 && c != 0x7F )
            {
                clean += c;
            }
        }
        const u32 begin = selection_begin();
        const u32 end = selection_end();
        if( m_options.max_length > 0 )
        {
            const u32 kept = count_codepoints( m_text ) - count_codepoints( std::string_view( m_text ).substr( begin, end - begin ) );
            const u32 room = m_options.max_length > kept ? m_options.max_length - kept : 0;
            u32 cut = 0;
            u32 count = 0;
            while( cut < clean.size() && count < room )
            {
                cut = next_boundary( clean, cut );
                ++count;
            }
            clean.resize( cut );
        }
        if( clean.empty() && begin == end )
        {
            return;
        }
        remember( kind );
        m_text.replace( begin, end - begin, clean );
        m_caret = m_anchor = begin + static_cast<u32>( clean.size() );
        m_changed = true;
        m_reveal = true;
        m_preferred_x = -1.0f;
        restart_blink();
    }

    void text_field::erase( u32 begin, u32 end, edit_kind kind )
    {
        if( begin >= end )
        {
            return;
        }
        remember( kind );
        m_text.erase( begin, end - begin );
        m_caret = m_anchor = begin;
        m_changed = true;
        m_reveal = true;
        m_preferred_x = -1.0f;
        restart_blink();
    }

    void text_field::move_to( u32 position, bool extend )
    {
        m_caret = position;
        if( !extend )
        {
            m_anchor = position;
        }
        m_last_edit = edit_kind::none;
        m_reveal = true;
        restart_blink();
    }

    void text_field::handle_key( const text_event& e )
    {
        const bool vertical = e.pressed_key == key::up || e.pressed_key == key::down;
        if( !vertical )
        {
            m_preferred_x = -1.0f;
        }
        const text_layout* layout = m_doc.text_layout_of( m_text_node );

        switch( e.pressed_key )
        {
        case key::left:
        case key::right:
            move_horizontally( e );
            break;
        case key::home:
        case key::end:
            move_to_line_edge( e, layout );
            break;
        case key::up:
        case key::down:
            move_vertically( e, layout );
            break;
        case key::backspace:
        case key::delete_key:
            erase_at_caret( e );
            break;
        case key::enter:
            if( m_options.multiline )
            {
                insert( "\n", edit_kind::none );
            }
            else
            {
                m_submitted = true;
            }
            break;
        default:
            if( e.control )
            {
                handle_shortcut( e );
            }
            break;
        }
    }

    // ← →: 選んでいれば選んだ範囲の端へ。Ctrl で単語ごと、Shift で選ぶ
    void text_field::move_horizontally( const text_event& e )
    {
        const std::string_view content = m_text;
        const bool right = e.pressed_key == key::right;
        if( has_selection() && !e.shift )
        {
            move_to( right ? selection_end() : selection_begin(), false );
            return;
        }
        if( right )
        {
            move_to( e.control ? next_word( content, m_caret ) : next_boundary( content, m_caret ), e.shift );
        }
        else
        {
            move_to( e.control ? previous_word( content, m_caret ) : previous_boundary( content, m_caret ), e.shift );
        }
    }

    // Home / End: 複数行なら行の初め・終わり(Ctrl で全体の初め・終わり)
    void text_field::move_to_line_edge( const text_event& e, const text_layout* layout )
    {
        const u32 size = static_cast<u32>( m_text.size() );
        const bool to_end = e.pressed_key == key::end;
        u32 position = to_end ? size : 0;
        if( !e.control && m_options.multiline && layout && !layout->lines().empty() )
        {
            const text_line& line = layout->lines()[ layout->line_of( m_caret ) ];
            position = std::min( to_end ? line.end_byte : line.first_byte, size );
            // 折り返した行の終わりは次の行の初めと同じ位置なので、行末の空白の前に置く
            if( to_end && position < size && m_text[ position ] != '\n' && position > line.first_byte )
            {
                position = previous_boundary( m_text, position );
            }
        }
        move_to( position, e.shift );
    }

    // ↑ ↓: 複数行なら上下の行の、最初に押したときの横の位置へ(1 行なら全体の初め・終わり)
    void text_field::move_vertically( const text_event& e, const text_layout* layout )
    {
        const u32 size = static_cast<u32>( m_text.size() );
        const bool up = e.pressed_key == key::up;
        if( !m_options.multiline || !layout || layout->lines().empty() )
        {
            move_to( up ? 0 : size, e.shift );
            return;
        }
        const u32 line = layout->line_of( m_caret );
        if( m_preferred_x < 0.0f )
        {
            m_preferred_x = layout->caret_x( m_caret, line );
        }
        const float keep = m_preferred_x;
        if( ( up && line == 0 ) || ( !up && line + 1 >= layout->lines().size() ) )
        {
            move_to( up ? 0 : size, e.shift );
        }
        else
        {
            move_to( std::min( layout->position_in_line( up ? line - 1 : line + 1, m_preferred_x ), size ), e.shift );
        }
        m_preferred_x = keep;
    }

    // Backspace / Delete: 選んだ範囲か、前・後ろの1文字(Ctrl で単語)を消す
    void text_field::erase_at_caret( const text_event& e )
    {
        const std::string_view content = m_text;
        if( has_selection() )
        {
            erase( selection_begin(), selection_end(), edit_kind::deleting );
        }
        else if( e.pressed_key == key::backspace )
        {
            erase( e.control ? previous_word( content, m_caret ) : previous_boundary( content, m_caret ), m_caret, edit_kind::deleting );
        }
        else
        {
            erase( m_caret, e.control ? next_word( content, m_caret ) : next_boundary( content, m_caret ), edit_kind::deleting );
        }
    }

    // Ctrl + A(全部選ぶ)/ C・X(コピーする・切り取る)/ V(貼る)/ Z・Shift+Z・Y(元に戻す・やり直す)
    void text_field::handle_shortcut( const text_event& e )
    {
        switch( e.pressed_key )
        {
        case key::a:
            select_all();
            break;
        case key::c:
        case key::x:
            if( has_selection() )
            {
                if( m_options.board )
                {
                    m_options.board->set_text( selected_text() );
                }
                if( e.pressed_key == key::x )
                {
                    erase( selection_begin(), selection_end(), edit_kind::none );
                }
            }
            break;
        case key::v:
            if( m_options.board )
            {
                insert( m_options.board->text(), edit_kind::none );
            }
            break;
        case key::z:
            e.shift ? restore( m_redo, m_undo ) : restore( m_undo, m_redo );
            break;
        case key::y:
            restore( m_redo, m_undo );
            break;
        default:
            break;
        }
    }

    // --- 1 フレーム ---

    u32 text_field::position_at( glm::vec2 point ) const noexcept
    {
        const text_layout* layout = m_doc.text_layout_of( m_text_node );
        if( !layout )
        {
            return 0;
        }
        const glm::vec2 origin = m_doc.content_bounds( m_text_node ).min;
        return snap( m_text, layout->position_at( point - origin ) );
    }

    void text_field::process()
    {
        const platform::input_state& input = m_input.frame_input();
        m_changed = false;
        m_submitted = false;
        m_committed_composition = false;
        m_time += std::max( m_input.frame_delta(), 0.0f );
        follow_focus();

        if( m_focused )
        {
            // ほかのフィールドから残った変換は、このフィールドの変換として扱わない
            static const platform::ime_composition none;
            const platform::ime_composition& composition = m_ignore_composition ? none : input.composition;
            // 変換を始めたら、選んでいた範囲を消す(確定した文字列で置き換わる)
            if( composition.active() && !m_composition.active() && has_selection() )
            {
                erase( selection_begin(), selection_end(), edit_kind::none );
            }
            if( !composition.active() )
            {
                handle_pointer();   // 変換中は使わない
            }

            // キーと文字(起きた順)
            for( const text_event& e : input.text_events )
            {
                if( e.type == text_event::kind::text )
                {
                    insert( e.text );
                }
                else
                {
                    handle_key( e );
                }
            }

            if( composition != m_composition )
            {
                m_composition = composition;
                m_reveal = true;
                restart_blink();
            }
        }
        refresh_display();
    }

    // フォーカスを得た・失った(失ったときは変換中の文字列を確定する)
    void text_field::follow_focus()
    {
        const platform::input_state& input = m_input.frame_input();
        const bool was_focused = m_focused;
        m_focused = enabled() && m_input.focused( m_box );
        if( m_focused != was_focused )
        {
            restart_blink();
            m_selecting = false;
            m_last_edit = edit_kind::none;
            if( !m_focused && m_composition.active() )
            {
                // 変換中のままフォーカスが外れた: 見えていた変換中の文字列をこのフィールドに確定する(ブラウザと同じ)。
                // IME に残った変換は呼ぶ側が消す(committed_composition())
                const std::string content = m_composition.text;
                m_composition = {};
                insert( content, edit_kind::none );
                m_committed_composition = true;
            }
            // フォーカスを得たときにほかのフィールドの変換が残っていたら、それが消えるまで使わない
            m_ignore_composition = m_focused && input.composition.active();
        }
        if( m_ignore_composition && !input.composition.active() )
        {
            m_ignore_composition = false;
        }
    }

    // ポインタ: 押して置く(Shift で選ぶ)、引いて選ぶ、ダブルクリックで単語を選ぶ
    void text_field::handle_pointer()
    {
        const platform::input_state& input = m_input.frame_input();
        for( const event& e : m_input.events() )
        {
            const bool press = e.type == event_type::press && e.button == platform::mouse_button::left;
            if( ( !press && e.type != event_type::double_click ) || !m_doc.within( e.target, m_box ) )
            {
                continue;
            }
            const u32 position = position_at( e.position );
            if( !press )
            {
                select_word_at( position );   // ダブルクリック(press の後に届く)
                m_selecting = false;
            }
            else
            {
                move_to( position, input.down( key::shift ) );
                m_selecting = true;
            }
            m_preferred_x = -1.0f;
        }
        if( m_selecting )
        {
            if( input.down( platform::mouse_button::left ) && m_doc.within( m_input.press_target(), m_box ) )
            {
                const u32 position = position_at( input.cursor );
                if( position != m_caret )
                {
                    move_to( position, true );
                }
            }
            else
            {
                m_selecting = false;
            }
        }
    }

    // 単語(同じ種類の文字の続き)を選ぶ
    void text_field::select_word_at( u32 position )
    {
        const char_class kind = classify( decode_at( m_text, position ) );
        u32 begin = position;
        u32 end = position;
        while( begin > 0 && classify( decode_at( m_text, previous_boundary( m_text, begin ) ) ) == kind )
        {
            begin = previous_boundary( m_text, begin );
        }
        while( end < m_text.size() && classify( decode_at( m_text, end ) ) == kind )
        {
            end = next_boundary( m_text, end );
        }
        select( begin, end );
    }

    bool text_field::after_layout()
    {
        if( !m_doc.alive( m_box ) )
        {
            return false;
        }
        const float scale = std::max( m_doc.scale(), 1e-6f );
        const text_layout* layout = m_doc.text_layout_of( m_text_node );
        const rect origin_box = m_doc.content_bounds( m_text_node );
        const u32 caret_index = m_composition.active() ? m_caret + m_composition.caret : to_display( m_caret );

        // キャレットの位置
        float x = 0.0f;
        float top = 0.0f;
        const text_content* settings = m_doc.text_settings( m_text_node );
        float height = settings ? settings->size * settings->line_height * scale : 0.0f;
        if( layout && !layout->lines().empty() )
        {
            const u32 line = layout->line_of( caret_index );
            x = layout->caret_x( caret_index, line );
            top = layout->lines()[ line ].top;
            height = layout->lines()[ line ].height;
        }
        const float width = std::max( m_options.caret_width * scale, 1.0f );
        m_caret_rect = rect::from_size( origin_box.min + glm::vec2( x - width * 0.5f, top ), glm::vec2( width, height ) );

        // キャレットが枠の内側に見えるようにずらす
        if( m_reveal && m_focused )
        {
            m_reveal = false;
            const rect view = m_doc.content_bounds( m_box );
            glm::vec2 offset = m_doc.scroll( m_box );
            const glm::vec2 before = offset;
            for( int axis = 0; axis < 2; ++axis )
            {
                if( m_caret_rect.min[ axis ] < view.min[ axis ] )
                {
                    offset[ axis ] -= ( view.min[ axis ] - m_caret_rect.min[ axis ] ) / scale;
                }
                else if( m_caret_rect.max[ axis ] > view.max[ axis ] )
                {
                    offset[ axis ] += ( m_caret_rect.max[ axis ] - view.max[ axis ] ) / scale;
                }
            }
            m_doc.set_scroll( m_box, offset );
            const glm::vec2 moved = ( m_doc.scroll( m_box ) - before ) * scale;
            m_caret_rect = rect::from_size( m_caret_rect.min - moved, m_caret_rect.size() );
        }
        else
        {
            m_doc.set_scroll( m_box, m_doc.scroll( m_box ) );   // 文字が減ったときに範囲へ収める
        }
        return false;   // スクロールは描くときにずらすだけなので並べ直さない
    }

    void text_field::paint_overlay( draw_list& list ) const
    {
        if( !m_focused || !m_doc.displayed( m_box ) )
        {
            return;
        }
        const float scale = std::max( m_doc.scale(), 1e-6f );
        const text_layout* layout = m_doc.text_layout_of( m_text_node );
        const rect origin_box = m_doc.content_bounds( m_text_node );
        const border_style& border = m_doc.visual( m_box ).background.border;
        const rect outer = m_doc.bounds( m_box );
        const rect inner{ outer.min + glm::vec2( std::max( border.left.width, 0.0f ), std::max( border.top.width, 0.0f ) ) * scale,
                          outer.max - glm::vec2( std::max( border.right.width, 0.0f ), std::max( border.bottom.width, 0.0f ) ) * scale };
        list.push_transform( m_doc.screen_transform( m_box ) );   // コンテナが変形していれば合わせる
        list.push_clip( inner, scaled_radii( m_doc.visual( m_box ).background.radius, scale ) );

        // [begin, end)(表示している文字列の位置)の範囲を行ごとの四角にして f を呼ぶ
        const auto for_each_span = [ & ]( u32 begin, u32 end, auto&& f ) {
            if( !layout )
            {
                return;
            }
            const auto lines = layout->lines();
            for( u32 i = 0; i < lines.size(); ++i )
            {
                const text_line& line = lines[ i ];
                const u32 b = std::max( begin, line.first_byte );
                const u32 e = std::min( end, line.end_byte );
                const bool crosses_end = end > line.end_byte && begin <= line.end_byte && i + 1 < lines.size();
                if( b >= e && !crosses_end )
                {
                    continue;
                }
                float x0 = layout->caret_x( b, i );
                float x1 = layout->caret_x( e, i );
                if( crosses_end && lines[ i + 1 ].first_byte != line.end_byte )
                {
                    x1 += line.height * 0.3f;   // 改行も選んでいる
                }
                f( rect{ origin_box.min + glm::vec2( x0, line.top ), origin_box.min + glm::vec2( x1, line.top + line.height ) } );
            }
        };

        if( has_selection() && !m_composition.active() )
        {
            const color selection = m_options.selection ? *m_options.selection : m_doc.shown_selection_color( m_text_node ).value_or( default_selection );
            for_each_span( to_display( selection_begin() ), to_display( selection_end() ),
                           [ & ]( const rect& r ) { list.add_box( r, { .fill = selection } ); } );
        }
        if( m_composition.active() )
        {
            const color underline = m_options.composition ? *m_options.composition : m_doc.shown_text_color( m_text_node ).with_alpha( composition_alpha );
            const u32 begin = m_caret;
            const u32 end = m_caret + static_cast<u32>( m_composition.text.size() );
            for_each_span( begin, end, [ & ]( const rect& r ) {
                const float thickness = std::max( 1.0f, scale );
                list.add_box( rect{ glm::vec2( r.min.x, r.max.y - thickness * 2.0f ), glm::vec2( r.max.x, r.max.y - thickness ) },
                              { .fill = underline } );
            } );
            if( m_composition.target_begin < m_composition.target_end )
            {
                for_each_span( begin + m_composition.target_begin, begin + m_composition.target_end, [ & ]( const rect& r ) {
                    const float thickness = std::max( 2.0f, 2.0f * scale );
                    list.add_box( rect{ glm::vec2( r.min.x, r.max.y - thickness * 1.5f ), glm::vec2( r.max.x, r.max.y - thickness * 0.5f ) },
                                  { .fill = underline } );
                } );
            }
        }

        const bool visible = m_options.blink_interval <= 0.0f ||
                             std::fmod( m_time - m_blink_start, m_options.blink_interval * 2.0f ) < m_options.blink_interval;
        if( visible )
        {
            const std::optional<color> written = m_options.caret ? m_options.caret : m_doc.shown_caret_color( m_text_node );
            list.add_box( m_caret_rect, { .fill = written ? *written : m_doc.shown_text_color( m_text_node ) } );
        }
        list.pop_clip();
        list.pop_transform();
    }
}
