// レンダーグラフ: パスの除去、バリア、実体の使い回し、宣言の誤り、非同期コンピュート、エイリアシング、パスの時間、
// compile() の結果の使い回し。
// 偽の rhi の記録(fake_device::log)でコマンドの並びを確認、fake_device::errors で状態の誤りが無いことを確認する。

#include "support/fake_rhi.h"

#include "ne/render/blackboard.h"
#include "ne/render/render_graph.h"
#include "ne/render/slots.h"
#include "ne/rhi/unique_handle.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <functional>
#include <map>
#include <string>
#include <vector>

using namespace ne;
using namespace ne::render;

namespace
{
    constexpr rhi::format rgba16f = rhi::format::r16g16b16a16_float;
    constexpr rhi::format r8 = rhi::format::r8_unorm;
    constexpr rhi::format d32 = rhi::format::d32_float;

    rg_texture_desc texture( u32 width, u32 height, rhi::format format ) { return { .width = width, .height = height, .format = format }; }

    struct graph_fixture
    {
        std::unique_ptr<rhi::device> device = test::create_fake_device();
        test::fake_device& fake = test::fake( *device );
        std::unique_ptr<rhi::swap_chain> swap_chain = device->create_swap_chain( { .width = 640, .height = 360 } ).value();
        rg_resource_pool pool{ *device };
        render_graph graph{ *device, pool };
        rg_blackboard blackboard{ graph };
        std::vector<std::string> order;   // 記録したパスの順(compute キューのパスは "@C" が付く)

        graph_fixture()
        {
            graph.set_async_compute( false );
            graph.set_aliasing( false );
        }
        ~graph_fixture() { graph.reset(); }   // execute のラムダ(フレームのアリーナ)を先に破棄する

        void begin()
        {
            graph.reset();
            blackboard.reset();
            fake.log.clear();
            order.clear();
        }

        // compile して記録する(1 フレーム)
        result<void> finish()
        {
            rhi::command_context& commands = device->begin_frame();
            auto compiled = graph.compile();
            if( compiled )
            {
                graph.execute( commands );
            }
            device->end_frame();
            return compiled;
        }

        void finish_ok()
        {
            const result<void> compiled = finish();
            REQUIRE_MESSAGE( compiled, ( compiled ? std::string() : compiled.error().message ) );
            CHECK_MESSAGE( fake.errors.empty(), fake.errors.front() );
        }

        // 中身の無いパス(setup で宣言し、記録したら order に名前を残す)
        void pass( std::string_view name, queue_type queue, std::function<void( rg_builder& )> setup,
                   std::function<void( rg_context& )> execute = {} )
        {
            struct no_data
            {
            };
            graph.add_pass<no_data>(
                name, queue, [ & ]( rg_builder& builder, no_data& ) { setup( builder ); },
                [ log = &order, name = std::string( name ), compute = &fake.compute, execute = std::move( execute ) ](
                    const no_data&, rg_context& context ) {
                    log->push_back( &context.commands() == compute ? name + "@C" : name );
                    if( execute )
                    {
                        execute( context );
                    }
                } );
        }

        // compute キューのリストに、compute キューで扱えない状態の遷移が無いか
        bool compute_barriers_are_valid() const
        {
            return std::none_of( fake.log.begin(), fake.log.end(), []( const std::string& line ) {
                return line.starts_with( "C barrier" ) && ( line.find( "dw" ) != std::string::npos || line.find( "rt" ) != std::string::npos ||
                                                            line.find( "srv" ) != std::string::npos );
            } );
        }

        bool log_contains( std::string_view text ) const
        {
            return std::any_of( fake.log.begin(), fake.log.end(),
                                [ & ]( const std::string& line ) { return line.find( text ) != std::string::npos; } );
        }
    };

    // GBuffer → AO(compute の2パス)と影(graphics)→ ライティング → 出力(非同期コンピュートの典型)。size は画面の大きさ
    void build_async_frame( graph_fixture& f, u32 size = 64 )
    {
        f.begin();
        const rg_texture back = f.graph.import_back_buffer( "back", *f.swap_chain );
        rg_texture depth, normal, mips, ao, shadow, lit;
        f.pass( "gbuffer", queue_type::graphics, [ & ]( rg_builder& b ) {
            depth = b.create_texture( "scene_depth", texture( size, size, d32 ) );
            normal = b.create_texture( "normal", texture( size, size, rhi::format::r8g8b8a8_unorm ) );
            b.color_target( normal, rhi::load_op::clear );
            b.depth_target( depth, { .load = rhi::load_op::clear } );
        } );
        f.pass( "ao.prefilter", queue_type::async_compute, [ & ]( rg_builder& b ) {
            b.read( depth );
            mips = b.write( b.create_texture( "mips", { .width = size, .height = size, .format = rhi::format::r32_float, .mip_levels = 5 } ) );
        } );
        f.pass( "ao.main", queue_type::async_compute, [ & ]( rg_builder& b ) {
            b.read( mips );
            b.read( normal );
            ao = b.write( b.create_texture( "ao", texture( size, size, r8 ) ) );
        } );
        f.pass( "shadow", queue_type::graphics, [ & ]( rg_builder& b ) {
            shadow = b.create_texture( "shadow", texture( 128, 128, d32 ) );
            b.depth_target( shadow, { .load = rhi::load_op::clear } );
        } );
        f.pass( "lighting", queue_type::graphics, [ & ]( rg_builder& b ) {
            b.read( depth );
            b.read( normal );
            b.read( ao );
            b.read( shadow );
            lit = b.write( b.create_texture( "lit", texture( size, size, rgba16f ) ) );
        } );
        f.pass( "output", queue_type::graphics, [ & ]( rg_builder& b ) {
            b.read( lit );
            b.color_target( back, rhi::load_op::discard );
        } );
    }
}

TEST_CASE_FIXTURE( graph_fixture, "使われないパスは除かれ、バックバッファは描いた後に present に戻る" )
{
    const auto build = [ & ]( bool unused_pass ) {
        begin();
        blackboard.set( slots::final_output, graph.import_back_buffer( "back", *swap_chain ) );
        rg_texture color, depth;
        pass( "forward", queue_type::graphics, [ & ]( rg_builder& b ) {
            color = b.create_texture( "scene_color", texture( 640, 360, rgba16f ) );
            depth = b.create_texture( "scene_depth", texture( 640, 360, d32 ) );
            b.color_target( color, rhi::load_op::clear );
            b.depth_target( depth, { .load = rhi::load_op::clear } );
        } );
        blackboard.set( slots::scene_color, color );
        blackboard.set( slots::scene_depth, depth );
        if( unused_pass )
        {
            pass( "unused", queue_type::graphics,
                  [ & ]( rg_builder& b ) { b.color_target( b.create_texture( "junk", texture( 4, 4, r8 ) ), rhi::load_op::clear ); } );
        }
        const rg_texture scene_color = blackboard.get( slots::scene_color );
        const rg_texture output = blackboard.get( slots::final_output );
        const rg_texture ao = blackboard.get( slots::ambient_occlusion );   // 書くパスが無いので既定値(1x1 の白)
        pass( "output", queue_type::graphics, [ & ]( rg_builder& b ) {
            b.read( scene_color );
            b.read( ao );
            b.color_target( output, rhi::load_op::discard );
        } );
        finish_ok();
    };

    build( true );
    CHECK( order == std::vector<std::string>{ "forward", "output" } );
    CHECK( graph.statistics().culled_passes == 1 );
    CHECK( fake.has( "barrier BB common->rt" ) );
    CHECK( fake.has( "barrier BB rt->common" ) );
    CHECK( fake.count( "barrier T" ) >= 2 );   // scene_color と既定の AO を rt → srv

    SUBCASE( "次のフレームは実体を使い回し、前のフレームの状態から遷移する" )
    {
        build( false );
        CHECK( fake.count( "create" ) == 0 );
        CHECK( log_contains( "srv->rt" ) );
    }
}

