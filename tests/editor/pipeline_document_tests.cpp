// レンダーパイプラインの編集(engine/src/editor/pipeline_model.h・pipeline_preview.h・pipeline_document.h)

#include "pipeline_fixture.h"

#include "editor/editor_runtime_settings.h"
#include "ne/asset/meta_file.h"
#include "ne/asset/runtime_settings_file.h"

#include <fstream>

// --- pipeline_model ---

TEST_CASE( "pipeline_model: フェーズの順に並べ、足す・外す・動かす(フェーズも)・id を変える・種類を置き換える" )
{
    editor::pipeline_model m;
    REQUIRE( m.load( "output tonemap ne.tonemap\nopaque opaque ne.gbuffer\n" ) );
    CHECK( ids( m ) == std::vector<std::string>{ "opaque", "tonemap" } );   // フェーズの順

    auto bloom = m.add( render_phase::post_process, "ne.bloom" );
    REQUIRE( bloom );
    CHECK( bloom.value() == "bloom" );
    CHECK( ids( m ) == std::vector<std::string>{ "opaque", "bloom", "tonemap" } );
    auto second = m.add( render_phase::post_process, "ne.bloom" );
    REQUIRE( second );
    CHECK( second.value() == "bloom_2" );
    CHECK_FALSE( m.add( render_phase::opaque, "ne.x", "opaque" ) );          // 同じ id
    CHECK_FALSE( m.add( render_phase::opaque, "ne.x", "Bad-Id" ) );          // 使えない文字
    CHECK_FALSE( m.add( render_phase::opaque, "ne.x", "editor_pick" ) );     // エディタのもの

    CHECK( m.move( "bloom_2", render_phase::post_process, "bloom" ) );     // bloom の前へ
    CHECK( ids( m ) == std::vector<std::string>{ "opaque", "bloom_2", "bloom", "tonemap" } );
    CHECK_FALSE( m.move( "bloom_2", render_phase::post_process, "bloom" ) ); // 同じ所
    CHECK_FALSE( m.move( "bloom_2", render_phase::post_process, "bloom_2" ) );   // 自分の前
    CHECK( m.move( "bloom", render_phase::opaque, "opaque" ) );             // フェーズを変える
    CHECK( m.find( "bloom" )->phase == render_phase::opaque );
    CHECK( ids( m ) == std::vector<std::string>{ "bloom", "opaque", "bloom_2", "tonemap" } );
    CHECK( m.move( "bloom", render_phase::output ) );                       // フェーズの最後
    CHECK( ids( m ) == std::vector<std::string>{ "opaque", "bloom_2", "tonemap", "bloom" } );
    CHECK( m.move( "tonemap", render_phase::output, "missing" ) );          // 前に置く機能が無ければフェーズの最後
    CHECK( ids( m ) == std::vector<std::string>{ "opaque", "bloom_2", "bloom", "tonemap" } );
    CHECK( m.move_up( "tonemap" ) );
    CHECK( ids( m ) == std::vector<std::string>{ "opaque", "bloom_2", "tonemap", "bloom" } );
    CHECK_FALSE( m.move_up( "tonemap" ) );                                  // フェーズの最初
    CHECK( m.move_down( "tonemap" ) );
    CHECK( ids( m ) == std::vector<std::string>{ "opaque", "bloom_2", "bloom", "tonemap" } );
    CHECK_FALSE( m.move_down( "tonemap" ) );                                // フェーズの最後

    REQUIRE( m.rename( "bloom_2", "glow" ) );
    CHECK_FALSE( m.rename( "glow", "tonemap" ) );
    CHECK_FALSE( m.rename( "glow", "a b" ) );
    CHECK( m.find( "glow" ) );

    CHECK( m.set_parameter( "tonemap", "mode", "neutral" ) );
    CHECK_FALSE( m.set_parameter( "tonemap", "mode", "neutral" ) );        // 同じ
    REQUIRE( m.replace( "tonemap", "ne.other" ) );
    CHECK( m.find( "tonemap" )->parameters.empty() );                       // 種類が違えばパラメータは捨てる
    CHECK( m.remove( "glow" ) );
    CHECK_FALSE( m.remove( "glow" ) );
    CHECK_FALSE( m.load( "nonsense" ) );
    CHECK( m.find( "tonemap" ) );                                           // 読めなければ前のまま
}

