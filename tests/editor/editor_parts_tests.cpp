// エディタの小さな共通ウィジェット: 入力フィールドを決める仕組み(field_commit.h)・分け合うスタイルシート(shared_style_sheet.h)・
// アセットの種類のアイコン(asset_icons.h)

#include "editor/asset_icons.h"
#include "editor/field_commit.h"
#include "editor/shared_style_sheet.h"
#include "ne/asset/mesh_format.h"
#include "ne/scene/scene_file.h"
#include "support/ui_input.h"

#include <doctest/doctest.h>

#include <optional>

using namespace ne;

TEST_CASE( "field_commit: Enter か、フォーカスが外れたフレームに 1 回だけ決める(文字が元と同じなら決めない)" )
{
    ui::text_system text;
    ui::document doc{ text };
    ui::interaction input{ doc };
    ui::text_field field( doc, input, doc.root() );
    editor::field_commit commit;
    const platform::input_state none;
    const auto step = [ & ]( const platform::input_state& state = {} ) {
        input.process( state, {}, 0.016f );   // 外したフォーカスはここで外れる
        field.process();
    };

    step();
    CHECK_FALSE( commit.committed( field ) );
    input.set_focus( field.box() );
    step();
    REQUIRE( field.focused() );
    CHECK_FALSE( commit.committed( field ) );
    input.blur();
    step();
    CHECK( commit.committed( field ) );   // 外れた
    step();
    CHECK_FALSE( commit.committed( field ) );   // 1 回だけ

    input.set_focus( field.box() );
    step();
    CHECK_FALSE( commit.left( field ) );
    step( test::with_key( none, platform::key::enter ) );
    REQUIRE( field.submitted() );
    CHECK( commit.committed( field ) );   // Enter
    field.set_text( "a" );
    step( test::with_key( none, platform::key::enter ) );
    CHECK_FALSE( commit.committed( field, "a" ) );   // 元と同じ
    step( test::with_key( none, platform::key::enter ) );
    CHECK( commit.committed( field, "b" ) );

    commit.reset( true );   // フォーカスを置いて作ったフィールド: 次に外れたら決める
    input.blur();
    step();
    CHECK( commit.left( field ) );
}

TEST_CASE( "shared_style_sheet: 同じ document の同じ名前は 1 度だけ登録し、最後の所有者が壊れたら外す" )
{
    ui::text_system text;
    ui::document doc{ text };
    ui::document other{ text };
    const std::size_t before = doc.style_sheet_count();
    const std::size_t other_before = other.style_sheet_count();
    const std::size_t live = editor::shared_style_sheet::live_count();
    {
        editor::shared_style_sheet a( doc, "test_a.nss", ".a { color: $accent; }" );
        std::optional<editor::shared_style_sheet> b( std::in_place, doc, "test_a.nss", ".a { color: $accent; }" );
        CHECK( a.registered() );
        CHECK( doc.style_sheet_count() == before + 1 );
        editor::shared_style_sheet c( doc, "test_c.nss", ".c { color: $text; }" );
        editor::shared_style_sheet d( other, "test_a.nss", ".a { color: $accent; }" );
        CHECK( doc.style_sheet_count() == before + 2 );
        CHECK( other.style_sheet_count() == other_before + 1 );
        CHECK( editor::shared_style_sheet::live_count() == live + 3 );

        b.reset();
        CHECK( doc.style_sheet_count() == before + 2 );   // a が持っている
        editor::shared_style_sheet copied = a;            // コピーも同じ登録
        a = {};
        CHECK( doc.style_sheet_count() == before + 2 );
        copied = {};
        CHECK( doc.style_sheet_count() == before + 1 );   // 最後の所有者
    }
    CHECK( doc.style_sheet_count() == before );
    CHECK( other.style_sheet_count() == other_before );
    CHECK( editor::shared_style_sheet::live_count() == live );
    CHECK_FALSE( editor::shared_style_sheet().registered() );
}

TEST_CASE( "asset_icons: アセットの種類のアイコン(表に無い種類はファイル、0 番はフォルダ)" )
{
    CHECK( editor::asset_icon_names[ editor::folder_icon_index ] == "folder" );
    CHECK( editor::asset_icon( scene::scene_document::asset_type ) == "layers" );
    CHECK( editor::asset_icon( asset::mesh_format::asset_type ) == "cube" );
    CHECK( editor::asset_icon( "texture" ) == "image" );
    CHECK( editor::asset_icon( "skeleton" ) == "bone" );
    CHECK( editor::asset_icon( "animation" ) == "film" );
    CHECK( editor::asset_icon( "font" ) == "font" );
    CHECK( editor::asset_icon( "sound" ) == "volume" );
    CHECK( editor::asset_icon( "material" ) == "file" );
    CHECK( editor::asset_icon_index( "material" ) == editor::asset_icon_names.size() - 1 );
}