TEST_CASE_FIXTURE( graph_fixture, "バッファ: 連続する読み取りは1回の遷移にまとめ、UAV への書き込みが続けば UAV バリア" )
{
    const rhi::unique_buffer instances = rhi::adopt( *device, device->create_buffer( { .size = 256 } ) ).value();
    begin();
    const rg_buffer imported = graph.import_buffer( "instances", instances.get() );
    CHECK( graph.import_buffer( "again", instances.get() ) == imported );   // 同じ実体は同じハンドル

    const rg_texture back = graph.import_back_buffer( "back", *swap_chain );
    rg_buffer commands, visible;
    pass( "reset", queue_type::async_compute, [ & ]( rg_builder& b ) {
        commands = b.write( b.create_buffer( "commands", { 400 } ) );
        visible = b.write( b.create_buffer( "visible", { 4000 } ) );
        b.read( imported );
    } );
    pass( "cull", queue_type::async_compute, [ & ]( rg_builder& b ) {
        b.write( commands );
        b.write( visible );
        b.read( imported );
    } );
    pass( "draw", queue_type::graphics, [ & ]( rg_builder& b ) {
        b.read( commands, rg_access::indirect_argument );
        b.read( visible );
        b.read( imported );
        b.color_target( back, rhi::load_op::clear );
    } );
    pass( "draw2", queue_type::graphics, [ & ]( rg_builder& b ) {
        b.read( commands, rg_access::indirect_argument );
        b.read( commands, rg_access::shader_read );
        b.color_target( back );
    } );
    finish_ok();

    const std::string scene_buffer = rhi::fake_name( instances.get() );
    CHECK( order == std::vector<std::string>{ "reset", "cull", "draw", "draw2" } );
    CHECK( fake.count( "uav B" ) == 2 );                                  // commands と visible の UAV → UAV
    CHECK( fake.has( "barrier " + scene_buffer + " common->srv" ) );     // 3 パスの読み取りを1回の遷移に
    CHECK( fake.count( "barrier " + scene_buffer ) == 1 );
    CHECK( std::count_if( fake.log.begin(), fake.log.end(),
                          []( const std::string& l ) { return l.ends_with( "uav->srv|indirect" ); } ) == 1 );   // draw と draw2 をまとめた
}

TEST_CASE_FIXTURE( graph_fixture, "寿命が重ならない一時テクスチャは同じ実体を使う" )
{
    std::vector<rhi::texture_handle> physical;
    const auto capture = [ & ]( std::vector<rg_texture> textures ) {
        return [ &physical, textures ]( rg_context& context ) {
            for( const rg_texture t : textures )
            {
                physical.push_back( context.texture( t ) );
            }
        };
    };

    SUBCASE( "同時に使うものは別" )
    {
        begin();
        rg_texture a, b;
        pass( "a1", queue_type::graphics, [ & ]( rg_builder& builder ) {
            a = builder.create_texture( "a", texture( 64, 64, r8 ) );
            builder.color_target( a, rhi::load_op::clear );
        } );
        pass( "a2", queue_type::graphics, [ & ]( rg_builder& builder ) {
            builder.read( a );
            b = builder.create_texture( "b", texture( 64, 64, r8 ) );
            builder.color_target( b, rhi::load_op::clear );
        } );
        pass( "a3", queue_type::graphics, [ & ]( rg_builder& builder ) {   // 出力を誰も読まない
            builder.read( b );
            builder.color_target( builder.create_texture( "c", texture( 64, 64, r8 ) ), rhi::load_op::clear );
        } );
        pass( "sink", queue_type::graphics, [ & ]( rg_builder& builder ) {
            builder.side_effect();
            builder.read( b );
        } );
        pass( "probe", queue_type::graphics, []( rg_builder& builder ) { builder.side_effect(); }, capture( { a, b } ) );
        finish_ok();
        CHECK( graph.statistics().culled_passes == 1 );
        REQUIRE( physical.size() == 2 );
        CHECK( physical[ 0 ] != physical[ 1 ] );
    }

    SUBCASE( "寿命が重ならなければ同じ実体で、前の使い方の状態から遷移する" )
    {
        begin();
        rg_texture x, y;
        pass( "x1", queue_type::graphics, [ & ]( rg_builder& b ) {
            x = b.create_texture( "x", texture( 64, 64, r8 ) );
            b.color_target( x, rhi::load_op::clear );
        } );
        pass( "x2", queue_type::graphics, [ & ]( rg_builder& b ) {
            b.read( x );
            b.side_effect();
        } );
        pass( "y1", queue_type::graphics, [ & ]( rg_builder& b ) {
            y = b.create_texture( "y", texture( 64, 64, r8 ) );
            b.color_target( y, rhi::load_op::clear );
        } );
        pass(
            "y2", queue_type::graphics,
            [ & ]( rg_builder& b ) {
                b.read( y );
                b.side_effect();
            },
            capture( { x, y } ) );
        finish_ok();
        REQUIRE( physical.size() == 2 );
        CHECK( physical[ 0 ] == physical[ 1 ] );
        CHECK( log_contains( "srv->rt" ) );
    }
}

TEST_CASE_FIXTURE( graph_fixture, "宣言の誤りは、どのフィーチャーの問題かを付けたエラーになる" )
{
    const auto expect_error = [ & ]( std::string_view scope, const std::function<void()>& build ) {
        begin();
        graph.set_scope( scope );
        build();
        const result<void> compiled = finish();
        REQUIRE_FALSE( compiled );
        MESSAGE( compiled.error().message );
        CHECK( compiled.error().message.find( std::string( "[" ) + std::string( scope ) + "]" ) != std::string::npos );
    };

    expect_error( "user.read_before_write", [ & ] {
        pass( "p", queue_type::graphics, []( rg_builder& b ) {
            b.read( b.create_texture( "t", texture( 8, 8, r8 ) ) );
            b.side_effect();
        } );
    } );
    expect_error( "user.load_transient", [ & ] {
        pass( "p", queue_type::graphics, []( rg_builder& b ) {
            b.color_target( b.create_texture( "t", texture( 8, 8, r8 ) ) );   // load_op::load
            b.side_effect();
        } );
    } );
    expect_error( "user.read_and_write", [ & ] {
        const rg_texture back = graph.import_back_buffer( "back", *swap_chain );
        pass( "p", queue_type::graphics, [ & ]( rg_builder& b ) {
            b.read( back );
            b.color_target( back );
        } );
    } );
    expect_error( "ne.output", [ & ] { (void)blackboard.get( slots::scene_color ); } );   // 必須のスロットが無い
    expect_error( "user.gbuffer", [ & ] {                                                // 形式の仕様違反
        pass( "p", queue_type::graphics, [ & ]( rg_builder& b ) {
            const rg_texture t = b.create_texture( "c", texture( 8, 8, rhi::format::r8g8b8a8_unorm ) );
            b.color_target( t, rhi::load_op::clear );
            blackboard.set( slots::scene_color, t );
        } );
    } );
    expect_error( "user.uav_then_target_async", [ & ] {   // 描く先にもするテクスチャを compute キューで使い始める(discard できない)
        graph.set_async_compute( true );
        rg_texture t;
        pass( "write", queue_type::async_compute, [ & ]( rg_builder& b ) { t = b.write( b.create_texture( "t", texture( 8, 8, r8 ) ) ); } );
        pass( "draw", queue_type::graphics, [ & ]( rg_builder& b ) {
            b.color_target( t, rhi::load_op::load );
            b.side_effect();
        } );
    } );
    expect_error( "user.shadow", [ & ] {   // テクスチャ配列の範囲外のスライス
        pass( "p", queue_type::graphics, []( rg_builder& b ) {
            const rg_texture map = b.create_texture( "map", { .width = 8, .height = 8, .format = d32, .array_size = 4 } );
            b.depth_target( map, { .load = rhi::load_op::clear, .array_slice = 4 } );
        } );
    } );
}

