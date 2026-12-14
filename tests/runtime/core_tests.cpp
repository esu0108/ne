#include "ne/core/ascii.h"
#include "ne/core/frame_arena.h"
#include "ne/core/handle.h"
#include "ne/core/key_value.h"
#include "ne/core/pool.h"
#include "ne/core/result.h"
#include "ne/ui/draw_list.h"

#include <doctest/doctest.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

using namespace ne;

namespace
{
    struct alignas( 64 ) aligned64
    {
        float values[ 16 ];
    };
    struct alignas( 256 ) aligned256
    {
        u8 bytes[ 256 ];   // アラインメントと同じ大きさ(詰め物が入ると MSVC が C4324 を出す)
    };

    template <class T>
    bool aligned( const T* p ) noexcept
    {
        return reinterpret_cast<std::uintptr_t>( p ) % alignof( T ) == 0;
    }

    struct base
    {
        virtual ~base() = default;
    };
    struct derived : base
    {
    };
}

TEST_CASE( "frame_arena: 拡張アラインメントの型もアドレスで揃え、ブロックをまたいでも揃える" )
{
    frame_arena arena( 1024 );
    for( int i = 0; i < 200; ++i )
    {
        (void)arena.allocate( 1 + static_cast<std::size_t>( i % 7 ), 1 );   // 先頭をずらす
        CHECK( aligned( arena.create<aligned64>() ) );
        CHECK( aligned( arena.create<aligned256>() ) );
    }
    // ブロックより大きく、強く揃える確保
    void* big = arena.allocate( 4000, 4096 );
    CHECK( reinterpret_cast<std::uintptr_t>( big ) % 4096 == 0 );

    arena.reset();   // 使い回しても同じ
    for( int i = 0; i < 200; ++i )
    {
        (void)arena.allocate( 3, 1 );
        CHECK( aligned( arena.create<aligned256>() ) );
    }
}

TEST_CASE( "frame_arena::join: つないだ文字列をアリーナにコピー、元の文字列が消えても reset() まで残る" )
{
    frame_arena arena( 64 );
    std::string_view joined;
    {
        std::string prefix = "ne.directional_shadows";   // 元はこのブロックで消える
        joined = arena.join( { prefix, ".", "cull_reset" } );
        prefix.assign( "xxxxxxxxxxxxxxxxxxxxxx" );
    }
    CHECK( joined == "ne.directional_shadows.cull_reset" );
    CHECK( arena.join( { "", "" } ).empty() );
    // ブロック(64 バイト)をまたいでも、前に作った文字列は残る
    std::vector<std::string_view> names;
    for( int i = 0; i < 20; ++i )
    {
        names.push_back( arena.join( { "pass_", std::string( 1, static_cast<char>( 'a' + i ) ) } ) );
    }
    CHECK( joined == "ne.directional_shadows.cull_reset" );
    CHECK( names.front() == "pass_a" );
    CHECK( names.back() == "pass_t" );
}

TEST_CASE( "result: 成功か失敗のどちらか一方を持つ" )
{
    const result<int> ok = 3;
    REQUIRE( ok );
    CHECK( ok.value() == 3 );
    CHECK( ok.value_or( 7 ) == 3 );

    const result<int> failed = make_error( "だめ", 5 );
    REQUIRE_FALSE( failed );
    CHECK( failed.error().message == "だめ" );
    CHECK( failed.error().code == 5 );
    CHECK( failed.value_or( 7 ) == 7 );

    // 変換できる値と、ムーブだけの値
    result<std::unique_ptr<base>> converted = std::make_unique<derived>();
    REQUIRE( converted );
    std::unique_ptr<base> moved = std::move( converted ).value();
    CHECK( moved != nullptr );
    CHECK( result<std::string>( make_error( "x" ) ).value_or( "既定" ) == "既定" );

    const result<void> done;
    CHECK( done );
    const result<void> not_done = make_error( "失敗" );
    CHECK( not_done.error().message == "失敗" );
}

TEST_CASE( "handle: 番号と世代を詰め、最大でも無効な値と区別する" )
{
    using test_handle = handle<struct test_tag>;
    const test_handle h( test_handle::index_mask, test_handle::max_generation );
    CHECK( h.valid() );
    CHECK( h.index() == test_handle::index_mask );
    CHECK( h.generation() == test_handle::max_generation );
    CHECK_FALSE( test_handle().valid() );
}

