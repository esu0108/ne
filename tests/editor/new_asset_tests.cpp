// エディタで新しいアセットを作る(engine/src/editor/new_asset.h・assets_panel の「新規作成」)

#include "editor/assets_panel.h"
#include "editor/editor_shell.h"
#include "editor/input_document.h"
#include "editor/material_document.h"
#include "editor/new_asset.h"
#include "editor/nss_document.h"
#include "editor/ui_layout_document.h"
#include "ne/asset/asset_database.h"
#include "ne/asset/source_types.h"
#include "ne/core/utf8.h"
#include "ne/editor/editor_texts.h"
#include "ne/platform/input_map.h"
#include "ne/render/render_pipeline.h"
#include "ne/ui/markup.h"
#include "ne/ui/style_sheet.h"
#include "support/pointer_input.h"
#include "support/read_file.h"
#include "support/test_assets.h"
#include "support/ui_input.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <format>
#include <fstream>
#include <string>

using namespace ne;
using namespace ne::test;

namespace
{
    using test::read_text;

    // 開いているタブの代わり: open が true の間、どのファイルも付いていけないタブで開いている(名前を変えられない)
    struct pinning_workspace final : editor::asset_workspace
    {
        explicit pinning_workspace( bool& open ) noexcept : m_open( open ) {}
        bool pinned( const std::filesystem::path& ) const override { return m_open; }
        bool release( const std::filesystem::path& ) override { return true; }
        void moved( const editor::asset_moves& ) override {}
        bool& m_open;
    };

    const editor::new_asset_kind& kind( std::string_view id )
    {
        for( const editor::new_asset_kind& k : editor::new_asset_kinds() )
        {
            if( k.id == id )
            {
                return k;
            }
        }
        FAIL( "知らない種類" );
        return editor::new_asset_kinds()[ 0 ];
    }
}

TEST_CASE( "create_new_asset: 見本の元ファイルとメタファイルを、空いている名前で作る。中身は書き間違いが無い" )
{
    temp_folder root;
    auto entries = editor::create_new_asset( root.path(), "ui", kind( "ui" ) );
    REQUIRE( entries );
    REQUIRE( entries.value().size() == 2 );
    CHECK( entries.value()[ 0 ].source == "ui/new_ui.nui" );
    CHECK( entries.value()[ 0 ].type == "ui" );
    CHECK( entries.value()[ 1 ].source == "ui/new_ui.nss" );
    const std::string nui = read_text( root.path() / "ui" / "new_ui.nui" );
    CHECK( ui::parse_markup( nui ).errors == 0 );
    CHECK( ui::parse_markup( nui ).markup.stylesheets()[ 0 ] == "new_ui.nss" );
    ui::style_sheet sheet;
    CHECK( ui::parse_style_sheet( read_text( root.path() / "ui" / "new_ui.nss" ), sheet ).errors == 0 );
    const std::string meta = read_text( root.path() / "ui" / "new_ui.nui.nmeta" );
    CHECK( meta.find( "guid = " + entries.value()[ 0 ].id.to_string() ) != std::string::npos );
    CHECK( meta.find( "type = ui" ) != std::string::npos );

    // 2 つ目は _2
    auto again = editor::create_new_asset( root.path(), "ui", kind( "ui" ) );
    REQUIRE( again );
    CHECK( again.value()[ 0 ].source == "ui/new_ui_2.nui" );

    auto input = editor::create_new_asset( root.path(), "", kind( "input" ) );
    REQUIRE( input );
    CHECK( input.value()[ 0 ].source == "new_input.ninput" );
    CHECK( platform::parse_input_map( read_text( root.path() / "new_input.ninput" ) ).errors == 0 );

    auto pipeline = editor::create_new_asset( root.path(), "pipelines", kind( "pipeline" ) );
    REQUIRE( pipeline );
    CHECK( render::render_pipeline_desc::parse( read_text( root.path() / "pipelines" / "new_pipeline.nrp" ) ) );

    auto style = editor::create_new_asset( root.path(), "", kind( "style" ) );
    REQUIRE( style );
    CHECK( ui::parse_style_sheet( read_text( root.path() / "new_style.nss" ), sheet ).errors == 0 );

    CHECK_FALSE( editor::create_new_asset( {}, "", kind( "ui" ) ) );   // 置き場が分からない
}

TEST_CASE( "エディタの種類の定数(ui・style・input)は、拡張子の表(ne/asset/source_types.h)の種類と同じ" )
{
    CHECK( asset::source_type_of( "a.nui" ) == editor::ui_asset_type );
    CHECK( asset::source_type_of( "a.nss" ) == editor::style_asset_type );
    CHECK( asset::source_type_of( "a.ninput" ) == editor::input_asset_type );
    CHECK( asset::source_type_of( "a.nmat" ) == editor::material_asset_type );

    // 「新規作成」の全部の種類が作れ、メタファイルの種類は表のもの
    temp_folder root;
    for( const editor::new_asset_kind& k : editor::new_asset_kinds() )
    {
        CAPTURE( k.id );
        const auto made = editor::create_new_asset( root.path(), "", k );
        REQUIRE( made );
        for( const asset::asset_entry& entry : made.value() )
        {
            CHECK( asset::source_type_of( utf8_to_path( entry.source ) ) == entry.type );
            CHECK( entry.path.empty() );   // 変換するまで変換済みのファイルは無い
        }
    }
}