TEST_CASE_FIXTURE( graph_fixture, "描く先にもする一時テクスチャを UAV で使い始めると、グラフが先に discard する" )
{
    for( const bool aliasing : { false, true } )
    {
        CAPTURE( aliasing );
        graph.set_aliasing( aliasing );
        begin();
        rg_texture t;
        std::string name;
        pass(
            "write", queue_type::graphics, [ & ]( rg_builder& b ) { t = b.write( b.create_texture( "t", texture( 8, 8, r8 ) ) ); },
            [ & ]( rg_context& context ) { name = rhi::fake_name( context.texture( t ) ); } );
        pass( "draw", queue_type::graphics, [ & ]( rg_builder& b ) {
            b.color_target( t, rhi::load_op::load );
            b.side_effect();
        } );
        finish_ok();
        INFO( fake.dump() );
        const auto at = [ & ]( const std::string& line ) {
            return std::find( fake.log.begin(), fake.log.end(), line ) - fake.log.begin();
        };
        REQUIRE( fake.has( "discard " + name ) );
        CHECK( at( "discard " + name ) < at( "barrier " + name + " rt->uav" ) );
        CHECK( at( "barrier " + name + " rt->uav" ) < at( "barrier " + name + " uav->rt" ) );
        CHECK( fake.count( "discard " ) == 1 );
    }
}

TEST_CASE_FIXTURE( graph_fixture, "使われなくなった実体は解放される" )
{
    SUBCASE( "しばらく使われなかったもの" )
    {
        begin();
        pass( "p", queue_type::graphics, []( rg_builder& b ) {
            b.color_target( b.create_texture( "t", texture( 64, 64, r8 ) ), rhi::load_op::clear );
            b.side_effect();
        } );
        finish_ok();
        REQUIRE( pool.texture_count() == 1 );

        pool.set_max_idle_frames( 3 );
        for( int i = 0; i < 5; ++i )
        {
            begin();
            finish_ok();
        }
        CHECK( pool.texture_count() == 0 );
    }

    SUBCASE( "リサイズ中: 毎フレーム大きさが変わっても、古い大きさの実体はすぐに解放される" )
    {
        std::size_t max_live = 0;
        for( u32 frame = 0; frame < 300; ++frame )
        {
            begin();
            const u32 w = 200 + frame * 3;
            const u32 h = 100 + frame * 2;
            pass( "p", queue_type::graphics, [ & ]( rg_builder& b ) {
                b.color_target( b.create_texture( "c", texture( w, h, rgba16f ) ), rhi::load_op::clear );
                b.depth_target( b.create_texture( "z", texture( w, h, d32 ) ), { .load = rhi::load_op::clear } );
                b.side_effect();
            } );
            finish_ok();
            max_live = std::max( max_live, fake.textures.size() );
        }
        CHECK( max_live <= 4 );   // 今の大きさの2つ + 前の大きさの2つ(次の reset で解放)
    }
}

TEST_CASE_FIXTURE( graph_fixture, "テクスチャ配列のスライスに順に描き、スライスの間にはバリアを入れない" )
{
    begin();
    rg_texture map;
    for( u32 slice = 0; slice < 4; ++slice )
    {
        pass( "shadow", queue_type::graphics, [ & ]( rg_builder& b ) {
            if( !map )
            {
                map = b.create_texture( "directional_shadow", { .width = 256, .height = 256, .format = d32, .array_size = 4 } );
            }
            b.depth_target( map, { .load = rhi::load_op::clear, .array_slice = slice } );
        } );
    }
    pass( "lighting", queue_type::async_compute, [ & ]( rg_builder& b ) {
        b.read( map );
        b.side_effect();
    } );
    finish_ok();

    CHECK( fake.count( "begin" ) == 4 );
    CHECK( fake.count( "barrier" ) == 1 );   // 描き終わってから dw → srv の1回
    CHECK( log_contains( "slice 3" ) );
    CHECK( fake.textures.rbegin()->second.desc.array_size == 4 );
}

TEST_CASE_FIXTURE( graph_fixture, "非同期コンピュート: キューをまたぐ依存のところだけ送信して待つ" )
{
    graph.set_async_compute( true );
    build_async_frame( *this );
    finish_ok();
    INFO( fake.dump() );

    CHECK( order == std::vector<std::string>{ "gbuffer", "ao.prefilter@C", "ao.main@C", "shadow", "lighting", "output" } );
    CHECK( compute_barriers_are_valid() );
    // 深度と法線は gbuffer の直後に graphics で csr へ遷移し、graphics を送信して compute がそれを待つ
    REQUIRE( fake.find( "submit G" ) != std::string::npos );
    CHECK( fake.find_prefix( "wait C<-G" ) > fake.find( "submit G" ) );
    // ライティングの前に、graphics が compute を待つ
    REQUIRE( fake.find( "submit C" ) != std::string::npos );
    CHECK( fake.find_prefix( "wait G<-C" ) > fake.find( "submit C" ) );
    CHECK( graph.statistics().queue_waits == 2 );
    CHECK( graph.statistics().async_passes == 2 );

    SUBCASE( "止めると、同じ構成を graphics キューだけで順に記録する" )
    {
        graph.set_async_compute( false );
        build_async_frame( *this );
        finish_ok();
        CHECK( fake.count( "submit" ) == 0 );
        CHECK( fake.count( "wait" ) == 0 );
        CHECK( fake.count( "C " ) == 0 );
        CHECK( order == std::vector<std::string>{ "gbuffer", "ao.prefilter", "ao.main", "shadow", "lighting", "output" } );
    }

    SUBCASE( "次のフレーム: 実体に残った状態から、compute キューで使える状態に graphics で遷移する" )
    {
        build_async_frame( *this );
        finish_ok();
        INFO( fake.dump() );
        CHECK( compute_barriers_are_valid() );
    }
}

TEST_CASE_FIXTURE( graph_fixture, "非同期コンピュート: 並んで進められる graphics のパスが無ければ、graphics キューで動かす" )
{
    graph.set_async_compute( true );
    // passes の名前の順にパスを足す。名前の先頭が c なら compute。読む・書くテクスチャは 1 文字ずつの名前
    struct declared_pass
    {
        std::string name;
        std::string reads;
        std::string writes;
    };
    const auto run = [ & ]( const std::vector<declared_pass>& passes ) {
        begin();
        std::map<char, rg_texture> textures;
        for( const declared_pass& declared : passes )
        {
            pass( declared.name.c_str(), declared.name.starts_with( 'c' ) ? queue_type::async_compute : queue_type::graphics, [ & ]( rg_builder& b ) {
                for( const char t : declared.reads )
                {
                    b.read( textures.at( t ) );
                }
                for( const char t : declared.writes )
                {
                    textures[ t ] = b.write( b.create_texture( "t", texture( 8, 8, r8 ) ) );
                }
                b.side_effect();
            } );
        }
        finish_ok();
    };
    using names = std::vector<std::string>;

    SUBCASE( "直後のパスが結果を読む" )
    {
        run( { { "g0", "", "a" }, { "c0", "a", "b" }, { "c1", "b", "c" }, { "g1", "c", "d" }, { "g2", "", "e" } } );
        CHECK( order == names{ "g0", "c0", "c1", "g1", "g2" } );
        CHECK( graph.statistics().queue_waits == 0 );
        CHECK( graph.statistics().async_passes == 0 );
    }

    SUBCASE( "前にある無関係のパスは、待つために一緒に送信するので並ばない" )
    {
        run( { { "g0", "", "a" }, { "g1", "", "x" }, { "c0", "a", "b" }, { "g2", "b", "c" } } );
        CHECK( order == names{ "g0", "g1", "c0", "g2" } );
    }

    SUBCASE( "続いた compute のパスはまとめて決める(待たずに始められるものだけを compute キューに残さない)" )
    {
        run( { { "g0", "", "a" }, { "c0", "", "b" }, { "c1", "ab", "c" }, { "g1", "c", "d" } } );
        CHECK( order == names{ "g0", "c0", "c1", "g1" } );
        CHECK( graph.statistics().queue_waits == 0 );
    }

    SUBCASE( "同じテクスチャを読むだけのパスも、状態の遷移を待つので並ばない" )
    {
        run( { { "g0", "", "a" }, { "c0", "a", "b" }, { "g1", "a", "c" }, { "g2", "b", "d" } } );
        CHECK( order == names{ "g0", "c0", "g1", "g2" } );
    }

    SUBCASE( "結果を待つ前に進められるパスがある" )
    {
        run( { { "g0", "", "a" }, { "c0", "a", "b" }, { "g1", "", "x" }, { "g2", "b", "c" } } );
        CHECK( order == names{ "g0", "c0@C", "g1", "g2" } );
        CHECK( graph.statistics().queue_waits == 2 );
    }

    SUBCASE( "compute の続き: 前の compute の結果だけを使うなら、間の graphics のパスと並ぶ" )
    {
        run( { { "g0", "", "a" }, { "c0", "a", "b" }, { "g1", "", "x" }, { "c1", "b", "c" }, { "g2", "c", "d" } } );
        CHECK( order == names{ "g0", "c0@C", "g1", "c1@C", "g2" } );
        CHECK( graph.statistics().queue_waits == 2 );
    }

    SUBCASE( "影と並ぶ AO は compute キュー、並ぶ相手の無い露出は graphics キュー" )
    {
        run( { { "g0", "", "a" }, { "c0", "a", "b" }, { "g1", "", "x" }, { "g2", "bx", "l" }, { "c1", "l", "e" }, { "g3", "le", "o" } } );
        CHECK( order == names{ "g0", "c0@C", "g1", "g2", "c1", "g3" } );
        CHECK( graph.statistics().queue_waits == 2 );
    }
}

