// ne.debug_draw(隠れる線と重ねる線)

#include "renderer_fixture.h"

#include <cstring>

using namespace ne;
using namespace ne::render;
using namespace ne::render::testing;

TEST_CASE_FIXTURE( renderer_fixture, "ne.debug_draw: 隠れる線は奥行きと比べ、重ねる線は続けて描く。線が無ければ何もしない" )
{
    const auto pipeline = create_pipeline( R"(
prepare      scene_upload ne.scene_upload
opaque       opaque       ne.gbuffer
lighting     lighting     ne.lighting
output       tonemap      ne.tonemap
output       debug_draw   ne.debug_draw
output       output       ne.output
)" );
    render( *pipeline );
    CHECK( fake.count( "draw 72" ) == 0 );

    scene::debug_draw lines;
    lines.box( glm::mat4( 1.0f ), glm::vec3( 1.0f ) );                       // 12 本
    lines.line( glm::vec3( 0.0f ), glm::vec3( 1.0f ), { .depth_test = false } );   // 1 本
    debug = lines.take( 0.0f );
    render( *pipeline );
    INFO( fake.dump() );
    // scene_color の上に、隠れる線、重ねる線を描いてから出力変換(draw 3)。scene_color はトーンマップが UAV で
    // 書き始めるので、グラフが先に discard している
    const auto position = [ & ]( std::string_view line, bool last = false ) {
        std::size_t found = std::string::npos;
        for( std::size_t i = 0; i < fake.log.size(); ++i )
        {
            if( fake.log[ i ] == line && ( last || found == std::string::npos ) )
            {
                found = i;
            }
        }
        return found;
    };
    CHECK( fake.count( "draw 3" ) == 1 );
    CHECK( fake.count( "discard " ) >= 1 );
    // 線 1 本は三角形 2 つ(6 頂点)
    REQUIRE( fake.has( "draw 72" ) );
    REQUIRE( fake.has( "draw 6" ) );
    CHECK( position( "draw 72" ) < position( "draw 6" ) );
    CHECK( position( "draw 6" ) < position( "draw 3", true ) );

    // 頂点は debug_draw.vertices にコピーしてある
    bool found = false;
    for( const auto& [ handle, buffer ] : fake.buffers )
    {
        if( buffer.name.find( "debug_draw.vertices" ) != std::string::npos && buffer.data.size() >= 26 * sizeof( scene::debug_vertex ) )
        {
            scene::debug_vertex last;
            std::memcpy( &last, buffer.data.data() + 25 * sizeof( scene::debug_vertex ), sizeof( last ) );
            found = last.position == glm::vec3( 1.0f );
        }
    }
    CHECK( found );
}
