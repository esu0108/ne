// 要素の木のファイル(.nui)を読み、document に要素を作る(書き方は ne/ui/markup.h)

#include "ne/ui/markup.h"

#include "ne/core/ascii.h"
#include "ne/core/log.h"
#include "ne/core/utf8.h"
#include "ne/ui/markup_widgets.h"
#include "ui/markup_text.h"

#include <algorithm>
#include <charconv>
#include <filesystem>
#include <format>
#include <optional>

namespace ne::ui
{
    namespace
    {
        bool is_name_char( char c ) noexcept
        {
            return ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) || ( c >= '0' && c <= '9' ) || c == '-' || c == '_';
        }

        std::optional<markup_kind> kind_of( std::string_view tag ) noexcept
        {
            if( tag == "box" )
            {
                return markup_kind::box;
            }
            if( tag == "text" )
            {
                return markup_kind::text;
            }
            if( tag == "rich" )
            {
                return markup_kind::rich;
            }
            if( tag == "image" )
            {
                return markup_kind::image;
            }
            if( tag == "slot" )
            {
                return markup_kind::slot;
            }
            if( tag == "icon" )
            {
                return markup_kind::icon;
            }
            return std::nullopt;
        }

        // value 属性の読み方
        enum class value_kind : u8
        {
            text,
            number,
            flag,
        };

        // ウィジェットのタグの決まり。属性を足すときは read_widget_attribute() にも読み方を、ウィジェットを足すときは
        // ui::markup_widgets にも作り方と値のつなぎ方を書く
        struct widget_rule
        {
            std::string_view tag;
            widget_type type;
            markup_content content;
            std::string_view child;        // content が parts のとき、中に書くタグ
            value_kind value;
            std::string_view attributes;   // どの要素にも書ける属性と value のほか(空白で区切る)
        };
        constexpr widget_rule widget_rules[] = {
            { "checkbox", widget_type::checkbox, markup_content::text, {}, value_kind::flag, {} },
            { "slider", widget_type::slider, markup_content::none, {}, value_kind::number, "min max step key-step" },
            { "number-field", widget_type::number_field, markup_content::none, {}, value_kind::number, "min max step key-step decimals integer label" },
            { "text-field", widget_type::text_field, markup_content::none, {}, value_kind::text, "placeholder multiline max-length" },
            { "progress-bar", widget_type::progress_bar, markup_content::none, {}, value_kind::number, {} },
            { "dropdown", widget_type::dropdown, markup_content::parts, "option", value_kind::text, {} },
            { "radio-group", widget_type::radio_group, markup_content::parts, "option", value_kind::text, {} },
            { "tabs", widget_type::tabs, markup_content::parts, "page", value_kind::text, {} },
        };

        // 決まったウィジェットの中でだけ意味のあるタグ
        struct part_rule
        {
            std::string_view tag;
            markup_kind kind;
            markup_content content;
            std::string_view attributes;
        };
        constexpr part_rule part_rules[] = {
            { "option", markup_kind::option, markup_content::text, {} },
            { "page", markup_kind::page, markup_content::elements, "label" },
        };

        const widget_rule* find_widget_rule( std::string_view tag ) noexcept
        {
            const auto it = std::ranges::find( widget_rules, tag, &widget_rule::tag );
            return it != std::end( widget_rules ) ? it : nullptr;
        }

        const part_rule* find_part_rule( std::string_view tag, std::string_view parent_tag ) noexcept
        {
            const widget_rule* parent = find_widget_rule( parent_tag );
            if( parent == nullptr || parent->content != markup_content::parts || parent->child != tag )
            {
                return nullptr;
            }
            return std::ranges::find( part_rules, tag, &part_rule::tag );
        }

        bool has_word( std::string_view words, std::string_view word ) noexcept
        {
            while( !words.empty() )
            {
                const std::size_t space = words.find( ' ' );
                if( words.substr( 0, space ) == word )
                {
                    return true;
                }
                words = space == std::string_view::npos ? std::string_view() : words.substr( space + 1 );
            }
            return false;
        }