TEST_CASE_FIXTURE( graph_fixture, "graphics の読み取りの後の compute の読み取りは、graphics が csr に遷移して渡す" )
{
    graph.set_async_compute( true );
    begin();
    const rg_texture back = graph.import_back_buffer( "back", *swap_chain );
    rg_texture lit, bloom, histogram;
    pass( "light", queue_type::graphics, [ & ]( rg_builder& b ) { lit = b.write( b.create_texture( "X", texture( 64, 64, rgba16f ) ) ); } );
    pass( "bloom", queue_type::graphics, [ & ]( rg_builder& b ) {
        b.read( lit );
        bloom = b.write( b.create_texture( "Y", texture( 32, 32, rgba16f ) ) );
    } );
    pass( "histogram", queue_type::async_compute, [ & ]( rg_builder& b ) {
        b.read( lit );
        histogram = b.write( b.create_texture( "H", texture( 16, 16, r8 ) ) );
    } );
    pass( "beside", queue_type::graphics, []( rg_builder& b ) { b.side_effect(); } );   // histogram と並ぶ
    pass( "tonemap", queue_type::graphics, [ & ]( rg_builder& b ) {
        b.read( lit );
        b.read( bloom );
        b.read( histogram );
        b.color_target( back, rhi::load_op::discard );
    } );
    finish_ok();
    INFO( fake.dump() );

    CHECK( compute_barriers_are_valid() );
    CHECK( std::any_of( fake.log.begin(), fake.log.end(), []( const std::string& l ) {
        return !l.starts_with( "C " ) && l.find( "srv->csr" ) != std::string::npos;
    } ) );
}

TEST_CASE_FIXTURE( graph_fixture, "エイリアシング: 寿命が重ならないものは同じ場所に置き、使い始めに aliasing バリア" )
{
    graph.set_aliasing( true );
    const auto build = [ & ] {
        begin();
        const rg_texture back = graph.import_back_buffer( "back", *swap_chain );
        rg_texture a, used, c;
        pass( "a", queue_type::graphics, [ & ]( rg_builder& b ) {
            a = b.create_texture( "A", texture( 256, 256, rhi::format::r8g8b8a8_unorm ) );
            b.color_target( a, rhi::load_op::clear );
        } );
        pass( "use_a", queue_type::graphics, [ & ]( rg_builder& b ) {
            b.read( a );
            used = b.write( b.create_texture( "U", texture( 256, 256, r8 ) ) );
        } );
        pass( "c", queue_type::graphics, [ & ]( rg_builder& b ) {
            b.read( used );
            c = b.create_texture( "C", texture( 256, 256, rgba16f ) );
            b.color_target( c, rhi::load_op::clear );
        } );
        pass( "out", queue_type::graphics, [ & ]( rg_builder& b ) {
            b.read( c );
            b.color_target( back, rhi::load_op::discard );
        } );
        finish_ok();
    };

    build();
    INFO( fake.dump() );
    // A と C は render_targets の区分の先頭(@0)、U は textures の区分の先頭(@0)
    CHECK( std::count_if( fake.log.begin(), fake.log.end(),
                          []( const std::string& l ) { return l.starts_with( "create" ) && l.ends_with( " @0" ); } ) == 3 );
    CHECK( fake.count( "alias" ) == 1 );   // C の使い始め
    CHECK( graph.statistics().aliased_memory < graph.statistics().unaliased_memory );

    SUBCASE( "次のフレームは作り直さない(A も、前のフレームの C から使い替える)" )
    {
        build();
        CHECK( fake.count( "create" ) == 0 );
        CHECK( fake.count( "memory" ) == 0 );
        CHECK( fake.count( "alias" ) == 2 );
    }

    SUBCASE( "止めると aliasing バリアは無い" )
    {
        graph.set_aliasing( false );
        build();
        CHECK( fake.count( "alias" ) == 0 );
    }

    SUBCASE( "非同期コンピュートと併用できる" )
    {
        graph.set_async_compute( true );
        for( int frame = 0; frame < 2; ++frame )
        {
            build_async_frame( *this );
            finish_ok();
            CHECK( compute_barriers_are_valid() );
            CHECK( graph.statistics().queue_waits == 2 );
        }
    }
}

TEST_CASE_FIXTURE( graph_fixture, "パスの GPU 時間: 開始の時刻はこのグラフの最初のパスを 0 にし、キューをまたいで並走が分かる" )
{
    graph.set_async_compute( true );
    for( u64 frame = 0; frame < 4; ++frame )
    {
        // タイマーの番号 i の開始は 10 + i(compute のパスも同じ時計)。番号 2 だけ前に戻す(compute が先に動いた)
        fake.timer_milliseconds.assign( 64, 0.5f );
        fake.timer_begin_ms.clear();
        for( u32 i = 0; i < 64; ++i )
        {
            fake.timer_begin_ms.push_back( 10.0f + static_cast<float>( i ) );
        }
        fake.timer_begin_ms[ 2 ] = 9.0f;
        build_async_frame( *this );
        finish_ok();
    }
    const std::span<const rg_pass_timing> timings = graph.pass_timings();
    REQUIRE( timings.size() == 6 );
    const auto earliest = std::ranges::min_element( timings, {}, &rg_pass_timing::start_ms );
    CHECK( earliest->start_ms == 0.0f );   // 一番早いパスが 0
    for( const rg_pass_timing& t : timings )
    {
        CHECK( t.start_ms >= 0.0f );
    }
    // 番号の順の差はそのまま(並べ替えない)
    CHECK( timings[ 3 ].start_ms - timings[ 0 ].start_ms > 0.0f );
    fake.timer_begin_ms.clear();
}

TEST_CASE_FIXTURE( graph_fixture, "パスの GPU 時間: 結果が届いたフレームのパスの名前・キューと対応する" )
{
    graph.set_async_compute( true );
    for( u64 frame = 0; frame < 4; ++frame )
    {
        // 偽の rhi は、frames_in_flight フレーム前の結果として「フレーム番号 × 1000 + タイマーの番号」を返す
        fake.timer_milliseconds.clear();
        for( u32 i = 0; i < 64; ++i )
        {
            fake.timer_milliseconds.push_back( static_cast<float>( ( frame - rhi::frames_in_flight ) * 1000 + i ) );
        }
        build_async_frame( *this );
        finish_ok();
    }

    // フレーム 3 で届くのはフレーム 1 の結果
    const std::span<const rg_pass_timing> timings = graph.pass_timings();
    REQUIRE( timings.size() == 6 );
    for( std::size_t i = 0; i < timings.size(); ++i )
    {
        CHECK( timings[ i ].milliseconds == static_cast<float>( 1000 + i ) );
    }
    CHECK( timings[ 0 ].name == "gbuffer" );
    CHECK( timings[ 1 ].name == "ao.prefilter" );
    CHECK( timings[ 1 ].queue == queue_type::async_compute );
    CHECK( timings[ 5 ].name == "output" );

    SUBCASE( "止めるとタイマーを使わない" )
    {
        graph.set_pass_timing( false );
        build_async_frame( *this );
        finish_ok();
        CHECK( fake.timers_used == 0 );
    }
}

