// ゲームのプロジェクト(ne/project/project.h): 雛形の書き出し、プロジェクトの読み込み、アイコン(ne/project/icon.h)

#include "ne/asset/runtime_settings_file.h"
#include "ne/core/guid.h"
#include "ne/core/language_catalog.h"
#include "ne/core/utf8.h"
#include "ne/project/build.h"
#include "ne/project/icon.h"
#include "ne/project/ide.h"
#include "ne/project/project.h"
#include "ne/project/recent.h"
#include "support/read_file.h"
#include "support/temp_folder.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <chrono>
#include <optional>
#include <string>
#include <thread>
#include <variant>

using namespace ne;

namespace
{
    using test::read_text;

    const project::engine_source local_ne = project::engine_folder{ .folder = "/src/ne" };
    const project::messages english;   // 文の言語(英語。日本語を確かめるところは project::messages( "ja" ))

    // ne_fetch_catalog_fonts() が取るもの(表のフォントとライセンス)の代わり(中身はファイルの名前)
    const std::filesystem::path& fake_fonts()
    {
        static const test::temp_folder folder( "project_fonts" );
        static const bool written = [] {
            for( const catalog_font& font : catalog_fonts() )
            {
                std::ofstream( folder / utf8_to_path( font.file ), std::ios::binary ) << font.file;
                std::ofstream( folder / utf8_to_path( license_file_name( font ) ), std::ios::binary ) << "OFL";
            }
            return true;
        }();
        (void)written;
        return folder.path();
    }
}

TEST_CASE( "project::valid_name: 英字で始まり、英数字・_・- だけ" )
{
    CHECK( project::valid_name( "hello" ) );
    CHECK( project::valid_name( "My_Game-2" ) );
    CHECK_FALSE( project::valid_name( "" ) );
    CHECK_FALSE( project::valid_name( "2game" ) );
    CHECK_FALSE( project::valid_name( "my game" ) );
    CHECK_FALSE( project::valid_name( "ゲーム" ) );
}

