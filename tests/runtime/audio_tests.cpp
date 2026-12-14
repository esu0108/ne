// オーディオ: 音のアセットの読み込み、位置を持つ音の計算、audio_world のボイスの管理(偽の audio_device で)

#include "support/fake_audio.h"
#include "support/read_file.h"
#include "support/test_assets.h"

#include "ne/audio/audio_world.h"
#include "ne/audio/components.h"
#include "ne/audio/music_player.h"
#include "ne/audio/sound.h"
#include "ne/audio/sound_stream.h"
#include "ne/audio/spatial.h"
#include "ne/job/job.h"
#include "ne/scene/scene.h"

#include <doctest/doctest.h>

#include <chrono>
#include <cmath>
#include <memory>
#include <thread>

using namespace ne;

namespace
{
    constexpr guid mono{ 0, 1 };
    constexpr guid stereo{ 0, 2 };
    constexpr guid broken{ 0, 3 };
    constexpr guid mesh{ 0, 4 };
    constexpr guid missing{ 0, 5 };
    constexpr guid music{ 0, 6 };     // ストリーミング: tone_loop.ogg(44.1 kHz ステレオ 88200 フレーム、ループ 22050〜66150)
    constexpr guid intro{ 0, 7 };     // PCM: 4800 フレーム、ループ 1000〜3000
    constexpr guid music_b{ 0, 8 };   // ストリーミング: 同じ曲の別のアセット

    constexpr u64 music_frames = 88200;
    constexpr u64 music_loop_start = 22050;
    constexpr u64 music_loop_end = 66150;

    std::vector<std::byte> read_test_asset( const char* name )
    {
        std::vector<std::byte> bytes = test::read_file( std::filesystem::path( NE_TEST_ASSETS ) / name );
        REQUIRE( !bytes.empty() );
        return bytes;
    }

    // 左チャンネルの符号の変わり目から求めた周波数
    double left_frequency( std::span<const i16> samples, u32 channels, u32 sample_rate )
    {
        u64 crossings = 0;
        const u64 frames = samples.size() / channels;
        for( u64 f = 1; f < frames; ++f )
        {
            crossings += ( samples[ ( f - 1 ) * channels ] < 0 ) != ( samples[ f * channels ] < 0 );
        }
        return static_cast<double>( crossings ) / 2.0 / ( static_cast<double>( frames ) / sample_rate );
    }

    struct audio_fixture
    {
        audio_fixture()
        {
            folder.add_sound( mono, 48000, 1, 4800 );
            folder.add_sound( stereo, 22050, 2, 2205 );
            folder.add_broken( broken, "sound" );
            folder.add_mesh( mesh );
            const std::vector<std::byte> ogg = read_test_asset( "sounds/tone_loop.ogg" );
            for( const guid& id : { music, music_b } )
            {
                folder.add( id, "sound", id.to_string() + ".nsound",
                            test::make_vorbis_sound_file( id, ogg, 44100, 2, music_frames, music_loop_start, music_loop_end ) );
            }
            folder.add( intro, "sound", intro.to_string() + ".nsound", test::make_sound_file( intro, 48000, 1, 4800, 1000, 3000 ) );
            folder.finish();
            database = std::make_unique<asset::asset_database>( asset::asset_database::load( folder.path() ).value() );
            sounds = std::make_unique<audio::sound_assets>( *database, *jobs );
        }

        ~audio_fixture()
        {
            world.reset();
            registry.clear();   // 音源が音の参照を持つ
            device.reset();   // ボイスが音の参照を持つので、音のストレージより先に
            sounds.reset();
        }

        // 読み込みが終わるまで update する
        audio::sound_asset load_ready( const guid& id )
        {
            audio::sound_asset s = sounds->load( id );
            for( int i = 0; i < 2000 && s.state() == asset::asset_state::loading; ++i )
            {
                sounds->update();
                std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
            }
            return s;
        }

        // リスナー: 原点で -Z を向く(右が +X)
        entt::entity add_listener()
        {
            const entt::entity e = registry.create();
            registry.emplace<scene::transform>( e );
            registry.emplace<audio::audio_listener>( e );
            return e;
        }

        entt::entity add_source( const audio::audio_source& source, const glm::vec3& position )
        {
            const entt::entity e = registry.create();
            registry.emplace<scene::transform>( e, scene::transform{ .position = position } );
            registry.emplace<audio::audio_source>( e, source );
            return e;
        }

        void move( entt::entity e, const glm::vec3& position )
        {
            registry.patch<scene::transform>( e, [ & ]( scene::transform& t ) { t.position = position; } );
        }

        // ボイスが1つだけのときの、そのボイス
        test::fake_voice only_voice() const
        {
            const auto voices = test::fake_voices( *device );
            REQUIRE( voices.size() == 1 );
            return voices[ 0 ];
        }