namespace
{
    // history_texture() の1フレーム: previous を読んで current に UAV で書く。読んだ実体と書いた実体を返す
    struct history_frame
    {
        bool valid = false;
        rhi::texture_handle previous;
        rhi::texture_handle current;
    };

    history_frame run_history_frame( graph_fixture& f, const rg_texture_desc& desc, bool write = true )
    {
        f.begin();
        f.graph.set_scope( "taa" );
        const rg_texture_history history = f.graph.history_texture( "history", desc );
        history_frame recorded{ .valid = history.valid };
        if( write )
        {
            f.pass( "resolve", queue_type::graphics,
                    [ & ]( rg_builder& b ) {
                        b.read( history.previous );
                        b.write( history.current );
                    },
                    [ &recorded, previous = history.previous, current = history.current ]( rg_context& context ) {
                        recorded.previous = context.texture( previous );
                        recorded.current = context.texture( current );
                    } );
        }
        f.finish_ok();
        return recorded;
    }

    std::size_t texture_count( test::fake_device& fake, std::string_view prefix )
    {
        std::scoped_lock lock( fake.mutex );
        return static_cast<std::size_t>(
            std::ranges::count_if( fake.textures, [ & ]( const auto& t ) { return t.second.name.starts_with( prefix ); } ) );
    }
}

TEST_CASE_FIXTURE( graph_fixture, "history_texture: 2枚を交互に使い、前のフレームに書いた方を previous として読む" )
{
    const rg_texture_desc desc = texture( 64, 64, rgba16f );
    const history_frame first = run_history_frame( *this, desc );
    CHECK_FALSE( first.valid );   // 初めて
    history_frame last = first;
    for( int i = 0; i < 4; ++i )
    {
        const history_frame next = run_history_frame( *this, desc );   // 偽の rhi が状態の食い違いを errors に記録する
        CHECK( next.valid );
        CHECK( next.previous == last.current );
        CHECK( next.current == last.previous );
        last = next;
    }
    CHECK( texture_count( fake, "rg.taa.history." ) == 2 );   // 鍵はスコープ(フィーチャーの id)+ 名前
}

TEST_CASE_FIXTURE( graph_fixture, "history_texture: 前の中身を使えないときは valid が false" )
{
    const rg_texture_desc desc = texture( 64, 64, rgba16f );
    run_history_frame( *this, desc );
    const history_frame written = run_history_frame( *this, desc );
    REQUIRE( written.valid );

    SUBCASE( "大きさが変わったら作り直す" )
    {
        CHECK_FALSE( run_history_frame( *this, texture( 32, 32, rgba16f ) ).valid );
        for( u32 i = 0; i < rhi::frames_in_flight + 1; ++i )
        {
            CHECK( run_history_frame( *this, texture( 32, 32, rgba16f ) ).valid );
        }
        CHECK( texture_count( fake, "rg.taa.history." ) == 2 );   // 古い2枚は GPU の使用が終わってから解放された
    }
    SUBCASE( "invalidate_history() のフレームだけ" )
    {
        begin();
        graph.invalidate_history();
        graph.set_scope( "taa" );
        const rg_texture_history history = graph.history_texture( "history", desc );
        CHECK_FALSE( history.valid );
        pass( "resolve", queue_type::graphics, [ & ]( rg_builder& b ) { b.write( history.current ); } );
        finish_ok();
        CHECK( run_history_frame( *this, desc ).valid );
    }
    SUBCASE( "compile() に失敗したフレームは中身も状態も前のまま" )
    {
        begin();
        graph.set_scope( "taa" );
        const rg_texture_history history = graph.history_texture( "history", desc );
        pass( "resolve", queue_type::graphics, [ & ]( rg_builder& b ) { b.write( history.current ); } );
        graph.error( "わざと失敗させる" );
        CHECK_FALSE( finish() );
        const history_frame next = run_history_frame( *this, desc );
        CHECK( next.valid );
        CHECK( next.previous == written.current );
    }
    SUBCASE( "書くパスが無かったフレームは中身を残さない(入れ替えない)" )
    {
        run_history_frame( *this, desc, false );
        const history_frame next = run_history_frame( *this, desc );
        CHECK( next.valid );
        CHECK( next.previous == written.current );
    }
}

TEST_CASE_FIXTURE( graph_fixture, "history_texture: usage を超える使い方と、同じ名前の2回目はエラー" )
{
    SUBCASE( "usage を超える" )
    {
        begin();
        graph.set_scope( "taa" );
        const rg_texture_history history = graph.history_texture( "history", texture( 64, 64, rgba16f ) );
        pass( "draw", queue_type::graphics, [ & ]( rg_builder& b ) { b.color_target( history.current, rhi::load_op::clear ); } );
        const result<void> compiled = finish();
        REQUIRE_FALSE( compiled );
        CHECK( compiled.error().message.find( "usage" ) != std::string::npos );
    }
    SUBCASE( "同じスコープと名前を1フレームに2回" )
    {
        begin();
        graph.set_scope( "taa" );
        graph.history_texture( "history", texture( 64, 64, rgba16f ) );
        CHECK_FALSE( graph.history_texture( "history", texture( 64, 64, rgba16f ) ).current );
        CHECK_FALSE( finish() );
    }
    SUBCASE( "スコープが違えば別のもの" )
    {
        begin();
        graph.set_scope( "a" );
        const rg_texture_history a = graph.history_texture( "history", texture( 64, 64, rgba16f ) );
        graph.set_scope( "b" );
        const rg_texture_history b = graph.history_texture( "history", texture( 64, 64, rgba16f ) );
        CHECK( a.current != b.current );
        finish_ok();
    }
}

TEST_CASE_FIXTURE( graph_fixture, "persistent_buffer: 書いたフレームの後は valid、使われなくなったら解放する" )
{
    const auto frame = [ & ]( bool invalidate ) {
        begin();
        if( invalidate )
        {
            graph.invalidate_history();
        }
        graph.set_scope( "exposure" );
        const rg_persistent_buffer state = graph.persistent_buffer( "state", { 16 } );
        pass( "adapt", queue_type::async_compute, [ & ]( rg_builder& b ) { b.write( state.buffer ); } );
        finish_ok();
        return state.valid;
    };
    CHECK_FALSE( frame( false ) );
    CHECK( frame( false ) );
    CHECK_FALSE( frame( true ) );
    CHECK( frame( false ) );
    {
        std::scoped_lock lock( fake.mutex );
        CHECK( std::ranges::count_if( fake.buffers, []( const auto& b ) { return b.second.name == "rg.exposure.state"; } ) == 1 );
    }

    pool.set_max_idle_frames( 3 );
    for( int i = 0; i < 6; ++i )
    {
        begin();
        finish_ok();
    }
    std::scoped_lock lock( fake.mutex );
    CHECK( std::ranges::none_of( fake.buffers, []( const auto& b ) { return b.second.name == "rg.exposure.state"; } ) );
}

TEST_CASE_FIXTURE( graph_fixture, "persistent_texture: 1枚を使い続け、書いたフレームだけ writes が増える(描く先にもできる)" )
{
    const rg_texture_desc desc = { .width = 64, .height = 64, .format = rhi::format::d32_float };
    const rhi::texture_usage usage = rhi::texture_usage::shader_resource | rhi::texture_usage::depth_stencil;
    struct frame_result
    {
        rg_persistent_texture texture;
        rhi::texture_handle handle;
    };
    const auto frame = [ & ]( bool write, bool fail = false ) {
        begin();
        graph.set_scope( "shadows" );
        frame_result r{ graph.persistent_texture( "atlas", desc, usage ), {} };
        if( write )
        {
            pass( "draw", queue_type::graphics,
                  [ & ]( rg_builder& b ) { b.depth_target( r.texture.texture, { .load = r.texture.valid ? rhi::load_op::load : rhi::load_op::clear } ); },
                  [ &r, texture = r.texture.texture ]( rg_context& context ) { r.handle = context.texture( texture ); } );
        }
        pass( "read", queue_type::graphics, [ & ]( rg_builder& b ) {
            b.read( r.texture.texture );
            b.side_effect();
        } );
        if( fail )
        {
            graph.error( "わざと失敗させる" );
            CHECK_FALSE( finish() );
        }
        else
        {
            finish_ok();   // 偽の rhi が状態の食い違いを errors に記録する
        }
        return r;
    };
    const frame_result first = frame( true );
    CHECK_FALSE( first.texture.valid );
    CHECK( first.texture.writes == 0 );
    const frame_result second = frame( false );   // 書かない: 中身はそのまま
    CHECK( second.texture.valid );
    CHECK( second.texture.writes == 1 );
    const frame_result third = frame( true );
    CHECK( third.texture.writes == 1 );
    CHECK( third.handle == first.handle );   // 同じ実体
    CHECK( frame( true, true ).texture.writes == 2 );   // compile に失敗したフレームは数えない
    CHECK( frame( false ).texture.writes == 2 );
    CHECK( texture_count( fake, "rg.shadows.atlas." ) == 1 );

    SUBCASE( "usage を超える使い方はエラー" )
    {
        begin();
        graph.set_scope( "shadows" );
        const rg_persistent_texture atlas = graph.persistent_texture( "atlas", desc, usage );
        pass( "write", queue_type::graphics, [ & ]( rg_builder& b ) { b.write( atlas.texture ); } );
        CHECK_FALSE( finish() );
    }
}