TEST_CASE( "pipeline_model: パラメータを書く・消す・読む" )
{
    editor::pipeline_model m;
    REQUIRE( m.load( game_text ) );
    CHECK( m.parameter( "tonemap", "mode" ) == "neutral" );
    CHECK( m.set_parameter( "tonemap", "exposure", "2" ) );
    CHECK( m.parameter( "tonemap", "exposure" ) == "2" );
    CHECK( m.reset_parameter( "tonemap", "mode" ) );
    CHECK_FALSE( m.reset_parameter( "tonemap", "mode" ) );
    CHECK_FALSE( m.parameter( "tonemap", "mode" ) );
    CHECK_FALSE( m.set_parameter( "missing", "a", "1" ) );
}

// --- pipeline_preview ---

TEST_CASE( "pipeline_preview: 映す定義を変えたら両方のパネルを作り直し、パラメータは両方へ渡す。券を返したら base に戻す" )
{
    editor::pipeline_preview preview( { .base = std::string( game_text ),
                                        .scene_pipeline = []( std::string_view t ) -> result<std::string> { return std::string( t ) + "# scene\n"; } } );
    editor::pipeline_preview::client a = preview.connect();
    editor::pipeline_preview::client b = preview.connect();
    app::frame_packet packet;
    preview.exchange( packet, {} );
    CHECK( packet.pipeline_rebuilds.empty() );
    CHECK_FALSE( packet.pipeline_query );
    CHECK( preview.idle() );

    a.show( game_text );   // 同じなら作り直さない
    a.measure();
    preview.exchange( packet, {} );
    CHECK( packet.pipeline_rebuilds.empty() );
    CHECK( a.showing() );
    CHECK_FALSE( b.showing() );
    // 映し始めたら、作り直さなくてもレポートを頼む(測る頼みはパネルを描くまで返らないので、その次のパケットで描かずに返る頼みも出す)
    REQUIRE( packet.pipeline_query );
    CHECK( packet.pipeline_query->measure );
    const u64 first_measure = packet.pipeline_query->tag;
    app::frame_packet plain;
    preview.exchange( plain, {} );
    REQUIRE( plain.pipeline_query );
    CHECK_FALSE( plain.pipeline_query->measure );
    app::frame_packet answered;
    preview.exchange( answered, std::vector<app::pipeline_report>{ { .pipeline = 0, .tag = plain.pipeline_query->tag } } );
    REQUIRE( a.report() );   // パネルを描かなくても届く
    preview.exchange( answered, std::vector<app::pipeline_report>{ { .pipeline = 0, .tag = first_measure, .measured = true } } );
    CHECK_FALSE( a.measuring() );

    const std::string edited = std::string( game_text ) + "post_process bloom ne.bloom\n";
    a.show( edited );
    b.set_parameter( "tonemap", "mode", "aces" );   // 映していない券: 渡さない
    a.set_parameter( "tonemap", "mode", "aces" );
    app::frame_packet next;
    preview.exchange( next, {} );
    REQUIRE( next.pipeline_rebuilds.size() == 2 );
    CHECK( next.pipeline_rebuilds[ 0 ].pipeline == 0u );
    CHECK( next.pipeline_rebuilds[ 0 ].desc == edited + "# scene\n" );
    CHECK( next.pipeline_rebuilds[ 1 ].pipeline == 1u );
    CHECK( next.pipeline_rebuilds[ 1 ].desc == edited );
    REQUIRE( next.pipeline_parameters.size() == 2 );
    CHECK( next.pipeline_parameters[ 1 ].pipeline == 1u );
    REQUIRE( next.pipeline_query );   // 作り直したらレポートを頼む(描かずに返る)
    CHECK( next.pipeline_query->pipeline == 0u );
    CHECK_FALSE( next.pipeline_query->measure );
    const u64 asked = next.pipeline_query->tag;
    CHECK( asked == preview.next_packet() - 1 );

    const std::vector<app::pipeline_report> reports{ { .pipeline = 0, .tag = asked } };
    app::frame_packet third;
    const u64 before_report = preview.revision();
    preview.exchange( third, reports );
    CHECK( preview.revision() == before_report + 1 );
    CHECK( preview.report_packet() == asked );   // どのパケットで頼んだレポートか
    REQUIRE( a.report() );
    CHECK_FALSE( b.report() );
    CHECK_FALSE( third.pipeline_query );   // 頼まなければ頼まない(一定の間隔でも頼まない)

    // GPU の時間を測る: 測ったレポートが届くまで measuring()
    b.measure();   // 映していない券: 頼まない
    CHECK_FALSE( preview.measuring() );
    a.measure();
    CHECK( a.measuring() );
    app::frame_packet measure_packet;
    preview.exchange( measure_packet, {} );
    REQUIRE( measure_packet.pipeline_query );
    CHECK( measure_packet.pipeline_query->measure );
    const u64 measure_tag = measure_packet.pipeline_query->tag;
    app::frame_packet later;
    preview.exchange( later, std::vector<app::pipeline_report>{ { .pipeline = 0, .tag = measure_tag - 1 } } );   // 前の頼みのレポート
    CHECK( a.measuring() );
    preview.exchange( later, std::vector<app::pipeline_report>{ { .pipeline = 0, .tag = measure_tag, .measured = true } } );
    CHECK_FALSE( a.measuring() );
    CHECK( a.report()->measured );
    // 後から届いた古い頼みのレポート: 測った時間だけ取り、新しいレポートは戻さない
    preview.exchange( later, std::vector<app::pipeline_report>{ { .pipeline = 0, .tag = measure_tag - 1, .measured = true, .timings = { {} } } } );
    CHECK( a.report()->tag == measure_tag );
    CHECK( a.report()->timings.size() == 1 );
    // 測れなかった(パネルが隠れていた): 測らないレポートが同じ tag で届いても終わる
    a.measure();
    app::frame_packet again;
    preview.exchange( again, {} );
    REQUIRE( again.pipeline_query );
    CHECK( a.measuring() );
    preview.exchange( later, std::vector<app::pipeline_report>{ { .pipeline = 0, .tag = again.pipeline_query->tag } } );
    CHECK_FALSE( a.measuring() );

    {
        editor::pipeline_preview::client moved = std::move( a );   // 券は動かせる
        CHECK( moved.showing() );
        CHECK_FALSE( a.showing() );
    }   // 映している券が壊れた: base に戻す
    CHECK( preview.idle() );
    CHECK( preview.shown() == game_text );
    app::frame_packet fourth;
    preview.exchange( fourth, {} );
    CHECK( fourth.pipeline_rebuilds.size() == 2 );

    // hide(): 映すのをやめて base に戻す(券は返さない。また show() できる)
    b.show( edited );
    CHECK( preview.shown() == edited );
    b.hide();
    CHECK( preview.idle() );
    CHECK( preview.shown() == game_text );
    b.show( edited );
    CHECK( b.showing() );

    // set_base(): 映している券があれば待ち、無ければすぐ映す
    const std::string other_base = "opaque opaque ne.gbuffer\nlighting lighting ne.lighting\noutput tonemap ne.tonemap mode=aces\n";
    preview.set_base( other_base );
    CHECK( preview.shown() == edited );
    b.hide();
    CHECK( preview.shown() == other_base );
    preview.set_base( game_text );
    CHECK( preview.shown() == game_text );
}

