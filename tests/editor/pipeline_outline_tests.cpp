// レンダーパイプラインの左の列と、機能の見せ方と選び方(engine/src/editor/pipeline_outline.h・outline_drag.h・feature_catalog.h・feature_picker.h)

#include "pipeline_fixture.h"

TEST_CASE_FIXTURE( document_fixture, "pipeline_document: ドラッグで並べ替え、ほかのフェーズに落とすとフェーズも変わる。置けないフェーズには落とせない" )
{
    editor::pipeline_document& d = open();
    // lighting(lighting のフェーズだけ)を opaque の見出しの上に落としても動かない
    drag( left_of( d.outline().feature_row( "lighting" ) ), center( d.outline().feature_row( "opaque" ) ) - glm::vec2( 0.0f, 6.0f ) );
    REQUIRE( d.model().find( "lighting" ) );
    CHECK( d.model().find( "lighting" )->phase == render_phase::lighting );
    CHECK_FALSE( d.modified() );

    // どのフェーズにも置ける種類は、ほかのフェーズに落とせる
    frame( click_at( center( d.outline().add_button( render_phase::post_process ) ) ) );
    pick( 1 );   // ne.bloom・test.anywhere
    REQUIRE( d.model().find( "anywhere" ) );
    // lighting の行の上半分に落とすと lighting のフェーズの、その前(先に下の行を見せてから、上の行の位置を取る)
    const glm::vec2 from = left_of( d.outline().feature_row( "anywhere" ) );
    const ui::rect target = doc.bounds( d.outline().feature_row( "lighting" ) );
    REQUIRE( target.min.y >= doc.bounds( view ).min.y );
    drag( from, glm::vec2( target.min.x + 20.0f, target.min.y + 4.0f ) );
    CHECK( d.model().find( "anywhere" )->phase == render_phase::lighting );
    CHECK( ids( d.model() ) == std::vector<std::string>{ "opaque", "anywhere", "lighting", "tonemap" } );
    CHECK( d.history().undo_name() == std::string( texts( "undo.pipeline_move" ) ) );
}

TEST_CASE_FIXTURE( document_fixture, "pipeline_outline: 「＋」はそのフェーズに置ける種類だけ。置ける種類が無いフェーズは押せず、置けないフェーズにある行にはマーク" )
{
    editor::pipeline_document& d = open();
    frame( click_at( center( d.outline().add_button( render_phase::lighting ) ) ) );
    REQUIRE( d.outline().picker().is_open() );
    CHECK( picker_types() == std::vector<std::string>{ "ne.lighting", "test.anywhere" } );
    frame( click_at( glm::vec2( 600.0f, 690.0f ) ) );   // 外を押して閉じる
    frame();
    frame( click_at( center( d.outline().add_button( render_phase::output ) ) ) );
    CHECK( picker_types() == std::vector<std::string>{ "ne.tonemap", "test.anywhere" } );   // ne.outline はエディタの種類
    frame( click_at( glm::vec2( 600.0f, 690.0f ) ) );   // 外を押して閉じる
    frame();

    // どこにも置ける種類が無ければ、置ける種類の無いフェーズの「＋」は押せない
    d.outline().set_addable( { { "ne.bloom", { render_phase::post_process } } } );
    CHECK( ( doc.state( d.outline().add_button( render_phase::transparent ) ) & ui::state_bit::disabled ) != 0 );
    CHECK( ( doc.state( d.outline().add_button( render_phase::post_process ) ) & ui::state_bit::disabled ) == 0 );
    frame( click_at( center( d.outline().add_button( render_phase::transparent ) ) ) );
    CHECK_FALSE( d.outline().picker().is_open() );
    REQUIRE( d.outline().empty_slot( render_phase::transparent ).valid() );   // 「＋ 機能を追加」も押せない
    CHECK( ( doc.state( d.outline().empty_slot( render_phase::transparent ) ) & ui::state_bit::disabled ) != 0 );
    frame( click_at( center( d.outline().empty_slot( render_phase::transparent ) ) ) );
    CHECK_FALSE( d.outline().picker().is_open() );
    // 置けないフェーズにある行(ne.lighting は種類を知らないのでどこでも、ne.gbuffer も同じ)。知っている種類でフェーズが違えばマーク
    CHECK_FALSE( doc.has_class( d.outline().feature_row( "lighting" ), "pl-wrong" ) );
    d.outline().set_addable( { { "ne.lighting", { render_phase::post_process } } } );
    CHECK( doc.has_class( d.outline().feature_row( "lighting" ), "pl-wrong" ) );
}

TEST_CASE( "pipeline_outline / pipeline_properties / feature_picker: スタイルシートに知らない項目や書き間違いが無い" )
{
    for( const std::string_view style : { editor::pipeline_outline::style_text(), editor::pipeline_properties::style_text(),
                                          editor::feature_picker::style_text(), editor::feature_group_style() } )
    {
        ui::style_sheet sheet;
        const ui::style_parse_result parsed = ui::parse_style_sheet( editor::themed( style ), sheet, "test.nss" );
        CHECK_MESSAGE( parsed.errors == 0, ( parsed.messages.empty() ? std::string() : parsed.messages.front() ) );
        CHECK( parsed.messages.empty() );
    }
}

