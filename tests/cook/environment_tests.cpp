// 環境(HDR のパノラマ .hdr / .exr → .nibl): パノラマの読み込み、ベイクの設定(メタファイル)、出力の並び、変換の省略と誤り。
// ベイク(GPU)は偽物に置き換える。GPU の environment_baker の手順は gpu_environment_baker_tests.cpp

#include "support/read_file.h"
#include "support/test_assets.h"

#include "ne/asset/asset_database.h"
#include "ne/asset/environment_file.h"
#include "ne/cook/cook.h"
#include "ne/cook/environment_baker.h"
#include "ne/asset/radiance_hdr.h"

#include "panorama_reader.h"

#include <doctest/doctest.h>

#include <stb_image_write.h>
#include <tinyexr.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <optional>
#include <string>

using namespace ne;

namespace
{
    namespace ef = asset::environment_format;

    using test::read_file;

    void write( const std::filesystem::path& path, std::span<const std::byte> bytes )
    {
        std::ofstream( path, std::ios::binary ).write( reinterpret_cast<const char*>( bytes.data() ), static_cast<std::streamsize>( bytes.size() ) );
    }

    // 画素 (x, y) が ( x, y, x + y × 10 ) の画像
    std::vector<float> gradient( u32 width, u32 height )
    {
        std::vector<float> rgb;
        for( u32 y = 0; y < height; ++y )
        {
            for( u32 x = 0; x < width; ++x )
            {
                rgb.insert( rgb.end(), { static_cast<float>( x ), static_cast<float>( y ), static_cast<float>( x + y * 10 ) } );
            }
        }
        return rgb;
    }

    std::vector<std::byte> hdr_file( u32 width, u32 height )
    {
        const std::vector<float> rgb = gradient( width, height );
        std::vector<std::byte> out;
        const auto append = []( void* context, void* data, int size ) {
            auto& bytes = *static_cast<std::vector<std::byte>*>( context );
            const auto* p = static_cast<const std::byte*>( data );
            bytes.insert( bytes.end(), p, p + size );
        };
        REQUIRE( stbi_write_hdr_to_func( append, &out, static_cast<int>( width ), static_cast<int>( height ), 3, rgb.data() ) != 0 );
        return out;
    }

    std::vector<std::byte> exr_file( u32 width, u32 height )
    {
        const std::vector<float> rgb = gradient( width, height );
        unsigned char* data = nullptr;
        const char* message = nullptr;
        const int size = SaveEXRToMemory( rgb.data(), static_cast<int>( width ), static_cast<int>( height ), 3, 0, &data, &message );
        REQUIRE( size > 0 );
        std::vector<std::byte> out( reinterpret_cast<const std::byte*>( data ), reinterpret_cast<const std::byte*>( data ) + size );
        std::free( data );
        return out;
    }

    // ベイクの偽物: 受け取ったものを残し、決まった中身を返す(キューブマップのバイトは番号、SH の係数 k は ( k, 2k, 3k ))
    class stub_baker final : public cook::environment_baker
    {
    public:
        u64 version() override { return baker_version; }
        u64 baker_version = 1;
        result<cook::baked_environment> bake( const cook::panorama_image& panorama, const cook::environment_bake_settings& settings ) override
        {
            ++calls;
            last_panorama = panorama;
            last_settings = settings;
            if( fail )
            {
                return make_error( "偽のベイクの失敗" );
            }
            cook::baked_environment out{ .face_size = settings.face_size, .mip_count = cook::environment_mip_count( settings.face_size ) };
            out.cube.resize( static_cast<std::size_t>( ef::cube_size( out.face_size, out.mip_count ) ) + extra_bytes );
            for( std::size_t i = 0; i < out.cube.size(); ++i )
            {
                out.cube[ i ] = static_cast<std::byte>( i );
            }
            for( u32 k = 0; k < 9; ++k )
            {
                out.sh[ k ] = { static_cast<float>( k ), static_cast<float>( k * 2 ), static_cast<float>( k * 3 ) };
            }
            return out;
        }

        result<std::vector<std::byte>> bake_brdf_lut() override { return make_error( "使わない" ); }

        int calls = 0;
        bool fail = false;
        std::size_t extra_bytes = 0;   // 大きさの合わないキューブマップを返す
        cook::panorama_image last_panorama;
        cook::environment_bake_settings last_settings;
    };