TEST_CASE( "compile() の結果の使い回し: 記録は毎フレーム作り直したときと同じ" )
{
    // a は使い回し、b は毎フレーム作り直す。どちらも非同期コンピュートとエイリアシングを使う
    graph_fixture a;
    graph_fixture b;
    b.graph.set_plan_cache( false );
    for( graph_fixture* f : { &a, &b } )
    {
        f->graph.set_async_compute( true );
        f->graph.set_aliasing( true );
    }

    // 4 フレーム目で画面の大きさが変わる。5 フレーム目は古い大きさの実体を捨てた(プールの番号がずれた)ので作り直す
    const std::array<u32, 7> sizes = { 64, 64, 64, 96, 96, 96, 96 };
    const std::array<bool, 7> reused = { false, true, true, false, false, true, true };
    for( std::size_t frame = 0; frame < sizes.size(); ++frame )
    {
        CAPTURE( frame );
        for( graph_fixture* f : { &a, &b } )
        {
            build_async_frame( *f, sizes[ frame ] );
            f->finish_ok();
        }
        CHECK( a.graph.statistics().reused_plan == reused[ frame ] );
        CHECK_FALSE( b.graph.statistics().reused_plan );
        CHECK( a.fake.log == b.fake.log );

        const rg_statistics& x = a.graph.statistics();
        const rg_statistics& y = b.graph.statistics();
        CHECK( x.passes == y.passes );
        CHECK( x.culled_passes == y.culled_passes );
        CHECK( x.transient_textures == y.transient_textures );
        CHECK( x.barriers == y.barriers );
        CHECK( x.queue_waits == y.queue_waits );
        CHECK( x.aliasing_barriers == y.aliasing_barriers );
        CHECK( x.aliased_memory == y.aliased_memory );
        CHECK( x.unaliased_memory == y.unaliased_memory );
        CHECK( a.compute_barriers_are_valid() );
    }
}

TEST_CASE_FIXTURE( graph_fixture, "compile() の結果の使い回し: 宣言か設定が変わったフレームは作り直す" )
{
    rhi::load_op load = rhi::load_op::clear;
    bool extra = false;
    u64 buffer_size = 1000;
    const auto build = [ & ] {
        begin();
        const rg_texture back = graph.import_back_buffer( "back", *swap_chain );
        rg_texture color;
        rg_buffer counts;
        pass( "count", queue_type::graphics, [ & ]( rg_builder& b ) { counts = b.write( b.create_buffer( "counts", { .size = buffer_size } ) ); } );
        pass( "draw", queue_type::graphics, [ & ]( rg_builder& b ) {
            b.read( counts );
            color = b.create_texture( "color", texture( 32, 32, rgba16f ) );
            b.color_target( color, load );
        } );
        if( extra )
        {
            pass( "blur", queue_type::graphics, [ & ]( rg_builder& b ) {
                b.read( color );
                color = b.write( b.create_texture( "blurred", texture( 32, 32, rgba16f ) ) );
            } );
        }
        pass( "out", queue_type::graphics, [ & ]( rg_builder& b ) {
            b.read( color );
            b.color_target( back, rhi::load_op::discard );
        } );
    };
    const auto reused = [ & ] {
        finish_ok();
        return graph.statistics().reused_plan;
    };

    build();
    CHECK_FALSE( reused() );
    build();
    CHECK( reused() );

    SUBCASE( "描く先の読み込み方" )
    {
        load = rhi::load_op::discard;
        build();
        CHECK_FALSE( reused() );
        build();
        CHECK( reused() );
    }

    SUBCASE( "バッファの大きさ(プールの鍵の丸めた大きさが同じなら使い回す)" )
    {
        buffer_size = 1020;   // 1024 に丸める
        build();
        CHECK( reused() );
        buffer_size = 1028;   // 2048 に丸める
        build();
        CHECK_FALSE( reused() );
    }

    SUBCASE( "パスの並び" )
    {
        extra = true;
        build();
        CHECK_FALSE( reused() );
        build();
        CHECK( reused() );
    }

    SUBCASE( "グラフの設定" )
    {
        graph.set_async_compute( true );
        build();
        CHECK_FALSE( reused() );
        graph.set_plan_cache( false );
        build();
        CHECK_FALSE( reused() );
    }

    SUBCASE( "宣言の誤りで失敗したフレームの後" )
    {
        begin();
        pass( "bad", queue_type::graphics, [ & ]( rg_builder& b ) { b.read( b.create_texture( "t", texture( 0, 0, r8 ) ) ); } );
        CHECK_FALSE( finish() );
        build();
        CHECK_FALSE( reused() );
        build();
        CHECK( reused() );
    }
}

TEST_CASE_FIXTURE( graph_fixture, "加速構造: 遷移せず、同じキューで作った後に読む・読んだ後に作り直すときだけ UAV バリア" )
{
    fake.caps.raytracing_tier = 0x11;
    fake.caps.shader_model = 0x65;
    const rhi::unique_acceleration_structure tlas(
        *device, device->create_acceleration_structure( { .kind = rhi::acceleration_structure_kind::top_level, .size = 1024, .debug_name = "tlas" } )
                     .value() );
    const rhi::unique_buffer instances = rhi::adopt( *device, device->create_buffer( { .size = 256 } ) ).value();
    const std::string name = rhi::fake_name( tlas.get() );

    begin();
    const rg_acceleration_structure structure = graph.import_acceleration_structure( "tlas", tlas.get() );
    CHECK( graph.import_acceleration_structure( "again", tlas.get() ) == structure );
    const rg_buffer imported = graph.import_buffer( "instances", instances.get() );
    rg_buffer scratch;
    rg_buffer lit;
    u32 bindless = rhi::invalid_bindless_index;
    pass( "build", queue_type::graphics, [ & ]( rg_builder& b ) {
        b.read( imported );
        scratch = b.write( b.create_buffer( "scratch", { 512 } ) );
        b.write( structure );
    } );
    pass( "trace", queue_type::graphics,
          [ & ]( rg_builder& b ) {
              b.read( structure );
              lit = b.write( b.create_buffer( "lit", { 256 } ) );
          },
          [ & ]( rg_context& context ) { bindless = context.bindless( structure ); } );
    pass( "trace2", queue_type::graphics, [ & ]( rg_builder& b ) {
        b.read( structure );
        b.write( lit );
    } );
    pass( "rebuild", queue_type::graphics, [ & ]( rg_builder& b ) {
        b.read( lit );
        b.write( scratch );
        b.write( structure );
        b.side_effect();
    } );
    finish_ok();
    INFO( fake.dump() );

    CHECK( order == std::vector<std::string>{ "build", "trace", "trace2", "rebuild" } );
    CHECK( fake.count( "uav " + name ) == 2 );   // build → trace と trace2 → rebuild
    CHECK( fake.count( "barrier " + name ) == 0 );
    CHECK( bindless == device->bindless_index( tlas.get() ) );
}