TEST_CASE( "assets_panel: 右クリックの「新規作成」で作り、一覧に足して選び、開く頼みを出す" )
{
    temp_folder cooked;
    temp_folder root;
    const std::string manifest = std::format( "{}\tmesh\tbox.nmesh\tmodels/box.glb\n", guid{ 9, 1 }.to_string() );
    cooked.write( "asset_manifest.txt", std::as_bytes( std::span( manifest ) ) );
    const asset::asset_database database = asset::asset_database::load( cooked.path() ).value();

    ui::text_system text;
    editor::text_catalog texts;
    editor::add_editor_texts( texts );
    fake_clipboard clipboard;
    editor::selection selected;
    auto shell = std::make_unique<editor::editor_shell>( text, texts, std::filesystem::path() );
    auto panel = std::make_unique<editor::assets_panel>( editor::assets_context{ .doc = shell->doc(),
                                                                                 .input = shell->input(),
                                                                                 .root = shell->root(),
                                                                                 .content = shell->panel_content( editor::panels::assets ),
                                                                                 .texts = texts,
                                                                                 .assets = &database,
                                                                                 .clipboard = &clipboard,
                                                                                 .source_root = root.path() } );
    const auto frame = [ & ]( const platform::input_state& input ) {
        shell->begin_frame( input, 0.016f );
        panel->process( { .raw = input, .input = shell->layer_input(), .delta_time = 0.016f, .selected = selected } );
        shell->end_frame( glm::vec2( 1200.0f, 800.0f ), 1.0f, {} );
    };
    for( int i = 0; i < 3; ++i )
    {
        frame( at( glm::vec2( -10.0f ) ) );
    }
    shell->show_panel( editor::panels::assets );
    frame( at( glm::vec2( -10.0f ) ) );
    frame( at( glm::vec2( -10.0f ) ) );

    // フォルダ models の行で右クリック → 新規作成 → 入力の割り当て
    std::optional<u32> models;
    for( u32 i = 0; i < panel->rows().size(); ++i )
    {
        if( panel->rows()[ i ].entry == nullptr && panel->rows()[ i ].folder == "models" )
        {
            models = i;
        }
    }
    REQUIRE( models );
    const ui::rect row = shell->doc().bounds( panel->row_node( *models ) );
    frame( right_click_at( ( row.min + row.max ) * 0.5f ) );
    REQUIRE( panel->menu().is_open() );
    frame( at( glm::vec2( -10.0f ) ) );
    frame( at( glm::vec2( -10.0f ) ) );
    // 新規作成のサブメニューを開く → 入力の割り当て
    const ui::node sub = menu_row_labeled( panel->menu(), 0, texts( "assets.new" ) );
    REQUIRE( sub.valid() );
    const glm::vec2 sub_point = menu_row_center( panel->menu(), sub );
    frame( click_at( sub_point ) );
    frame( at( sub_point ) );
    frame( at( sub_point ) );
    const ui::node item = menu_row_labeled( panel->menu(), 1, texts( kind( "input" ).label_key ) );
    REQUIRE( item.valid() );
    frame( click_at( menu_row_center( panel->menu(), item ) ) );

    CHECK( std::filesystem::exists( root.path() / "models" / "new_input.ninput" ) );
    CHECK( std::filesystem::exists( root.path() / "models" / "new_input.ninput.nmeta" ) );
    REQUIRE( panel->requests().size() == 1 );
    CHECK( panel->requests()[ 0 ].kind == editor::asset_request_kind::open );
    CHECK( panel->requests()[ 0 ].entry->source == "models/new_input.ninput" );
    CHECK( panel->requests()[ 0 ].entry->type == "input" );
    REQUIRE( panel->selected() );
    CHECK( panel->rows()[ *panel->selected() ].entry->source == "models/new_input.ninput" );

    // API でも
    panel->create( "", 0 );
    frame( at( glm::vec2( -10.0f ) ) );
    CHECK( std::filesystem::exists( root.path() / "new_ui.nss" ) );
    panel.reset();
    shell.reset();
}

#include "editor/asset_files.h"

