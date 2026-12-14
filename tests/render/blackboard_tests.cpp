// ブラックボード: スロットの読み書き、形式の仕様、任意のスロットの既定値

#include "support/fake_rhi.h"

#include "ne/render/blackboard.h"
#include "ne/render/slots.h"

#include <doctest/doctest.h>

using namespace ne;
using namespace ne::render;

namespace
{
    struct blackboard_fixture
    {
        std::unique_ptr<rhi::device> device = test::create_fake_device();
        rg_resource_pool pool{ *device };
        render_graph graph{ *device, pool };
        rg_blackboard blackboard{ graph };

        blackboard_fixture()
        {
            graph.reset();
            graph.set_scope( "test" );
        }
        ~blackboard_fixture() { graph.reset(); }

        rg_texture new_texture( rhi::format format )
        {
            struct data
            {
                rg_texture texture;
            };
            return graph
                .add_pass<data>(
                    "make", queue_type::graphics,
                    [ & ]( rg_builder& b, data& d ) {
                        d.texture = b.create_texture( "t", { .width = 4, .height = 4, .format = format } );
                        b.color_target( d.texture, rhi::load_op::clear );
                    },
                    []( const data&, rg_context& ) {} )
                .texture;
        }
    };
}

TEST_CASE_FIXTURE( blackboard_fixture, "書いたものを読める" )
{
    const rg_texture color = new_texture( rhi::format::r16g16b16a16_float );
    blackboard.set( slots::scene_color, color );
    CHECK( blackboard.get( slots::scene_color ) == color );
    CHECK( blackboard.find( slots::scene_color ) == color );
    CHECK( blackboard.contains( slots::scene_color ) );
    CHECK( blackboard.entries().front().writer == "test" );
    CHECK( graph.compile() );
}

TEST_CASE_FIXTURE( blackboard_fixture, "find() は既定値を作らない。get() は任意のスロットの既定値を作る" )
{
    CHECK_FALSE( blackboard.find( slots::bloom ) );
    CHECK_FALSE( blackboard.contains( slots::exposure ) );
    CHECK_FALSE( blackboard.find( slots::ambient_occlusion ) );

    const rg_texture ao = blackboard.get( slots::ambient_occlusion );
    REQUIRE( ao );
    CHECK( graph.desc( ao ).width == 1 );
    CHECK( blackboard.find( slots::ambient_occlusion ) == ao );
    CHECK( blackboard.get( slots::ambient_occlusion ) == ao );   // 同じフレームの2回目は使い回す

    CHECK_FALSE( blackboard.get( slots::exposure ) );   // 任意のバッファのスロットは、無ければ無効
    CHECK( graph.compile() );
}

TEST_CASE_FIXTURE( blackboard_fixture, "必須のスロットが無い・形式が仕様と違うのはエラー" )
{
    SUBCASE( "必須のスロット" )
    {
        CHECK_FALSE( blackboard.get( slots::gbuffer_a ) );
    }
    SUBCASE( "形式" )
    {
        blackboard.set( slots::scene_color, new_texture( rhi::format::r8g8b8a8_unorm ) );
        CHECK_FALSE( blackboard.contains( slots::scene_color ) );
    }
    const result<void> compiled = graph.compile();
    REQUIRE_FALSE( compiled );
    CHECK( compiled.error().message.find( "[test]" ) != std::string::npos );
}
