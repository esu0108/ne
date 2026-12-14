// メタファイルの変換の設定を直すタブの共通(engine/src/editor/meta_settings_document.h)

#include "editor/meta_settings_document.h"
#include "support/test_assets.h"

#include <doctest/doctest.h>

#include <charconv>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

using namespace ne;

namespace
{
    struct level_settings
    {
        int level = 1;
        friend bool operator==( const level_settings&, const level_settings& ) = default;
    };

    result<level_settings> read_level( const asset::meta_file& meta )
    {
        const std::string_view text = meta.get( "level", "1" );
        level_settings s;
        const auto [ end, ec ] = std::from_chars( text.data(), text.data() + text.size(), s.level );
        if( ec != std::errc() || end != text.data() + text.size() )
        {
            return make_error( "level が数ではありません" );
        }
        return s;
    }

    void write_level( asset::meta_file& meta, const level_settings& settings ) { meta.set( "level", std::to_string( settings.level ) ); }
    std::string level_state( const level_settings& settings ) { return std::to_string( settings.level ); }
    level_settings level_from_state( std::string_view state ) { return { .level = std::stoi( std::string( state ) ) }; }

    constexpr editor::meta_settings_format<level_settings> level_format{
        .read = &read_level, .write = &write_level, .state = &level_state, .from_state = &level_from_state };

    class level_document final : public editor::meta_settings_document<level_settings>
    {
    public:
        level_document( std::filesystem::path path, editor::cook_request saved ) : meta_settings_document( std::move( path ), level_format, std::move( saved ) )
        {
            load_meta();
        }

        std::span<const std::string> panels() const noexcept override { return m_panels; }
        std::string title() const override { return "level"; }
        std::string file_name() const override { return title(); }
        void process( const editor::editor_frame& ) override {}
        guid meta_id() const noexcept { return id(); }

        int shown = 0;                          // settings_changed() の数
        std::vector<bool> saves;                // after_save() の引数

    private:
        void settings_changed() override { ++shown; }
        void after_save( bool cooking ) override { saves.push_back( cooking ); }

        std::vector<std::string> m_panels{ "doc.1" };
    };

    void write_meta( const std::filesystem::path& source, std::string_view level )
    {
        asset::meta_file meta;
        meta.set_id( guid{ 0, 7 } );
        meta.set_type( "test" );
        meta.set( "level", level );
        meta.set( "other", "keep" );
        std::ofstream out( asset::meta_path_for( source ), std::ios::binary | std::ios::trunc );
        out << meta.serialize();
    }
}

TEST_CASE( "meta_settings_document: メタファイルの設定を読み、直し・元に戻し、保存でそのキーだけ書いて変換を頼む" )
{
    test::temp_folder folder;
    const std::filesystem::path source = folder.path() / "a.src";
    std::ofstream( source ) << "src";
    write_meta( source, "3" );
    std::vector<std::filesystem::path> cooked;
    level_document d( source, [ & ]( const std::filesystem::path& p ) {
        cooked.push_back( p );
        return true;
    } );
    CHECK( d.settings().level == 3 );
    CHECK( d.meta_problem().empty() );
    CHECK( d.meta_id() == guid{ 0, 7 } );
    CHECK_FALSE( d.modified() );

    d.set_settings( { .level = 3 }, "同じ" );
    CHECK( d.shown == 0 );   // 同じ値は積まない
    d.set_settings( { .level = 5 }, "直す" );
    CHECK( d.shown == 1 );
    CHECK( d.modified() );
    CHECK( d.can_save() );
    d.history().undo();
    CHECK( d.settings().level == 3 );
    CHECK( d.shown == 2 );
    d.history().redo();
    CHECK( d.settings().level == 5 );

    REQUIRE( d.save() );
    CHECK_FALSE( d.modified() );
    REQUIRE( d.saves.size() == 1 );
    CHECK( d.saves.front() );
    CHECK( cooked == std::vector<std::filesystem::path>{ source } );
    const auto meta = asset::meta_file::load( asset::meta_path_for( source ) );
    REQUIRE( meta );
    CHECK( meta->get( "level" ) == "5" );
    CHECK( meta->get( "other" ) == "keep" );   // ほかのキーと GUID はそのまま
    CHECK( meta->id() == guid{ 0, 7 } );

    // 外で書き換えたメタファイルを読み直す
    write_meta( source, "9" );
    d.set_settings( { .level = 6 }, "直す" );
    d.revert();
    CHECK( d.settings().level == 9 );
    CHECK_FALSE( d.modified() );
    CHECK_FALSE( d.history().can_undo() );
}

TEST_CASE( "meta_settings_document: 読めない値は既定で始めて理由を出し、保存できない。変換を頼めなければ after_save( false )" )
{
    test::temp_folder folder;
    const std::filesystem::path source = folder.path() / "a.src";
    std::ofstream( source ) << "src";
    write_meta( source, "x" );
    level_document d( source, {} );
    CHECK( d.settings().level == 1 );
    CHECK_FALSE( d.meta_problem().empty() );
    d.set_settings( { .level = 2 }, "直す" );
    CHECK_FALSE( d.can_save() );

    write_meta( source, "4" );
    d.revert();
    CHECK( d.meta_problem().empty() );
    d.set_settings( { .level = 2 }, "直す" );
    REQUIRE( d.save() );
    REQUIRE( d.saves.size() == 1 );
    CHECK_FALSE( d.saves.front() );   // 頼む先が無い
}