TEST_CASE( "project::create: 雛形を書き出し、名前と ne の入れ方を置き換える。open() で読める" )
{
    const test::temp_folder temp( "project" );
    const std::filesystem::path folder = temp.path() / "hello";
    REQUIRE( project::create( folder, { .name = "hello", .engine = local_ne }, "0.1.0", fake_fonts(), english ) );

    for( const project::template_file& file : project::templates() )
    {
        CAPTURE( file.path );
        if( file.path.starts_with( "assets/strings/" ) && file.path != "assets/strings/en.ntxt" )
        {
            continue;   // UI の文字の表は対応する言語(en)のものだけ
        }
        const std::filesystem::path path = folder / std::string( file.path );
        REQUIRE( std::filesystem::exists( path ) );
        CHECK( read_text( path ).find( "{{" ) == std::string::npos );   // 置き換え残しが無い
    }
    const std::string cmake = read_text( folder / "CMakeLists.txt" );
    CHECK( cmake.find( "project( hello LANGUAGES CXX )" ) != std::string::npos );
    CHECK( cmake.find( "FetchContent_Declare( ne SOURCE_DIR \"/src/ne\" )" ) != std::string::npos );
    CHECK( cmake.find( "ne_add_assets( hello_assets SOURCE_ROOT assets DIRECTORY CODE src )" ) != std::string::npos );
    CHECK( read_text( folder / "src" / "game.cpp" ).find( ".title = \"hello\"" ) != std::string::npos );
    CHECK( read_text( folder / "src" / "main.cpp" ).find( "ne::app::run( game::runtime_desc()" ) != std::string::npos );
    CHECK( read_text( folder / "editor" / "main.cpp" ).find( "ne::editor::run_editor( game::runtime_desc()" ) != std::string::npos );
    CHECK( read_text( folder / "editor" / "main.cpp" ).find( ".scene_file = game::scene_file" ) != std::string::npos );
    CHECK( read_text( folder / "src" / "main.cpp" ).find( "build_scene" ) == std::string::npos );   // シーンはファイルだけ
    CHECK( read_text( folder / "src" / "game.cpp" ).find( "ne::app::load_runtime_pipeline()" ) != std::string::npos );   // 描き方はランタイム設定
    CHECK( read_text( folder / "src" / "game.cpp" ).find( "ne::app::game_input::create( rt )" ) != std::string::npos );   // 入力もランタイム設定
    CHECK( read_text( folder / "src" / "main.cpp" ).find( "ne::app::load_scene( rt, game::scene_file )" ) != std::string::npos );
    CHECK( cmake.find( "ne_deploy_editor( hello_editor SOURCE_ASSETS assets CODE src )" ) != std::string::npos );
    CHECK( cmake.find( "add_library( hello_game STATIC" ) != std::string::npos );
    CHECK( cmake.find( "target_link_libraries( hello PRIVATE hello_game )" ) != std::string::npos );   // ゲームはエディタをリンクしない
    CHECK( cmake.find( "target_link_libraries( hello_editor PRIVATE hello_game ne::editor )" ) != std::string::npos );
    CHECK( cmake.find( "ne_project_executable( hello_editor EDITOR )" ) != std::string::npos );
    CHECK( std::filesystem::exists( folder / "assets" / "models" / "cube.gltf" ) );
    // シーンの雛形: 箱と床のメッシュは cube.gltf(メタファイルの GUID がメッシュ。プロジェクトごとに新しい GUID)。
    // モデルのマテリアルのスロットの既定は雛形の .nmat(メタファイルの GUID)
    const auto guid_in = []( const std::string& meta ) {
        const std::size_t at = meta.find( "guid = " );
        return at != std::string::npos ? meta.substr( at + 7, 32 ) : std::string();
    };
    const std::string meta = read_text( folder / "assets" / "models" / "cube.gltf.nmeta" );
    const std::string cube = guid_in( meta );
    CHECK( guid::parse( cube ) );
    const std::string material = guid_in( read_text( folder / "assets" / "models" / "Materials" / "cube.nmat.nmeta" ) );
    CHECK( guid::parse( material ) );
    CHECK( meta.find( "material.cube = " + material ) != std::string::npos );
    const std::string scene_text = read_text( folder / "assets" / "scenes" / "main.nscene" );
    const std::string mesh = "\"mesh\": \"" + cube + "\"";
    REQUIRE( scene_text.find( mesh ) != std::string::npos );
    CHECK( scene_text.find( mesh, scene_text.find( mesh ) + 1 ) != std::string::npos );   // 箱と床
    CHECK( scene_text.find( "\"prefab\"" ) == std::string::npos );
    REQUIRE( project::create( temp.path() / "other", { .name = "other", .engine = local_ne }, "0.1.0", fake_fonts(), english ) );
    CHECK( read_text( temp.path() / "other" / "assets" / "models" / "cube.gltf.nmeta" ).find( cube ) == std::string::npos );
    CHECK( read_text( folder / "assets" / "ui" / "main.nui" ).find( "<stylesheet src=\"main.nss\"/>" ) != std::string::npos );   // UI の見本
    CHECK( read_text( folder / "assets" / "ui" / "main.nui" ).find( ">hello</text>" ) != std::string::npos );
    CHECK( std::filesystem::exists( folder / "assets" / "ui" / "main.nss" ) );
    CHECK( read_text( folder / "assets" / "pipelines" / "game.nrp" ).find( "lighting       lighting       ne.lighting" ) != std::string::npos );   // 標準の描き方
    // ランタイム設定: パイプラインのメタファイルの GUID を指す
    const std::string pipeline_meta = read_text( folder / "assets" / "pipelines" / "game.nrp.nmeta" );
    const std::size_t pipeline_at = pipeline_meta.find( "guid = " );
    REQUIRE( pipeline_at != std::string::npos );
    const std::optional<guid> pipeline = guid::parse( pipeline_meta.substr( pipeline_at + 7, 32 ) );
    REQUIRE( pipeline );
    const auto runtime = asset::parse_runtime_settings( read_text( folder / "assets" / "runtime.nrs" ) );
    REQUIRE( runtime );
    CHECK( runtime->pipeline == *pipeline );
    const std::string input_meta = read_text( folder / "assets" / "input" / "game.ninput.nmeta" );   // 入力の割り当ても指す
    const std::size_t input_at = input_meta.find( "guid = " );
    REQUIRE( input_at != std::string::npos );
    CHECK( guid::parse( input_meta.substr( input_at + 7, 32 ) ) == runtime->input );
    CHECK( input_meta.find( "type = input" ) != std::string::npos );
    CHECK( read_text( folder / "assets" / "runtime.nrs.nmeta" ).find( "type = runtime_settings" ) != std::string::npos );
    CHECK( std::filesystem::exists( folder / "assets" / "fonts" / "NotoSans.ttf" ) );   // 既定は en(Noto Sans だけ)
    CHECK( std::filesystem::exists( folder / "assets" / "fonts" / "NotoSans.OFL.txt" ) );
    CHECK_FALSE( std::filesystem::exists( folder / "assets" / "fonts" / "NotoSansJP.ttf" ) );
    CHECK( read_text( folder / "assets" / "fonts" / "NotoSans.ttf" ) == "NotoSans.ttf" );
    CHECK( read_text( folder / "project.nproj" ).find( "languages = en" ) != std::string::npos );
    CHECK( read_text( folder / "src" / "game.h" ).find( "languages[] = { \"en\" };" ) != std::string::npos );
    CHECK( std::filesystem::exists( folder / "assets" / "strings" / "en.ntxt" ) );   // 対応する言語の UI の文字の表だけ
    CHECK_FALSE( std::filesystem::exists( folder / "assets" / "strings" / "ja.ntxt" ) );
    CHECK( std::filesystem::exists( folder / "CMakePresets.json" ) );
    CHECK( std::filesystem::exists( folder / ".gitignore" ) );

    const auto opened = project::open( folder, english );
    REQUIRE( opened );
    CHECK( opened.value().name == "hello" );
    CHECK( opened.value().engine_version == "0.1.0" );
    CHECK( opened.value().languages == std::vector<std::string>{ "en" } );
    CHECK( opened.value().modules.empty() );   // 追加モジュールは選ばなければ無し(行も残らない)
    CHECK( read_text( folder / "src" / "game.cpp" ).find( "desc.modules.push_back" ) == std::string::npos );
    CHECK( cmake.find( "target_link_libraries( hello_game PUBLIC ne::ne )" ) != std::string::npos );
    CHECK( project::build_folder( opened.value(), project::configuration::debug ) == folder / "out" / "build" / "windows-debug" );
    CHECK( project::build_folder( opened.value(), project::configuration::release ) == folder / "out" / "build" / "windows-release" );
    CHECK( cmake.find( "ne_project_executable( hello )" ) != std::string::npos );
    CHECK( cmake.find( "ne_add_icon( hello icon/app.ico )" ) != std::string::npos );
    // アイコン: 選ばなければ ne の既定のもの
    const std::string icon = read_text( folder / "icon" / "app.ico" );
    const auto expected = project::default_icon();
    CHECK( icon == std::string( reinterpret_cast<const char*>( expected.data() ), expected.size() ) );
    CHECK( opened.value().icon == folder / "icon" / "app.ico" );
}