// --- 機能の見せ方と選び方 ---

TEST_CASE( "feature_catalog: 登録する組み込みの種類はすべて表にあり、両方の言語で表示名と説明がある。表に余分な種類は無い。知らない種類は名前のまま" )
{
    editor::text_catalog texts;
    editor::add_editor_texts( texts );
    texts.set_language( "ja" );
    render::feature_registry registry;
    app::register_builtin_features( registry );
    const std::vector<std::string> registered = registry.types();
    REQUIRE_FALSE( registered.empty() );
    for( const std::string& type : registered )
    {
        CAPTURE( type );
        const editor::feature_look look = editor::describe_feature( type, texts );
        CHECK( look.known );
        CHECK( look.group != editor::feature_group::other );
        CHECK( ui::find_icon( look.icon ) );
        for( const std::string_view language : { "ja", "en" } )
        {
            CHECK( texts.contains( language, "feature." + type + ".title" ) );
            CHECK( texts.contains( language, "feature." + type + ".summary" ) );
        }
    }
    for( const std::string_view type : editor::known_feature_types() )
    {
        CAPTURE( type );
        CHECK( std::ranges::find( registered, type ) != registered.end() );   // 消した種類が表に残っていない
    }
    const editor::feature_look bloom = editor::describe_feature( "ne.bloom", texts );
    CHECK( bloom.title == "ブルーム" );
    CHECK( bloom.group == editor::feature_group::camera );

    const editor::feature_look game = editor::describe_feature( "game.water", texts );
    CHECK_FALSE( game.known );
    CHECK( game.title == "game.water" );
    CHECK( game.summary.empty() );
    CHECK( game.group == editor::feature_group::other );
    CHECK( ui::find_icon( game.icon ) );

    CHECK( editor::phase_title( render_phase::post_process, texts ) == "ポストプロセス" );
    for( u32 i = 0; i < render::render_phase_count; ++i )
    {
        CHECK( texts.contains( "en", "phase." + std::string( render::to_string( static_cast<render_phase>( i ) ) ) ) );
    }
}

TEST_CASE( "arrange_features: グループの順に分け、グループの中は渡した順。表示名・種類・説明で絞る。使用中のマーク" )
{
    editor::text_catalog texts;
    editor::add_editor_texts( texts );
    const std::vector<editor::feature_choice> choices = {
        { "game.water" }, { "ne.motion_blur" }, { "ne.bloom", true }, { "ne.debug.motion_vectors" }, { "ne.lighting" } };
    const auto sections = editor::arrange_features( choices, "", texts );
    REQUIRE( sections.size() == 4 );
    CHECK( sections[ 0 ].group == editor::feature_group::lighting );
    CHECK( sections[ 1 ].group == editor::feature_group::camera );
    REQUIRE( sections[ 1 ].entries.size() == 2 );
    CHECK( sections[ 1 ].entries[ 0 ].look.type == "ne.motion_blur" );
    CHECK_FALSE( sections[ 1 ].entries[ 0 ].used );
    CHECK( sections[ 1 ].entries[ 1 ].used );
    CHECK( sections[ 2 ].group == editor::feature_group::debug );
    CHECK( sections[ 3 ].group == editor::feature_group::other );

    const auto motion = editor::arrange_features( choices, "MOTION", texts );   // 表示名(Motion Blur・Show Motion Vectors)。大文字と小文字は区別しない
    REQUIRE( motion.size() == 2 );
    CHECK( motion[ 0 ].entries[ 0 ].look.type == "ne.motion_blur" );
    CHECK( motion[ 1 ].entries[ 0 ].look.type == "ne.debug.motion_vectors" );
    CHECK( editor::arrange_features( choices, "water", texts ).size() == 1 );   // 種類の名前
    CHECK( editor::arrange_features( choices, "glow", texts ).size() == 1 );    // 説明(Makes bright areas glow)
    CHECK( editor::arrange_features( choices, "nothing", texts ).empty() );
}

