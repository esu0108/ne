// レンダーパイプライン: 定義の読み書き、機能の登録・置き換え・削除、パラメータ

#include "support/fake_rhi.h"
#include "support/test_assets.h"

#include "ne/render/builtin_features.h"
#include "ne/render/render_pipeline.h"
#include "ne/render/slots.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

using namespace ne;
using namespace ne::render;

namespace
{
    // scene_color と scene_depth を書く、テスト用の「ユーザーの機能」(形式の仕様に反するものも作れる)
    class test_opaque final : public render_feature
    {
    public:
        explicit test_opaque( rhi::format color_format ) : m_color_format( color_format ) {}

        void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
        {
            struct data
            {
                rg_texture color;
                rg_texture depth;
            };
            const data& d = graph.add_pass<data>(
                "test_opaque", queue_type::graphics,
                [ & ]( rg_builder& b, data& out ) {
                    out.color = b.create_texture( "scene_color", { .width = view.width, .height = view.height, .format = m_color_format } );
                    out.depth = b.create_texture( "scene_depth", { .width = view.width, .height = view.height, .format = rhi::format::d32_float } );
                    b.color_target( out.color, rhi::load_op::clear );
                    b.depth_target( out.depth, { .load = rhi::load_op::clear } );
                },
                []( const data&, rg_context& context ) { context.commands().draw( 36 ); } );
            blackboard.set( slots::scene_color, d.color );
            blackboard.set( slots::scene_depth, d.depth );
        }

    private:
        rhi::format m_color_format;
    };

    // パラメータの型をひととおり持つ機能
    enum class test_mode : u8
    {
        first,
        second,
        third,
    };
    constexpr std::string_view test_mode_names[] = { "first", "second", "third" };

    class test_parameters final : public render_feature
    {
    public:
        bool flag = false;
        i32 bias = -4;
        u32 count = 3;
        float strength = 0.5f;
        test_mode mode = test_mode::first;

        void parameters( parameter_list& list ) override
        {
            list.add( "flag", flag );
            list.add( "bias", bias, -10, 0 );
            list.add( "count", count, 1u, 8u );
            list.add( "strength", strength, 0.0f, 1.0f );
            list.add( "mode", mode, test_mode_names );
        }
        void build( render_graph&, rg_blackboard&, const render_view& ) override {}
    };

    template <class Feature, class... Args>
    feature_registry::factory make( Args... args )
    {
        return [ = ]( const feature_context& ) -> result<std::unique_ptr<render_feature>> {
            return std::make_unique<Feature>( args... );
        };
    }

    struct pipeline_fixture
    {
        std::unique_ptr<rhi::device> device = test::create_fake_device();
        test::fake_device& fake = test::fake( *device );
        std::unique_ptr<rhi::swap_chain> swap_chain =
            device->create_swap_chain( { .width = 320, .height = 200, .view_format = rhi::format::b8g8r8a8_unorm } ).value();
        test::shader_folder shaders{ "ne.output.vs", "ne.output.ps", "ne.deform.cs" };
        feature_registry registry;
        feature_context context{ *device, shaders.path() };

        pipeline_fixture()
        {
            register_builtin_features( registry );
            registry.add( "test.opaque", make<test_opaque>( rhi::format::r16g16b16a16_float ) );
            registry.add( "test.bad_opaque", make<test_opaque>( rhi::format::r8g8b8a8_unorm ) );   // scene_color の仕様に反する
            registry.add( "test.parameters", make<test_parameters>() );
        }

        std::unique_ptr<render_pipeline> create( std::string_view text )
        {
            auto created = render_pipeline::create( render_pipeline_desc::parse( text ).value(), registry, context );
            REQUIRE_MESSAGE( created, ( created ? std::string() : created.error().message ) );
            return std::move( created ).value();
        }
    };
}

TEST_CASE( "定義は読み書きでき、書いたものを読むと同じになる" )
{
    const auto desc = render_pipeline_desc::parse( "# comment\n"
                                                   "prepare scene_upload ne.scene_upload\n"
                                                   " opaque   opaque  test.opaque  # 行末のコメント\n"
                                                   "output tonemap ne.tonemap mode=neutral bloom_strength=0.05\n" );
    REQUIRE( desc );
    REQUIRE( desc->entries.size() == 3 );
    CHECK( desc->entries[ 1 ].phase == render_phase::opaque );
    CHECK( desc->entries[ 1 ].id == "opaque" );
    CHECK( desc->entries[ 1 ].type == "test.opaque" );
    REQUIRE( desc->entries[ 2 ].parameters.size() == 2 );
    CHECK( desc->entries[ 2 ].parameters[ 1 ].name == "bloom_strength" );
    CHECK( desc->entries[ 2 ].parameters[ 1 ].value == "0.05" );

    const auto again = render_pipeline_desc::parse( desc->to_text() );
    REQUIRE( again );
    CHECK( again->to_text() == desc->to_text() );
}

