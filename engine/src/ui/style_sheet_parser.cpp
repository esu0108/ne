// スタイルシート(規則・変数・キーフレーム)を読む。書ける項目は ne/ui/style_sheet.h の説明を参照

#include "ui/style_parsing.h"

#include "ne/core/log.h"

#include <algorithm>
#include <cctype>
#include <format>
#include <unordered_map>

namespace ne::ui
{
    namespace detail
    {
        namespace
        {
            // スタイルシートを行の番号を数えながら1文字ずつ読む
            class style_sheet_reader
            {
            public:
                style_sheet_reader( std::string_view text, style_sheet& sheet, std::string_view file_name ) noexcept
                    : m_text( text ), m_sheet( sheet ), m_file_name( file_name )
                {
                }

                style_parse_result read()
                {
                    while( true )
                    {
                        skip_space_and_comments();
                        if( m_at >= m_text.size() )
                        {
                            break;
                        }
                        const u32 start_line = m_line;
                        if( peek() == '@' )
                        {
                            advance();
                            if( m_text.substr( m_at ).starts_with( "keyframes" ) )
                            {
                                read_keyframes( start_line );
                            }
                            else if( m_text.substr( m_at ).starts_with( "font-face" ) )
                            {
                                read_font_face( start_line );
                            }
                            else
                            {
                                std::size_t end = m_at;
                                while( end < m_text.size() && ( std::isalnum( static_cast<unsigned char>( m_text[ end ] ) ) || m_text[ end ] == '-' ) )
                                {
                                    ++end;
                                }
                                const std::string_view at_name = m_text.substr( m_at, end - m_at );
                                constexpr std::string_view css_rules[] = { "media", "import", "supports", "layer", "container", "page", "charset",
                                                                           "namespace", "property", "counter-style", "font-feature-values", "scope",
                                                                           "starting-style", "view-transition" };
                                const bool css = std::ranges::any_of( css_rules, [ & ]( std::string_view r ) { return iequals( r, at_name ); } );
                                report( start_line, css ? std::format( "{}@{}(@keyframes・@font-face だけ。中身ごと飛ばす)", unsupported_prefix, at_name )
                                                        : std::string( "知らない @ の規則です(@keyframes・@font-face だけ)" ) );
                                skip_block();
                            }
                        }
                        else if( peek() == '$' )
                        {
                            read_variable( start_line );
                        }
                        else
                        {
                            read_rule( start_line );
                        }
                    }
                    return std::move( m_result );
                }

            private:
                char peek() const noexcept { return m_text[ m_at ]; }
                bool at( char c ) const noexcept { return m_at < m_text.size() && m_text[ m_at ] == c; }

                void report( u32 line, const std::string& why )
                {
                    m_result.messages.push_back( std::format( "{}:{}: {}", m_file_name, line, why ) );
                    log_warning( "スタイルシート: {}", m_result.messages.back() );
                    ++m_result.errors;
                    if( is_unsupported_message( why ) )
                    {
                        ++m_result.unsupported;
                    }
                }

                void advance() noexcept
                {
                    if( m_text[ m_at ] == '\n' )
                    {
                        ++m_line;
                    }
                    ++m_at;
                }

                void skip_space_and_comments()
                {
                    while( m_at < m_text.size() )
                    {
                        const char c = peek();
                        if( c == ' ' || c == '\t' || c == '\r' || c == '\n' )
                        {
                            advance();
                        }
                        else if( m_text.substr( m_at, 2 ) == "/*" )
                        {
                            const u32 start = m_line;
                            m_at += 2;
                            while( m_at < m_text.size() && m_text.substr( m_at, 2 ) != "*/" )
                            {
                                advance();
                            }
                            if( m_at >= m_text.size() )
                            {
                                report( start, "コメントが閉じていません" );
                                return;
                            }
                            m_at += 2;
                        }
                        else if( m_text.substr( m_at, 2 ) == "//" )
                        {
                            while( m_at < m_text.size() && m_text[ m_at ] != '\n' )
                            {
                                ++m_at;
                            }
                        }
                        else
                        {
                            break;
                        }
                    }
                }

                // stops のどれかまで読む(コメントは除く。url の // はコメントにしない)
                std::string read_until( std::string_view stops )
                {
                    std::string out;
                    while( m_at < m_text.size() && stops.find( peek() ) == std::string_view::npos )
                    {
                        if( m_text.substr( m_at, 2 ) == "/*" || ( m_text.substr( m_at, 2 ) == "//" && ( m_at == 0 || m_text[ m_at - 1 ] != ':' ) ) )
                        {
                            skip_space_and_comments();
                            out += ' ';
                            continue;
                        }
                        out += peek();
                        advance();
                    }
                    return out;
                }