    struct cooked_environment
    {
        std::vector<std::byte> bytes;
        asset::environment_file_view view;
    };

    std::optional<cooked_environment> load( const std::filesystem::path& output, std::string_view source )
    {
        auto database = asset::asset_database::load( output );
        REQUIRE( database.has_value() );
        const asset::asset_entry* entry = database->find_by_source( source );
        REQUIRE( entry != nullptr );
        CHECK( entry->type == "environment" );
        cooked_environment out{ .bytes = read_file( entry->path ), .view = {} };
        auto view = asset::environment_file_view::open( out.bytes );
        REQUIRE_MESSAGE( view.has_value(), ( view ? std::string() : view.error().message ) );
        out.view = view.value();
        CHECK( out.view.asset_guid() == entry->id );
        return out;
    }

    using test::read_text;
}

TEST_CASE( "環境: mip の数は面の一辺から 4 × 4 まで" )
{
    CHECK( cook::environment_mip_count( 256 ) == 7 );
    CHECK( cook::environment_mip_count( 16 ) == 3 );
    CHECK( cook::environment_mip_count( 4 ) == 1 );
}

TEST_CASE( "環境: .hdr をベイクして .nibl にする。設定はメタファイル、変更が無ければベイクしない" )
{
    test::temp_folder sources;
    test::temp_folder output;
    stub_baker baker;
    const cook::cook_options options{ .source_root = sources.path(), .output_dir = output.path(), .environment = &baker };
    const std::filesystem::path source = sources.path() / "room.hdr";
    write( source, hdr_file( 8, 4 ) );

    const cook::cook_summary summary = cook::cook_assets( std::span( &source, 1 ), options );
    REQUIRE( summary.failed == 0 );
    REQUIRE( baker.calls == 1 );
    // パノラマ: 行は上から、rgb(RGBE なので誤差がある)
    CHECK( baker.last_panorama.width == 8 );
    CHECK( baker.last_panorama.height == 4 );
    REQUIRE( baker.last_panorama.rgb.size() == 8 * 4 * 3 );
    const std::size_t pixel = ( 2 * 8 + 5 ) * 3;   // (5, 2)
    CHECK( baker.last_panorama.rgb[ pixel + 0 ] == doctest::Approx( 5.0f ).epsilon( 0.05 ) );
    CHECK( baker.last_panorama.rgb[ pixel + 1 ] == doctest::Approx( 2.0f ).epsilon( 0.05 ) );
    CHECK( baker.last_panorama.rgb[ pixel + 2 ] == doctest::Approx( 25.0f ).epsilon( 0.05 ) );
    // 既定の設定がメタファイルに書き足される
    CHECK( baker.last_settings.face_size == 256 );
    CHECK( baker.last_settings.sample_count == 256 );
    CHECK( baker.last_settings.high_quality );
    const std::string meta = read_text( sources.path() / "room.hdr.nmeta" );
    CHECK( meta.find( "face_size = 256" ) != std::string::npos );
    CHECK( meta.find( "bc6h_quality = true" ) != std::string::npos );
    {
        const auto cooked = load( output.path(), "room.hdr" );
        const asset::environment_file_view& view = cooked->view;
        CHECK( view.info().format == ef::pixel_format::bc6h );
        CHECK( view.info().face_size == 256 );
        CHECK( view.info().mip_count == 7 );
        CHECK( view.irradiance()[ 4 ].g == doctest::Approx( 8.0f ) );
        // キューブマップはベイクの結果のまま(面ごとに mip 0 から)
        const u64 face_bytes = ef::cube_size( 256, 7 ) / 6;
        CHECK( view.cube_bytes( 1, 0 )[ 0 ] == static_cast<std::byte>( face_bytes ) );
        CHECK( view.cube_bytes( 0, 6 ).size() == 16 );
    }

    // 2 回目はベイクしない(ベイクが無くてもよい)
    const cook::cook_options no_gpu{ .source_root = sources.path(), .output_dir = output.path() };
    CHECK( cook::cook_assets( std::span( &source, 1 ), no_gpu ).skipped == 1 );
    // ベイクのシェーダーが変わると(バージョンが変わると)ベイクし直す
    baker.baker_version = 2;
    CHECK( cook::cook_assets( std::span( &source, 1 ), options ).cooked == 1 );
    CHECK( baker.calls == 2 );

    // 設定を変えるとベイクし直す
    std::ofstream( sources.path() / "room.hdr.nmeta" ) << meta.substr( 0, meta.find( "face_size" ) )
                                                        << "face_size = 32\nsample_count = 64\nbc6h_quality = false\n";
    CHECK( cook::cook_assets( std::span( &source, 1 ), options ).cooked == 1 );
    CHECK( baker.calls == 3 );
    CHECK( baker.last_settings.face_size == 32 );
    CHECK( baker.last_settings.sample_count == 64 );
    CHECK( !baker.last_settings.high_quality );
    CHECK( load( output.path(), "room.hdr" )->view.info().mip_count == 4 );
}