TEST_CASE( "rename_asset_file: 元ファイルとメタファイルを一緒に。.nss は指している <stylesheet src> も書き換える" )
{
    temp_folder root;
    auto entries = editor::create_new_asset( root.path(), "ui", kind( "ui" ) );
    REQUIRE( entries );
    const asset::asset_entry sheet = entries.value()[ 1 ];   // ui/new_ui.nss
    // ほかのフォルダの .nui からも指す
    std::filesystem::create_directories( root.path() / "menus" );
    std::ofstream( root.path() / "menus" / "pause.nui", std::ios::binary ) << "<!-- c -->\n<stylesheet src='../ui/new_ui.nss'/>\n<box/>\n";

    auto renamed = editor::rename_asset_file( root.path(), sheet.source, "hud" );   // 拡張子は元のもの
    REQUIRE( renamed );
    REQUIRE( renamed.value().moves.size() == 1 );
    CHECK( renamed.value().moves[ 0 ].first == "ui/new_ui.nss" );
    CHECK( renamed.value().moves[ 0 ].second == "ui/hud.nss" );
    CHECK( std::filesystem::exists( root.path() / "ui" / "hud.nss" ) );
    CHECK( std::filesystem::exists( root.path() / "ui" / "hud.nss.nmeta" ) );
    CHECK_FALSE( std::filesystem::exists( root.path() / "ui" / "new_ui.nss" ) );
    CHECK_FALSE( std::filesystem::exists( root.path() / "ui" / "new_ui.nss.nmeta" ) );
    CHECK( renamed.value().rewritten.size() == 2 );
    CHECK( read_text( root.path() / "ui" / "new_ui.nui" ).find( "<stylesheet src=\"hud.nss\"/>" ) != std::string::npos );
    CHECK( read_text( root.path() / "menus" / "pause.nui" ) == "<!-- c -->\n<stylesheet src='../ui/hud.nss'/>\n<box/>\n" );

    // 同じ名前・使えない名前
    const std::string markup = entries.value()[ 0 ].source;   // ui/new_ui.nui
    const auto error_of = []( const auto& r ) { return editor::asset_file_error_of( r.error() ); };
    CHECK( error_of( editor::rename_asset_file( root.path(), markup, "new_ui.nui" ) ) == editor::asset_file_error::same_place );
    CHECK( error_of( editor::rename_asset_file( root.path(), markup, "a/b" ) ) == editor::asset_file_error::invalid_name );
    std::ofstream( root.path() / "ui" / "taken.nui", std::ios::binary ) << "<box/>";
    const auto taken = editor::rename_asset_file( root.path(), markup, "taken.nui" );
    CHECK( error_of( taken ) == editor::asset_file_error::exists );
    CHECK( taken.error().message == "ui/taken.nui" );   // テキストはエディタが作る(message は対象の名前)
    CHECK( error_of( editor::rename_asset_file( {}, markup, "x" ) ) == editor::asset_file_error::no_source_root );
    CHECK( error_of( editor::rename_asset_file( root.path(), "ui/none.nui", "x" ) ) == editor::asset_file_error::missing );
}

TEST_CASE( "move_asset_file: 別のフォルダへ。動いた .nui の <stylesheet src> も、動いた .nss を指すものも書き換える" )
{
    temp_folder root;
    auto entries = editor::create_new_asset( root.path(), "ui", kind( "ui" ) );   // ui/new_ui.nui → new_ui.nss
    REQUIRE( entries );
    std::filesystem::create_directories( root.path() / "menus" );
    std::filesystem::create_directories( root.path() / "styles" );

    // .nui を動かす: 指す先は同じ .nss のまま
    auto moved = editor::move_asset_file( root.path(), "ui/new_ui.nui", "menus" );
    REQUIRE( moved );
    CHECK( moved.value().moves[ 0 ].second == "menus/new_ui.nui" );
    CHECK( std::filesystem::exists( root.path() / "menus" / "new_ui.nui.nmeta" ) );
    CHECK( read_text( root.path() / "menus" / "new_ui.nui" ).find( "<stylesheet src=\"../ui/new_ui.nss\"/>" ) != std::string::npos );

    // .nss を動かす
    REQUIRE( editor::move_asset_file( root.path(), "ui/new_ui.nss", "styles" ) );
    CHECK( read_text( root.path() / "menus" / "new_ui.nui" ).find( "<stylesheet src=\"../styles/new_ui.nss\"/>" ) != std::string::npos );

    // 同じフォルダ・同じ名前があるとき
    CHECK_FALSE( editor::move_asset_file( root.path(), "styles/new_ui.nss", "styles" ) );
    std::ofstream( root.path() / "ui" / "new_ui.nss", std::ios::binary ) << "";
    CHECK_FALSE( editor::move_asset_file( root.path(), "styles/new_ui.nss", "ui" ) );
}

TEST_CASE( "rewrite_stylesheet_sources: パーサが読んだ所だけ。引用符・&amp; を保ち、ほかの属性やコメントの中は変えない" )
{
    const editor::asset_moves moves{ { "ui/a&b.nss", "styles/a&b.nss" } };
    const std::string text = "<!-- <stylesheet src='a&amp;b.nss'/> -->\n<stylesheet src='a&amp;b.nss'/>\n<stylesheet src=other.nss/>\n<box class=\"a&amp;b.nss\"/>\n";
    CHECK( editor::rewrite_stylesheet_sources( text, "ui/main.nui", "ui/main.nui", moves ) ==
           "<!-- <stylesheet src='a&amp;b.nss'/> -->\n<stylesheet src='../styles/a&amp;b.nss'/>\n<stylesheet src=other.nss/>\n<box class=\"a&amp;b.nss\"/>\n" );
    // .nui が動いた: 引用符の無い値は引用符で囲む
    CHECK( editor::rewrite_stylesheet_sources( "<stylesheet src=other.nss/>", "ui/main.nui", "menus/main.nui", {} ) == "<stylesheet src=\"../ui/other.nss\"/>" );
    // <stylesheet> が無ければ読まない
    CHECK( editor::rewrite_stylesheet_sources( "<box/>", "ui/main.nui", "x/main.nui", {} ) == "<box/>" );
}