TEST_CASE_FIXTURE( graph_fixture, "加速構造: compute キューで作り graphics で読むと、バリアでなくキューの同期で待つ" )
{
    fake.caps.raytracing_tier = 0x11;
    fake.caps.shader_model = 0x65;
    graph.set_async_compute( true );
    const rhi::unique_acceleration_structure tlas(
        *device, device->create_acceleration_structure( { .kind = rhi::acceleration_structure_kind::top_level, .size = 1024 } ).value() );
    begin();
    const rg_acceleration_structure structure = graph.import_acceleration_structure( "tlas", tlas.get() );
    const rg_texture back = graph.import_back_buffer( "back", *swap_chain );
    pass( "build", queue_type::async_compute, [ & ]( rg_builder& b ) {
        b.write( b.create_buffer( "scratch", { 512 } ) );
        b.write( structure );
    } );
    pass( "beside", queue_type::graphics, []( rg_builder& b ) { b.side_effect(); } );   // build と並ぶ
    pass( "trace", queue_type::graphics, [ & ]( rg_builder& b ) {
        b.read( structure );
        b.color_target( back, rhi::load_op::clear );
    } );
    finish_ok();
    INFO( fake.dump() );

    CHECK( order == std::vector<std::string>{ "build@C", "beside", "trace" } );
    CHECK( fake.count( "uav " + rhi::fake_name( tlas.get() ) ) == 0 );
    CHECK( fake.find_prefix( "wait G<-C" ) > fake.find( "submit C" ) );
}

TEST_CASE_FIXTURE( graph_fixture, "加速構造: 種類の違うアクセスと無効なハンドルはエラー" )
{
    fake.caps.raytracing_tier = 0x11;
    fake.caps.shader_model = 0x65;
    const rhi::unique_acceleration_structure tlas(
        *device, device->create_acceleration_structure( { .kind = rhi::acceleration_structure_kind::top_level, .size = 1024 } ).value() );

    SUBCASE( "テクスチャに加速構造のアクセス" )
    {
        begin();
        const rg_texture back = graph.import_back_buffer( "back", *swap_chain );
        pass( "wrong", queue_type::graphics, [ & ]( rg_builder& b ) {
            b.read( back, rg_access::acceleration_structure_read );
            b.color_target( back, rhi::load_op::clear );
        } );
        const result<void> compiled = finish();
        REQUIRE_FALSE( compiled );
        CHECK( compiled.error().message.find( "acceleration_structure_read" ) != std::string::npos );
    }
    SUBCASE( "無効なハンドル" )
    {
        begin();
        const rg_acceleration_structure structure = graph.import_acceleration_structure( "none", {} );
        CHECK_FALSE( structure );
        const result<void> compiled = finish();
        REQUIRE_FALSE( compiled );
        CHECK( compiled.error().message.find( "none" ) != std::string::npos );
    }
}

TEST_CASE_FIXTURE( graph_fixture, "MSAA: 見本が 4 つの一時テクスチャに描き、resolve してから読む。MSAA のテクスチャは描く先・resolve・シェーダーで読む(Texture2DMS)だけに使える" )
{
    const rg_texture_desc msaa = { .width = 16, .height = 8, .format = rgba16f, .sample_count = 4 };
    begin();
    rg_texture target, resolved;
    std::string target_name, resolved_name;
    rhi::texture_handle target_handle;
    pass( "draw", queue_type::graphics, [ & ]( rg_builder& b ) {
        target = b.create_texture( "msaa", msaa );
        b.color_target( target, rhi::load_op::clear );
    } );
    pass(
        "resolve", queue_type::graphics,
        [ & ]( rg_builder& b ) {
            b.read( target, rg_access::resolve_source );
            resolved = b.write( b.create_texture( "resolved", texture( 16, 8, rgba16f ) ), rg_access::resolve_dest );
        },
        [ & ]( rg_context& context ) {
            target_handle = context.texture( target );
            target_name = rhi::fake_name( target_handle );
            resolved_name = rhi::fake_name( context.texture( resolved ) );
            context.commands().resolve( context.texture( resolved ), context.texture( target ) );
        } );
    pass( "read", queue_type::graphics, [ & ]( rg_builder& b ) {
        b.read( resolved );
        b.side_effect();
    } );
    finish_ok();
    INFO( fake.dump() );
    CHECK( fake.has( "barrier " + target_name + " rt->rs" ) );
    CHECK( fake.has( "barrier " + resolved_name + " common->rd" ) );
    CHECK( fake.has( "resolve " + resolved_name + " <- " + target_name ) );
    CHECK( fake.has( "barrier " + resolved_name + " rd->srv" ) );
    const auto& created = fake.textures.at( target_handle.value() );
    CHECK( created.desc.sample_count == 4 );
    CHECK( created.desc.usage == rhi::texture_usage::render_target );   // resolve_source は SRV にしない

    SUBCASE( "add_resolve_pass(): 同じ大きさ・形式で見本の数 1 のテクスチャに resolve するパスを足す" )
    {
        begin();
        rg_texture drawn, single;
        pass( "draw", queue_type::graphics, [ & ]( rg_builder& b ) {
            drawn = b.create_texture( "msaa", msaa );
            b.color_target( drawn, rhi::load_op::clear );
        } );
        single = graph.add_resolve_pass( "resolve", drawn );
        pass( "read", queue_type::graphics, [ & ]( rg_builder& b ) {
            b.read( single );
            b.side_effect();
        } );
        CHECK( graph.desc( single ).sample_count == 1 );
        CHECK( graph.desc( single ).width == 16 );
        CHECK( graph.desc( single ).format == rgba16f );
        finish_ok();
        CHECK( fake.count( "resolve " ) == 1 );
    }
    SUBCASE( "偽の rhi: パイプラインの見本の数が描く先と違う draw は誤り" )
    {
        const std::byte code[ 4 ] = {};
        const rhi::unique_pipeline single_sample = rhi::adopt( *device, device->create_graphics_pipeline( { .vertex_shader = code } ) ).value();
        begin();
        pass(
            "draw", queue_type::graphics,
            [ & ]( rg_builder& b ) {
                b.color_target( b.create_texture( "msaa", msaa ), rhi::load_op::clear );
                b.side_effect();
            },
            [ & ]( rg_context& context ) {
                context.commands().set_pipeline( single_sample.get() );
                context.commands().draw( 3 );
            } );
        REQUIRE( finish() );
        CHECK( fake.errors.size() == 1 );
        fake.errors.clear();
    }
    SUBCASE( "見本の数が違えば作り直す(compile() の結果も使い回さない)" )
    {
        for( const u32 samples : { 4u, 4u, 4u, 2u } )
        {
            begin();
            pass( "draw", queue_type::graphics, [ & ]( rg_builder& b ) {
                b.color_target( b.create_texture( "msaa", { .width = 16, .height = 8, .format = rgba16f, .sample_count = samples } ), rhi::load_op::clear );
                b.side_effect();
            } );
            finish_ok();
        }
        CHECK_FALSE( graph.statistics().reused_plan );
    }
    SUBCASE( "MSAA のテクスチャを描いてからシェーダーで読む(Texture2DMS)。SRV も付けて作る" )
    {
        begin();
        rg_texture drawn;
        rhi::texture_handle handle;
        pass( "draw", queue_type::graphics, [ & ]( rg_builder& b ) {
            drawn = b.create_texture( "msaa", msaa );
            b.color_target( drawn, rhi::load_op::clear );
        } );
        pass(
            "read", queue_type::graphics,
            [ & ]( rg_builder& b ) {
                b.read( drawn );
                b.side_effect();
            },
            [ & ]( rg_context& context ) { handle = context.texture( drawn ); } );
        finish_ok();
        const auto& readable = fake.textures.at( handle.value() );
        CHECK( readable.desc.sample_count == 4 );
        CHECK( rhi::has_flag( readable.desc.usage, rhi::texture_usage::shader_resource ) );
        CHECK( rhi::has_flag( readable.desc.usage, rhi::texture_usage::render_target ) );
    }
    SUBCASE( "MSAA のテクスチャを UAV で使う・resolve_dest に見本が 1 つ以上のテクスチャ・resolve_source に見本 1 つはエラー" )
    {
        for( int mistake = 0; mistake < 3; ++mistake )
        {
            CAPTURE( mistake );
            begin();
            pass( "draw", queue_type::graphics, [ & ]( rg_builder& b ) {
                const rg_texture t = b.create_texture( "msaa", msaa );
                const rg_texture single = b.create_texture( "single", texture( 16, 8, rgba16f ) );
                b.color_target( t, rhi::load_op::clear );
                b.color_target( single, rhi::load_op::clear );
                b.side_effect();
            } );
            pass( "wrong", queue_type::graphics, [ & ]( rg_builder& b ) {
                const rg_texture t = b.create_texture( "msaa2", msaa );
                const rg_texture single = b.create_texture( "single2", texture( 16, 8, rgba16f ) );
                if( mistake == 0 )
                {
                    b.write( t, rg_access::unordered_access );
                }
                else if( mistake == 1 )
                {
                    b.write( t, rg_access::resolve_dest );
                }
                else
                {
                    b.read( single, rg_access::resolve_source );
                }
                b.side_effect();
            } );
            CHECK_FALSE( finish() );
        }
    }
}

