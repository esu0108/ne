// 要素の木のファイル(.nui)を読み、document に要素を作る(書き方は ne/ui/markup.h)

#include "ne/ui/markup.h"

#include "ne/core/ascii.h"
#include "ne/core/log.h"
#include "ne/core/utf8.h"

#include <algorithm>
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

        // 空白と改行の続きを1つの空白にし、前後の空白を除く
        std::string collapse_spaces( std::string_view s )
        {
            std::string out;
            out.reserve( s.size() );
            bool space = false;
            for( const char c : s )
            {
                if( ascii::is_space( c ) )
                {
                    space = true;
                    continue;
                }
                if( space && !out.empty() )
                {
                    out.push_back( ' ' );
                }
                space = false;
                out.push_back( c );
            }
            return out;
        }

        // &lt; &gt; &amp; &quot; &apos; &#10;(only_newline なら &#10; だけ)
        std::string decode_entities( std::string_view s, bool only_newline )
        {
            std::string out;
            out.reserve( s.size() );
            for( std::size_t i = 0; i < s.size(); )
            {
                if( s[ i ] == '&' )
                {
                    struct entity
                    {
                        std::string_view name;
                        char value;
                        bool always;
                    };
                    constexpr entity entities[] = { { "&#10;", '\n', true }, { "&lt;", '<', false },  { "&gt;", '>', false },
                                                    { "&amp;", '&', false }, { "&quot;", '"', false }, { "&apos;", '\'', false } };
                    bool replaced = false;
                    for( const entity& e : entities )
                    {
                        if( ( e.always || !only_newline ) && s.substr( i ).starts_with( e.name ) )
                        {
                            out.push_back( e.value );
                            i += e.name.size();
                            replaced = true;
                            break;
                        }
                    }
                    if( replaced )
                    {
                        continue;
                    }
                }
                out.push_back( s[ i ] );
                ++i;
            }
            return out;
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
            const std::string content = decode_entities( collapse_spaces( raw ), false );
            if( content.empty() )
            {
                return;
            }
            if( open.empty() )
            {
                report( at, "文字は要素の中に書きます" );
                return;
            }
            markup_element e;
            e.kind = markup_kind::text;
            e.tag = "text";
            e.text = content;
            e.line = at;
            add_element( std::move( e ) );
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
                        value = decode_entities( text.substr( start, i - start ), false );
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
                        value = decode_entities( text.substr( start, i - start ), false );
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

            markup_element e = make_element( tag, attributes, at );
            if( e.kind == markup_kind::text || e.kind == markup_kind::rich )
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
        markup_element make_element( const std::string& tag, const attribute_list& attributes, u32 at )
        {
            markup_element e;
            e.tag = tag;
            e.line = at;
            if( const auto kind = kind_of( tag ) )
            {
                e.kind = *kind;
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
                else
                {
                    report( at, std::format( "<{}> に {} は書けません", tag, key ) );
                }
            }
            return e;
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
            e.text = e.kind == markup_kind::text ? decode_entities( collapse_spaces( raw ), false ) : decode_entities( collapse_spaces( raw ), true );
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

    node markup::create( u32 index, document& doc, node parent, markup_instance& out ) const
    {
        const markup_element& e = m_elements[ index ];
        node n;
        switch( e.kind )
        {
        case markup_kind::box:
        case markup_kind::slot: n = doc.create( parent, e.classes ); break;
        case markup_kind::text:
        case markup_kind::rich:
        case markup_kind::image:
        case markup_kind::icon:
            if( e.kind == markup_kind::icon )
            {
                n = doc.create_icon( parent, e.icon );
            }
            else if( e.kind == markup_kind::text )
            {
                n = doc.create_text( parent, e.text );
            }
            else if( e.kind == markup_kind::rich )
            {
                n = doc.create_rich_text( parent, e.text );
            }
            else
            {
                image_content picture;
                if( const document::inline_image* registered = doc.find_inline_image( e.image_name() ) )
                {
                    picture.texture = registered->texture;
                    picture.size = registered->size;
                }
                n = doc.create_image( parent, picture );
            }
            if( !e.classes.empty() )
            {
                doc.set_classes( n, e.classes );
            }
            break;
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
        for( const u32 child : e.children )
        {
            create( child, doc, n, out );
        }
        return n;
    }

    markup_instance markup::create_all( std::span<const u32> root_list, document& doc, node parent ) const
    {
        markup_instance out;
        for( const u32 index : root_list )
        {
            out.m_roots.push_back( create( index, doc, parent, out ) );
        }
        return out;
    }

    markup_instance markup::instantiate( document& doc, node parent ) const
    {
        return create_all( m_roots, doc, parent );
    }

    markup_instance markup::instantiate_template( std::string_view name, document& doc, node parent ) const
    {
        for( const template_entry& t : m_templates )
        {
            if( t.name == name )
            {
                return create_all( t.roots, doc, parent );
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