TEST_CASE( "フォルダ: 作る(空いている名前)・名前を変える(中を指す <stylesheet src> も)・消す" )
{
    temp_folder root;
    auto made = editor::create_asset_folder( root.path(), "" );
    REQUIRE( made );
    CHECK( made.value() == "new_folder" );
    auto second = editor::create_asset_folder( root.path(), "" );
    REQUIRE( second );
    CHECK( second.value() == "new_folder_2" );
    auto inner = editor::create_asset_folder( root.path(), "new_folder" );
    REQUIRE( inner );
    CHECK( inner.value() == "new_folder/new_folder" );

    REQUIRE( editor::create_new_asset( root.path(), "new_folder/new_folder", kind( "ui" ) ) );
    std::filesystem::create_directories( root.path() / "menus" );
    std::ofstream( root.path() / "menus" / "pause.nui", std::ios::binary ) << "<stylesheet src=\"../new_folder/new_folder/new_ui.nss\"/>\n<box/>\n";

    auto renamed = editor::rename_asset_folder( root.path(), "new_folder", "screens" );
    REQUIRE( renamed );
    CHECK( renamed.value().moves.size() == 2 );
    CHECK( std::filesystem::exists( root.path() / "screens" / "new_folder" / "new_ui.nui.nmeta" ) );
    CHECK_FALSE( std::filesystem::exists( root.path() / "new_folder" ) );
    CHECK( read_text( root.path() / "menus" / "pause.nui" ) == "<stylesheet src=\"../screens/new_folder/new_ui.nss\"/>\n<box/>\n" );
    CHECK( read_text( root.path() / "screens" / "new_folder" / "new_ui.nui" ).find( "<stylesheet src=\"new_ui.nss\"/>" ) != std::string::npos );   // 同じフォルダのまま

    CHECK_FALSE( editor::rename_asset_folder( root.path(), "screens", "new_folder_2" ) );   // 同じ名前がある
    CHECK_FALSE( editor::rename_asset_folder( root.path(), "screens", "a/b" ) );
    CHECK_FALSE( editor::rename_asset_folder( root.path(), "", "x" ) );                       // ルートは変えない
}

TEST_CASE( "assets_panel: 名前の変更(下のフィールド、F2)・削除(確認しない)。タブで開いているものは名前を変えない" )
{
    temp_folder cooked;
    temp_folder root;
    const std::string manifest = std::format( "{}\tmesh\tbox.nmesh\tmodels/box.glb\n", guid{ 9, 1 }.to_string() );
    cooked.write( "asset_manifest.txt", std::as_bytes( std::span( manifest ) ) );
    std::filesystem::create_directories( root.path() / "models" );
    std::ofstream( root.path() / "models" / "box.glb" ) << "x";
    std::ofstream( root.path() / "models" / "box.glb.nmeta" ) << "guid = " << guid{ 9, 1 }.to_string() << "\n";
    const asset::asset_database database = asset::asset_database::load( cooked.path() ).value();

    ui::text_system text;
    editor::text_catalog texts;
    editor::add_editor_texts( texts );
    fake_clipboard clipboard;
    editor::selection selected;
    bool open_in_tab = false;
    pinning_workspace tabs{ open_in_tab };
    temp_folder trash;
    auto shell = std::make_unique<editor::editor_shell>( text, texts, std::filesystem::path() );
    auto panel = std::make_unique<editor::assets_panel>( editor::assets_context{ .doc = shell->doc(),
                                                                                 .input = shell->input(),
                                                                                 .root = shell->root(),
                                                                                 .content = shell->panel_content( editor::panels::assets ),
                                                                                 .texts = texts,
                                                                                 .assets = &database,
                                                                                 .clipboard = &clipboard,
                                                                                 .source_root = root.path(),
                                                                                 .workspace = &tabs,
                                                                                 .trash_root = trash.path() } );
    const auto frame = [ & ]( const platform::input_state& input ) {
        shell->begin_frame( input, 0.016f );
        panel->process( { .raw = input, .input = shell->layer_input(), .delta_time = 0.016f, .selected = selected } );
        shell->end_frame( glm::vec2( 1200.0f, 800.0f ), 1.0f, {} );
    };
    const auto idle = [ & ] { frame( at( glm::vec2( -10.0f ) ) ); };
    for( int i = 0; i < 3; ++i )
    {
        idle();
    }
    shell->show_panel( editor::panels::assets );
    idle();
    idle();
    const auto row_of = [ & ]( std::string_view source ) -> std::optional<u32> {
        for( u32 i = 0; i < panel->rows().size(); ++i )
        {
            if( panel->rows()[ i ].entry != nullptr && panel->rows()[ i ].entry->source == source )
            {
                return i;
            }
        }
        return std::nullopt;
    };
    panel->set_view( editor::asset_view::icons );   // セル: 今いるフォルダの中身
    panel->open_folder( "models" );
    idle();
    idle();
    const std::optional<u32> box = row_of( "models/box.glb" );
    REQUIRE( box );
    const asset::asset_entry& entry = *panel->rows()[ *box ].entry;

    // タブで開いている間は変えない
    open_in_tab = true;
    CHECK_FALSE( panel->rename( entry, "crate.glb" ) );
    open_in_tab = false;

    // 下のフィールドで変える
    panel->begin_rename( entry );
    idle();
    REQUIRE( panel->rename_field() != nullptr );
    CHECK( panel->rename_field()->text() == "box.glb" );
    CHECK( panel->rename_field()->selected_text() == "box" );   // 拡張子の前まで
    frame( with_text( at( glm::vec2( -10.0f ) ), "crate" ) );
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::enter ) );
    idle();
    CHECK( panel->rename_field() == nullptr );
    CHECK( std::filesystem::exists( root.path() / "models" / "crate.glb" ) );
    CHECK( std::filesystem::exists( root.path() / "models" / "crate.glb.nmeta" ) );
    CHECK_FALSE( row_of( "models/box.glb" ) );
    const std::optional<u32> crate = row_of( "models/crate.glb" );
    REQUIRE( crate );
    CHECK( panel->rows()[ *crate ].entry->id == ( guid{ 9, 1 } ) );
    CHECK( panel->selected() == crate );

    // Esc でやめる
    panel->begin_rename( *panel->rows()[ *crate ].entry );
    idle();
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::escape ) );
    idle();
    CHECK( panel->rename_field() == nullptr );
    CHECK( row_of( "models/crate.glb" ) );

    // 右クリック → 削除: 確認せずに消す(元に戻せる)
    const ui::rect r = shell->doc().bounds( panel->row_node( *row_of( "models/crate.glb" ) ) );
    frame( right_click_at( ( r.min + r.max ) * 0.5f ) );
    REQUIRE( panel->menu().is_open() );
    idle();
    idle();
    const ui::node item = menu_row_labeled( panel->menu(), 0, texts( "assets.remove" ) );
    REQUIRE( item.valid() );
    frame( click_at( menu_row_center( panel->menu(), item ) ) );
    idle();
    CHECK_FALSE( std::filesystem::exists( root.path() / "models" / "crate.glb" ) );
    CHECK_FALSE( std::filesystem::exists( root.path() / "models" / "crate.glb.nmeta" ) );
    CHECK_FALSE( row_of( "models/crate.glb" ) );
    panel.reset();
    shell.reset();
}