TEST_CASE_FIXTURE( document_fixture, "pipeline_document: フェーズごとに機能を並べ、押して選ぶとインスペクタにパラメータ。エディタの機能は出さない" )
{
    editor::pipeline_document& d = open();
    CHECK_FALSE( preview.idle() );
    REQUIRE( d.columns().count() == 2 );
    CHECK( doc.parent( d.columns().box() ) == view );   // タブの中で完結する
    CHECK( d.outline().feature_row( "opaque" ).valid() );
    CHECK( doc.within( d.outline().feature_row( "opaque" ), d.columns().pane( 0 ) ) );
    CHECK( d.outline().feature_row( "tonemap" ).valid() );
    CHECK_FALSE( d.outline().feature_row( "editor_outline" ).valid() );
    CHECK( d.outline().add_button( render_phase::post_process ).valid() );   // 空のフェーズにも「＋」

    frame( click_at( left_of( d.outline().feature_row( "tonemap" ) ) ) );
    CHECK( d.selected() == "tonemap" );
    REQUIRE( d.properties().parameter_row( "mode" ).valid() );
    CHECK( doc.within( d.properties().parameter_row( "mode" ), d.columns().pane( 1 ) ) );
    CHECK( d.properties().parameter_row( "exposure" ).valid() );
    CHECK( d.properties().marked( "mode" ) );          // 書いてある
    CHECK_FALSE( d.properties().marked( "exposure" ) );
    REQUIRE( d.properties().id_field() );
    CHECK( d.properties().id_field()->text() == "tonemap" );

    // GPU プロファイラ: 選んでいるパイプラインのレポート。エディタの機能のパスと除いたパスは出さない
    // (プロファイラは対象を動かす前にコピーするので、選んだ機能は次のフレームに出る)
    frame();
    const editor::pipeline_timeline& t = profiler();
    REQUIRE( t.passes().size() == 3 );
    CHECK( t.passes()[ 0 ].name == "gbuffer" );
    CHECK( t.passes()[ 2 ].name == "tonemap" );
    // 選んでいる機能(tonemap)のほかは薄く。プロファイラのパスを押すとその機能を選ぶ
    CHECK( doc.has_class( t.passes()[ 0 ].block, "tl-dim" ) );
    frame( click_at( center( t.passes()[ 0 ].block ) ) );
    frame();
    CHECK( d.selected() == "opaque" );
    CHECK_FALSE( doc.has_class( t.passes()[ 0 ].block, "tl-dim" ) );
    CHECK( doc.has_class( t.passes()[ 2 ].block, "tl-dim" ) );

    // プロファイラに出すものが無い対象を選ぶと空に
    struct plain_document final : editor::editor_document
    {
        std::span<const std::string> panels() const noexcept override { return {}; }
        std::string title() const override { return {}; }
        std::string file_name() const override { return {}; }
        const std::filesystem::path& file() const noexcept override { return path; }
        bool modified() const override { return false; }
        bool can_save() const override { return false; }
        result<void> save() override { return {}; }
        bool can_revert() const override { return false; }
        void revert() override {}
        editor::edit_history& history() override { return edits; }
        void process( const editor::editor_frame& ) override {}
        std::filesystem::path path;
        editor::snapshot_history edits{ [] { return std::string(); }, []( std::string_view ) {} };
    } plain;
    pipelines->process( at( glm::vec2( -10.0f ) ), 1.0f, 0.016f, &plain );
    CHECK( profiler().passes().empty() );
    pipelines->process( at( glm::vec2( -10.0f ) ), 1.0f, 0.016f, &d );   // 戻すと出す
    CHECK( profiler().passes().size() == 3 );
}