TEST_CASE( "定義の誤りは行番号付きのエラー" )
{
    for( const char* text : { "opaque x", "nowhere a b", "opaque a b c", "opaque a t\nopaque a u", "opaque a t =1", "opaque a t x=" } )
    {
        CAPTURE( text );
        const auto desc = render_pipeline_desc::parse( text );
        REQUIRE_FALSE( desc );
        CHECK( desc.error().message.find( "行目" ) != std::string::npos );
    }
}

TEST_CASE_FIXTURE( pipeline_fixture, "機能はフェーズの順に並び、知らない種類はエラー" )
{
    const auto pipeline = create( "output output ne.output\nopaque opaque test.opaque\nprepare scene_upload ne.scene_upload\n" );
    REQUIRE( pipeline->desc().entries.size() == 3 );
    CHECK( pipeline->desc().entries[ 0 ].id == "scene_upload" );
    CHECK( pipeline->desc().entries[ 2 ].id == "output" );

    CHECK_FALSE( render_pipeline::create( render_pipeline_desc::parse( "opaque x unknown.type" ).value(), registry, context ) );
}

TEST_CASE_FIXTURE( pipeline_fixture, "置き換え・削除・コードで作った機能の差し込み" )
{
    rg_resource_pool pool( *device );
    render_graph graph( *device, pool );
    rg_blackboard blackboard( graph );
    const auto pipeline = create( "opaque opaque test.opaque\noutput output ne.output\n" );

    const auto frame = [ & ]() -> result<void> {
        graph.reset();
        blackboard.reset();
        fake.log.clear();
        render_view view;
        view.width = swap_chain->width();
        view.height = swap_chain->height();
        graph.set_scope( "ne.renderer" );
        blackboard.set( slots::final_output, graph.import_back_buffer( "back", *swap_chain ) );
        pipeline->build( graph, blackboard, view );
        rhi::command_context& commands = device->begin_frame();
        auto compiled = graph.compile();
        if( compiled )
        {
            graph.execute( commands );
        }
        device->end_frame();
        return compiled;
    };

    REQUIRE( frame() );
    CHECK( fake.has( "draw 36" ) );   // test.opaque
    CHECK( fake.has( "draw 3" ) );    // ne.output(sRGB でないバックバッファなので、シェーダーで符号化する経路)
    CHECK( fake.errors.empty() );

    SUBCASE( "仕様と違う形式を書く機能に置き換えると、その機能の id がエラーに出る" )
    {
        REQUIRE( pipeline->replace( "opaque", "test.bad_opaque" ) );
        const result<void> compiled = frame();
        REQUIRE_FALSE( compiled );
        CHECK( compiled.error().message.find( "[opaque]" ) != std::string::npos );
    }
    SUBCASE( "構成から外すと、必須のスロットを読む側がエラーになる" )
    {
        REQUIRE( pipeline->remove( "opaque" ) );
        const result<void> compiled = frame();
        REQUIRE_FALSE( compiled );
        CHECK( compiled.error().message.find( "[output]" ) != std::string::npos );

        REQUIRE( pipeline->add( render_phase::opaque, "opaque", "test.opaque" ) );
        CHECK( frame() );
        CHECK_FALSE( pipeline->add( render_phase::opaque, "opaque", "test.opaque" ) );   // id の重複
    }
    SUBCASE( "コードで作った機能は定義に載らず(文字に書いて読み直せる)、describe() には (code) として出る" )
    {
        pipeline->set( render_phase::opaque, "opaque", std::make_unique<test_opaque>( rhi::format::r16g16b16a16_float ) );
        CHECK( frame() );
        CHECK( std::ranges::none_of( pipeline->desc().entries, []( const render_pipeline_desc::entry& e ) { return e.id == "opaque"; } ) );
        CHECK( render_pipeline_desc::parse( pipeline->desc().to_text() ) );
        const std::vector<feature_info> described = pipeline->describe();
        CHECK( std::ranges::any_of( described, []( const feature_info& f ) { return f.id == "opaque" && f.type == render_pipeline::code_type; } ) );
    }
    graph.reset();
}