TEST_CASE( "assets_panel: フォルダを作って名前を付け、アセットをドラッグで入れ、名前を変えて削除する" )
{
    temp_folder cooked;
    temp_folder root;
    temp_folder trash;
    const std::string manifest = std::format( "{}\tmesh\tbox.nmesh\tmodels/box.glb\n", guid{ 9, 1 }.to_string() );
    cooked.write( "asset_manifest.txt", std::as_bytes( std::span( manifest ) ) );
    std::filesystem::create_directories( root.path() / "models" );
    std::ofstream( root.path() / "models" / "box.glb", std::ios::binary ) << "x";
    std::ofstream( root.path() / "models" / "box.glb.nmeta", std::ios::binary ) << "guid = " << guid{ 9, 1 }.to_string() << "\n";
    const asset::asset_database database = asset::asset_database::load( cooked.path() ).value();

    ui::text_system text;
    editor::text_catalog texts;
    editor::add_editor_texts( texts );
    fake_clipboard clipboard;
    editor::selection selected;
    bool open_in_tab = false;
    pinning_workspace tabs{ open_in_tab };
    auto shell = std::make_unique<editor::editor_shell>( text, texts, std::filesystem::path() );
    auto panel = std::make_unique<editor::assets_panel>( editor::assets_context{ .doc = shell->doc(),
                                                                                 .input = shell->input(),
                                                                                 .root = shell->root(),
                                                                                 .content = shell->panel_content( editor::panels::assets ),
                                                                                 .texts = texts,
                                                                                 .assets = &database,
                                                                                 .clipboard = &clipboard,
                                                                                 .source_root = root.path(),
                                                                                 .workspace = &tabs,
                                                                                 .trash_root = trash.path() / "editor_trash" } );
    const auto frame = [ & ]( const platform::input_state& input ) {
        shell->begin_frame( input, 0.016f );
        panel->process( { .raw = input, .input = shell->layer_input(), .delta_time = 0.016f, .selected = selected } );
        shell->end_frame( glm::vec2( 1200.0f, 800.0f ), 1.0f, {} );
    };
    const auto idle = [ & ] { frame( at( glm::vec2( -10.0f ) ) ); };
    const auto wait = [ & ] {
        for( int i = 0; i < 40; ++i )
        {
            idle();   // ダブルクリックにならないように
        }
    };
    for( int i = 0; i < 3; ++i )
    {
        idle();
    }
    shell->show_panel( editor::panels::assets );
    idle();
    idle();
    const auto row_of = [ & ]( std::string_view source, bool folder ) -> std::optional<u32> {
        for( u32 i = 0; i < panel->rows().size(); ++i )
        {
            const editor::asset_row& row = panel->rows()[ i ];
            if( folder ? row.entry == nullptr && row.folder == source : row.entry != nullptr && row.entry->source == source )
            {
                return i;
            }
        }
        return std::nullopt;
    };
    const auto center_of = [ & ]( u32 index ) {
        const ui::rect r = shell->doc().bounds( panel->row_node( index ) );
        return ( r.min + r.max ) * 0.5f;
    };
    panel->set_view( editor::asset_view::icons );
    panel->open_folder( "models" );
    idle();
    idle();

    // 作る: 続けて名前のフィールドが出る
    REQUIRE( panel->create_folder( "models" ) );
    idle();
    REQUIRE( panel->rename_field() != nullptr );
    CHECK( panel->rename_field()->text() == "new_folder" );
    frame( with_text( at( glm::vec2( -10.0f ) ), "props" ) );
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::enter ) );
    idle();
    CHECK( panel->rename_field() == nullptr );
    CHECK( std::filesystem::is_directory( root.path() / "models" / "props" ) );
    CHECK_FALSE( std::filesystem::exists( root.path() / "models" / "new_folder" ) );
    REQUIRE( row_of( "models/props", true ) );

    // ドラッグしてフォルダの上で離すと動かす(シーンへ落とす頼みは出さない)
    wait();
    const glm::vec2 box = center_of( *row_of( "models/box.glb", false ) );
    const glm::vec2 props = center_of( *row_of( "models/props", true ) );
    frame( press_at( box ) );
    frame( held_at( box + glm::vec2( 0.0f, 10.0f ) ) );
    frame( held_at( props ) );
    REQUIRE( panel->dragging() != nullptr );
    frame( release_at( props ) );
    CHECK( panel->requests().empty() );
    CHECK( panel->dragging() == nullptr );
    CHECK( std::filesystem::exists( root.path() / "models" / "props" / "box.glb" ) );
    CHECK( std::filesystem::exists( root.path() / "models" / "props" / "box.glb.nmeta" ) );
    CHECK_FALSE( std::filesystem::exists( root.path() / "models" / "box.glb" ) );
    idle();
    CHECK_FALSE( row_of( "models/box.glb", false ) );
    panel->open_folder( "models/props" );
    idle();
    const std::optional<u32> moved = row_of( "models/props/box.glb", false );
    REQUIRE( moved );
    CHECK( panel->rows()[ *moved ].entry->id == ( guid{ 9, 1 } ) );

    // フォルダの名前を変える: 中のアセットも新しい場所に。タブで開いているものがあれば変えない
    open_in_tab = true;
    CHECK_FALSE( panel->rename_folder( "models/props", "things" ) );
    open_in_tab = false;
    panel->begin_rename_folder( "models/props" );
    idle();
    REQUIRE( panel->rename_field() != nullptr );
    CHECK( panel->rename_field()->text() == "props" );
    frame( with_text( at( glm::vec2( -10.0f ) ), "things" ) );
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::enter ) );
    idle();
    CHECK( std::filesystem::exists( root.path() / "models" / "things" / "box.glb" ) );
    CHECK( panel->current_folder() == "models/things" );
    CHECK( row_of( "models/things/box.glb", false ) );
    panel->open_folder( "models" );
    idle();
    CHECK_FALSE( row_of( "models/props", true ) );
    REQUIRE( row_of( "models/things", true ) );

    // 右クリック → 削除: 中のファイルの数を出して確認する
    wait();
    frame( right_click_at( center_of( *row_of( "models/things", true ) ) ) );
    REQUIRE( panel->menu().is_open() );
    idle();
    idle();
    const ui::node remove_row = menu_row_labeled( panel->menu(), 0, texts( "assets.remove" ) );
    REQUIRE( remove_row.valid() );
    frame( click_at( menu_row_center( panel->menu(), remove_row ) ) );
    idle();
    CHECK_FALSE( std::filesystem::exists( root.path() / "models" / "things" ) );
    CHECK_FALSE( row_of( "models/things", true ) );
    CHECK( std::filesystem::is_directory( root.path() / "models" ) );

    // 元に戻す: フォルダと中身が戻り、次のフレームにそれを選ぶ
    REQUIRE( panel->history().can_undo() );
    CHECK( panel->history().undo_name() == texts.format( "assets.undo_remove_folder", "models/things" ) );
    panel->history().undo();
    idle();
    CHECK( std::filesystem::exists( root.path() / "models" / "things" / "box.glb.nmeta" ) );
    const std::optional<u32> restored = row_of( "models/things", true );
    REQUIRE( restored );
    CHECK( panel->selected() == restored );
    panel->history().undo();   // フォルダの名前の変更
    idle();
    CHECK( std::filesystem::exists( root.path() / "models" / "props" / "box.glb" ) );

    // セルでフォルダの中に作って元に戻すと、そのフォルダにいたまま。やり直すと戻ってきたものを選ぶ
    panel->open_folder( "models/props" );
    idle();
    const std::size_t pipeline = static_cast<std::size_t>( &kind( "pipeline" ) - editor::new_asset_kinds().data() );
    panel->create( "models/props", pipeline );
    idle();
    REQUIRE( std::filesystem::exists( root.path() / "models" / "props" / "new_pipeline.nrp" ) );
    panel->history().undo();
    idle();
    CHECK_FALSE( std::filesystem::exists( root.path() / "models" / "props" / "new_pipeline.nrp" ) );
    CHECK( panel->current_folder() == "models/props" );
    CHECK( row_of( "models/props/box.glb", false ) );
    panel->history().redo();
    idle();
    CHECK( panel->current_folder() == "models/props" );
    const std::optional<u32> again = row_of( "models/props/new_pipeline.nrp", false );
    REQUIRE( again );
    CHECK( panel->selected() == again );

    // ドラッグの途中で無くなったら、ドラッグはやめる(落とす頼みも出さない)
    wait();
    const glm::vec2 nrp = center_of( *again );
    frame( press_at( nrp ) );
    frame( held_at( nrp + glm::vec2( 0.0f, 10.0f ) ) );
    frame( held_at( glm::vec2( 300.0f, 700.0f ) ) );
    REQUIRE( panel->dragging() != nullptr );
    REQUIRE( panel->remove( *panel->dragging() ) );
    CHECK( panel->dragging() == nullptr );
    frame( held_at( glm::vec2( 300.0f, 700.0f ) ) );
    frame( release_at( glm::vec2( 300.0f, 700.0f ) ) );
    CHECK( panel->requests().empty() );
    panel.reset();
    CHECK_FALSE( std::filesystem::exists( trash.path() / "editor_trash" ) );   // 閉じると退避した分は消える
    shell.reset();
}