TEST_CASE_FIXTURE( document_fixture, "pipeline_document: 「＋」で足し、右クリックで動かす・外す。どれも 1 つの操作で、映す定義を作り直す" )
{
    editor::pipeline_document& d = open();
    frame( click_at( center( d.outline().add_button( render_phase::post_process ) ) ) );
    REQUIRE( d.outline().picker().is_open() );
    pick( 0 );   // 足せる種類はグループの順(ne.outline・ne.pick は出さない): ne.bloom
    REQUIRE( d.model().find( "bloom" ) );
    CHECK( d.model().find( "bloom" )->phase == render_phase::post_process );
    CHECK( d.selected() == "bloom" );
    CHECK( d.history().undo_name() == std::string( texts( "undo.pipeline_add" ) ) );
    REQUIRE( last_packet.pipeline_rebuilds.size() == 2 );
    CHECK( last_packet.pipeline_rebuilds[ 1 ].desc.find( "post_process bloom ne.bloom" ) != std::string::npos );
    CHECK( d.modified() );

    // 右クリック → 上へ・下へ・区切り・削除
    frame( right_click_at( left_of( d.outline().feature_row( "bloom" ) ) ) );
    choose( d.outline().menu(), 3 );
    CHECK_FALSE( d.model().find( "bloom" ) );
    d.history().undo();
    frame();
    CHECK( d.model().find( "bloom" ) );
    d.history().undo();
    frame();
    CHECK_FALSE( d.model().find( "bloom" ) );
    CHECK_FALSE( d.modified() );
}

