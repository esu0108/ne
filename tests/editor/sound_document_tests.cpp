// 音のタブ(engine/src/editor/sound_document.h・sound_waveform.h・audio_preview.h)

#include "editor/editor_theme.h"
#include "editor/editor_workspaces.h"
#include "editor/sound_document.h"
#include "ne/editor/editor_texts.h"
#include "ne/editor/selection.h"
#include "support/fake_audio.h"
#include "support/editor_host_fixture.h"
#include "support/read_file.h"
#include "support/temp_folder.h"

#include "ne/job/job.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <chrono>

using namespace ne;
using namespace ne::test;

namespace
{
    using test::read_text;

    constexpr u64 frames = 88200;   // tone_loop.ogg: 44.1 kHz ステレオ 2 秒、コメントに LOOPSTART=22050・LOOPLENGTH=44100

    struct sound_fixture : editor_host_fixture
    {
        sound_fixture() : editor_host_fixture( { .viewport = glm::vec2( 900.0f, 500.0f ) } )
        {
            const std::filesystem::path source = std::filesystem::path( NE_TEST_SOURCE_DIR ) / "tests" / "assets" / "sounds";
            std::filesystem::copy_file( source / "tone_loop.ogg", file );
            std::ofstream( folder / "tone_loop.ogg.nmeta", std::ios::binary ) << "# ne asset meta\nguid = 0123456789abcdef0123456789abcdef\ntype = sound\n"
                                                                                   "stream = true\nquality = 0.4\nkeep = me\n";
        }
        ~sound_fixture() override { document.reset(); }
        editor::editor_document* current_tab() override { return document.get(); }

        editor::sound_document& open( job::scheduler* jobs = nullptr )
        {
            document = std::make_unique<editor::sound_document>( editor::sound_document_desc{ .host = host,
                                                                                               .panel = "doc.1",
                                                                                               .file = file,
                                                                                               .preview = &preview,
                                                                                               .jobs = jobs,
                                                                                               .saved = [ this ]( const std::filesystem::path& f ) { saved = f; return true; } } );
            frame();
            frame();
            return *document;
        }

        // 試聴を進めるのはタブの process と update の間(エディタと同じ)
        void process_tab( const editor::editor_frame& f ) override
        {
            document->process( f );
            preview.update();
            document->update( f.delta_time );
            document->history().update( document->interacting() );
        }

        // 波形の上で from から to へドラッグする
        void drag( glm::vec2 from, glm::vec2 to )
        {
            frame( press_at( from ) );
            frame( held_at( ( from + to ) * 0.5f ) );
            frame( held_at( to ) );
            frame( release_at( to ) );
        }

        std::unique_ptr<audio::audio_device> speaker = audio::audio_device::create().value();
        editor::audio_preview preview{ *speaker };
        std::optional<std::filesystem::path> saved;
        temp_folder folder{ "sound_document" };
        std::filesystem::path file = folder / "tone_loop.ogg";
        std::unique_ptr<editor::sound_document> document;
    };
}

TEST_CASE( "sound_settings: メタファイルから読み(読めない値はエラー)、自動は空の値で書き、元に戻すの状態と行き来する" )
{
    auto meta = asset::meta_file::parse( "guid = 0123456789abcdef0123456789abcdef\ntype = sound\nstream = true\nquality = 0.6\nloop_start = 100\nother = x\n" );
    REQUIRE( meta.has_value() );
    auto read = cook::read_sound_settings( meta.value() );
    REQUIRE( read.has_value() );
    cook::sound_settings s = read.value();
    CHECK( s.stream );
    CHECK( s.quality == doctest::Approx( 0.6f ) );
    CHECK( s.loop_start == 100u );
    CHECK_FALSE( s.loop_end );
    CHECK( editor::sound_settings_from_state( editor::sound_settings_state( s ) ) == s );

    s.loop_start.reset();
    s.loop_end = 500;
    cook::write_sound_settings( meta.value(), s );
    CHECK( meta->get( "loop_start" ) == "" );   // 書いてあったものは空にする(自動)
    CHECK( meta->get( "loop_end" ) == "500" );
    CHECK( meta->get( "other" ) == "x" );

    meta->set( "loop_end", "abc" );
    CHECK_FALSE( cook::read_sound_settings( meta.value() ).has_value() );
    meta->set( "loop_end", "" );
    meta->set( "quality", "2" );
    CHECK_FALSE( cook::read_sound_settings( meta.value() ).has_value() );
}