TEST_CASE_FIXTURE( graph_fixture, "describe: パスの並び・機能・除いたか・読むリソースと書くリソース(重ねない)" )
{
    begin();
    const rg_texture back = graph.import_back_buffer( "back", *swap_chain );
    rg_texture color;
    graph.set_scope( "opaque" );
    pass( "forward", queue_type::graphics, [ & ]( rg_builder& b ) {
        color = b.create_texture( "scene_color", texture( 64, 64, rgba16f ) );
        b.color_target( color, rhi::load_op::clear );
    } );
    graph.set_scope( "junk" );
    pass( "unused", queue_type::graphics, [ & ]( rg_builder& b ) { b.color_target( b.create_texture( "junk", texture( 4, 4, r8 ) ), rhi::load_op::clear ); } );
    graph.set_scope( "output" );
    pass( "output", queue_type::graphics, [ & ]( rg_builder& b ) {
        b.read( color );
        b.read( color );
        b.color_target( back, rhi::load_op::discard );
    } );
    finish_ok();

    const rg_description d = graph.describe();
    REQUIRE( d.passes.size() == 3 );
    CHECK( d.passes[ 0 ].name == "forward" );
    CHECK( d.passes[ 0 ].scope == "opaque" );
    CHECK_FALSE( d.passes[ 0 ].culled );
    CHECK( d.passes[ 1 ].culled );
    REQUIRE( d.passes[ 2 ].reads.size() == 1 );
    CHECK( d.resources[ d.passes[ 2 ].reads[ 0 ] ].name == "scene_color" );
    REQUIRE( d.passes[ 2 ].writes.size() == 1 );
    const rg_resource_info& written = d.resources[ d.passes[ 2 ].writes[ 0 ] ];
    CHECK( written.name == "back" );
    CHECK( written.imported );
    CHECK( written.texture );
    REQUIRE( d.passes[ 0 ].writes.size() == 1 );
    CHECK_FALSE( d.resources[ d.passes[ 0 ].writes[ 0 ] ].imported );
}

TEST_CASE_FIXTURE( graph_fixture, "名前はグラフがコピーして持つ: 組み立てた文字列が消えても、パス・リソース・スコープ・黒板の名前が残る" )
{
    begin();
    const rg_texture back = graph.import_back_buffer( "back", *swap_chain );
    rg_texture color;
    {
        std::string scope = "ne.some_long_feature_name";
        graph.set_scope( scope );
        scope.assign( scope.size(), 'x' );   // 元の文字列を壊す
    }
    {
        const std::string pass_name = std::string( "forward" ) + ".with_a_long_suffix";
        pass( pass_name, queue_type::graphics, [ & ]( rg_builder& b ) {
            const std::string texture_name = std::string( "scene_color" ) + ".long_resource_name";
            color = b.create_texture( texture_name, texture( 64, 64, rgba16f ) );
            b.color_target( color, rhi::load_op::clear );
        } );
    }
    blackboard.set( slots::scene_color, color );
    graph.set_scope( "output" );
    pass( "output", queue_type::graphics, [ & ]( rg_builder& b ) {
        b.read( color );
        b.color_target( back, rhi::load_op::discard );
    } );
    finish_ok();

    const rg_description d = graph.describe();
    REQUIRE( d.passes.size() == 2 );
    CHECK( d.passes[ 0 ].name == "forward.with_a_long_suffix" );
    CHECK( d.passes[ 0 ].scope == "ne.some_long_feature_name" );
    CHECK( graph.name( color ) == "scene_color.long_resource_name" );
    REQUIRE( blackboard.entries().size() == 1 );
    CHECK( blackboard.entries().front().name == slots::scene_color.name );
    CHECK( blackboard.entries().front().writer == "ne.some_long_feature_name" );
}

TEST_CASE_FIXTURE( graph_fixture, "パスの GPU 時間: 前の記録を使い回しても、パスの数と名前が変わったフレームはその名前と数になる" )
{
    // フレームごとに違う名前と数のパス(使い回す記録の要素より多い・少ない)
    const auto build = [ & ]( int count, std::string_view prefix ) {
        begin();
        const rg_texture back = graph.import_back_buffer( "back", *swap_chain );
        for( int i = 0; i < count; ++i )
        {
            const std::string name = std::string( prefix ) + "_pass_with_a_long_name_" + std::to_string( i );
            graph.set_scope( prefix );
            pass( name, queue_type::graphics, [ & ]( rg_builder& b ) { b.color_target( back, rhi::load_op::load ); } );
        }
        finish_ok();
    };
    const int counts[] = { 3, 5, 2, 4, 1, 3 };
    const std::string_view prefixes[] = { "a", "b", "c", "d", "e", "f" };
    for( std::size_t frame = 0; frame < std::size( counts ); ++frame )
    {
        fake.timer_milliseconds.assign( 64, 1.0f );
        build( counts[ frame ], prefixes[ frame ] );
        if( frame < rhi::frames_in_flight )
        {
            continue;
        }
        // 届くのは frames_in_flight フレーム前の結果
        const std::size_t source = frame - rhi::frames_in_flight;
        const std::span<const rg_pass_timing> timings = graph.pass_timings();
        REQUIRE( timings.size() == static_cast<std::size_t>( counts[ source ] ) );
        for( std::size_t i = 0; i < timings.size(); ++i )
        {
            CHECK( timings[ i ].name == std::string( prefixes[ source ] ) + "_pass_with_a_long_name_" + std::to_string( i ) );
            CHECK( timings[ i ].scope == prefixes[ source ] );
        }
    }
}

TEST_CASE( "frame_span_ms / median_frame: トータルは最初の始まりから最後の終わりまで。中央値のフレームを選ぶ" )
{
    using render::rg_pass_timing;
    const auto frame = []( float graphics, float compute_end ) {
        return std::vector<rg_pass_timing>{ { .name = "a", .scope = "a", .milliseconds = graphics, .start_ms = 0.0f },
                                            { .name = "b", .scope = "b", .queue = render::queue_type::async_compute, .milliseconds = compute_end - 0.5f,
                                              .start_ms = 0.5f } };
    };
    CHECK( render::frame_span_ms( {} ) == 0.0f );
    CHECK( render::frame_span_ms( frame( 2.0f, 1.0f ) ) == doctest::Approx( 2.0f ) );   // compute は graphics の中
    CHECK( render::frame_span_ms( frame( 1.0f, 3.0f ) ) == doctest::Approx( 3.0f ) );   // compute が後に終わる

    // トータル: 5, 1, 9, 3, 7, 2, 8, 4 → 並べると 1 2 3 4 5 7 8 9。真ん中の小さい方は 4(7 番目)
    std::vector<std::vector<rg_pass_timing>> frames;
    for( const float total : { 5.0f, 1.0f, 9.0f, 3.0f, 7.0f, 2.0f, 8.0f, 4.0f } )
    {
        frames.push_back( frame( total, 0.75f ) );
    }
    CHECK( render::median_frame( frames ) == 7u );
    frames.pop_back();   // 7 つ: 1 2 3 5 7 8 9 → 5(0 番目)
    CHECK( render::median_frame( frames ) == 0u );
    CHECK( render::median_frame( {} ) == 0u );
}