TEST_CASE_FIXTURE( pipeline_fixture, "パイプラインを破棄すると、機能のパイプラインも破棄される" )
{
    {
        rg_resource_pool pool( *device );
        render_graph graph( *device, pool );
        rg_blackboard blackboard( graph );
        const auto pipeline = create( "opaque opaque test.opaque\noutput output ne.output\n" );
        graph.reset();
        blackboard.set( slots::final_output, graph.import_back_buffer( "back", *swap_chain ) );
        render_view view;
        view.width = 320;
        view.height = 200;
        pipeline->build( graph, blackboard, view );   // ne.output はここでバックバッファの形式のパイプラインを作る
        CHECK( fake.live_pipelines == 1 );
        graph.reset();
    }
    CHECK( fake.live_pipelines == 0 );
}

TEST_CASE_FIXTURE( pipeline_fixture, "パラメータ: 定義・文字列・数値で読み書きでき、誤った値は値を変えずにエラー" )
{
    const auto pipeline = create( "after_opaque p test.parameters flag=true bias=-7 strength=0.25 mode=third count=8\n" );
    auto& feature = *static_cast<test_parameters*>( pipeline->find( "p" ) );
    CHECK( feature.flag );
    CHECK( feature.bias == -7 );
    CHECK( feature.count == 8 );
    CHECK( feature.strength == 0.25f );
    CHECK( feature.mode == test_mode::third );

    SUBCASE( "定義に戻すと同じものになり、値は正規化して残る" )
    {
        const std::string text = pipeline->desc().to_text();
        CHECK( render_pipeline_desc::parse( text ).value().to_text() == text );

        REQUIRE( pipeline->set_parameter( "p", "strength", "0.50" ) );
        CHECK( pipeline->desc().entries[ 0 ].parameters.size() == 5 );   // 同じ名前は上書き
        CHECK( pipeline->desc().to_text().find( "strength=0.5 " ) != std::string::npos );
    }

    SUBCASE( "範囲外・型違い・不明な名前" )
    {
        const std::pair<const char*, const char*> bad[] = {
            { "bias", "1" }, { "count", "2.5" }, { "count", "0" }, { "flag", "yes" }, { "mode", "fourth" }, { "strength", "abc" }, { "missing", "1" },
        };
        for( const auto& [ name, value ] : bad )
        {
            CAPTURE( name );
            CAPTURE( value );
            const result<void> set = pipeline->set_parameter( "p", name, value );
            REQUIRE_FALSE( set );
            CHECK( set.error().message.find( "[p]" ) != std::string::npos );
        }
        CHECK_FALSE( pipeline->set_parameter( "nothing", "x", "1" ) );
        CHECK( feature.bias == -7 );   // 失敗した設定は値を変えない
        CHECK( feature.count == 8 );
    }

    SUBCASE( "数値での読み書き(エディタ向け)" )
    {
        parameter_list list = pipeline->parameters( "p" );
        REQUIRE( list.items().size() == 5 );
        parameter& mode = *list.find( "mode" );
        CHECK( mode.type() == parameter_type::choice );
        CHECK( mode.value() == 2.0 );
        CHECK( mode.choices().size() == 3 );
        CHECK( mode.max() == 2.0 );
        REQUIRE( mode.set_value( 1.0 ) );
        CHECK( feature.mode == test_mode::second );
        CHECK( mode.to_text() == "second" );

        const parameter& bias = *list.find( "bias" );
        CHECK( bias.type() == parameter_type::integer );
        CHECK( bias.min() == -10.0 );
    }

    SUBCASE( "種類を置き換えると、パラメータは既定値に戻る" )
    {
        REQUIRE( pipeline->replace( "p", "test.parameters" ) );
        CHECK( pipeline->desc().entries[ 0 ].parameters.empty() );
        CHECK( static_cast<test_parameters*>( pipeline->find( "p" ) )->bias == -4 );
    }

    SUBCASE( "不明なパラメータを書いた定義からは作れない" )
    {
        const auto created =
            render_pipeline::create( render_pipeline_desc::parse( "opaque p test.parameters speed=1" ).value(), registry, context );
        REQUIRE_FALSE( created );
        CHECK( created.error().message.find( "speed" ) != std::string::npos );
    }
}