                // $名前 を変数の値に置き換える(知らない変数があれば nullopt)
                std::optional<std::string> substitute( std::string value ) const
                {
                    std::size_t found = 0;
                    while( ( found = value.find( '$', found ) ) != std::string::npos )
                    {
                        std::size_t end = found + 1;
                        while( end < value.size() && ( std::isalnum( static_cast<unsigned char>( value[ end ] ) ) || value[ end ] == '-' || value[ end ] == '_' ) )
                        {
                            ++end;
                        }
                        const auto it = m_variables.find( value.substr( found + 1, end - found - 1 ) );
                        if( it == m_variables.end() )
                        {
                            return std::nullopt;
                        }
                        value.replace( found, end - found, it->second );
                        found += it->second.size();
                    }
                    return value;
                }

                // 「名前: 値」を名前と(変数を置き換えた)値に分ける
                struct name_value
                {
                    std::string name;
                    std::optional<std::string> value;
                };
                std::optional<name_value> split_declaration( std::string_view declaration ) const
                {
                    const std::size_t colon = declaration.find( ':' );
                    if( colon == std::string_view::npos )
                    {
                        return std::nullopt;
                    }
                    return name_value{ std::string( trim( declaration.substr( 0, colon ) ) ), substitute( std::string( trim( declaration.substr( colon + 1 ) ) ) ) };
                }

                // 変数 $名前: 値;
                void read_variable( u32 start_line )
                {
                    ++m_at;
                    const std::string declaration = read_until( ";" );
                    if( m_at < m_text.size() )
                    {
                        advance();
                    }
                    auto parts = split_declaration( declaration );
                    if( !parts )
                    {
                        report( start_line, "変数は $名前: 値; と書きます" );
                        return;
                    }
                    if( !parts->value )
                    {
                        report( start_line, std::format( "${} の値に知らない変数があります", parts->name ) );
                        return;
                    }
                    m_variables[ parts->name ] = std::move( *parts->value );
                }

                // セレクター[, セレクター] { 宣言 }。並びの 1 つでも読めなければ規則ごと捨てる(CSS と同じ)
                void read_rule( u32 start_line )
                {
                    const std::string selectors = read_until( "{}" );
                    if( !at( '{' ) )
                    {
                        report( start_line, "{ がありません" );
                        if( m_at < m_text.size() )
                        {
                            advance();   // 余分な }
                        }
                        return;
                    }
                    advance();
                    style_patch patch;
                    read_declarations( patch, start_line, nullptr );
                    const std::vector<std::string_view> list = split( selectors, ',' );
                    bool readable = true;
                    for( const std::string_view one : list )
                    {
                        std::string error;
                        if( !parse_selector( one, &error ) )
                        {
                            const bool css = is_unsupported_message( error );
                            report( start_line, std::format( "{}セレクター \"{}\" を読めません({}){}", css ? unsupported_prefix : std::string_view(), one,
                                                             css ? std::string_view( error ).substr( unsupported_prefix.size() ) : std::string_view( error ),
                                                             list.size() > 1 ? "。並びの規則ごと捨てます" : "" ) );
                            readable = false;
                        }
                    }
                    if( !readable )
                    {
                        return;
                    }
                    const std::string origin = std::format( "{}:{}", m_file_name, start_line );
                    for( const std::string_view one : list )
                    {
                        m_sheet.rule( one, origin ) = patch;
                        ++m_result.rules;
                    }
                }