TEST_CASE( "create_new_asset: 失敗は asset_files と同じ形(種類と対象の名前)" )
{
    const auto made = editor::create_new_asset( {}, "ui", kind( "ui" ) );
    REQUIRE_FALSE( made );
    CHECK( editor::asset_file_error_of( made.error() ) == editor::asset_file_error::no_source_root );
}

#include "editor/stylesheet_index.h"

TEST_CASE( "stylesheet_index: 時刻の変わった .nui だけ読み直し、動いた .nss を指すものと動いた .nui を直す先にする" )
{
    temp_folder root;
    std::filesystem::create_directories( root.path() / "ui" );
    std::ofstream( root.path() / "ui" / "a.nui", std::ios::binary ) << "<stylesheet src='a.nss'/><box/>";
    std::ofstream( root.path() / "ui" / "b.nui", std::ios::binary ) << "<stylesheet src='b.nss'/><box/>";
    std::ofstream( root.path() / "ui" / "plain.nui", std::ios::binary ) << "<box/>";
    std::ofstream( root.path() / "ui" / "a.nss", std::ios::binary ) << "";
    std::ofstream( root.path() / "ui" / "b.nss", std::ios::binary ) << "";
    editor::stylesheet_index index( root.path() );
    CHECK( index.referencing( { { "ui/a.nss", "x/a.nss" } } ) == std::vector<std::string>{ "ui/a.nui" } );
    CHECK( index.reads() == 3 );
    CHECK( index.referencing( { { "ui/b.nss", "x/b.nss" } } ) == std::vector<std::string>{ "ui/b.nui" } );
    CHECK( index.reads() == 3 );   // 変わっていなければ読まない

    // 実際に動かす: 動いた .nss を指すものだけ読んで書き換える
    auto moved = editor::relocate_asset_file( root.path(), "ui/a.nss", "themes/a.nss", &index );
    REQUIRE( moved );
    CHECK( moved.value().rewritten == std::vector<std::string>{ "ui/a.nui" } );
    CHECK( read_text( root.path() / "ui" / "a.nui" ) == "<stylesheet src='../themes/a.nss'/><box/>" );
    // .nui を動かす: 覚えを移すので読み直さず、自分を直す先にする
    const std::size_t before = index.reads();
    auto again = editor::relocate_asset_file( root.path(), "ui/b.nui", "menus/b.nui", &index );
    REQUIRE( again );
    CHECK( read_text( root.path() / "menus" / "b.nui" ) == "<stylesheet src='../ui/b.nss'/><box/>" );
    CHECK( index.reads() == before + 1 );   // 書き換えた b.nui を覚え直しただけ
}