TEST_CASE( "project::executable_path: CMake が書き出した記録を読む" )
{
    const test::temp_folder temp( "project" );
    const project::project_info info{ .folder = temp.path(), .name = "hello" };
    CHECK_FALSE( project::executable_path( info, project::configuration::debug ) );   // まだ構成していない

    const std::filesystem::path record = project::build_folder( info, project::configuration::debug ) / "ne_project" / "Debug" / "executable.txt";
    std::filesystem::create_directories( record.parent_path() );
    std::ofstream( record, std::ios::binary ) << "C:/games/ゲーム/bin/hello.exe";
    const auto exe = project::executable_path( info, project::configuration::debug );
    REQUIRE( exe );
    CHECK( path_to_generic_utf8( exe.value() ) == "C:/games/ゲーム/bin/hello.exe" );
    CHECK_FALSE( project::executable_path( info, project::configuration::release ) );   // 構成ごとに別
    CHECK_FALSE( project::executable_path( info, project::configuration::debug, project::executable_kind::editor ) );   // エディタは別の記録
    std::ofstream( record.parent_path() / "editor_executable.txt", std::ios::binary ) << "C:/games/bin/hello_editor.exe";
    const auto editor_path = project::executable_path( info, project::configuration::debug, project::executable_kind::editor );
    REQUIRE( editor_path );
    CHECK( editor_path.value().filename() == "hello_editor.exe" );

    std::ofstream( record, std::ios::binary | std::ios::trunc ) << "  \n";
    CHECK_FALSE( project::executable_path( info, project::configuration::debug ) );   // 空
}

TEST_CASE( "project::create: Git の URL とタグで ne を入れる" )
{
    const test::temp_folder temp( "project" );
    const project::engine_source git = project::engine_git{ .repository = "https://example.com/ne.git", .tag = "v1.2.3" };
    REQUIRE( project::create( temp.path(), { .name = "game", .engine = git }, "1.2.3", fake_fonts(), english ) );
    CHECK( read_text( temp.path() / "CMakeLists.txt" ).find( "FetchContent_Declare( ne GIT_REPOSITORY https://example.com/ne.git GIT_TAG v1.2.3 GIT_SHALLOW TRUE )" ) !=
           std::string::npos );
}

TEST_CASE( "project::create: シーンのエンティティの名前は渡した言語にし、ゲームのコードも同じ名前で探す" )
{
    const test::temp_folder temp( "project" );
    const auto names_in = [ & ]( std::string_view language, const std::vector<std::string_view>& names ) {
        CAPTURE( language );
        const std::filesystem::path folder = temp.path() / std::string( language );
        REQUIRE( project::create( folder, { .name = "hello", .engine = local_ne }, "0.1.0", fake_fonts(), project::messages( language ) ) );
        const std::string scene_text = read_text( folder / "assets" / "scenes" / "main.nscene" );
        for( const std::string_view name : names )
        {
            CHECK( scene_text.find( std::format( "\"name\": {{ \"value\": \"{}\" }}", name ) ) != std::string::npos );
        }
        const std::string game = read_text( folder / "src" / "game.cpp" );
        CHECK( game.find( std::format( "find_by_name( registry, \"{}\" )", names[ 0 ] ) ) != std::string::npos );   // 箱
        CHECK( game.find( std::format( "find_by_name( registry, \"{}\" )", names[ 3 ] ) ) != std::string::npos );   // カメラ
    };
    names_in( "en", { "Box", "Floor", "Sun", "Camera" } );
    names_in( "ja", { "箱", "床", "太陽", "カメラ" } );
}

TEST_CASE( "project::create: 空でないフォルダと使えない名前は失敗して、何も書かない" )
{
    const test::temp_folder temp( "project" );
    std::ofstream( temp.path() / "mine.txt" ) << "x";
    const auto refused = project::create( temp.path(), { .name = "hello", .engine = local_ne }, "0.1.0", fake_fonts(), project::messages( "ja" ) );
    REQUIRE_FALSE( refused );
    CHECK( refused.error().message.find( "空ではありません" ) != std::string::npos );
    const auto refused_en = project::create( temp.path(), { .name = "hello", .engine = local_ne }, "0.1.0", fake_fonts(), english );
    REQUIRE_FALSE( refused_en );
    CHECK( refused_en.error().message.find( "not empty" ) != std::string::npos );
    CHECK_FALSE( std::filesystem::exists( temp.path() / "CMakeLists.txt" ) );

    const std::filesystem::path empty = temp.path() / "empty";
    std::filesystem::create_directories( empty );
    CHECK( project::create( empty, { .name = "ok", .engine = local_ne }, "0.1.0", fake_fonts(), english ) );   // 空のフォルダはよい
    CHECK_FALSE( project::create( temp.path() / "bad", { .name = "bad name", .engine = local_ne }, "0.1.0", fake_fonts(), english ) );
    CHECK_FALSE( std::filesystem::exists( temp.path() / "bad" ) );
}