TEST_CASE( "ワークスペース: オーディオは 5 番目(ローカライズの後)で、音のアイコン" )
{
    const auto table = editor::workspace_table();
    REQUIRE( table.size() >= 5 );
    CHECK( table[ 4 ].id == editor::workspaces::audio );
    CHECK( table[ 4 ].icon == "volume" );
    CHECK( editor::find_workspace( "audio" ) == &table[ 4 ] );
}

TEST_CASE_FIXTURE( sound_fixture, "sound_document: 元ファイルをデコードして波形に出し、ループの範囲は OGG のコメントから自動で決める" )
{
    editor::sound_document& d = open();
    REQUIRE( d.decoded().has_value() );
    CHECK( d.decoded()->frame_count() == frames );
    CHECK( d.problem().empty() );
    CHECK( d.waveform().frame_count() == frames );
    CHECK( d.settings().stream );
    CHECK_FALSE( d.settings().loop_start );
    CHECK( d.loop() == cook::sound_loop{ 22050, 66150 } );
    CHECK( d.stream_box().checked() );
    CHECK( d.quality_field().value() == doctest::Approx( 0.4 ) );
    CHECK( d.loop_start_field().text().empty() );
    CHECK_FALSE( d.modified() );
    CHECK( d.status() == texts.format( "sound.status", 44100, 2, "0:02.000" ) );
    CHECK( d.title() == "tone_loop.ogg" );
}

TEST_CASE_FIXTURE( sound_fixture, "sound_document: ループの開始を打ち込むと直り、元に戻せ、保存でメタファイルに書く(ほかのキーは残す)" )
{
    editor::sound_document& d = open();
    type( d.loop_start_field(), "1000" );
    CHECK( d.settings().loop_start == 1000u );
    CHECK( d.loop() == cook::sound_loop{ 1000, frames } );   // 開始を書けば、終わりはコメントを使わず最後
    CHECK( d.modified() );
    REQUIRE( d.history().can_undo() );
    d.history().undo();
    CHECK_FALSE( d.settings().loop_start );
    CHECK_FALSE( d.modified() );
    d.history().redo();
    CHECK( d.settings().loop_start == 1000u );

    type( d.loop_end_field(), "abc" );   // 数でなければそのまま
    CHECK_FALSE( d.settings().loop_end );

    REQUIRE( d.save() );
    CHECK_FALSE( d.modified() );
    REQUIRE( saved.has_value() );
    CHECK( *saved == file );
    const std::string meta = read_text( folder / "tone_loop.ogg.nmeta" );
    CHECK( meta.find( "loop_start = 1000" ) != std::string::npos );
    CHECK( meta.find( "keep = me" ) != std::string::npos );
    CHECK( meta.find( "guid = 0123456789abcdef0123456789abcdef" ) != std::string::npos );

    type( d.loop_start_field(), "" );   // 空は自動
    CHECK_FALSE( d.settings().loop_start );
    CHECK( d.loop() == cook::sound_loop{ 22050, 66150 } );
}