        test::asset_folder folder;
        std::unique_ptr<job::scheduler> jobs = job::scheduler::create( { .worker_threads = 2 } ).value();
        std::unique_ptr<asset::asset_database> database;
        std::unique_ptr<audio::sound_assets> sounds;
        scene::scene scene;
        entt::registry& registry = scene.registry();
        std::unique_ptr<audio::audio_device> device = audio::audio_device::create().value();
        std::unique_ptr<audio::audio_world> world =
            std::make_unique<audio::audio_world>( *device, scene, audio::world_desc{ .max_voices = 3 } );
    };
}

TEST_SUITE( "audio" )
{
    TEST_CASE_FIXTURE( audio_fixture, "音を非同期に読み込み、中身を持つ。読めないもの・種類の違うもの・無いものは failed" )
    {
        const audio::sound_asset a = load_ready( mono );
        REQUIRE( a.ready() );
        CHECK( a.get()->sample_rate == 48000 );
        CHECK( a.get()->channels == 1 );
        CHECK( a.get()->frame_count == 4800 );
        CHECK( a.get()->samples.size() == 4800 );
        CHECK( a.get()->duration() == doctest::Approx( 0.1 ) );
        CHECK( a.get()->samples[ 1 ] == static_cast<i16>( 97 - 10000 ) );

        const audio::sound_asset b = load_ready( stereo );
        REQUIRE( b.ready() );
        CHECK( b.get()->channels == 2 );
        CHECK( b.get()->samples.size() == 4410 );

        CHECK( load_ready( broken ).failed() );
        CHECK( load_ready( mesh ).failed() );
        CHECK( load_ready( missing ).failed() );

        // 同じ GUID は共有する
        CHECK( sounds->load( mono ).get() == a.get() );
    }

    TEST_CASE_FIXTURE( audio_fixture, "一回だけ鳴らす: 音量とピッチを渡し、鳴り終わったら片付ける。読み込み中の音は鳴らさない" )
    {
        const audio::sound_asset s = load_ready( mono );
        CHECK( world->play_one_shot( s, { .volume = 0.5f, .pitch = 1.2f } ) );
        auto voices = test::fake_voices( *device );
        REQUIRE( voices.size() == 1 );
        CHECK( voices[ 0 ].sound == mono );
        CHECK( voices[ 0 ].volume == doctest::Approx( 0.5f ) );
        CHECK( voices[ 0 ].pitch == doctest::Approx( 1.2f ) );
        CHECK_FALSE( voices[ 0 ].loop );
        CHECK( world->playing_count() == 1 );

        world->update( 0.016f );
        CHECK( test::fake_update_count( *device ) == 1 );
        CHECK( world->playing_count() == 1 );   // まだ鳴っている

        test::finish_voice( *device, voices[ 0 ].id );
        world->update( 0.016f );
        CHECK( world->playing_count() == 0 );
        CHECK( test::fake_voices( *device ).empty() );

        const audio::sound_asset loading = sounds->load( stereo );   // update していないので loading
        CHECK_FALSE( world->play_one_shot( loading ) );
        CHECK_FALSE( world->play_one_shot( s, { .volume = 0.0f } ) );
        CHECK( world->statistics().started == 1 );
        CHECK( world->statistics().dropped == 2 );
    }

    TEST_CASE_FIXTURE( audio_fixture, "ボイスの数の上限: 最も小さいボイスを止めて鳴らす。新しい音の方が小さければ鳴らさない" )
    {
        const audio::sound_asset s = load_ready( mono );
        CHECK( world->play_one_shot( s, { .volume = 0.5f } ) );
        CHECK( world->play_one_shot( s, { .volume = 0.8f } ) );
        CHECK( world->play_one_shot( s, { .volume = 0.6f } ) );
        CHECK( world->playing_count() == 3 );

        CHECK_FALSE( world->play_one_shot( s, { .volume = 0.3f } ) );   // 一番小さい 0.5 より小さい
        CHECK( world->play_one_shot( s, { .volume = 0.9f } ) );         // 0.5 を止める
        CHECK( world->playing_count() == 3 );
        CHECK( world->statistics().stolen == 1 );
        CHECK( world->statistics().dropped == 1 );

        world->update( 0.016f );
        float smallest = 1.0f;
        for( const test::fake_voice& v : test::fake_voices( *device ) )
        {
            CHECK( v.playing );
            smallest = std::min( smallest, v.volume );
        }
        CHECK( test::fake_voices( *device ).size() == 3 );
        CHECK( smallest == doctest::Approx( 0.6f ) );

        // 破棄ですべて止める
        world.reset();
        CHECK( test::fake_voices( *device ).empty() );
    }

    TEST_CASE_FIXTURE( audio_fixture, "ボイスの番号: 止めて片付いた後の古い番号の操作は無視する" )
    {
        const audio::sound_asset s = load_ready( mono );
        const audio::voice_id first = device->play( s, {} );
        REQUIRE( first );
        device->stop( first );
        CHECK_FALSE( device->playing( first ) );
        device->update();

        const audio::voice_id second = device->play( s, { .volume = 0.7f } );   // 同じ枠を使い回す
        REQUIRE( second );
        CHECK( second != first );
        device->set_volume( first, 0.1f );   // 古い番号: 無視
        device->stop( first );
        CHECK( device->playing( second ) );
        CHECK( test::fake_voices( *device )[ 0 ].volume == doctest::Approx( 0.7f ) );
        device->stop( second );
        device->update();
    }

    TEST_CASE( "位置を持つ音の計算: 減衰の曲線、等パワーのパン、左右、ドップラー効果" )
    {
        const audio::spatial_desc inverse{ .min_distance = 2.0f, .max_distance = 20.0f };
        CHECK( audio::attenuation( 1.0f, inverse ) == doctest::Approx( 1.0f ) );
        CHECK( audio::attenuation( 2.0f, inverse ) == doctest::Approx( 1.0f ) );
        CHECK( audio::attenuation( 20.0f, inverse ) == doctest::Approx( 0.0f ) );
        CHECK( audio::attenuation( 30.0f, inverse ) == 0.0f );
        CHECK( audio::attenuation( 4.0f, inverse ) == doctest::Approx( ( 0.5f - 0.1f ) / 0.9f ) );   // 1/距離 の形
        const audio::spatial_desc linear{ .min_distance = 2.0f, .max_distance = 20.0f, .curve = audio::rolloff::linear };
        CHECK( audio::attenuation( 11.0f, linear ) == doctest::Approx( 0.5f ) );
        CHECK( audio::attenuation( 11.0f, inverse ) < audio::attenuation( 11.0f, linear ) );   // 遠くでは inverse の方が小さい
        const audio::spatial_desc none{ .max_distance = 5.0f, .curve = audio::rolloff::none };
        CHECK( audio::attenuation( 100.0f, none ) == 1.0f );

        for( const float pan : { -1.0f, -0.3f, 0.0f, 0.6f, 1.0f } )
        {
            const audio::stereo_gains g = audio::pan_gains( pan );
            CHECK( g.left * g.left + g.right * g.right == doctest::Approx( 1.0f ) );
        }
        CHECK( audio::pan_gains( 0.0f ).left == doctest::Approx( std::sqrt( 0.5f ) ) );
        CHECK( audio::pan_gains( -1.0f ).right == doctest::Approx( 0.0f ).epsilon( 1e-6 ) );
        CHECK( audio::pan_gains( 1.0f ).left == doctest::Approx( 0.0f ).epsilon( 1e-6 ) );

        // リスナーは原点で -Z を向く。右(+X)の音は pan > 0。リスナーを右へ 90 度回すと、その音は正面(pan 0)
        audio::listener_pose listener;
        CHECK( audio::spatialize( listener, { 10.0f, 0.0f, 0.0f }, {}, inverse ).pan == doctest::Approx( 1.0f ) );
        CHECK( audio::spatialize( listener, { -10.0f, 0.0f, 0.0f }, {}, inverse ).pan == doctest::Approx( -1.0f ) );
        CHECK( audio::spatialize( listener, { 0.0f, 0.0f, -10.0f }, {}, inverse ).pan == doctest::Approx( 0.0f ) );
        CHECK( audio::spatialize( listener, { 1.0f, 0.0f, 0.0f }, {}, inverse ).pan == doctest::Approx( 0.5f ) );   // min_distance の内側は中央へ寄せる
        listener.rotation = glm::angleAxis( glm::radians( -90.0f ), glm::vec3( 0.0f, 1.0f, 0.0f ) );
        CHECK( audio::spatialize( listener, { 10.0f, 0.0f, 0.0f }, {}, inverse ).pan == doctest::Approx( 0.0f ).epsilon( 1e-5 ) );

        // ドップラー効果: 近づく音源は高く、離れる音源は低く。リスナーが近づいても高い。factor 0 で無し
        const glm::vec3 to_source( 1.0f, 0.0f, 0.0f );
        const float approaching = audio::doppler_ratio( to_source, { -34.3f, 0.0f, 0.0f }, {}, 1.0f );
        CHECK( approaching == doctest::Approx( 343.0f / ( 343.0f - 34.3f ) ) );
        CHECK( audio::doppler_ratio( to_source, { 34.3f, 0.0f, 0.0f }, {}, 1.0f ) < 1.0f );
        CHECK( audio::doppler_ratio( to_source, {}, { 34.3f, 0.0f, 0.0f }, 1.0f ) == doctest::Approx( 1.1f ) );
        CHECK( audio::doppler_ratio( to_source, { -34.3f, 0.0f, 0.0f }, {}, 0.0f ) == 1.0f );
        CHECK( audio::doppler_ratio( to_source, { -10000.0f, 0.0f, 0.0f }, {}, 1.0f ) == doctest::Approx( 2.0f ) );   // 音速の半分で切り詰める
    }

    TEST_CASE_FIXTURE( audio_fixture, "音源: 付けると鳴り、減衰と左右を毎フレーム反映する。外すと止まる" )
    {
        add_listener();
        const audio::sound_asset s = load_ready( mono );
        const entt::entity e = add_source( { .sound = s, .volume = 0.8f, .spatial = { .min_distance = 1.0f, .max_distance = 21.0f } },
                                           { 5.0f, 0.0f, 0.0f } );
        world->update( 0.016f );
        test::fake_voice v = only_voice();
        CHECK( v.loop );
        CHECK( v.start_frame == 0 );
        REQUIRE( v.pan.has_value() );
        CHECK( *v.pan == doctest::Approx( 1.0f ) );
        const float at_5 = 0.8f * audio::attenuation( 5.0f, { .min_distance = 1.0f, .max_distance = 21.0f } );
        CHECK( v.volume == doctest::Approx( at_5 ) );
        CHECK( v.pitch == doctest::Approx( 1.0f ) );   // 動いていない

        move( e, { 0.0f, 0.0f, -10.0f } );   // 正面の遠く(一瞬で動いたのでドップラー効果が出るが、音量と左右だけを見る)
        world->update( 0.016f );
        v = only_voice();
        CHECK( *v.pan == doctest::Approx( 0.0f ).epsilon( 1e-5 ) );
        CHECK( v.volume < at_5 );
        CHECK( world->playing_count() == 1 );

        registry.remove<audio::audio_source>( e );
        CHECK( world->playing_count() == 0 );
        world->update( 0.016f );
        CHECK( test::fake_voices( *device ).empty() );

        // エンティティを壊しても止まる
        const entt::entity f = add_source( { .sound = s }, { 1.0f, 0.0f, 0.0f } );
        world->update( 0.016f );
        CHECK( world->playing_count() == 1 );
        registry.destroy( f );
        world->update( 0.016f );
        CHECK( world->playing_count() == 0 );
        CHECK( test::fake_voices( *device ).empty() );
    }

    TEST_CASE_FIXTURE( audio_fixture, "音源: 読み込み中は待つ。位置を持たない音源(BGM)はリスナーの音量だけ。リスナーが無ければ原点" )
    {
        audio::sound_asset s = sounds->load( mono );
        const entt::entity bgm = registry.create();
        registry.emplace<audio::audio_source>( bgm, audio::audio_source{ .sound = s, .volume = 0.5f, .positional = false } );
        world->update( 0.016f );
        CHECK( test::fake_voices( *device ).empty() );   // 読み込み中

        s = load_ready( mono );
        world->update( 0.016f );
        test::fake_voice v = only_voice();
        CHECK( v.start_frame == 0 );   // 読み終わってから最初から
        CHECK_FALSE( v.pan.has_value() );
        CHECK( v.volume == doctest::Approx( 0.5f ) );

        const entt::entity listener = add_listener();
        registry.get<audio::audio_listener>( listener ).volume = 0.5f;
        move( listener, { 100.0f, 0.0f, 0.0f } );   // 位置を持たないので距離は関係ない
        world->update( 0.016f );
        CHECK( only_voice().volume == doctest::Approx( 0.25f ) );
    }

    TEST_CASE_FIXTURE( audio_fixture, "音源: 遠い間はボイスを持たずに再生の位置を進め、近づくと途中から鳴る" )
    {
        add_listener();
        const audio::sound_asset s = load_ready( mono );   // 0.1 秒
        const entt::entity e = add_source( { .sound = s, .spatial = { .max_distance = 10.0f } }, { 50.0f, 0.0f, 0.0f } );
        for( int i = 0; i < 3; ++i )
        {
            world->update( 0.02f );
        }
        CHECK( test::fake_voices( *device ).empty() );
        CHECK( world->virtual_count() == 0 );   // 聞こえない所なので数えない

        move( e, { 2.0f, 0.0f, 0.0f } );
        world->update( 0.02f );
        const test::fake_voice v = only_voice();
        CHECK( v.start_frame == doctest::Approx( 0.06 * 48000.0 ).epsilon( 0.01 ) );   // 遠かった 3 フレーム分

        move( e, { 50.0f, 0.0f, 0.0f } );
        world->update( 0.02f );
        world->update( 0.02f );
        CHECK( world->playing_count() == 0 );
        CHECK( test::fake_voices( *device ).empty() );
    }

    TEST_CASE_FIXTURE( audio_fixture, "ボイスの数の上限: 大きい音源にボイスを割り当て、近づいた音源は小さいボイスを奪う" )
    {
        add_listener();
        const audio::sound_asset s = load_ready( mono );
        const audio::spatial_desc spatial{ .min_distance = 1.0f, .max_distance = 100.0f, .doppler = 0.0f };
        add_source( { .sound = s, .spatial = spatial }, { 1.0f, 0.0f, 0.0f } );
        add_source( { .sound = s, .spatial = spatial }, { 3.0f, 0.0f, 0.0f } );
        const entt::entity far_one = add_source( { .sound = s, .spatial = spatial }, { 6.0f, 0.0f, 0.0f } );
        const entt::entity farthest = add_source( { .sound = s, .spatial = spatial }, { 9.0f, 0.0f, 0.0f } );
        world->update( 0.016f );
        CHECK( world->playing_count() == 3 );
        CHECK( world->virtual_count() == 1 );

        // 少しだけ大きくなっても奪わない(行き来しないように)
        move( farthest, { 5.9f, 0.0f, 0.0f } );
        world->update( 0.016f );
        CHECK( world->statistics().stolen == 0 );
        CHECK( world->virtual_count() == 1 );

        move( farthest, { 1.5f, 0.0f, 0.0f } );
        world->update( 0.016f );
        CHECK( world->statistics().stolen == 1 );
        CHECK( world->playing_count() == 3 );
        world->update( 0.016f );   // 奪われた音源は次のフレームからボイスを持たない音源に数える
        CHECK( world->virtual_count() == 1 );
        CHECK( world->statistics().stolen == 1 );
        // 奪われたのは 6 m の音源
        move( far_one, { 0.5f, 0.0f, 0.0f } );
        world->update( 0.016f );
        CHECK( world->statistics().stolen == 2 );

        // 一回だけ鳴らす音も同じ上限を使う
        CHECK_FALSE( world->play_one_shot( s, { .volume = 0.01f } ) );
    }

    TEST_CASE_FIXTURE( audio_fixture, "音源: ループしない音は最後まで鳴ったら止まり、patch で鳴らし直す" )
    {
        add_listener();
        const audio::sound_asset s = load_ready( mono );
        const entt::entity e = add_source( { .sound = s, .loop = false }, { 0.0f, 0.0f, -1.0f } );
        world->update( 0.016f );
        const test::fake_voice v = only_voice();
        CHECK_FALSE( v.loop );
        test::finish_voice( *device, v.id );
        world->update( 0.016f );
        world->update( 0.016f );
        CHECK( world->playing_count() == 0 );
        CHECK( test::fake_voices( *device ).empty() );

        registry.patch<audio::audio_source>( e, []( audio::audio_source& a ) { a.volume = 0.5f; } );
        world->update( 0.016f );
        CHECK( only_voice().volume == doctest::Approx( 0.5f ) );
        CHECK( only_voice().start_frame == 0 );
    }

    TEST_CASE_FIXTURE( audio_fixture, "音源: patch は記録だけで、鳴らし直すのは次の update()" )
    {
        add_listener();
        const audio::sound_asset s = load_ready( mono );
        const entt::entity e = add_source( { .sound = s }, { 0.0f, 0.0f, -1.0f } );
        world->update( 0.016f );
        const test::fake_voice first = only_voice();

        registry.patch<audio::audio_source>( e, []( audio::audio_source& a ) { a.volume = 0.5f; } );
        registry.patch<audio::audio_source>( e, []( audio::audio_source& a ) { a.volume = 0.25f; } );
        CHECK( only_voice().id == first.id );   // まだ止めない
        world->update( 0.016f );
        CHECK( only_voice().id != first.id );   // 1 回だけ鳴らし直す
        CHECK( only_voice().volume == doctest::Approx( 0.25f ) );
    }

    TEST_CASE_FIXTURE( audio_fixture, "ドップラー効果: transform の動きから速さを求め、近づく音源は高く鳴る" )
    {
        add_listener();
        const audio::sound_asset s = load_ready( mono );
        const entt::entity e = add_source( { .sound = s, .spatial = { .max_distance = 1000.0f } }, { 100.0f, 0.0f, 0.0f } );
        world->update( 0.016f );
        CHECK( only_voice().pitch == doctest::Approx( 1.0f ) );
        float x = 100.0f;
        for( int i = 0; i < 30; ++i )   // 30 m/s で近づく
        {
            x -= 30.0f * 0.016f;
            move( e, { x, 0.0f, 0.0f } );
            world->update( 0.016f );
        }
        CHECK( only_voice().pitch == doctest::Approx( 343.0f / ( 343.0f - 30.0f ) ).epsilon( 0.01 ) );
    }

    TEST_CASE_FIXTURE( audio_fixture, "位置を持つ一回だけ鳴らす音: 減衰と左右。遠すぎれば鳴らさず、リスナーが離れたら止める" )
    {
        const entt::entity listener = add_listener();
        world->update( 0.016f );
        const audio::sound_asset s = load_ready( mono );
        const audio::spatial_desc spatial{ .min_distance = 1.0f, .max_distance = 10.0f, .curve = audio::rolloff::linear };
        CHECK( world->play_one_shot( s, { .volume = 1.0f, .position = glm::vec3( -5.5f, 0.0f, 0.0f ), .spatial = spatial } ) );
        test::fake_voice v = only_voice();
        CHECK( v.volume == doctest::Approx( 0.5f ) );
        REQUIRE( v.pan.has_value() );
        CHECK( *v.pan == doctest::Approx( -1.0f ) );
        CHECK_FALSE( world->play_one_shot( s, { .position = glm::vec3( 20.0f, 0.0f, 0.0f ), .spatial = spatial } ) );

        move( listener, { 30.0f, 0.0f, 0.0f } );
        world->update( 0.016f );
        CHECK( world->playing_count() == 0 );
    }

    // --- ストリーミングとループの範囲 ---

    TEST_CASE_FIXTURE( audio_fixture, "ストリーミングの音: Ogg Vorbis のまま持ち、sound_stream で少しずつデコードする(440 Hz・最後まで)" )
    {
        const audio::sound_asset s = load_ready( music );
        REQUIRE( s.ready() );
        CHECK( s.get()->streamed() );
        CHECK( s.get()->samples.empty() );
        CHECK( s.get()->encoded.size() < music_frames * 2 * sizeof( i16 ) / 4 );   // PCM の 1/4 より小さい
        CHECK( s.get()->loop_start == music_loop_start );
        CHECK( s.get()->loop_end == music_loop_end );

        auto stream = audio::sound_stream::open( s );
        REQUIRE( stream.has_value() );
        std::vector<i16> all;
        std::vector<i16> block( 1000 * 2 );
        for( ;; )
        {
            const u32 frames = ( *stream )->read( block, false );
            if( frames == 0 )
            {
                break;
            }
            all.insert( all.end(), block.begin(), block.begin() + frames * 2 );
        }
        CHECK( all.size() == music_frames * 2 );   // 長さはファイルのとおり(デコーダーの端の扱いによらない)
        CHECK( ( *stream )->position() == music_frames );
        CHECK( left_frequency( all, 2, 44100 ) == doctest::Approx( 440.0 ).epsilon( 0.03 ) );
    }

    TEST_CASE_FIXTURE( audio_fixture, "ストリーミングの音: ループは loop_end の後 loop_start から続き、つなぎ目は loop_start から読んだものと同じ" )
    {
        const audio::sound_asset s = load_ready( music );
        auto looping = audio::sound_stream::open( s, music_loop_end - 500 );
        REQUIRE( looping.has_value() );
        std::vector<i16> seam( 1500 * 2 );
        CHECK( ( *looping )->read( seam, true ) == 1500 );   // 500 フレームで loop_end に着き、loop_start から 1000 フレーム
        CHECK( ( *looping )->position() == music_loop_start + 1000 );

        auto fresh = audio::sound_stream::open( s, music_loop_start );
        REQUIRE( fresh.has_value() );
        std::vector<i16> head( 1000 * 2 );
        CHECK( ( *fresh )->read( head, false ) == 1000 );
        CHECK( std::equal( head.begin(), head.end(), seam.begin() + 500 * 2 ) );

        // 何周しても終わらない
        std::vector<i16> big( 50000 * 2 );
        for( int i = 0; i < 4; ++i )
        {
            CHECK( ( *looping )->read( big, true ) == 50000 );
        }
        CHECK( ( *looping )->position() >= music_loop_start );
        CHECK( ( *looping )->position() < music_loop_end );
    }

    TEST_CASE_FIXTURE( audio_fixture, "PCM の音も sound_stream で読め、advance_position はイントロの後ループの範囲を回る" )
    {
        const audio::sound_asset s = load_ready( intro );
        REQUIRE( s.ready() );
        const audio::sound& data = *s.get();
        auto stream = audio::sound_stream::open( s );
        REQUIRE( stream.has_value() );
        std::vector<i16> out( 3500 );
        CHECK( ( *stream )->read( out, true ) == 3500 );   // 3000 で 1000 に戻り、500 進む
        CHECK( ( *stream )->position() == 1500 );
        CHECK( out[ 3000 ] == data.samples[ 1000 ] );
        CHECK( out[ 2999 ] == data.samples[ 2999 ] );

        CHECK( audio::advance_position( data, 0, 2500, true ) == 2500 );
        CHECK( audio::advance_position( data, 0, 3000, true ) == 1000 );   // イントロ(0〜1000)は 1 回だけ
        CHECK( audio::advance_position( data, 2000, 5500, true ) == 1000 + ( 7500 - 3000 ) % 2000 );
        CHECK( audio::advance_position( data, 0, 9000, false ) == 4800 );   // ループしなければ最後で止まる
    }

    TEST_CASE_FIXTURE( audio_fixture, "デバイス: バス・一時停止・再生の位置(ループの範囲で戻る)" )
    {
        const audio::sound_asset s = load_ready( intro );
        const audio::voice_id v = device->play( s, { .loop = true, .start_frame = 2500, .bus = audio::audio_bus::voice } );
        CHECK( only_voice().bus == audio::audio_bus::voice );
        CHECK( device->position( v ) == 2500u );
        test::advance_voice( *device, v, 600 );
        CHECK( device->position( v ) == 1100u );   // 3000 で 1000 へ
        device->set_paused( v, true );
        test::advance_voice( *device, v, 600 );   // 止まっている間は進まない
        CHECK( only_voice().paused );
        CHECK( device->position( v ) == 1100u );

        const audio::voice_id one_shot = device->play( s, { .bus = audio::audio_bus::master } );
        bool found = false;
        for( const test::fake_voice& f : test::fake_voices( *device ) )
        {
            if( f.id == one_shot )
            {
                CHECK( f.bus == audio::audio_bus::sfx );   // master には出さない
                found = true;
            }
        }
        CHECK( found );

        device->set_bus_volume( audio::audio_bus::music, 0.25f );
        CHECK( device->bus_volume( audio::audio_bus::music ) == 0.25f );
        CHECK( device->bus_volume( audio::audio_bus::master ) == 1.0f );
    }

    TEST_CASE_FIXTURE( audio_fixture, "音源: ループの範囲があれば、ボイスを持たない間の位置もイントロの後はその範囲を回る。バスを渡す" )
    {
        add_listener();
        const audio::sound_asset s = load_ready( intro );   // 0.1 秒、ループ 1000〜3000
        const entt::entity e =
            add_source( { .sound = s, .spatial = { .max_distance = 10.0f }, .bus = audio::audio_bus::voice }, { 50.0f, 0.0f, 0.0f } );
        world->update( 0.05f );   // 2400 フレーム
        world->update( 0.05f );   // 4800 → 3000 を過ぎて 1000 + 1800
        move( e, { 1.0f, 0.0f, 0.0f } );
        world->update( 0.0f );
        const test::fake_voice v = only_voice();
        CHECK( v.start_frame == 2800 );
        CHECK( v.bus == audio::audio_bus::voice );
    }

    // --- BGM ---

    TEST_CASE_FIXTURE( audio_fixture, "music_player: music のバスで鳴らし、フェードインして、別の曲へクロスフェードする" )
    {
        audio::music_player player( *device );
        const audio::sound_asset a = load_ready( music );
        const audio::sound_asset b = load_ready( music_b );
        player.play( a, { .volume = 0.8f, .fade_in = 1.0f } );
        test::fake_voice v = only_voice();
        CHECK( v.bus == audio::audio_bus::music );
        CHECK( v.loop );
        CHECK( v.volume == 0.0f );
        player.update( 0.5f );
        CHECK( only_voice().volume == doctest::Approx( 0.4f ) );
        player.update( 0.6f );
        CHECK( only_voice().volume == doctest::Approx( 0.8f ) );

        player.play( a, { .volume = 0.5f } );   // 同じ曲: 最初に戻らず音量だけ
        player.update( 0.0f );
        CHECK( test::fake_voices( *device ).size() == 1 );
        CHECK( only_voice().volume == doctest::Approx( 0.5f ) );

        player.play( b, { .volume = 1.0f, .fade_in = 2.0f, .crossfade = 2.0f } );
        CHECK( player.current() == b );
        CHECK( player.fading_out() );
        player.update( 1.0f );
        auto voices = test::fake_voices( *device );
        REQUIRE( voices.size() == 2 );
        for( const test::fake_voice& f : voices )
        {
            CHECK( f.volume == doctest::Approx( f.sound == music ? 0.25f : 0.5f ) );   // 古い曲は小さく、新しい曲は大きく
        }
        player.update( 1.5f );
        device->update();
        CHECK_FALSE( player.fading_out() );
        voices = test::fake_voices( *device );
        REQUIRE( voices.size() == 1 );
        CHECK( voices[ 0 ].sound == music_b );
        CHECK( voices[ 0 ].volume == doctest::Approx( 1.0f ) );
    }

    TEST_CASE_FIXTURE( audio_fixture, "music_player: 読み込み中は待ち、一時停止の間はフェードも止まり、stop で消えていく。位置を返す" )
    {
        audio::music_player player( *device );
        audio::sound_asset a = sounds->load( music );
        player.play( a, { .fade_in = 1.0f, .start_frame = 100 } );
        CHECK( test::fake_voices( *device ).empty() );
        CHECK_FALSE( player.position() );
        a = load_ready( music );
        player.update( 0.0f );
        const test::fake_voice v = only_voice();
        CHECK( v.start_frame == 100 );
        test::advance_voice( *device, v.id, 44100 );
        CHECK( player.position() == 44200u );
        CHECK( *player.position_seconds() == doctest::Approx( 44200.0 / 44100.0 ) );

        player.set_paused( true );
        CHECK( only_voice().paused );
        player.update( 0.5f );
        CHECK( only_voice().volume == 0.0f );   // フェードも止まる
        player.set_paused( false );
        player.update( 0.5f );
        CHECK( only_voice().volume == doctest::Approx( 0.5f ) );

        player.stop( 1.0f );
        CHECK_FALSE( player.current() );
        player.update( 0.25f );
        CHECK( only_voice().volume == doctest::Approx( 0.25f ) );
        player.update( 0.5f );
        device->update();
        CHECK( test::fake_voices( *device ).empty() );
    }

    TEST_CASE_FIXTURE( audio_fixture, "music_source: シーンの BGM を鳴らし、曲を変えるとクロスフェードし、外すと消える。ボイスの上限に数えない" )
    {
        const audio::sound_asset a = load_ready( music );
        const audio::sound_asset b = load_ready( music_b );
        const entt::entity e = registry.create();
        registry.emplace<audio::music_source>( e, audio::music_source{ .music = a, .volume = 0.6f, .crossfade = 1.0f } );
        world->update( 0.016f );
        CHECK( world->music().current() == a );
        CHECK( only_voice().volume == doctest::Approx( 0.6f ) );
        CHECK( world->playing_count() == 0 );

        registry.patch<audio::music_source>( e, [ & ]( audio::music_source& m ) { m.music = b; } );
        world->update( 0.5f );
        CHECK( world->music().current() == b );
        CHECK( test::fake_voices( *device ).size() == 2 );
        world->update( 0.6f );
        world->update( 0.0f );
        CHECK( only_voice().sound == music_b );

        registry.remove<audio::music_source>( e );
        world->update( 0.5f );
        CHECK_FALSE( world->music().current() );
        world->update( 0.6f );
        world->update( 0.0f );
        CHECK( test::fake_voices( *device ).empty() );
    }

    TEST_CASE_FIXTURE( audio_fixture, "null の audio_device: 操作を受け付けて何も鳴らさず、統計は 0。audio_world はそのまま動く" )
    {
        const std::unique_ptr<audio::audio_device> silent = audio::audio_device::create_null();
        const audio::sound_asset s = load_ready( mono );
        const audio::voice_id voice = silent->play( s, { .loop = true } );
        CHECK_FALSE( voice );
        silent->set_volume( voice, 0.5f );
        silent->set_paused( voice, true );
        silent->stop( voice );
        silent->update();
        silent->release_stopped();
        CHECK_FALSE( silent->playing( voice ) );
        CHECK_FALSE( silent->position( voice ) );
        CHECK( silent->active_voices() == 0 );
        CHECK( silent->stream_underruns() == 0 );
        CHECK( silent->output_sample_rate() == 0 );
        CHECK( silent->output_channels() == 0 );
        silent->set_bus_volume( audio::audio_bus::music, 0.25f );   // 設定画面が読み返せるように覚える
        CHECK( silent->bus_volume( audio::audio_bus::music ) == doctest::Approx( 0.25f ) );

        audio::audio_world quiet( *silent, scene );
        const entt::entity e = registry.create();
        registry.emplace<audio::audio_source>( e, audio::audio_source{ .sound = s, .loop = true } );
        quiet.update( 0.016f );
        CHECK_FALSE( quiet.play_one_shot( s ) );
        CHECK( quiet.playing_count() == 0 );
        registry.destroy( e );
        quiet.update( 0.016f );
    }

    TEST_CASE( "audio_device::create_or_null: 出力のデバイスを作れなければ null のデバイスにする" )
    {
        test::fail_audio_device_create( true );
        CHECK_FALSE( audio::audio_device::create() );
        const std::unique_ptr<audio::audio_device> fallback = audio::audio_device::create_or_null();
        test::fail_audio_device_create( false );
        REQUIRE( fallback != nullptr );
        CHECK( fallback->output_sample_rate() == 0 );
        const std::unique_ptr<audio::audio_device> real = audio::audio_device::create_or_null();
        CHECK( real->output_sample_rate() == 48000 );   // 作れれば create() のもの(偽物)
    }
}