TEST_CASE( "project::open: project.nproj が無いか name が正しくなければ失敗" )
{
    const test::temp_folder temp( "project" );
    CHECK_FALSE( project::open( temp.path(), english ) );
    std::ofstream( temp.path() / std::string( project::project_file_name ) ) << "# コメント\nname = bad name\n";
    CHECK_FALSE( project::open( temp.path(), english ) );
}

TEST_CASE( "project::render_template: 知っている {{…}} だけを置き換える" )
{
    project::template_guids guids;
    const std::string out = project::render_template( "{{name}} {{other}} {{ {{engine_version}} {{guid:}} {{guid:a", { .name = "a", .engine = local_ne }, "9", guids, english );
    CHECK( out == "a {{other}} {{ 9 {{guid:}} {{guid:a" );
    // 雛形の言葉は表にあるキーだけ、渡した言語で
    const project::project_desc desc{ .name = "a", .engine = local_ne };
    CHECK( project::render_template( "{{text:box}} {{text:nope}} {{text:camera}}", desc, "9", guids, project::messages( "ja" ) ) == "箱 {{text:nope}} カメラ" );
    CHECK( project::render_template( "{{text:box}}", desc, "9", guids, english ) == "Box" );
}

TEST_CASE( "project::render_template: {{guid:キー}} は同じキーなら同じ GUID(別のファイルでも)、別のキーなら別の GUID" )
{
    project::template_guids guids;
    const project::project_desc desc{ .name = "a", .engine = local_ne };
    const std::string first = project::render_template( "{{guid:x}} {{guid:y}} {{guid:x}}", desc, "9", guids, english );
    const std::string second = project::render_template( "{{guid:x}}", desc, "9", guids, english );
    REQUIRE( first.size() == 32 * 3 + 2 );
    const std::string x = first.substr( 0, 32 );
    CHECK( guid::parse( x ) );
    CHECK( first.substr( 33, 32 ) != x );
    CHECK( first.substr( 66, 32 ) == x );
    CHECK( second == x );
    project::template_guids other;
    CHECK( project::render_template( "{{guid:x}}", desc, "9", other, english ) != x );   // 別のプロジェクト
}

TEST_CASE( "project::create: フォントは対応する言語に要るものだけ。言語は表の綴りで残す。足りないか知らない言語なら何も書かない" )
{
    const test::temp_folder temp( "project" );
    project::project_desc desc{ .name = "hello", .engine = local_ne };
    desc.languages = { "ko", "fr", "zh-hans", "ko" };
    REQUIRE( project::create( temp.path() / "ko", desc, "0.1.0", fake_fonts(), english ) );
    const std::filesystem::path fonts = temp.path() / "ko" / "assets" / "fonts";
    CHECK( std::filesystem::exists( fonts / "NotoSans.ttf" ) );
    CHECK( std::filesystem::exists( fonts / "NotoSansKR.ttf" ) );
    CHECK( std::filesystem::exists( fonts / "NotoSansKR.OFL.txt" ) );
    CHECK( std::filesystem::exists( fonts / "NotoSansSC.ttf" ) );
    CHECK_FALSE( std::filesystem::exists( fonts / "NotoSansJP.ttf" ) );
    const auto opened = project::open( temp.path() / "ko", english );
    REQUIRE( opened );
    CHECK( opened.value().languages == std::vector<std::string>{ "ko", "fr", "zh-Hans" } );   // 表の綴り。同じものは 1 つ
    CHECK( read_text( temp.path() / "ko" / "src" / "game.h" ).find( "languages[] = { \"ko\", \"fr\", \"zh-Hans\" };" ) != std::string::npos );
    // UI の文字の表: 雛形に無い言語は英語の表をコピーする(英語は選んでいないので置かない)
    const std::filesystem::path strings = temp.path() / "ko" / "assets" / "strings";
    CHECK( read_text( strings / "fr.ntxt" ).starts_with( "# fr: " ) );
    CHECK( read_text( strings / "fr.ntxt" ).find( "hud.stop = Stop" ) != std::string::npos );
    CHECK( std::filesystem::exists( strings / "zh-Hans.ntxt" ) );
    CHECK_FALSE( std::filesystem::exists( strings / "en.ntxt" ) );
    CHECK_FALSE( std::filesystem::exists( strings / "ja.ntxt" ) );

    desc.languages = {};
    CHECK_FALSE( project::create( temp.path() / "none", desc, "0.1.0", fake_fonts(), english ) );   // 1 つ以上
    CHECK_FALSE( std::filesystem::exists( temp.path() / "none" ) );
    desc.languages = { "xx" };
    CHECK_FALSE( project::create( temp.path() / "xx", desc, "0.1.0", fake_fonts(), english ) );
    CHECK_FALSE( std::filesystem::exists( temp.path() / "xx" ) );
    desc.languages = { "ja" };
    CHECK_FALSE( project::create( temp.path() / "nofonts", desc, "0.1.0", temp.path() / "missing", english ) );
    CHECK_FALSE( std::filesystem::exists( temp.path() / "nofonts" ) );
}