TEST_CASE_FIXTURE( pipeline_fixture, "組み込みの機能のパラメータ" )
{
    test::shader_folder all_shaders{ "ne.tonemap.cs", "ne.gtao_prefilter.cs", "ne.gtao_main.cs", "ne.gtao_denoise.cs" };
    const feature_context all{ *device, all_shaders.path() };
    auto pipeline = render_pipeline::create(
        render_pipeline_desc::parse( "after_opaque gtao ne.gtao quality=ultra half_resolution=true\noutput tonemap ne.tonemap mode=neutral\n" ).value(),
        registry, all );
    REQUIRE_MESSAGE( pipeline, ( pipeline ? std::string() : pipeline.error().message ) );
    CHECK( pipeline.value()->parameters( "gtao" ).find( "quality" )->to_text() == "ultra" );
    CHECK( pipeline.value()->parameters( "tonemap" ).find( "mode" )->to_text() == "neutral" );
    CHECK_FALSE( pipeline.value()->set_parameter( "tonemap", "mode", "aces" ) );
}

TEST_CASE( "パラメータ: 色は \"r,g,b\" の文字列か color() / set_color() で読み書きし、範囲は成分ごと" )
{
    glm::vec3 value( 1.0f, 0.5f, 0.0f );
    parameter_list list;
    list.add( "color", value, 0.0f, 2.0f );
    parameter& color = *list.find( "color" );
    CHECK( color.type() == parameter_type::color );
    CHECK( color.to_text() == "1,0.5,0" );
    REQUIRE( color.set_text( "0.25,2,0" ) );
    CHECK( value == glm::vec3( 0.25f, 2.0f, 0.0f ) );
    REQUIRE( color.set_color( glm::vec3( 0.0f, 0.0f, 1.0f ) ) );
    CHECK( color.color() == glm::vec3( 0.0f, 0.0f, 1.0f ) );
    for( const char* text : { "1,2", "1,2,3,4", "1,,2", "a,b,c", "0,0,3", "-1,0,0", "" } )
    {
        CAPTURE( text );
        CHECK_FALSE( color.set_text( text ) );
    }
    CHECK_FALSE( color.set_value( 1.0 ) );   // 数値 1 つでは表せない
    CHECK( value == glm::vec3( 0.0f, 0.0f, 1.0f ) );   // 失敗した設定は値を変えない

    float scalar = 0.0f;
    list.add( "scalar", scalar, 0.0f, 1.0f );
    CHECK_FALSE( list.find( "scalar" )->color() );
    CHECK_FALSE( list.find( "scalar" )->set_color( glm::vec3( 0.0f ) ) );
}

TEST_CASE_FIXTURE( pipeline_fixture, "describe: 定義の機能を順に、パラメータの型・範囲・今の値・書いてあるかを付けて" )
{
    const auto pipeline = create( "opaque o test.opaque\nafter_opaque p test.parameters bias=-7 mode=third\n" );
    const std::vector<feature_info> info = pipeline->describe();
    REQUIRE( info.size() == 2 );
    CHECK( info[ 0 ].id == "o" );
    CHECK( info[ 0 ].type == "test.opaque" );
    CHECK( info[ 0 ].parameters.empty() );
    CHECK( info[ 1 ].phase == render_phase::after_opaque );
    REQUIRE( info[ 1 ].parameters.size() == 5 );
    const auto find = [ & ]( std::string_view name ) {
        return *std::find_if( info[ 1 ].parameters.begin(), info[ 1 ].parameters.end(), [ & ]( const feature_parameter_info& p ) { return p.name == name; } );
    };
    CHECK( find( "flag" ).type == parameter_type::boolean );
    CHECK_FALSE( find( "flag" ).set );
    CHECK( find( "bias" ).value == "-7" );
    CHECK( find( "bias" ).set );
    CHECK( find( "bias" ).min == -10.0 );
    CHECK( find( "bias" ).max == 0.0 );
    CHECK( find( "strength" ).type == parameter_type::real );
    CHECK( find( "mode" ).type == parameter_type::choice );
    CHECK( find( "mode" ).choices == std::vector<std::string>{ "first", "second", "third" } );
    CHECK( find( "mode" ).value == "third" );
}