TEST_CASE( "assets_panel: Ctrl・Shift+クリックと Ctrl+A でいくつも選び、Delete でまとめて削除(元に戻すは 1 回)、ドラッグでまとめて動かす" )
{
    temp_folder cooked;
    temp_folder root;
    temp_folder trash;
    std::string manifest;
    const std::array<std::string_view, 5> sources{ "models/a.glb", "models/b.glb", "models/c.glb", "models/props/x.glb", "models/other/y.glb" };
    for( u64 i = 0; i < sources.size(); ++i )
    {
        manifest += std::format( "{}\tmesh\tm{}.nmesh\t{}\n", guid{ 8, i + 1 }.to_string(), i, sources[ i ] );
        std::filesystem::create_directories( ( root.path() / sources[ i ] ).parent_path() );
        std::ofstream( root.path() / sources[ i ], std::ios::binary ) << "x";
    }
    cooked.write( "asset_manifest.txt", std::as_bytes( std::span( manifest ) ) );
    const asset::asset_database database = asset::asset_database::load( cooked.path() ).value();

    ui::text_system text;
    editor::text_catalog texts;
    editor::add_editor_texts( texts );
    fake_clipboard clipboard;
    editor::selection selected;
    auto shell = std::make_unique<editor::editor_shell>( text, texts, std::filesystem::path() );
    auto panel = std::make_unique<editor::assets_panel>( editor::assets_context{ .doc = shell->doc(),
                                                                                 .input = shell->input(),
                                                                                 .root = shell->root(),
                                                                                 .content = shell->panel_content( editor::panels::assets ),
                                                                                 .texts = texts,
                                                                                 .assets = &database,
                                                                                 .clipboard = &clipboard,
                                                                                 .source_root = root.path(),
                                                                                 .trash_root = trash.path() / "t",
                                                                                 .view = editor::asset_view::icons } );
    const auto frame = [ & ]( const platform::input_state& input ) {
        shell->begin_frame( input, 0.016f );
        panel->process( { .raw = input, .input = shell->layer_input(), .delta_time = 0.016f, .selected = selected } );
        shell->end_frame( glm::vec2( 1200.0f, 800.0f ), 1.0f, {} );
    };
    const auto idle = [ & ] { frame( at( glm::vec2( -10.0f ) ) ); };
    const auto wait = [ & ] {
        for( int i = 0; i < 40; ++i )
        {
            idle();
        }
    };
    for( int i = 0; i < 3; ++i )
    {
        idle();
    }
    shell->show_panel( editor::panels::assets );
    panel->open_folder( "models" );
    idle();
    idle();
    const auto center_of = [ & ]( std::string_view path, bool folder ) {
        for( u32 i = 0; i < panel->rows().size(); ++i )
        {
            const editor::asset_row& r = panel->rows()[ i ];
            if( folder ? r.entry == nullptr && r.folder == path : r.entry != nullptr && r.entry->source == path )
            {
                const ui::rect b = shell->doc().bounds( panel->row_node( i ) );
                return ( b.min + b.max ) * 0.5f;
            }
        }
        FAIL( "行がありません" );
        return glm::vec2( 0.0f );
    };
    const auto with = []( platform::input_state s, platform::key k ) {
        s.keys_down.set( static_cast<u8>( k ) );
        return s;
    };
    const auto chosen = [ & ] {
        std::vector<std::string> out;
        for( const editor::asset_item& item : panel->list().selection() )
        {
            out.push_back( item.path );
        }
        std::ranges::sort( out );
        return out;
    };

    frame( click_at( center_of( "models/a.glb", false ) ) );
    wait();
    frame( with( click_at( center_of( "models/c.glb", false ) ), platform::key::control ) );   // 足す
    CHECK( chosen() == std::vector<std::string>{ "models/a.glb", "models/c.glb" } );
    wait();
    frame( with( click_at( center_of( "models/a.glb", false ) ), platform::key::control ) );   // 外す
    CHECK( chosen() == std::vector<std::string>{ "models/c.glb" } );
    wait();
    frame( click_at( center_of( "models/c.glb", false ) ) );   // 起点(Ctrl+クリックで外したものも起点になる。Windows と同じ)
    wait();
    frame( with( click_at( center_of( "models/a.glb", false ) ), platform::key::shift ) );   // c から a まで
    CHECK( chosen() == std::vector<std::string>{ "models/a.glb", "models/b.glb", "models/c.glb" } );
    CHECK( shell->doc().text( panel->info() ) == texts.format( "assets.selected_count", 3 ) );

    // 選んでいるものをドラッグしてフォルダで離すと、まとめて動かす
    wait();
    const glm::vec2 from = center_of( "models/b.glb", false );
    const glm::vec2 props = center_of( "models/props", true );
    frame( press_at( from ) );
    frame( held_at( from + glm::vec2( 0.0f, 10.0f ) ) );
    frame( held_at( props ) );
    REQUIRE( panel->dragging() != nullptr );
    frame( release_at( props ) );
    idle();
    CHECK( std::filesystem::exists( root.path() / "models" / "props" / "a.glb" ) );
    CHECK( std::filesystem::exists( root.path() / "models" / "props" / "c.glb" ) );
    CHECK( panel->history().undo_name() == texts.format( "assets.undo_move_many", 3, "models/props" ) );
    panel->history().undo();
    idle();
    CHECK( std::filesystem::exists( root.path() / "models" / "a.glb" ) );

    // Ctrl+A → Delete: まとめて削除(元に戻すは 1 回)
    wait();
    frame( click_at( center_of( "models/a.glb", false ) ) );   // パネルを押したことにする
    platform::input_state select_all = at( glm::vec2( -10.0f ) );
    select_all.text_events.push_back( { .type = platform::text_event::kind::key, .pressed_key = platform::key::a, .control = true } );
    frame( select_all );
    CHECK( panel->list().selection().size() == 5 );   // 子フォルダ 2 つと 3 つ
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::delete_key ) );
    idle();
    CHECK_FALSE( std::filesystem::exists( root.path() / "models" / "a.glb" ) );
    CHECK_FALSE( std::filesystem::exists( root.path() / "models" / "props" ) );
    CHECK( panel->history().undo_name() == texts.format( "assets.undo_remove_many", 5 ) );
    panel->history().undo();
    idle();
    CHECK( std::filesystem::exists( root.path() / "models" / "a.glb" ) );
    CHECK( std::filesystem::exists( root.path() / "models" / "props" / "x.glb" ) );

    // フォルダもドラッグで動かせる(中身ごと)
    wait();
    frame( click_at( center_of( "models/a.glb", false ) ) );   // 選び直す(props は選んでいない)
    wait();
    const glm::vec2 folder_from = center_of( "models/props", true );
    const glm::vec2 other = center_of( "models/other", true );
    frame( press_at( folder_from ) );
    frame( held_at( folder_from + glm::vec2( 0.0f, 10.0f ) ) );
    frame( held_at( other ) );
    CHECK( panel->dragging() == nullptr );   // フォルダはシーンに落とさない
    frame( release_at( other ) );
    idle();
    CHECK( std::filesystem::exists( root.path() / "models" / "other" / "props" / "x.glb" ) );
    CHECK( panel->requests().empty() );
    CHECK( panel->history().undo_name() == texts.format( "assets.undo_move", "models/props", "models/other/props" ) );
    panel->history().undo();
    idle();
    CHECK( std::filesystem::exists( root.path() / "models" / "props" / "x.glb" ) );
    panel.reset();
    shell.reset();
}