TEST_CASE_FIXTURE( sound_fixture, "sound_document: 波形のループの終わりのマークをドラッグして直す(元に戻すは 1 回)。ほかの所を押すとそこから試聴する" )
{
    editor::sound_document& d = open();
    editor::sound_waveform& w = d.waveform();
    const ui::rect area = doc.content_bounds( w.canvas() );
    const float y = ( area.min.y + area.max.y ) * 0.5f;
    const float end_x = w.x_of( 66150.0 );
    const float target_x = w.x_of( 44100.0 );
    drag( { end_x, y }, { target_x, y } );
    REQUIRE( d.settings().loop_end.has_value() );
    CHECK( static_cast<double>( *d.settings().loop_end ) == doctest::Approx( 44100.0 ).epsilon( 0.01 ) );
    CHECK( d.settings().loop_start == 22050u );   // マークを動かすと両方を書く
    CHECK_FALSE( w.dragging() );
    d.history().undo();
    CHECK_FALSE( d.settings().loop_end );
    CHECK_FALSE( d.history().can_undo() );

    // 押した所から鳴らす(試聴は music のバス、ループで試す)
    frame( click_at( { w.x_of( 30000.0 ), y } ) );
    CHECK( d.playing() );
    auto voices = fake_voices( preview.device() );
    REQUIRE( voices.size() == 1 );
    CHECK( voices[ 0 ].bus == audio::audio_bus::music );
    CHECK( voices[ 0 ].loop );
    CHECK( static_cast<double>( voices[ 0 ].start_frame ) == doctest::Approx( 30000.0 ).epsilon( 0.01 ) );

    // 再生のボタンで止め、もう一度押すと止めた所から
    advance_voice( preview.device(), voices[ 0 ].id, 1000 );
    const u64 stopped_at = voices[ 0 ].start_frame + 1000;
    frame( click_at( center( d.play_button() ) ) );
    CHECK_FALSE( d.playing() );
    frame( click_at( center( d.play_button() ) ) );
    CHECK( d.playing() );
    voices = fake_voices( preview.device() );
    REQUIRE( voices.size() == 1 );
    CHECK( voices[ 0 ].start_frame == stopped_at );
}

TEST_CASE_FIXTURE( sound_fixture, "sound_document: 鳴らしている間にループの範囲を変えると、同じ位置から新しい範囲で鳴らし直す。閉じると止める" )
{
    editor::sound_document& d = open();
    d.play( 5000 );
    frame();
    REQUIRE( d.playing() );
    const audio::voice_id before = fake_voices( preview.device() ).at( 0 ).id;
    advance_voice( preview.device(), before, 100 );
    cook::sound_settings next = d.settings();
    next.loop_start = 4000;
    next.loop_end = 9000;
    d.set_settings( next, "test" );
    frame();
    const auto voices = fake_voices( preview.device() );
    REQUIRE( voices.size() == 1 );
    CHECK( voices[ 0 ].id != before );
    CHECK( voices[ 0 ].start_frame == 5100 );

    document.reset();
    preview.update();
    CHECK( fake_voices( preview.device() ).empty() );
}

TEST_CASE_FIXTURE( sound_fixture, "sound_document: 試聴の音量を変えると鳴っているボイスにすぐ効き、スピーカーでミュート。変えたフレームに設定に残す" )
{
    std::optional<std::pair<float, bool>> stored;
    preview.load_settings( 0.8f, false );
    preview.set_settings_changed( [ & ]( float volume, bool muted ) { stored = { volume, muted }; } );
    editor::sound_document& d = open();
    CHECK( d.volume_field().value() == doctest::Approx( 80.0 ) );   // 始めの値(load_settings は残さない)
    d.play( 0 );
    frame();
    CHECK( fake_voices( preview.device() ).at( 0 ).volume == doctest::Approx( 0.8f ) );

    frame( click_at( center( d.volume_field().box() ) ) );   // 押すと打ち込む
    REQUIRE( d.volume_field().editing() );
    d.volume_field().field().select_all();
    frame( with_text( at( glm::vec2( -10.0f ) ), "50" ) );
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::enter ) );
    CHECK( preview.volume() == doctest::Approx( 0.5f ) );
    CHECK( fake_voices( preview.device() ).at( 0 ).volume == doctest::Approx( 0.5f ) );
    REQUIRE( stored );   // 打ち込んで決めたフレームに残す
    CHECK( stored->first == doctest::Approx( 0.5f ) );
    CHECK_FALSE( stored->second );

    frame( click_at( center( d.mute_button() ) ) );
    CHECK( preview.muted() );
    CHECK( fake_voices( preview.device() ).at( 0 ).volume == 0.0f );
    CHECK( stored->second );
    frame( click_at( center( d.mute_button() ) ) );
    CHECK_FALSE( preview.muted() );
    CHECK( fake_voices( preview.device() ).at( 0 ).volume == doctest::Approx( 0.5f ) );

    // ほかの所で変えてもフィールドに映る(どの音のタブも同じ値)
    preview.set_volume( 0.3f );
    frame();
    CHECK( d.volume_field().value() == doctest::Approx( 30.0 ) );
}