                // { の後の「項目: 値;」を } まで読んで patch に書く。keyframes_name があれば動かせない項目は書き間違いにする
                void read_declarations( style_patch& patch, u32 start_line, const char* keyframes_name )
                {
                    while( true )
                    {
                        skip_space_and_comments();
                        if( m_at >= m_text.size() )
                        {
                            report( start_line, "} がありません" );
                            return;
                        }
                        if( peek() == '}' )
                        {
                            advance();
                            return;
                        }
                        const u32 declaration_line = m_line;
                        const std::string declaration = read_until( ";}" );
                        if( at( ';' ) )
                        {
                            advance();
                        }
                        const auto parts = split_declaration( declaration );
                        if( !parts )
                        {
                            report( declaration_line, std::format( "\"{}\" は 項目: 値; の形ではありません", trim( declaration ) ) );
                            continue;
                        }
                        if( !parts->value )
                        {
                            report( declaration_line, std::format( "{} の値に知らない変数があります", parts->name ) );
                            continue;
                        }
                        std::string_view value = *parts->value;
                        const bool important = strip_important( value );
                        if( important && keyframes_name )
                        {
                            report( declaration_line, std::format( "@keyframes {} の中の !important の宣言は使いません(CSS と同じ)", keyframes_name ) );
                            continue;
                        }
                        style_patch one;
                        std::vector<std::string> messages;
                        const bool applied = apply_declaration( one, parts->name, value, messages );
                        for( const std::string& message : messages )
                        {
                            report( declaration_line, message );
                        }
                        if( !applied )
                        {
                            continue;
                        }
                        if( important )
                        {
                            one.make_important();
                        }
                        if( keyframes_name && !animatable( one ) )
                        {
                            report( declaration_line, std::format( "@keyframes {} では {} を動かせません", keyframes_name, parts->name ) );
                            continue;
                        }
                        if( keyframes_name && one.uses_viewport() )
                        {
                            report( declaration_line, std::format( "{}@keyframes {} の中の画面の大きさの単位(動かす値は要素のスタイルと別に読む。% で書く)",
                                                                   unsupported_prefix, keyframes_name ) );
                            continue;
                        }
                        patch.merge( one );
                    }
                }

                // キーフレームで動かせる項目だけか(background はグラデーションも消すが、キーフレームでは色だけを使う)
                static bool animatable( const style_patch& one ) noexcept
                {
                    if( one.has_transitions() || one.has_animations() )
                    {
                        return false;
                    }
                    // background の省略形は、色のほかに画像なども既定に戻す。動かすのは色だけなので、画像を書いていなければ使える
                    std::vector<image_name> images;
                    one.append_images( images );
                    const auto resets_with_background = [ & ]( style_property property ) {
                        return images.empty() && one.has( style_property::background ) &&
                               ( property == style_property::gradient || property == style_property::background_image || property == style_property::background_size ||
                                 property == style_property::background_position || property == style_property::background_repeat );
                    };
                    for( u32 p = 0; p < style_property_count; ++p )
                    {
                        const auto property = static_cast<style_property>( p );
                        if( one.has( property ) && !is_keyframe_animatable( property ) && !resets_with_background( property ) )
                        {
                            return false;
                        }
                    }
                    return true;
                }

                // { から対応する } まで飛ばす({ が無ければ ; まで)
                void skip_block()
                {
                    read_until( "{;" );
                    if( at( '{' ) )
                    {
                        int depth = 0;
                        do
                        {
                            depth += peek() == '{' ? 1 : peek() == '}' ? -1 : 0;
                            advance();
                        } while( m_at < m_text.size() && depth > 0 );
                    }
                    else if( m_at < m_text.size() )
                    {
                        advance();
                    }
                }

                // キーフレームの位置: from / to / 0%〜100%
                static std::optional<float> keyframe_offset( std::string_view one )
                {
                    std::optional<float> offset;
                    if( one == "from" )
                    {
                        offset = 0.0f;
                    }
                    else if( one == "to" )
                    {
                        offset = 1.0f;
                    }
                    else if( one.ends_with( '%' ) )
                    {
                        offset = parse_number( one.substr( 0, one.size() - 1 ) );
                        if( offset )
                        {
                            *offset /= 100.0f;
                        }
                    }
                    if( !offset || *offset < 0.0f || *offset > 1.0f )
                    {
                        return std::nullopt;
                    }
                    return offset;
                }