TEST_CASE( "project::create: 選んだ追加モジュールをコードに登録し、CMake でリンクし、project.nproj に残す。要るものは足す" )
{
    const test::temp_folder temp( "project" );
    const std::filesystem::path folder = temp.path() / "mods";
    REQUIRE( project::create( folder, { .name = "mods", .engine = local_ne, .modules = { "nav", "animation" } }, "0.1.0", fake_fonts(), english ) );
    const std::string game = read_text( folder / "src" / "game.cpp" );
    CHECK( game.find( "{{" ) == std::string::npos );
    // 表の順(アニメーション・物理・ナビゲーション)。ナビゲーションは物理を要る
    const std::size_t anim_index = game.find( "#include \"ne/app/animation_module.h\"" );
    const std::size_t physics_index = game.find( "#include \"ne/app/physics_module.h\"" );
    const std::size_t nav_index = game.find( "#include \"ne/app/nav_module.h\"" );
    REQUIRE( anim_index != std::string::npos );
    REQUIRE( physics_index != std::string::npos );
    REQUIRE( nav_index != std::string::npos );
    CHECK( anim_index < physics_index );
    CHECK( physics_index < nav_index );
    CHECK( game.find( "\n        desc.modules.push_back( &ne::app::physics_module::type );" ) != std::string::npos );   // 行の字下げのまま
    CHECK( game.find( "desc.modules.push_back( &ne::app::nav_module::type );" ) != std::string::npos );
    CHECK( game.find( "desc.modules.push_back( &ne::app::animation_module::type );" ) != std::string::npos );
    CHECK( read_text( folder / "CMakeLists.txt" ).find( "target_link_libraries( mods_game PUBLIC ne::ne ne::anim ne::physics ne::nav )" ) != std::string::npos );
    const auto opened = project::open( folder, english );
    REQUIRE( opened );
    CHECK( opened.value().modules == std::vector<std::string>{ "animation", "physics", "nav" } );

    CHECK_FALSE( project::create( temp.path() / "bad", { .name = "bad", .engine = local_ne, .modules = { "sound" } }, "0.1.0", fake_fonts(), english ) );
    CHECK_FALSE( std::filesystem::exists( temp.path() / "bad" ) );
}

TEST_CASE( "project::create: 音(audio)を選ぶと app::audio_module を登録し、ne::audio をリンクする" )
{
    const test::temp_folder temp( "project" );
    const std::filesystem::path folder = temp.path() / "sound";
    REQUIRE( project::create( folder, { .name = "sound", .engine = local_ne, .modules = { "audio", "animation" } }, "0.1.0", fake_fonts(), english ) );
    const std::string game = read_text( folder / "src" / "game.cpp" );
    CHECK( game.find( "{{" ) == std::string::npos );
    const std::size_t anim_index = game.find( "#include \"ne/app/animation_module.h\"" );
    const std::size_t sound = game.find( "#include \"ne/app/audio_module.h\"" );
    REQUIRE( anim_index != std::string::npos );
    REQUIRE( sound != std::string::npos );
    CHECK( anim_index < sound );   // 表の順
    CHECK( game.find( "\n        desc.modules.push_back( &ne::app::audio_module::type );   // 音(" ) != std::string::npos );
    CHECK( read_text( folder / "CMakeLists.txt" ).find( "target_link_libraries( sound_game PUBLIC ne::ne ne::anim ne::audio )" ) != std::string::npos );
    const auto opened = project::open( folder, english );
    REQUIRE( opened );
    CHECK( opened.value().modules == std::vector<std::string>{ "animation", "audio" } );
}

TEST_CASE( "project::normalize_modules: 表の順にし、同じものは 1 つ、要るものを足す。知らない id はエラー" )
{
    CHECK( project::normalize_modules( std::vector<std::string>{} ).value().empty() );
    CHECK( project::normalize_modules( std::vector<std::string>{ "nav", "nav" } ).value() == std::vector<std::string>{ "physics", "nav" } );
    CHECK( project::normalize_modules( std::vector<std::string>{ "physics", "animation" } ).value() == std::vector<std::string>{ "animation", "physics" } );
    CHECK_FALSE( project::normalize_modules( std::vector<std::string>{ "Physics" } ) );
    for( const project::module_option& option : project::module_options() )   // 要るものは表にある
    {
        CHECK( ( option.requires_module.empty() || project::find_module_option( option.requires_module ) != nullptr ) );
    }
}

TEST_CASE( "project::render_template: 追加モジュールの行は選んだ分だけ(無ければ行ごと消す。CRLF の行は CRLF のまま)" )
{
    project::template_guids guids;
    const std::string text = "a\r\n    {{module_list}}\r\nb\n{{module_includes}}\nc{{module_libraries}}";
    CHECK( project::render_template( text, { .name = "x", .engine = local_ne }, "9", guids, english ) == "a\r\nb\nc" );
    const std::string two = project::render_template( text, { .name = "x", .engine = local_ne, .modules = { "animation", "physics" } }, "9", guids, english );
    CHECK( two.starts_with( "a\r\n    desc.modules.push_back( &ne::app::animation_module::type );" ) );
    CHECK( two.find( "\r\n    desc.modules.push_back( &ne::app::physics_module::type );" ) != std::string::npos );
    CHECK( two.find( "#include \"ne/app/animation_module.h\"\n#include \"ne/app/physics_module.h\"\nc ne::anim ne::physics" ) != std::string::npos );
}