TEST_CASE_FIXTURE( sound_fixture, "sound_document: 試聴の音量をドラッグしている間はボイスにすぐ効くが設定に残さず、離したときに 1 度だけ残す" )
{
    int writes = 0;
    std::optional<float> stored;
    preview.load_settings( 0.5f, false );
    preview.set_settings_changed( [ & ]( float volume, bool ) {
        ++writes;
        stored = volume;
    } );
    editor::sound_document& d = open();
    d.play( 0 );
    frame();

    const glm::vec2 from = center( d.volume_field().box() );
    frame( press_at( from ) );
    for( int i = 1; i <= 6; ++i )   // 少しずつ右へ(毎フレーム音量が変わる)
    {
        frame( held_at( from + glm::vec2( 8.0f * static_cast<float>( i ), 0.0f ) ), 1.0f );   // 長く止まっていても残さない
        CHECK( d.volume_field().dragging() );
    }
    CHECK( preview.volume() > 0.5f );
    CHECK( fake_voices( preview.device() ).at( 0 ).volume == doctest::Approx( preview.volume() ) );   // ボイスにはすぐ効く
    CHECK( writes == 0 );

    frame( release_at( from + glm::vec2( 48.0f, 0.0f ) ) );
    frame();
    CHECK( writes == 1 );   // 離したら 1 度だけ
    REQUIRE( stored );
    CHECK( *stored == doctest::Approx( preview.volume() ) );
    frame();
    CHECK( writes == 1 );   // 変えなければもう書かない
}

TEST_CASE_FIXTURE( sound_fixture, "sound_document: ジョブがあれば元ファイルを後ろでデコードし、終わるまで読み込み中。その間は鳴らさない" )
{
    const auto jobs = job::scheduler::create( { .worker_threads = 1 } ).value();
    document = std::make_unique<editor::sound_document>(
        editor::sound_document_desc{ .host = host, .panel = "doc.1", .file = file, .preview = &preview, .jobs = jobs.get() } );
    editor::sound_document& d = *document;
    CHECK( d.decoding() );
    CHECK( d.status() == texts( "sound.loading" ) );
    d.play( 0 );
    CHECK_FALSE( d.playing() );
    for( int i = 0; i < 2000 && d.decoding(); ++i )
    {
        frame();
        std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
    }
    REQUIRE_FALSE( d.decoding() );
    REQUIRE( d.decoded().has_value() );
    CHECK( d.waveform().frame_count() == frames );
    CHECK( d.loop() == cook::sound_loop{ 22050, 66150 } );
}

TEST_CASE( "sound_document: スタイルシートに書き間違いが無い" )
{
    ui::style_sheet sheet;
    const ui::style_parse_result parsed = ui::parse_style_sheet( editor::themed( editor::sound_document::style_text() ), sheet, "test.nss" );
    CHECK_MESSAGE( parsed.errors == 0, ( parsed.messages.empty() ? std::string() : parsed.messages.front() ) );
}