TEST_CASE_FIXTURE( document_fixture, "pipeline_properties: 種類は今のフェーズに置けるものだけ、フェーズはその種類を置けるものだけ。置けないフェーズなら注意" )
{
    editor::pipeline_document& d = open();
    d.select( "lighting" );
    frame();
    CHECK( std::vector<std::string>( d.properties().type_items().begin(), d.properties().type_items().end() ) ==
           std::vector<std::string>{ "ne.lighting", "test.anywhere" } );
    CHECK( std::vector<render_phase>( d.properties().phase_items().begin(), d.properties().phase_items().end() ) ==
           std::vector<render_phase>{ render_phase::lighting } );
    CHECK_FALSE( d.properties().phase_warning().valid() );

    // 定義で置けないフェーズにある(ファイルを手で書いた): 今のフェーズも選べるまま、注意を出す
    REQUIRE( d.model().move( "lighting", render_phase::post_process ) );
    frame();
    CHECK( std::vector<render_phase>( d.properties().phase_items().begin(), d.properties().phase_items().end() ) ==
           std::vector<render_phase>{ render_phase::lighting, render_phase::post_process } );
    REQUIRE( d.properties().phase_warning().valid() );
    CHECK( doc.text( d.properties().phase_warning() ).find( "lighting" ) != std::string::npos );
    CHECK( std::vector<std::string>( d.properties().type_items().begin(), d.properties().type_items().end() ) ==
           std::vector<std::string>{ "ne.bloom", "ne.lighting", "test.anywhere" } );
}

TEST_CASE_FIXTURE( document_fixture, "pipeline_document: パラメータを変えると作り直さずに両方のパネルへ渡し、右クリックで既定に戻す" )
{
    editor::pipeline_document& d = open();
    d.select( "tonemap" );
    frame();
    last_packet = {};
    // dither(チェック)を押す
    const ui::node check = d.properties().parameter_control( "dither" );
    REQUIRE( check.valid() );
    frame( click_at( center( check ) ) );
    frame();
    CHECK( d.model().parameter( "tonemap", "dither" ) == "false" );
    CHECK( last_packet.pipeline_rebuilds.empty() );
    REQUIRE( last_packet.pipeline_parameters.size() == 2 );
    CHECK( last_packet.pipeline_parameters[ 0 ].value == "false" );
    CHECK( d.properties().marked( "dither" ) );

    frame( right_click_at( left_of( d.properties().parameter_row( "mode" ) ) ) );
    choose( d.properties().menu(), 0 );
    CHECK_FALSE( d.model().parameter( "tonemap", "mode" ) );
    CHECK( last_packet.pipeline_rebuilds.size() == 2 );   // 既定の値は作り直して知る
}

TEST_CASE_FIXTURE( document_fixture, "pipeline_document: id を変える(使えない id は戻す)・インスペクタから外す" )
{
    editor::pipeline_document& d = open();
    d.select( "lighting" );
    frame();
    REQUIRE( d.properties().id_field() );
    frame( click_at( center( d.properties().id_field()->box() ) ) );
    d.properties().id_field()->set_text( "light" );
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::enter ) );
    frame();
    CHECK( d.model().find( "light" ) );
    CHECK( d.selected() == "light" );

    REQUIRE( d.properties().id_field() );
    frame( click_at( center( d.properties().id_field()->box() ) ) );
    d.properties().id_field()->set_text( "tonemap" );   // もうある
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::enter ) );
    frame();
    CHECK( d.model().find( "light" ) );
    CHECK( d.status().find( "tonemap" ) != std::string::npos );   // 理由をステータスバーに

    frame( click_at( center( d.properties().remove_button() ) ) );
    frame();
    CHECK_FALSE( d.model().find( "light" ) );
    CHECK( d.selected().empty() );
}

TEST_CASE_FIXTURE( document_fixture, "pipeline_document: 保存すると書く。選ばなくなったら・閉じたら映すものを戻す" )
{
    {
        editor::pipeline_document& first = open( file );
        CHECK_FALSE( preview.idle() );
        first.set_active( false );   // ほかのタブ・ほかのワークスペース
        CHECK( preview.idle() );
        first.set_active( true );
        CHECK_FALSE( preview.idle() );
    }
    document.reset();
    CHECK( preview.idle() );

    editor::pipeline_document& d = open( file );
    CHECK( d.can_save() );
    CHECK_FALSE( d.can_revert() );
    REQUIRE( d.model().set_parameter( "tonemap", "exposure", "2" ) );
    static_cast<editor::snapshot_history&>( d.history() ).changed( "変更" );
    frame();
    CHECK( d.modified() );
    REQUIRE( d.save() );
    CHECK_FALSE( d.modified() );
    auto read = app::read_pipeline_file( file );
    REQUIRE( read );
    CHECK( read.value().find( "exposure=2" ) != std::string::npos );
    CHECK( preview.base() == game_text );   // ランタイム設定のものでなければ base は替えない
    CHECK( d.can_revert() );

    REQUIRE( d.model().remove( "tonemap" ) );
    static_cast<editor::snapshot_history&>( d.history() ).changed( "変更" );
    frame();
    d.revert();
    frame();
    CHECK( d.model().find( "tonemap" ) );
    CHECK_FALSE( d.modified() );
}