TEST_CASE( "project::normalize_languages: 表の綴りにし、同じものは 1 つ。空か知らない言語はエラー" )
{
    const auto normalized = project::normalize_languages( std::vector<std::string>{ "JA", "en", "ja" } );
    REQUIRE( normalized );
    CHECK( normalized.value() == std::vector<std::string>{ "ja", "en" } );
    CHECK_FALSE( project::normalize_languages( std::vector<std::string>{} ) );
    CHECK_FALSE( project::normalize_languages( std::vector<std::string>{ "en", "" } ) );
    CHECK_FALSE( project::normalize_languages( std::vector<std::string>{ "en-US" } ) );   // 表のタグそのもの
}

TEST_CASE( "line_splitter: 届いたバイト列を行に分け、途中で切れた行はつなぎ、\\r\\n の \\r は除く" )
{
    std::vector<std::string> lines;
    project::line_splitter splitter( [ & ]( std::string_view line ) { lines.emplace_back( line ); } );
    splitter.feed( "[1/3] cl a.cpp\r\n[2/3] c" );
    CHECK( lines == std::vector<std::string>{ "[1/3] cl a.cpp" } );
    splitter.feed( "l b.cpp\n\nリンク" );   // 日本語も行の途中で切れて届くことがある
    CHECK( lines == std::vector<std::string>{ "[1/3] cl a.cpp", "[2/3] cl b.cpp", "" } );
    splitter.flush();
    CHECK( lines.back() == "リンク" );
    splitter.flush();   // 残りが無ければ何もしない
    CHECK( lines.size() == 4 );
}

TEST_CASE( "recent: 新しい順に、同じフォルダは 1 つ、最大 recent_limit 個。書いて読める" )
{
    const test::temp_folder temp( "project" );
    const std::filesystem::path file = temp.path() / "ne" / "recent_projects.txt";
    CHECK( project::load_recent( file ).empty() );   // 無いファイル

    std::vector<std::filesystem::path> recent;
    recent = project::add_recent( recent, temp.path() / "a" );
    recent = project::add_recent( recent, temp.path() / utf8_to_path( "ゲーム" ) );
    recent = project::add_recent( recent, temp.path() / "x" / ".." / "a" );   // 同じフォルダは前へ
    REQUIRE( recent.size() == 2 );
    CHECK( recent[ 0 ] == temp.path() / "a" );
    CHECK( recent[ 1 ] == temp.path() / utf8_to_path( "ゲーム" ) );

    REQUIRE( project::save_recent( file, recent ) );
    CHECK( project::load_recent( file ) == recent );

    for( int i = 0; i < 20; ++i )
    {
        recent = project::add_recent( recent, temp.path() / std::to_string( i ) );
    }
    CHECK( recent.size() == project::recent_limit );
    CHECK( recent.front() == temp.path() / "19" );

    // 空の行と重なりは読むときにも除く
    std::ofstream( file, std::ios::binary | std::ios::trunc ) << path_to_utf8( temp.path() / "b" ) << "\r\n\r\n" << path_to_utf8( temp.path() / "b" ) << "\n"
                                                             << path_to_utf8( temp.path() / "c" );
    CHECK( project::load_recent( file ) == std::vector<std::filesystem::path>{ temp.path() / "b", temp.path() / "c" } );
}

TEST_CASE( "installation: この ne のバージョンと既定の ne の入れ方" )
{
    CHECK_FALSE( project::engine_version().empty() );
    const project::engine_source engine = project::default_engine();
    if( const auto* folder = std::get_if<project::engine_folder>( &engine ) )
    {
        CHECK( std::filesystem::exists( folder->folder / "CMakeLists.txt" ) );   // この ne のフォルダ
    }
}

TEST_CASE( "background_build: 別のスレッドで動かし、出力の行と結果を引き取る。止めても壊しても待てる" )
{
    const test::temp_folder temp( "background_build" );
    const project::project_info info{ .folder = temp.path(), .name = "hello", .engine_version = "0.1.0" };
#if !defined( _WIN32 )   // Windows では本当にビルドしようとするので、結果の中身は Windows 以外で確認する
    {
        project::background_build build( info, project::configuration::release, project::messages( "ja" ), project::executable_kind::game );
        for( int i = 0; i < 5000 && !build.finished(); ++i )
        {
            std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
        }
        REQUIRE( build.finished() );
        CHECK_FALSE( build.succeeded() );
        const std::vector<std::string> output = build.take_output();
        CHECK( output == std::vector<std::string>{ "--- hello: ビルドします(windows-release)", "ビルドは Windows だけです" } );   // 最後に結果の行
        CHECK( build.take_output().empty() );   // 引き取ったものは残らない
    }
    {
        project::background_build build( info, project::configuration::release, project::messages( "en-US" ), project::executable_kind::game );
        for( int i = 0; i < 5000 && !build.finished(); ++i )
        {
            std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
        }
        REQUIRE( build.finished() );
        const std::vector<std::string> output = build.take_output();
        CHECK( output == std::vector<std::string>{ "--- hello: Building (windows-release)", "Building is available only on Windows" } );   // 英語
        CHECK( project::classify_line( output.front() ) == project::line_kind::note );   // 区切りの行のまま
    }
#endif
    {
        project::background_build build( info, project::configuration::debug, english );
        build.stop();   // すぐに止めて壊しても待てる
    }
}