                // @keyframes 名前 { 位置[, 位置] { 宣言 } … }
                // @font-face { font-family: 系統; src: "パス"; }(値の "…" と '…' は外す)
                void read_font_face( u32 start_line )
                {
                    read_until( "{;" );
                    if( !at( '{' ) )
                    {
                        report( start_line, "@font-face { font-family: …; src: \"…\"; } と書きます" );
                        skip_block();
                        return;
                    }
                    advance();
                    const std::string body = read_until( "}" );
                    if( at( '}' ) )
                    {
                        advance();
                    }
                    // src: "パス" か url( パス ) [format( … )](CSS の候補の並びは最初の 1 つを使う)
                    const auto source_of = [ & ]( std::string_view v ) {
                        const std::vector<std::string_view> candidates = split( v, ',' );
                        if( candidates.size() > 1 )
                        {
                            report( start_line, std::format( "{}@font-face の src の候補の並び(最初の 1 つだけを読む)", unsupported_prefix ) );
                        }
                        const std::string_view first = candidates.empty() ? std::string_view() : trim( candidates[ 0 ] );
                        const std::vector<std::string_view> words = split( first, ' ' );
                        if( words.empty() )
                        {
                            return std::string();
                        }
                        if( auto path = parse_url( words[ 0 ] ) )
                        {
                            return std::move( *path );
                        }
                        if( istarts_with( words[ 0 ], "local" ) )
                        {
                            report( start_line, std::format( "{}@font-face の src の local()(assets/ からのパスを書く)", unsupported_prefix ) );
                            return std::string();
                        }
                        return unquote( first );
                    };
                    font_face face{ .line = start_line };
                    for( const std::string_view declaration : split( body, ';' ) )
                    {
                        const std::size_t colon = declaration.find( ':' );
                        if( trim( declaration ).empty() )
                        {
                            continue;
                        }
                        const std::string_view key = colon == std::string_view::npos ? trim( declaration ) : trim( declaration.substr( 0, colon ) );
                        const std::string_view value = colon == std::string_view::npos ? std::string_view() : declaration.substr( colon + 1 );
                        constexpr std::string_view css_descriptors[] = { "font-weight", "font-style", "font-stretch", "font-display", "unicode-range",
                                                                         "font-feature-settings", "font-variation-settings", "ascent-override",
                                                                         "descent-override", "line-gap-override", "size-adjust" };
                        if( iequals( key, "font-family" ) )
                        {
                            face.family = unquote( value );
                        }
                        else if( iequals( key, "src" ) )
                        {
                            face.source = source_of( value );
                        }
                        else if( std::ranges::any_of( css_descriptors, [ & ]( std::string_view d ) { return iequals( d, key ); } ) )
                        {
                            report( start_line, std::format( "{}@font-face の {}(font-family・src だけ。太さはフォントのファイルが持つ)", unsupported_prefix, key ) );
                        }
                        else
                        {
                            report( start_line, std::format( "@font-face に {} は書けません(font-family・src だけ)", key ) );
                        }
                    }
                    if( face.family.empty() || face.source.empty() )
                    {
                        report( start_line, "@font-face には font-family と src が要ります" );
                        return;
                    }
                    m_sheet.add_font_face( std::move( face ) );
                }

                void read_keyframes( u32 start_line )
                {
                    const std::string header = read_until( "{;" );
                    const std::string_view name = trim( std::string_view( header ).substr( std::string_view( "keyframes" ).size() ) );
                    if( !at( '{' ) || name.empty() || name.find_first_of( " \t" ) != std::string_view::npos )
                    {
                        report( start_line, "@keyframes 名前 { … } と書きます" );
                        skip_block();
                        return;
                    }
                    advance();
                    const std::string key( name );
                    keyframes& frames = m_sheet.keyframes( key );
                    frames.clear();   // 同じ名前を書き直したら置き換える
                    while( true )
                    {
                        skip_space_and_comments();
                        if( m_at >= m_text.size() )
                        {
                            report( start_line, "} がありません" );
                            return;
                        }
                        if( peek() == '}' )
                        {
                            advance();
                            return;
                        }
                        const u32 frame_line = m_line;
                        const std::string offsets = read_until( "{}" );
                        if( !at( '{' ) )
                        {
                            report( frame_line, "キーフレームの { がありません" );
                            continue;
                        }
                        advance();
                        style_patch patch;
                        read_declarations( patch, frame_line, key.c_str() );
                        for( const std::string_view one : split( offsets, ',' ) )
                        {
                            const std::optional<float> offset = keyframe_offset( one );
                            if( !offset )
                            {
                                report( frame_line, std::format( "キーフレームの位置 \"{}\" を読めません(from / to / 0%〜100%)", one ) );
                                continue;
                            }
                            frames.at( *offset ).merge( patch );
                        }
                    }
                }

                std::string_view m_text;
                style_sheet& m_sheet;
                std::string_view m_file_name;
                std::size_t m_at = 0;
                u32 m_line = 1;
                style_parse_result m_result;
                std::unordered_map<std::string, std::string> m_variables;
            };
        }
    }

    style_parse_result parse_style_sheet( std::string_view text, style_sheet& sheet, std::string_view file_name )
    {
        return detail::style_sheet_reader( text, sheet, file_name ).read();
    }
}