TEST_CASE( "ascii: 空白の 3 つの範囲と、前後を除く" )
{
    CHECK( ascii::trim( " \t\r\nab c\r\n " ) == "ab c" );
    CHECK( ascii::trim_line( " a b\r" ) == "a b" );
    CHECK( ascii::trim_line( "\na\n" ) == "\na\n" );   // LF は行の区切り(空白にしない)
    CHECK( ascii::trim_blanks( "\t a\r " ) == "a\r" );   // CR も文の一部
    CHECK( ascii::trim( "   " ).empty() );
    CHECK( ascii::trim( "" ).empty() );
    CHECK_FALSE( ascii::is_space( '\xE3' ) );            // UTF-8 の多バイトの字は空白にしない
}

TEST_CASE( "ui::rect::contains( 点 ): min を含み max を含まない" )
{
    const ui::rect r{ { 10.0f, 20.0f }, { 30.0f, 40.0f } };
    CHECK( r.contains( glm::vec2( 10.0f, 20.0f ) ) );
    CHECK( r.contains( glm::vec2( 29.9f, 39.9f ) ) );
    CHECK_FALSE( r.contains( glm::vec2( 30.0f, 25.0f ) ) );
    CHECK_FALSE( r.contains( glm::vec2( 15.0f, 40.0f ) ) );
}

TEST_CASE( "ui::mix( color ): 不透明度が同じなら普通に混ぜ、透明からは黒ずまない" )
{
    const ui::color red = ui::color::rgb( 0xFF0000 );
    const ui::color blue = ui::color::rgb( 0x0000FF );
    CHECK( ui::mix( red, blue, 0.5f ) == ui::color{ 128, 0, 128, 255 } );
    const ui::color clear = ui::color::transparent();
    const ui::color half = ui::mix( clear, ui::color::white(), 0.5f );
    CHECK( half.r == 255 );   // 透明の黒の色を混ぜない
    CHECK( half.a == 128 );
    CHECK( ui::mix( red, blue, 0.0f ) == red );
    CHECK( ui::mix( red, blue, 1.0f ) == blue );
}

TEST_CASE( "key_value: 空の行とコメントを飛ばし、最初の '=' で分ける。行の番号・BOM・CRLF" )
{
    const std::string_view text = "\xEF\xBB\xBF# コメント\r\n"
                                  "  name = ne \r\n"
                                  "\n"
                                  "url=a=b\n"
                                  "broken line\n"
                                  "empty =";
    std::vector<key_value::line> lines;
    for( const key_value::line& l : key_value::lines( text ) )
    {
        lines.push_back( l );
    }
    REQUIRE( lines.size() == 4 );
    CHECK( lines[ 0 ].number == 2 );
    CHECK( lines[ 0 ].key == "name" );
    CHECK( lines[ 0 ].value == "ne" );
    CHECK( lines[ 1 ].number == 4 );
    CHECK( lines[ 1 ].key == "url" );
    CHECK( lines[ 1 ].value == "a=b" );
    CHECK_FALSE( lines[ 2 ].has_equal );
    CHECK( lines[ 2 ].text == "broken line" );
    CHECK( lines[ 3 ].has_equal );
    CHECK( lines[ 3 ].value.empty() );
    CHECK( key_value::lines( "" ).begin() == std::default_sentinel );
}

TEST_CASE( "pool::clear: 前のハンドルは無効のまま、スロットは再利用する" )
{
    struct tag;
    pool<tag, int> items;
    const auto a = items.create( 1 );
    const auto b = items.create( 2 );
    items.clear();
    CHECK( items.empty() );
    CHECK_FALSE( items.contains( a ) );
    CHECK_FALSE( items.contains( b ) );
    const auto c = items.create( 3 );
    CHECK( c.index() == a.index() );   // 番号の小さい順に再利用
    CHECK_FALSE( items.contains( a ) );   // 同じスロットでも世代が違う
    REQUIRE( items.get( c ) != nullptr );
    CHECK( *items.get( c ) == 3 );
}