TEST_CASE( "classify_line: MSVC・clang・CMake・ninja の警告とエラーを見分ける" )
{
    using project::line_kind;
    CHECK( project::classify_line( "[3/9] Building CXX object src/game.cpp.obj" ) == line_kind::normal );
    CHECK( project::classify_line( "--- game: ビルドします(windows-debug)" ) == line_kind::note );
    CHECK( project::classify_line( "C:\\game\\src\\game.cpp(42): warning C4244: 'float' から 'int' への変換" ) == line_kind::warning );
    CHECK( project::classify_line( "game.cpp(7): error C2065: 'x': 定義されていない識別子です" ) == line_kind::error );
    CHECK( project::classify_line( "LINK : fatal error LNK1104: ファイル 'game.exe' を開くことができません" ) == line_kind::error );
    CHECK( project::classify_line( "src/game.cpp:3:5: error: use of undeclared identifier 'x'" ) == line_kind::error );
    CHECK( project::classify_line( "CMake Warning at CMakeLists.txt:10 (message):" ) == line_kind::warning );
    CHECK( project::classify_line( "CMake Error at CMakeLists.txt:12 (add_executable):" ) == line_kind::error );
    CHECK( project::classify_line( "FAILED: src/CMakeFiles/game.dir/game.cpp.obj" ) == line_kind::error );
    CHECK( project::classify_line( "" ) == line_kind::normal );
}

TEST_CASE( "parse_progress: 行の先頭の [n/m] を読む" )
{
    CHECK( project::parse_progress( "[142/229] Linking CXX executable game.exe" ) == project::build_progress{ .done = 142, .total = 229 } );
    CHECK( project::parse_progress( "[1/1] Re-running CMake..." ) == project::build_progress{ .done = 1, .total = 1 } );
    CHECK( project::parse_progress( "[229/229]" )->fraction() == doctest::Approx( 1.0f ) );
    CHECK_FALSE( project::parse_progress( "Building [3/9]" ) );
    CHECK_FALSE( project::parse_progress( "[3/]" ) );
    CHECK_FALSE( project::parse_progress( "[/9]" ) );
    CHECK_FALSE( project::parse_progress( "[3/9" ) );
    CHECK_FALSE( project::parse_progress( "[10/9] x" ) );
    CHECK_FALSE( project::parse_progress( "[0/0] x" ) );
    CHECK_FALSE( project::parse_progress( "" ) );
}

namespace
{
    image::rgba8 solid( u32 width, u32 height, u8 r, u8 g, u8 b, u8 a )
    {
        image::rgba8 picture{ .width = width, .height = height };
        for( u32 i = 0; i < width * height; ++i )
        {
            picture.pixels.insert( picture.pixels.end(), { r, g, b, a } );
        }
        return picture;
    }

    const u8* pixel( const image::rgba8& source, u32 x, u32 y )
    {
        return source.at( x, y );
    }

    std::span<const std::byte> bytes_of( const std::vector<std::byte>& v )
    {
        return std::span<const std::byte>( v.data(), v.size() );
    }
}

TEST_CASE( "icon: 既定のアイコンは全部の大きさを持ち、読める" )
{
    const auto large = project::decode_image( project::default_icon() );
    REQUIRE( large );
    CHECK( large.value().width == 256 );   // 0 は一番大きいもの(PNG の項目)
    CHECK( large.value().height == 256 );
    const auto medium = project::decode_image( project::default_icon(), 30 );   // 30 以上で一番小さいもの(BMP の項目)
    REQUIRE( medium );
    CHECK( medium.value().width == 32 );
    CHECK( pixel( medium.value(), 0, 0 )[ 3 ] == 0 );         // 角は透明
    CHECK( pixel( medium.value(), 16, 28 )[ 3 ] == 255 );     // 真ん中の下(猫)は不透明
    const auto too_large = project::decode_image( project::default_icon(), 1000 );   // 足りなければ一番大きいもの
    REQUIRE( too_large );
    CHECK( too_large.value().width == 256 );
}

TEST_CASE( "icon: 画像から .ico を作り、読み戻せる。正方形でなければ透明の余白を足す" )
{
    image::rgba8 wide = solid( 40, 20, 200, 30, 10, 255 );   // 横長(上下に余白)
    const auto encoded = project::encode_icon( wide );
    REQUIRE( encoded );
    const auto& ico = encoded.value();
    REQUIRE( ico.size() > 6 );
    CHECK( static_cast<u32>( ico[ 4 ] ) == project::icon_sizes.size() );   // 項目の数

    for( const u32 size : project::icon_sizes )
    {
        CAPTURE( size );
        const auto decoded = project::decode_image( bytes_of( ico ), size );
        REQUIRE( decoded );
        const image::rgba8& picture = decoded.value();
        REQUIRE( picture.width == size );
        REQUIRE( picture.height == size );
        const u8* center = pixel( picture, size / 2, size / 2 );
        CHECK( center[ 0 ] == 200 );
        CHECK( center[ 1 ] == 30 );
        CHECK( center[ 2 ] == 10 );
        CHECK( center[ 3 ] == 255 );
        CHECK( pixel( picture, size / 2, 0 )[ 3 ] == 0 );          // 上の余白
        CHECK( pixel( picture, size / 2, size - 1 )[ 3 ] == 0 );   // 下の余白
    }
}