TEST_CASE( "app::pipeline_file: 書いて読む。書き間違いは読めない" )
{
    const temp_folder folder( "pipeline_file" );
    const std::filesystem::path file = folder / "a" / "p.nrp";   // フォルダ a は書くときに作る
    REQUIRE( app::write_pipeline_file( file, game_text ) );
    auto read = app::read_pipeline_file( file );
    REQUIRE( read );
    CHECK( read.value() == game_text );
    REQUIRE( app::write_pipeline_file( file, "nonsense\n" ) );
    CHECK_FALSE( app::read_pipeline_file( file ) );
    CHECK_FALSE( app::read_pipeline_file( folder / "missing.nrp" ) );
}

TEST_CASE_FIXTURE( document_fixture, "pipeline_document: 古いレポートは、その後に書いた値を戻さない。右の列は形が変わったときだけ作り直す" )
{
    editor::pipeline_document& d = open();
    d.select( "tonemap" );
    frame();
    const u32 built = d.properties().rebuilds();
    for( int i = 0; i < 5; ++i )
    {
        frame();   // 値だけ: 作り直さない
    }
    deliver();     // 同じ形のレポート: 作り直さない
    CHECK( d.properties().rebuilds() == built );

    // レポートを頼んでから値を書く → その頼みへのレポート(古い値)が届いても手元の値のまま
    // 届くレポートは、書く前に映していた定義から作る(dither は既定の true)
    editor::pipeline_model before;
    REQUIRE( before.load( preview.shown() ) );
    const ui::node check = d.properties().parameter_control( "dither" );
    frame( click_at( center( check ) ) );
    REQUIRE( d.model().parameter( "tonemap", "dither" ) == "false" );
    const render::feature_info* local = d.described( "tonemap" );
    REQUIRE( local );
    const auto value_of = [ & ]( const render::feature_info& f, std::string_view name ) {
        return std::ranges::find( f.parameters, name, &render::feature_parameter_info::name )->value;
    };
    CHECK( value_of( *local, "dither" ) == "false" );   // 書いたらすぐ手元も
    const std::vector<app::pipeline_report> stale{ make_report( before ) };   // 書く前に頼んだレポート(dither = true。tag 0)
    app::frame_packet packet;
    preview.exchange( packet, stale );
    frame();
    CHECK( value_of( *d.described( "tonemap" ), "dither" ) == "false" );   // 古いレポートでは戻らない
    CHECK( d.properties().rebuilds() == built );

    // 書いた後に頼んだレポートが届けば、それに従う
    editor::pipeline_model after;
    REQUIRE( after.load( d.model().text() ) );
    preview.request_report();
    app::frame_packet asked;
    preview.exchange( asked, {} );
    REQUIRE( asked.pipeline_query );
    std::vector<app::pipeline_report> fresh{ make_report( after ) };
    fresh[ 0 ].tag = asked.pipeline_query->tag;
    preview.exchange( packet, fresh );
    frame();
    CHECK( value_of( *d.described( "tonemap" ), "dither" ) == "false" );

    // 種類を変えると作り直す
    REQUIRE( d.model().replace( "tonemap", "ne.bloom" ) );
    frame();
    CHECK( d.properties().rebuilds() > built );
}