        // 空白で区切ったクラスを足す
        void add_classes( document& doc, node n, std::string_view names )
        {
            while( !names.empty() )
            {
                const std::size_t space = names.find( ' ' );
                if( const std::string_view name = names.substr( 0, space ); !name.empty() )
                {
                    doc.add_class( n, name );
                }
                names = space == std::string_view::npos ? std::string_view() : names.substr( space + 1 );
            }
        }

        template <class T>
        std::optional<T> parse_number( std::string_view s ) noexcept
        {
            T out{};
            const auto [ end, error ] = std::from_chars( s.data(), s.data() + s.size(), out );
            return error == std::errc() && end == s.data() + s.size() ? std::optional( out ) : std::nullopt;
        }
    }

    markup_content markup_content_of( std::string_view tag, std::string_view parent_tag ) noexcept
    {
        if( tag == "text" || tag == "rich" )
        {
            return markup_content::text;
        }
        if( tag == "image" || tag == "icon" )
        {
            return markup_content::none;
        }
        if( const widget_rule* widget = find_widget_rule( tag ) )
        {
            return widget->content;
        }
        const part_rule* part = find_part_rule( tag, parent_tag );
        return part != nullptr ? part->content : markup_content::elements;
    }

    // --- 読む ---

    struct markup_parser
    {
        using attribute_list = std::vector<std::pair<std::string, std::string>>;
        using text_range = std::pair<std::size_t, std::size_t>;   // 文字の中の位置と長さ

        std::string_view text;
        std::string_view file_name;
        markup_parse_result& output;
        bool log_messages = true;
        std::size_t i = 0;
        u32 line = 1;

        // 開いている要素(番号。テンプレートの中なら template_index)
        std::vector<u32> open;
        std::optional<std::size_t> template_index;   // 開いているテンプレート(m_templates の番号)
        u32 template_line = 0;
        // id の重なりを調べる(作る単位ごと: 一番外の要素の全体、テンプレートごと)
        std::vector<std::pair<std::string, u32>> ids;   // id と単位(0 は一番外、1〜 はテンプレートの番号 + 1)
        std::vector<text_range> value_ranges;           // 最後に読んだタグの属性の値の書いてある所(attribute_list と同じ並び)

        markup& tree() { return output.markup; }

        void report( u32 at, const std::string& why )
        {
            output.messages.push_back( std::format( "{}:{}: {}", file_name, at, why ) );
            if( log_messages )
            {
                log_warning( "UI のファイル: {}", output.messages.back() );
            }
            ++output.errors;
        }

        void advance( std::size_t count = 1 )
        {
            for( std::size_t k = 0; k < count && i < text.size(); ++k )
            {
                if( text[ i ] == '\n' )
                {
                    ++line;
                }
                ++i;
            }
        }

        void skip_spaces()
        {
            while( i < text.size() && ascii::is_space( text[ i ] ) )
            {
                advance();
            }
        }

        // 子を足す先(開いている要素、テンプレート、一番外)
        void attach( u32 index )
        {
            if( !open.empty() )
            {
                tree().m_elements[ open.back() ].children.push_back( index );
            }
            else if( template_index )
            {
                tree().m_templates[ *template_index ].roots.push_back( index );
            }
            else
            {
                tree().m_roots.push_back( index );
            }
        }

        u32 add_element( markup_element e )
        {
            const u32 index = static_cast<u32>( tree().m_elements.size() );
            tree().m_elements.push_back( std::move( e ) );
            attach( index );
            ++output.elements;
            return index;
        }

        // 要素の外の文字: box の中なら text の要素にする
        void add_loose_text( std::string_view raw, u32 at )
        {
            const std::string content = markup_text( raw, white_space_collapse::collapse, false );
            if( content.empty() )
            {
                return;
            }
            if( open.empty() )
            {
                report( at, "文字は要素の中に書きます" );
                return;
            }
            if( const markup_element& parent = tree().m_elements[ open.back() ]; parent.kind == markup_kind::widget )
            {
                report( at, misplaced_in( parent ) );
            }
            markup_element e;
            e.kind = markup_kind::text;
            e.tag = "text";
            e.text = content;
            e.raw_text = raw;
            e.line = at;
            add_element( std::move( e ) );
        }

        // ウィジェットの中に、書けないものを書いたときの理由
        static std::string misplaced_in( const markup_element& parent )
        {
            const std::string_view child = find_widget_rule( parent.tag )->child;
            return child.empty() ? std::format( "<{}> は中身を持てません", parent.tag ) : std::format( "<{}> の中には <{}> だけを書きます", parent.tag, child );
        }

        // 属性 name="value" …(> か /> の前まで)。閉じなら self_closing
        bool read_attributes( attribute_list& out, bool& self_closing, u32 at )
        {
            self_closing = false;
            value_ranges.clear();
            while( true )
            {
                skip_spaces();
                if( i >= text.size() )
                {
                    report( at, "タグが > で閉じていません" );
                    return false;
                }
                if( text[ i ] == '>' )
                {
                    advance();
                    return true;
                }
                if( text.substr( i, 2 ) == "/>" )
                {
                    advance( 2 );
                    self_closing = true;
                    return true;
                }
                const std::size_t name_start = i;
                while( i < text.size() && is_name_char( text[ i ] ) )
                {
                    advance();
                }
                const std::string name( text.substr( name_start, i - name_start ) );
                if( name.empty() )
                {
                    report( line, std::format( "属性を読めません(\"{}\")", text[ i ] ) );
                    advance();
                    continue;
                }
                skip_spaces();
                std::string value;
                text_range range{ i, 0 };
                if( i < text.size() && text[ i ] == '=' )
                {
                    advance();
                    skip_spaces();
                    if( i < text.size() && ( text[ i ] == '"' || text[ i ] == '\'' ) )
                    {
                        const char quote = text[ i ];
                        advance();
                        const std::size_t start = i;
                        while( i < text.size() && text[ i ] != quote )
                        {
                            advance();
                        }
                        value = decode_markup_entities( text.substr( start, i - start ), false );
                        range = { start, i - start };
                        advance();
                    }
                    else
                    {
                        const std::size_t start = i;
                        while( i < text.size() && !ascii::is_space( text[ i ] ) && text[ i ] != '>' && text.substr( i, 2 ) != "/>" )
                        {
                            advance();
                        }
                        value = decode_markup_entities( text.substr( start, i - start ), false );
                        range = { start, i - start };
                    }
                }
                out.emplace_back( name, std::move( value ) );
                value_ranges.push_back( range );
            }
        }

        // 同じ作る単位で同じ id を書いたか
        void check_id( const std::string& id, u32 at )
        {
            const u32 unit = template_index ? static_cast<u32>( *template_index + 1 ) : 0;
            for( const auto& [ existing, u ] : ids )
            {
                if( u == unit && existing == id )
                {
                    report( at, std::format( "id \"{}\" を2回書いています(find は初めのものを返す)", id ) );
                    return;
                }
            }
            ids.emplace_back( id, unit );
        }

        // 開きタグ(< の次から)
        void read_open_tag( u32 at )
        {
            const std::size_t name_start = i;
            while( i < text.size() && is_name_char( text[ i ] ) )
            {
                advance();
            }
            const std::string tag( text.substr( name_start, i - name_start ) );
            attribute_list attributes;
            bool self_closing = false;
            if( !read_attributes( attributes, self_closing, at ) )
            {
                return;
            }
            if( tag.empty() )
            {
                report( at, "タグの名前がありません" );
                return;
            }
            if( tag == "template" )
            {
                read_template( attributes, self_closing, at );
                return;
            }
            if( tag == "stylesheet" )
            {
                read_stylesheet( attributes, self_closing, at );
                return;
            }

            const std::string parent_tag = open.empty() ? std::string() : tree().m_elements[ open.back() ].tag;
            if( !open.empty() && tree().m_elements[ open.back() ].kind == markup_kind::widget && find_part_rule( tag, parent_tag ) == nullptr )
            {
                report( at, misplaced_in( tree().m_elements[ open.back() ] ) );
            }
            markup_element e = make_element( tag, attributes, parent_tag, at );
            if( markup_content_of( tag, parent_tag ) == markup_content::text )
            {
                // 中身は閉じタグまでそのまま(rich の中のタグはリッチテキストのもの)
                if( !self_closing && !read_raw_content( e, tag, at ) )
                {
                    return;
                }
                add_element( std::move( e ) );
                return;
            }
            const u32 index = add_element( std::move( e ) );
            if( !self_closing )
            {
                open.push_back( index );
            }
        }

        // <stylesheet src="..."/>(一番外にだけ書ける。中身は持たない)
        void read_stylesheet( const attribute_list& attributes, bool self_closing, u32 at )
        {
            std::string src;
            text_range written{ 0, 0 };
            for( std::size_t k = 0; k < attributes.size(); ++k )
            {
                const auto& [ key, value ] = attributes[ k ];
                if( key == "src" )
                {
                    src = value;
                    written = value_ranges[ k ];
                }
                else
                {
                    report( at, std::format( "stylesheet には src だけを書きます({} は書けません)", key ) );
                }
            }
            if( !self_closing )
            {
                report( at, "stylesheet は <stylesheet src=\"…\"/> と書きます(中身は持てません)" );
                skip_to_close( "stylesheet", at );
            }
            if( !open.empty() || template_index )
            {
                report( at, "stylesheet は一番外にだけ書けます" );
                return;
            }
            if( src.empty() )
            {
                report( at, "stylesheet には src を書きます" );
                return;
            }
            output.stylesheet_links.push_back( { .src = src, .offset = written.first, .length = written.second } );
            tree().m_stylesheets.push_back( std::move( src ) );
        }

        // <template name="...">(一番外にだけ書ける)
        void read_template( const attribute_list& attributes, bool self_closing, u32 at )
        {
            std::string name;
            for( const auto& [ key, value ] : attributes )
            {
                if( key == "name" )
                {
                    name = value;
                }
                else
                {
                    report( at, std::format( "template には name だけを書きます({} は書けません)", key ) );
                }
            }
            if( !open.empty() || template_index )
            {
                report( at, "template は一番外にだけ書けます" );
                if( !self_closing )
                {
                    skip_to_close( "template", at );
                }
                return;
            }
            if( name.empty() )
            {
                report( at, "template には name を書きます" );
            }
            if( tree().has_template( name ) )
            {
                report( at, std::format( "template \"{}\" を2回書いています(後のものを使う)", name ) );
                std::erase_if( tree().m_templates, [ & ]( const markup::template_entry& t ) { return t.name == name; } );
            }
            tree().m_templates.push_back( { name, {} } );
            if( !self_closing )
            {
                template_index = tree().m_templates.size() - 1;
                template_line = at;
            }
        }

        // タグの名前と属性から要素を作る(知らない名前のタグは box。名前をクラスにする)
        markup_element make_element( const std::string& tag, const attribute_list& attributes, std::string_view parent_tag, u32 at )
        {
            markup_element e;
            e.tag = tag;
            e.line = at;
            if( const auto kind = kind_of( tag ) )
            {
                e.kind = *kind;
            }
            else if( const widget_rule* widget = find_widget_rule( tag ) )
            {
                e.kind = markup_kind::widget;
                e.widget.type = widget->type;
            }
            else if( const part_rule* part = find_part_rule( tag, parent_tag ) )
            {
                e.kind = part->kind;
            }
            else
            {
                e.classes = tag;
            }
            for( const auto& [ key, value ] : attributes )
            {
                if( key == "id" )
                {
                    e.id = value;
                    if( !value.empty() )
                    {
                        check_id( value, at );
                    }
                }
                else if( key == "class" )
                {
                    e.classes = e.classes.empty() ? value : e.classes + " " + value;
                }
                else if( key == "style" )
                {
                    for( const std::string& error : parse_style_declarations( value, e.style ) )
                    {
                        report( at, std::format( "style: {}", error ) );
                    }
                }
                else if( key == "lang" )
                {
                    e.language = value;
                }
                else if( key == "tooltip" )
                {
                    e.tooltip = value;
                }
                else if( key == "name" && e.kind == markup_kind::icon )
                {
                    e.icon = value;
                }
                else if( key == "image" && e.kind == markup_kind::image )
                {
                    e.image = value;
                }
                else if( key == "src" && e.kind == markup_kind::image )
                {
                    e.source = value;
                }
                else if( !read_widget_attribute( e, key, value, at ) )
                {
                    report( at, std::format( "<{}> に {} は書けません", tag, key ) );
                }
            }
            check_range( e, at );
            return e;
        }

        template <class T>
        void read_number( std::optional<T>& out, std::string_view tag, std::string_view key, std::string_view value, u32 at )
        {
            out = parse_number<T>( value );
            if( !out )
            {
                report( at, std::format( "<{}> の {} を数として読めません(\"{}\")", tag, key, value ) );
            }
        }

        // オン・オフの属性の値: 名前だけ(integer)か "true" なら true
        bool read_flag( std::string_view tag, std::string_view key, std::string_view value, u32 at )
        {
            if( !value.empty() && value != "true" && value != "false" )
            {
                report( at, std::format( "<{}> の {} は true か false です(\"{}\")", tag, key, value ) );
            }
            return value.empty() || value == "true";
        }

        // slider は範囲が空なら動かないので、min・max の片方だけを書いて既定の 0〜1 と合わないときも書き間違い
        void check_range( markup_element& e, u32 at )
        {
            const bool slides = e.kind == markup_kind::widget && e.widget.type == widget_type::slider;
            const slider_options defaults;
            const std::optional<double> min = slides ? e.widget.min.value_or( defaults.min ) : e.widget.min;
            const std::optional<double> max = slides ? e.widget.max.value_or( defaults.max ) : e.widget.max;
            if( min && max && ( *min > *max || ( slides && *min == *max ) ) )
            {
                report( at, std::format( "<{}> の max({})は min({})より大きくします", e.tag, *max, *min ) );
                e.widget.min.reset();
                e.widget.max.reset();
            }
        }

        // ウィジェット・option・page の属性。この要素に書けないものなら false
        bool read_widget_attribute( markup_element& e, std::string_view key, const std::string& value, u32 at )
        {
            const widget_rule* widget = e.kind == markup_kind::widget ? find_widget_rule( e.tag ) : nullptr;
            const auto part = std::ranges::find( part_rules, e.kind, &part_rule::kind );
            if( widget == nullptr && part == std::end( part_rules ) )
            {
                return false;
            }
            if( key == "value" )
            {
                read_value( e, widget != nullptr ? widget->value : value_kind::text, value, at );
                return true;
            }
            if( !has_word( widget != nullptr ? widget->attributes : part->attributes, key ) )
            {
                return false;
            }
            constexpr std::pair<std::string_view, std::optional<double> markup_widget::*> numbers[] = {
                { "min", &markup_widget::min }, { "max", &markup_widget::max }, { "step", &markup_widget::step }, { "key-step", &markup_widget::key_step } };
            constexpr std::pair<std::string_view, bool markup_widget::*> flags[] = { { "integer", &markup_widget::integer }, { "multiline", &markup_widget::multiline } };
            for( const auto& [ name, member ] : numbers )
            {
                if( key == name )
                {
                    read_number( e.widget.*member, e.tag, key, value, at );
                }
            }
            for( const auto& [ name, member ] : flags )
            {
                if( key == name )
                {
                    e.widget.*member = read_flag( e.tag, key, value, at );
                }
            }
            if( key == "decimals" )
            {
                read_number( e.widget.decimals, e.tag, key, value, at );
            }
            else if( key == "max-length" )
            {
                std::optional<u32> length;
                read_number( length, e.tag, key, value, at );
                e.widget.max_length = length.value_or( 0 );
            }
            else if( key == "label" )
            {
                e.label = value;
            }
            else if( key == "placeholder" )
            {
                e.widget.placeholder = value;
            }
            return true;
        }

        void read_value( markup_element& e, value_kind kind, const std::string& value, u32 at )
        {
            e.value = value;
            if( kind == value_kind::number )
            {
                std::optional<double> number;
                read_number( number, e.tag, "value", value, at );
            }
            else if( kind == value_kind::flag )
            {
                e.value = read_flag( e.tag, "value", value, at ) ? "true" : "false";
            }
        }

        // 選択肢・ページの値を省いた所に番号を入れ、重なりと、最初の値が選択肢にあるかを調べる
        void check_choices()
        {
            for( const markup_element& e : tree().m_elements )
            {
                const widget_rule* rule = e.kind == markup_kind::widget ? find_widget_rule( e.tag ) : nullptr;
                if( rule == nullptr || rule->content != markup_content::parts )
                {
                    continue;
                }
                std::vector<std::string_view> values;
                for( const u32 child : e.children )
                {
                    markup_element& choice = tree().m_elements[ child ];
                    if( choice.kind != markup_kind::option && choice.kind != markup_kind::page )
                    {
                        continue;
                    }
                    if( !choice.value )
                    {
                        choice.value = std::to_string( values.size() );
                    }
                    if( std::ranges::find( values, *choice.value ) != values.end() )
                    {
                        report( choice.line, std::format( "<{}> の value \"{}\" を2回書いています", e.tag, *choice.value ) );
                    }
                    values.push_back( *choice.value );
                }
                if( e.value && std::ranges::find( values, *e.value ) == values.end() )
                {
                    report( e.line, std::format( "<{}> の value \"{}\" が、中の {} にありません", e.tag, *e.value, rule->child ) );
                }
            }
        }

        // 閉じタグまでの中身を文字として読む。閉じていなければ false
        bool read_raw_content( markup_element& e, const std::string& tag, u32 at )
        {
            const std::string close = "</" + tag;
            const std::size_t end = text.find( close, i );
            if( end == std::string_view::npos )
            {
                report( at, std::format( "<{}> が閉じていません", tag ) );
                advance( text.size() - i );
                return false;
            }
            const std::string_view raw = text.substr( i, end - i );
            e.text = markup_text( raw, white_space_collapse::collapse, e.kind == markup_kind::rich );
            e.raw_text = raw;
            advance( end - i );
            const std::size_t gt = text.find( '>', i );
            advance( ( gt == std::string_view::npos ? text.size() : gt + 1 ) - i );
            return true;
        }

        // 閉じタグ(</ の次から)
        void read_close_tag( u32 at )
        {
            const std::size_t name_start = i;
            while( i < text.size() && is_name_char( text[ i ] ) )
            {
                advance();
            }
            const std::string tag( text.substr( name_start, i - name_start ) );
            skip_spaces();
            if( i < text.size() && text[ i ] == '>' )
            {
                advance();
            }
            else
            {
                report( at, std::format( "</{}> が > で閉じていません", tag ) );
            }
            if( tag == "template" && open.empty() && template_index )
            {
                template_index.reset();
                return;
            }
            // 一番近い同じ名前を閉じる(間の閉じていない要素も閉じる)
            for( std::size_t k = open.size(); k-- > 0; )
            {
                if( tree().m_elements[ open[ k ] ].tag == tag )
                {
                    if( k + 1 != open.size() )
                    {
                        report( at, std::format( "<{}>(行 {})が閉じていません", tree().m_elements[ open.back() ].tag, tree().m_elements[ open.back() ].line ) );
                    }
                    open.resize( k );
                    return;
                }
            }
            report( at, std::format( "開いていないタグ </{}>", tag ) );
        }

        // 中身を読まずに </name> まで飛ばす
        void skip_to_close( std::string_view name, u32 at )
        {
            const std::string close = "</" + std::string( name ) + ">";
            const std::size_t end = text.find( close, i );
            if( end == std::string_view::npos )
            {
                report( at, std::format( "<{}> が閉じていません", name ) );
                advance( text.size() - i );
                return;
            }
            advance( end + close.size() - i );
        }

        void run()
        {
            std::size_t text_start = 0;
            u32 text_line = 1;
            while( i < text.size() )
            {
                if( text[ i ] != '<' )
                {
                    advance();
                    continue;
                }
                add_loose_text( text.substr( text_start, i - text_start ), text_line );
                const u32 at = line;
                if( text.substr( i, 4 ) == "<!--" )
                {
                    const std::size_t end = text.find( "-->", i + 4 );
                    if( end == std::string_view::npos )
                    {
                        report( at, "コメントが閉じていません" );
                        advance( text.size() - i );
                    }
                    else
                    {
                        advance( end + 3 - i );
                    }
                }
                else if( text.substr( i, 2 ) == "</" )
                {
                    advance( 2 );
                    read_close_tag( at );
                }
                else
                {
                    advance();
                    read_open_tag( at );
                }
                text_start = i;
                text_line = line;
            }
            add_loose_text( text.substr( text_start ), text_line );
            for( const u32 index : open )
            {
                report( tree().m_elements[ index ].line, std::format( "<{}> が閉じていません", tree().m_elements[ index ].tag ) );
            }
            if( template_index )
            {
                report( template_line, "<template> が閉じていません" );
            }
            check_choices();
        }
    };

    markup_parse_result parse_markup( std::string_view text, std::string_view file_name, markup_log log )
    {
        markup_parse_result parsed;
        markup_parser{ .text = text, .file_name = file_name, .output = parsed, .log_messages = log == markup_log::warnings }.run();
        return parsed;
    }

    // --- 作る ---

    node markup_instance::find( std::string_view id ) const noexcept
    {
        for( const auto& [ name, n ] : m_ids )
        {
            if( name == id )
            {
                return n;
            }
        }
        return {};
    }

    void markup_instance::destroy( document& doc )
    {
        for( const node n : m_roots )
        {
            doc.destroy( n );
        }
        m_roots.clear();
        m_ids.clear();
        m_elements.clear();
    }

    bool markup::has_template( std::string_view name ) const noexcept
    {
        return std::any_of( m_templates.begin(), m_templates.end(), [ & ]( const template_entry& t ) { return t.name == name; } );
    }

    node markup::create_node( const markup_element& e, document& doc, node parent ) const
    {
        node n;
        switch( e.kind )
        {
        case markup_kind::text:
        case markup_kind::rich:
            n = doc.create_text( parent, {} );
            doc.set_markup_text( n, e.raw_text, e.kind == markup_kind::rich );
            break;
        case markup_kind::icon: n = doc.create_icon( parent, e.icon ); break;
        case markup_kind::image:
        {
            image_content picture;
            if( const document::inline_image* registered = doc.find_inline_image( e.image_name() ) )
            {
                picture.texture = registered->texture;
                picture.size = registered->size;
            }
            n = doc.create_image( parent, picture );
            break;
        }
        case markup_kind::box:
        case markup_kind::slot:
        case markup_kind::widget:   // ここに来るのは、ウィジェットを作る markup_widgets が無いとき
        case markup_kind::option:
        case markup_kind::page: return doc.create( parent, e.classes );
        }
        if( !e.classes.empty() )
        {
            doc.set_classes( n, e.classes );
        }
        return n;
    }

    node markup::create( u32 index, document& doc, node parent, markup_widgets* widgets, markup_instance& out, node made ) const
    {
        const markup_element& e = m_elements[ index ];
        const bool as_widget = e.kind == markup_kind::widget && widgets != nullptr;
        if( e.kind == markup_kind::widget && widgets == nullptr )
        {
            log_warning( "UI のファイル: 行 {} の <{}> は、ウィジェットを作る markup_widgets を渡していないので空の要素にします", e.line, e.tag );
        }
        std::vector<node> parts;   // ウィジェットが作った選択肢・ページ(e.children と同じ並び)
        const node n = made.valid() ? made : as_widget ? widgets->create( *this, e, parent, parts ) : create_node( e, doc, parent );
        if( made.valid() || as_widget )
        {
            add_classes( doc, n, e.classes );   // ウィジェットの付けたクラスは残す
        }
        if( !e.tooltip.empty() )
        {
            doc.set_tooltip( n, e.tooltip );
            doc.edit_visual( n ).hit_testable = true;   // 文字・アイコンにも乗れるように
        }
        if( !e.style.empty() )
        {
            doc.set_inline_style( n, e.style );   // 規則より強い(書いていない項目は作ったときのまま: 文字・アイコンは当たり判定なし)
        }
        if( !e.language.empty() )
        {
            doc.set_language( n, e.language );
        }
        out.m_elements.emplace_back( index, n );
        if( !e.id.empty() && !out.find( e.id ).valid() )
        {
            out.m_ids.emplace_back( e.id, n );
        }
        for( std::size_t i = 0; i < e.children.size(); ++i )
        {
            if( !as_widget )
            {
                create( e.children[ i ], doc, n, widgets, out );
            }
            else if( parts[ i ].valid() )
            {
                create( e.children[ i ], doc, n, widgets, out, parts[ i ] );
            }
            else
            {
                out.m_elements.emplace_back( e.children[ i ], n );   // dropdown の選択肢は開くまで要素が無いので、dropdown の要素にする
            }
        }
        return n;
    }

    markup_instance markup::create_all( std::span<const u32> root_list, document& doc, node parent, markup_widgets* widgets ) const
    {
        markup_instance out;
        for( const u32 index : root_list )
        {
            out.m_roots.push_back( create( index, doc, parent, widgets, out ) );
        }
        return out;
    }

    markup_instance markup::instantiate( document& doc, node parent, markup_widgets* widgets ) const
    {
        return create_all( m_roots, doc, parent, widgets );
    }

    markup_instance markup::instantiate_template( std::string_view name, document& doc, node parent, markup_widgets* widgets ) const
    {
        for( const template_entry& t : m_templates )
        {
            if( t.name == name )
            {
                return create_all( t.roots, doc, parent, widgets );
            }
        }
        log_warning( "UI のファイルにテンプレート \"{}\" がありません", name );
        return {};
    }

    node markup_instance::node_of( u32 element ) const noexcept
    {
        for( const auto& [ index, n ] : m_elements )
        {
            if( index == element )
            {
                return n;
            }
        }
        return {};
    }

    std::optional<u32> markup_instance::element_of( node n ) const noexcept
    {
        for( const auto& [ index, created ] : m_elements )
        {
            if( created == n )
            {
                return index;
            }
        }
        return std::nullopt;
    }

    std::string resolve_stylesheet( std::string_view markup_name, std::string_view src )
    {
        const std::filesystem::path path = ( utf8_to_path( markup_name ).parent_path() / utf8_to_path( src ) ).lexically_normal();
        return path_to_generic_utf8( path );
    }
}