TEST_CASE( "icon: 読めないものはエラー" )
{
    const std::vector<std::byte> junk( 16, std::byte{ 7 } );
    CHECK_FALSE( project::decode_image( bytes_of( junk ) ) );
    CHECK_FALSE( project::decode_image( {} ) );
    std::vector<std::byte> broken( project::default_icon().begin(), project::default_icon().begin() + 30 );   // 目次の途中で切れた .ico
    CHECK_FALSE( project::decode_image( bytes_of( broken ) ) );
    CHECK_FALSE( project::encode_icon( {} ) );
    CHECK_FALSE( project::load_image( "/no/such/image.png" ) );
}

TEST_CASE( "project::create: 選んだ画像をアイコンにする。読めなければ何も書かない" )
{
    const test::temp_folder temp( "project" );
    // 画像の代わりに .ico を渡す(ne/project/icon.h はどちらも読む)
    const auto source = project::encode_icon( solid( 8, 8, 10, 200, 90, 255 ) );
    REQUIRE( source );
    const std::filesystem::path picture = temp.path() / "art.ico";
    {
        std::ofstream out( picture, std::ios::binary );
        out.write( reinterpret_cast<const char*>( source.value().data() ), static_cast<std::streamsize>( source.value().size() ) );
    }
    project::project_desc desc{ .name = "iconic", .engine = local_ne };
    desc.icon = picture;
    REQUIRE( project::create( temp.path() / "iconic", desc, "0.1.0", fake_fonts(), english ) );
    const auto opened = project::open( temp.path() / "iconic", english );
    REQUIRE( opened );
    REQUIRE( !opened.value().icon.empty() );
    const auto written = project::load_image( opened.value().icon, 48 );
    REQUIRE( written );
    CHECK( written.value().width == 48 );
    CHECK( pixel( written.value(), 24, 24 )[ 1 ] == 200 );

    desc.icon = temp.path() / "missing.png";
    CHECK_FALSE( project::create( temp.path() / "noicon", desc, "0.1.0", fake_fonts(), english ) );
    CHECK_FALSE( std::filesystem::exists( temp.path() / "noicon" ) );

    // アイコンを持つ前に作ったプロジェクト(icon/app.ico が無い)も開ける
    std::filesystem::remove( temp.path() / "iconic" / "icon" / "app.ico" );
    const auto old = project::open( temp.path() / "iconic", english );
    REQUIRE( old );
    CHECK( old.value().icon.empty() );
}

TEST_CASE( "ide: 引数を引用符で囲む(中の引用符と、引用符の直前のバックスラッシュを逃がす)と、起動する 1 行" )
{
    CHECK( project::quote_argument( L"C:\\games\\my game" ) == L"\"C:\\games\\my game\"" );   // 途中の \ はそのまま
    CHECK( project::quote_argument( L"C:\\" ) == L"\"C:\\\\\"" );                         // 最後の \ は 2 つ(引用符が閉じるように)
    CHECK( project::quote_argument( L"a\"b" ) == L"\"a\\\"b\"" );                         // 中の引用符は \"
    CHECK( project::quote_argument( L"a\\\"b" ) == L"\"a\\\\\\\"b\"" );                   // 引用符の前の \ も 2 つに
    CHECK( project::quote_argument( L"" ) == L"\"\"" );

    CHECK( project::ide_command_line( L"C:\\Program Files\\Microsoft VS Code\\Code.exe", L"D:\\" ) ==
           L"\"C:\\Program Files\\Microsoft VS Code\\Code.exe\" \"D:\\\\\"" );
    CHECK( project::ide_name( project::ide::visual_studio ) == "Visual Studio" );
    CHECK( project::ide_name( project::ide::vscode ) == "VS Code" );
#if !defined( _WIN32 )
    CHECK_FALSE( project::find_ide( project::ide::vscode ) );   // 開くのは Windows だけ
#endif
}

TEST_CASE( "project::messages: 言語のタグで表を選び(無ければ英語)、{} を埋める" )
{
    CHECK( project::messages().language() == "en" );   // 既定は英語
    CHECK( project::messages( "ja" ).language() == "ja" );
    CHECK( project::messages( "ja-JP" ).language() == "ja" );    // 詳しいタグから短くして探す
    CHECK( project::messages( "ja_jp" ).language() == "ja" );    // 区切りと大文字小文字も text_catalog と同じ
    CHECK( project::messages( "jav" ).language() == "en" );      // ja で始まる別の言語ではない
    CHECK( project::messages( "fr-CA" ).language() == "en" );    // 表の無い言語は英語
    CHECK( project::messages( "ja" ).format( project::message_id::build_failed, 2 ) == "ビルドに失敗しました(終了コード 2)" );
    CHECK( project::messages( "en" ).format( project::message_id::build_failed, 2 ) == "Build failed (exit code 2)" );
    CHECK( project::messages( "en" ).format( project::message_id::build_succeeded ) == "Build succeeded" );
    // 知らない値に添える一覧の区切りも言語に合わせる
    const std::vector<std::string> unknown = { "sound" };
    const auto en = project::normalize_modules( unknown, project::messages( "en" ) );
    REQUIRE_FALSE( en );
    CHECK( en.error().message.starts_with( "Unknown module: sound (" ) );
    CHECK( en.error().message.find( "・" ) == std::string::npos );
    const auto ja = project::normalize_modules( unknown, project::messages( "ja" ) );
    REQUIRE_FALSE( ja );
    CHECK( ja.error().message.starts_with( "知らない追加モジュールです: sound(" ) );
}