TEST_CASE( "環境: .exr も読める(アルファは捨てる)" )
{
    test::temp_folder sources;
    test::temp_folder output;
    stub_baker baker;
    const cook::cook_options options{ .source_root = sources.path(), .output_dir = output.path(), .environment = &baker };
    const std::filesystem::path source = sources.path() / "studio.EXR";
    write( source, exr_file( 6, 3 ) );
    REQUIRE( cook::cook_assets( std::span( &source, 1 ), options ).failed == 0 );
    CHECK( baker.last_panorama.width == 6 );
    CHECK( baker.last_panorama.height == 3 );
    REQUIRE( baker.last_panorama.rgb.size() == 6 * 3 * 3 );
    const std::size_t pixel = ( 1 * 6 + 4 ) * 3;   // (4, 1)
    CHECK( baker.last_panorama.rgb[ pixel + 0 ] == doctest::Approx( 4.0f ) );
    CHECK( baker.last_panorama.rgb[ pixel + 2 ] == doctest::Approx( 14.0f ) );
}

TEST_CASE( "環境: ベイクが無い、壊れた画像、ベイクの失敗、大きさの合わない結果は失敗する" )
{
    test::temp_folder sources;
    test::temp_folder output;
    stub_baker baker;
    const std::filesystem::path source = sources.path() / "a.hdr";
    const auto fails = [ & ]( cook::environment_baker* with ) {
        const cook::cook_options options{ .source_root = sources.path(), .output_dir = output.path(), .force = true, .environment = with };
        return cook::cook_assets( std::span( &source, 1 ), options ).failed == 1;
    };

    write( source, hdr_file( 4, 2 ) );
    CHECK( fails( nullptr ) );

    const std::byte junk[] = { std::byte{ '#' }, std::byte{ '?' }, std::byte{ 'x' } };
    write( source, junk );
    CHECK( fails( &baker ) );
    CHECK( baker.calls == 0 );

    write( source, hdr_file( 4, 2 ) );
    baker.fail = true;
    CHECK( fails( &baker ) );
    baker.fail = false;
    baker.extra_bytes = 16;
    CHECK( fails( &baker ) );
}

TEST_CASE( "asset::write_radiance_hdr の .hdr は、ne_cook の読み込みで元の値に戻る(RLE の行・そのままの行)" )
{
    for( const ne::u32 width : { 64u, 4u } )
    {
        CAPTURE( width );
        std::vector<glm::vec3> radiance;
        for( ne::u32 i = 0; i < width * 3; ++i )
        {
            radiance.push_back( glm::vec3( 0.01f * static_cast<float>( i + 1 ), 2.5f, 1000.0f / static_cast<float>( i + 1 ) ) );
        }
        const std::vector<std::byte> bytes = ne::asset::write_radiance_hdr( width, 3, radiance );
        auto read = ne::cook::read_panorama( bytes, ".hdr" );
        REQUIRE( read );
        REQUIRE( read->width == width );
        REQUIRE( read->height == 3 );
        for( std::size_t i = 0; i < radiance.size(); ++i )
        {
            const glm::vec3 expected = radiance[ i ];
            const float largest = std::max( expected.r, std::max( expected.g, expected.b ) );   // RGBE は一番明るい成分に対して 8 ビット
            for( int c = 0; c < 3; ++c )
            {
                CHECK( std::abs( read->rgb[ i * 3 + static_cast<std::size_t>( c ) ] - expected[ c ] ) <= largest * 0.01f );
            }
        }
    }
}