TEST_CASE_FIXTURE( document_fixture, "pipeline_document: GPU 時間は選んだとき・作り直したとき・パラメータを変えて止まったときに自動で測る。「GPU 時間の再計測」でも測る。何もしなければ頼まない" )
{
    editor::pipeline_document& d = open();   // 開くと測る頼み(届いた)
    editor::pipeline_timeline& t = profiler();
    const ui::document& w = doc;
    CHECK( t.measured() );
    CHECK( w.text( t.summary() ) == "2.50 ms" );   // 1.5 + 0.75 + 0.25
    CHECK( ( w.state( t.measure_button() ) & ui::state_bit::disabled ) == 0 );
    CHECK( w.text( w.first_child( t.measure_button() ) ) == texts( "pipeline.measure" ) );

    // 何もしなければ頼まない
    const int asked = queries;
    for( int i = 0; i < 120; ++i )
    {
        frame();
    }
    CHECK( queries == asked );

    // 「GPU 時間の再計測」: 測る頼み。測ったレポートが届くまでボタンは押せない
    frame( click_at( center( t.measure_button() ) ) );
    CHECK( last_query.measure );
    frame();
    CHECK( ( w.state( t.measure_button() ) & ui::state_bit::disabled ) != 0 );
    deliver();
    CHECK( ( w.state( t.measure_button() ) & ui::state_bit::disabled ) == 0 );
    CHECK( t.measured() );

    // パラメータを変えたら、すぐはレポートだけ。0.5 秒止まったら測る(時間はその間も残す)
    d.select( "tonemap" );
    frame();
    frame( click_at( center( d.properties().parameter_control( "dither" ) ) ) );
    CHECK_FALSE( last_query.measure );
    deliver();
    CHECK( t.measured() );
    CHECK( w.text( t.summary() ) == "2.50 ms" );
    for( int i = 0; i < 15; ++i )   // 0.24 秒
    {
        frame();
    }
    CHECK_FALSE( last_query.measure );
    for( int i = 0; i < 20; ++i )   // 0.56 秒
    {
        frame();
    }
    CHECK( last_query.measure );
    deliver();

    // 作り直すとすぐ測る(機能のレポートは先に描かずに届く)
    const int measured_before = measures;
    frame( click_at( center( d.outline().add_button( render_phase::post_process ) ) ) );
    pick( 0 );
    REQUIRE( d.model().find( "bloom" ) );
    CHECK( measures == measured_before + 1 );
    deliver( true );
    CHECK( t.measured() );
    CHECK( w.text( t.summary() ) == "2.50 ms" );
}