TEST_CASE_FIXTURE( document_fixture, "feature_picker: 打つと絞り、↑↓ と Enter で足す。Esc で閉じる。使用中のマーク。空のフェーズの「＋ 機能を追加」でも開く" )
{
    editor::pipeline_document& d = open();
    editor::feature_picker& picker = d.outline().picker();
    // 機能の無いフェーズには「＋ 機能を追加」。押すと「＋」と同じ
    CHECK_FALSE( d.outline().empty_slot( render_phase::lighting ).valid() );
    REQUIRE( d.outline().empty_slot( render_phase::output ).valid() == false );
    REQUIRE( d.outline().empty_slot( render_phase::post_process ).valid() );
    frame( click_at( center( d.outline().empty_slot( render_phase::post_process ) ) ) );
    frame();
    REQUIRE( picker.is_open() );
    CHECK( picker_types() == std::vector<std::string>{ "ne.bloom", "test.anywhere" } );
    CHECK( picker.active() == 0 );
    CHECK( picker.search().focused() );

    // 打つと絞る(英語の表示名)
    frame( with_text( at( glm::vec2( -10.0f ) ), "any" ) );
    frame();
    CHECK( picker_types() == std::vector<std::string>{ "test.anywhere" } );
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::escape ) );
    frame();
    CHECK_FALSE( picker.is_open() );
    CHECK_FALSE( d.model().find( "anywhere" ) );

    // ↓ で次へ、Enter で足す
    frame( click_at( center( d.outline().add_button( render_phase::post_process ) ) ) );
    frame();
    REQUIRE( picker.is_open() );
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::down ) );
    CHECK( picker.active() == 1 );
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::down ) );
    CHECK( picker.active() == 0 );   // 端で回る
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::up ) );
    CHECK( picker.active() == 1 );
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::enter ) );
    frame();
    CHECK_FALSE( picker.is_open() );
    REQUIRE( d.model().find( "anywhere" ) );
    CHECK( d.model().find( "anywhere" )->phase == render_phase::post_process );
    CHECK_FALSE( d.outline().empty_slot( render_phase::post_process ).valid() );   // もう空ではない

    // 使っている種類にはマーク(選べる)
    frame( click_at( center( d.outline().add_button( render_phase::post_process ) ) ) );
    frame();
    REQUIRE( picker.is_open() );
    REQUIRE( picker_types().size() == 2 );
    const auto has_badge = [ & ]( std::size_t row ) {
        for( ui::node n = picker.doc().first_child( picker.row( row ) ); n.valid(); n = picker.doc().next_sibling( n ) )
        {
            if( picker.doc().has_class( n, "fp-badge" ) )
            {
                return true;
            }
        }
        return false;
    };
    CHECK_FALSE( has_badge( 0 ) );
    CHECK( has_badge( 1 ) );
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::escape ) );
}

TEST_CASE_FIXTURE( document_fixture, "pipeline_outline: カードに表示名、フェーズの見出しにフェーズの合計、割合の棒" )
{
    editor::pipeline_document& d = open();
    deliver( true );
    const auto text_in = [ & ]( ui::node n, std::string_view cls ) -> std::string {
        std::vector<ui::node> stack{ n };
        while( !stack.empty() )
        {
            const ui::node c = stack.back();
            stack.pop_back();
            if( doc.has_class( c, std::string( cls ) ) )
            {
                return std::string( doc.text( c ) );
            }
            for( ui::node k = doc.first_child( c ); k.valid(); k = doc.next_sibling( k ) )
            {
                stack.push_back( k );
            }
        }
        return {};
    };
    CHECK( text_in( d.outline().feature_row( "tonemap" ), "pl-title" ) == "Tone Mapping" );
    CHECK( text_in( d.outline().feature_row( "tonemap" ), "pl-sub" ) == "tonemap · ne.tonemap" );
    // 時間(make_report: opaque 1.5、lighting 0.75、tonemap 0.25。合計 2.5)
    CHECK( text_in( d.outline().feature_row( "opaque" ), "pl-time" ) == "1.50 ms" );
    CHECK( std::string( doc.text( d.outline().phase_time( render_phase::lighting ) ) ) == "0.75 ms" );
    CHECK( std::string( doc.text( d.outline().phase_time( render_phase::post_process ) ) ).empty() );
    CHECK( doc.layout( d.outline().time_bar( "opaque" ) ).width.value == doctest::Approx( 60.0f ) );
    CHECK( doc.layout( d.outline().time_bar( "tonemap" ) ).width.value == doctest::Approx( 10.0f ) );
}

TEST_CASE_FIXTURE( document_fixture, "pipeline_outline: ドラッグ中に列の下の端に近づけると下へずらす" )
{
    editor::pipeline_document& d = open();
    const ui::node row = d.outline().feature_row( "opaque" );
    ui::node box = doc.parent( row );
    REQUIRE( doc.layout( box ).overflow == ui::overflow::scroll );
    REQUIRE( doc.scroll_range( box ).y > 0.0f );
    const glm::vec2 from = left_of( row );
    const glm::vec2 edge( from.x, doc.bounds( box ).max.y - 4.0f );
    frame( press_at( from ) );
    frame( held_at( from + glm::vec2( 0.0f, 6.0f ) ) );
    for( int i = 0; i < 5; ++i )
    {
        frame( held_at( edge + glm::vec2( 0.0f, i % 2 == 0 ? 0.0f : 1.0f ) ) );
    }
    CHECK( doc.scroll( box ).y > 0.0f );
    frame( release_at( glm::vec2( -10.0f ) ) );
    frame();
}