TEST_CASE_FIXTURE( document_fixture, "pipeline_document: 「ゲームで使う」はランタイム設定に書き、題にマーク。ほかのワークスペースのパネルはランタイム設定のもの" )
{
    // 元のアセットのフォルダ(folder)に、メタファイルのある .nrp 2 つ。GUID → 元ファイルは host(アセットの一覧)が引く
    const guid game_id{ 7, 1 };
    const guid other_id{ 7, 2 };
    const std::filesystem::path other = folder / "pipelines" / "other.nrp";
    const std::string other_text = "opaque opaque ne.gbuffer\nlighting lighting ne.lighting\noutput tonemap ne.tonemap mode=aces\n";
    REQUIRE( app::write_pipeline_file( file, game_text ) );
    REQUIRE( app::write_pipeline_file( other, other_text ) );
    for( const auto& [ path, id ] : { std::pair{ file, game_id }, std::pair{ other, other_id } } )
    {
        std::ofstream( asset::meta_path_for( path ), std::ios::binary ) << "guid = " << id.to_string() << "\ntype = render_pipeline\n";
    }
    std::ofstream( folder / "runtime.nrs", std::ios::binary ) << asset::serialize_runtime_settings( { .pipeline = game_id } );
    editor::asset_services services;   // つなぐまで空
    editor::editor_runtime_settings runtime( folder.path(), services, texts );
    CHECK( runtime.settings().pipeline == game_id );
    CHECK( runtime.pipeline_file().empty() );   // つなぐまで引けない
    std::vector<std::string> written;
    const asset::asset_entry entries[] = { { .id = game_id, .type = "render_pipeline", .source = "pipelines/game.nrp" },
                                           { .id = other_id, .type = "render_pipeline", .source = "pipelines/other.nrp" } };
    services.write = [ & ]( std::string_view source, std::string_view contents, std::string_view undo_name ) {
        CHECK( source == asset::runtime_settings_file );
        CHECK_FALSE( undo_name.empty() );
        written.emplace_back( contents );
        std::ofstream( folder / "runtime.nrs", std::ios::binary ) << contents;
        return true;
    };
    services.find = [ & ]( const guid& id ) -> const asset::asset_entry* {
        const auto it = std::ranges::find( entries, id, &asset::asset_entry::id );
        return it != std::end( entries ) ? &*it : nullptr;
    };
    const u64 before_connect = runtime.revision();
    runtime.connected();
    CHECK( runtime.revision() != before_connect );   // 所有者がパネルのパイプラインを見直す
    CHECK( runtime.pipeline_file() == folder / "pipelines" / "game.nrp" );
    CHECK( editor::apply_runtime_pipeline( runtime, preview ) );
    CHECK( preview.base() == game_text );

    editor::pipeline_document& d = open( other, &runtime );
    CHECK_FALSE( d.in_use() );
    CHECK( d.title() == "other.nrp" );
    CHECK( doc.text( doc.first_child( d.use_button() ) ) == texts( "pipeline.use" ) );
    CHECK( ( doc.state( d.use_button() ) & ui::state_bit::disabled ) == 0 );
    CHECK_FALSE( preview.idle() );   // 選んでいる: このタブのもの

    frame( click_at( center( d.use_button() ) ) );
    REQUIRE( written.size() == 1 );
    CHECK( asset::parse_runtime_settings( written[ 0 ] )->pipeline == other_id );
    CHECK( d.in_use() );
    CHECK( d.title() == texts.format( "pipeline.title_in_use", "other.nrp" ) );
    CHECK( d.file_name() == texts.format( "document.pipeline", "other.nrp" ) );   // 保存のメッセージにはマークを付けない
    CHECK( doc.text( doc.first_child( d.use_button() ) ) == texts( "pipeline.in_use" ) );
    CHECK( ( doc.state( d.use_button() ) & ui::state_bit::disabled ) != 0 );
    frame( click_at( center( d.use_button() ) ) );   // 使用中: 書かない
    CHECK( written.size() == 1 );

    // ほかのワークスペース: ランタイム設定のもの(元ファイルの定義。所有者が revision を見て apply_runtime_pipeline())
    CHECK( editor::apply_runtime_pipeline( runtime, preview ) );
    d.set_active( false );
    CHECK( preview.idle() );
    CHECK( preview.shown() == other_text );
    CHECK( preview.base() == other_text );

    // 設定のものを保存すると base も
    d.set_active( true );
    REQUIRE( d.model().set_parameter( "tonemap", "exposure", "3" ) );
    static_cast<editor::snapshot_history&>( d.history() ).changed( "変更" );
    frame();
    REQUIRE( d.save() );
    CHECK( preview.base().find( "exposure=3" ) != std::string::npos );

    // 元に戻した(ファイルが前の中身に戻って変換し終えた): 読み直してマークを外す
    std::ofstream( folder / "runtime.nrs", std::ios::binary ) << asset::serialize_runtime_settings( { .pipeline = game_id } );
    const asset::asset_entry cooked{ .id = guid{ 7, 3 }, .type = "runtime_settings", .source = std::string( asset::runtime_settings_file ) };
    const u64 before_reload = runtime.revision();
    runtime.assets_cooked( std::span( &cooked, 1 ) );
    CHECK( runtime.revision() != before_reload );
    frame();
    CHECK_FALSE( d.in_use() );
    CHECK( d.title() == "other.nrp" );
    CHECK( editor::apply_runtime_pipeline( runtime, preview ) );
    CHECK( preview.base() == game_text );

    // ランタイム設定のタブに未保存の変更があれば押せない(理由を出す)
    runtime.set_unsaved( true );
    frame();
    CHECK( ( doc.state( d.use_button() ) & ui::state_bit::disabled ) != 0 );
    frame( click_at( center( d.use_button() ) ) );
    CHECK( written.size() == 1 );
    runtime.set_unsaved( false );
    frame();
    CHECK( ( doc.state( d.use_button() ) & ui::state_bit::disabled ) == 0 );

    // メタファイルの無い .nrp は使えない(理由をステータスバーに)
    std::filesystem::remove( asset::meta_path_for( other ) );
    document.reset();
    editor::pipeline_document& fresh = open( other, &runtime );
    frame( click_at( center( fresh.use_button() ) ) );
    CHECK( written.size() == 1 );
    CHECK( fresh.status().find( "other.nrp" ) != std::string::npos );
}
