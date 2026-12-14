#include "ne/audio/audio_world.h"

#include "ne/core/assert.h"
#include "ne/scene/components.h"
#include "ne/scene/entity_set.h"
#include "ne/scene/hierarchy.h"
#include "ne/scene/scene.h"

#include <entt/entity/registry.hpp>
#include <entt/signal/sigh.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

namespace ne::audio
{
    namespace
    {
        constexpr float velocity_smoothing = 0.05f;   // 秒。補間した transform の差分はフレームごとに揺れるので均す
        constexpr float steal_margin = 1.25f;          // 音源が他のボイスを奪うには、これだけ大きい必要がある(行き来を防ぐ)
        constexpr float min_pitch = 0.25f;
        constexpr float max_pitch = 4.0f;

        // 前のフレームの位置から速さを求めて均す(ドップラー効果に使う)
        struct velocity_tracker
        {
            glm::vec3 previous = glm::vec3( 0.0f );
            glm::vec3 velocity = glm::vec3( 0.0f );
            bool known = false;   // previous が前のフレームのもの

            glm::vec3 update( const glm::vec3& position, float delta_time )
            {
                if( !known )
                {
                    velocity = glm::vec3( 0.0f );
                }
                else if( delta_time > 0.0f )
                {
                    const glm::vec3 raw = ( position - previous ) / delta_time;
                    velocity = glm::mix( velocity, raw, 1.0f - std::exp( -delta_time / velocity_smoothing ) );
                }
                previous = position;
                known = true;
                return velocity;
            }
        };

        // 音源ごとの状態(audio_world がシーンに置く)
        struct source_state
        {
            voice_id voice;                 // 無効ならボイスを持たない(読み込み中、遠い、上限、鳴り終わった)
            double frame = 0.0;             // 再生の位置(フレーム)。ボイスを持たない間も進める
            velocity_tracker motion;
            bool finished = false;          // ループしない音が最後まで鳴った(か stop_all)
        };

        // 鳴らす大きさ・高さ・左右
        struct voice_mix
        {
            float gain = 0.0f;
            float pitch = 1.0f;
            std::optional<float> pan;
        };

        // ボイスを持つ音。音源のボイスは source_state::voice からも指す(両側は stop_voice() / forget_voice() だけが切る)
        struct playing_voice
        {
            voice_id id;
            float gain = 0.0f;                   // 止める順を決める大きさ(音量 × 減衰)
            entt::entity owner{ entt::null };    // 音源。一回だけ鳴らす音は entt::null
            // 一回だけ鳴らす音(位置を持つものは毎フレーム減衰を掛け直す)
            float volume = 0.0f;
            std::optional<glm::vec3> position;
            spatial_desc spatial;
        };

        // ボイスを持たない、鳴らしたい音源
        struct voice_request
        {
            entt::entity entity;
            voice_mix mix;
            u64 start_frame;
        };
    }

    struct audio_world::impl
    {
        impl( audio_device& device_, scene::scene& world, const world_desc& desc_ );
        ~impl();

        bool play_one_shot( const sound_asset& sound, const play_desc& play );
        void update( float delta_time );
        void stop_all();

        // --- シグナル: 記録(record_*)と、消える前の後片付け(release_*)だけ ---
        void record_restart( entt::registry&, entt::entity entity ) { restarts.add( entity ); }
        void release_source( entt::registry& r, entt::entity entity ) { r.remove<source_state>( entity ); }
        void release_state( entt::registry& r, entt::entity entity );

        // --- update() の段 ---
        void apply_restarts();   // patch された音源を、止めて最初から鳴らし直す
        void forget_finished_voices();
        void update_listener( float delta_time );
        void update_one_shots();
        void update_sources( float delta_time );
        void update_music();
        void attach_source_states();
        void advance_source( entt::entity e, const audio_source& source, source_state& state, float delta_time );
        void update_voice( source_state& state, const voice_mix& mix );
        void assign_voices();

        // --- 混ぜ方 ---
        voice_mix one_shot_mix( float volume, const std::optional<glm::vec3>& position, const spatial_desc& spatial ) const;
        voice_mix source_mix( entt::entity e, const audio_source& source, source_state& state, float delta_time );

        // --- ボイス ---
        bool make_room( float gain );                // 上限なら gain より小さいボイスを止めて空ける。空いたら true
        std::size_t find_voice( voice_id id ) const;   // voices の位置(無ければ voices.size())
        void stop_voice( std::size_t index );        // ボイスを止めて忘れる
        void forget_voice( std::size_t index );      // ボイスを忘れる(音源の側のつながりも切る。ボイスはもう止まっている)

        audio_device& device;
        entt::registry& registry;
        world_desc desc;
        std::vector<playing_voice> voices;
        listener_pose listener;
        float listener_volume = 1.0f;
        entt::entity listener_entity{ entt::null };
        velocity_tracker listener_motion;
        u32 virtual_count = 0;
        std::vector<voice_request> requests;   // update_sources() の作業領域
        audio_statistics statistics;
        scene::change_set restarts;             // audio_source が patch された(apply_restarts() で反映する)
        music_player music;
        bool music_from_scene = false;          // music_source の曲を鳴らしている(外したら消す)
        sound_asset scene_music;                // 最後に鳴らした music_source の曲(鳴り終わっても鳴らし直さない)
        float music_crossfade = 1.0f;           // 最後に見た music_source の crossfade
        std::vector<entt::scoped_connection> connections;   // 最後に宣言する(先に外れる)
    };

    audio_world::impl::impl( audio_device& device_, scene::scene& world, const world_desc& desc_ )
        : device( device_ ), registry( world.registry() ), desc( desc_ ), music( device_ )
    {
        connections.emplace_back( registry.on_update<audio_source>().connect<&impl::record_restart>( *this ) );
        connections.emplace_back( registry.on_destroy<audio_source>().connect<&impl::release_source>( *this ) );
        connections.emplace_back( registry.on_destroy<source_state>().connect<&impl::release_state>( *this ) );
    }

    audio_world::impl::~impl()
    {
        connections.clear();   // 先に外す(下で止めるボイスを、後片付けでもう一度止めない)
        for( const playing_voice& v : voices )
        {
            device.stop( v.id );
        }
        voices.clear();
        registry.clear<source_state>();
        music.stop();
        music.update( 0.0f );
        device.update();
    }

    bool audio_world::impl::play_one_shot( const sound_asset& sound, const play_desc& play )
    {
        if( sound.state() != asset::asset_state::ready || play.volume <= 0.0f || desc.max_voices == 0 )
        {
            ++statistics.dropped;
            return false;
        }
        const voice_mix mix = one_shot_mix( play.volume, play.position, play.spatial );
        if( mix.gain <= 0.0f || !make_room( mix.gain ) )
        {
            ++statistics.dropped;
            return false;
        }
        const voice_id id = device.play( sound, { .volume = mix.gain, .pitch = play.pitch, .pan = mix.pan, .bus = play.bus } );
        if( !id )
        {
            ++statistics.dropped;
            return false;
        }
        voices.push_back( { .id = id, .gain = mix.gain, .volume = play.volume, .position = play.position, .spatial = play.spatial } );
        ++statistics.started;
        return true;
    }

    void audio_world::impl::update( float delta_time )
    {
        delta_time = std::max( delta_time, 0.0f );
        apply_restarts();
        update_listener( delta_time );
        forget_finished_voices();
        update_one_shots();
        update_sources( delta_time );
        update_music();
        music.update( delta_time );
        device.update();
    }

    void audio_world::impl::stop_all()
    {
        for( const playing_voice& v : voices )
        {
            device.stop( v.id );
        }
        voices.clear();
        for( auto [ e, state ] : registry.view<source_state>().each() )
        {
            state.voice = {};
            state.finished = true;
        }
        music.stop();
        music.update( 0.0f );
    }

    void audio_world::impl::release_state( entt::registry&, entt::entity entity )
    {
        if( const std::size_t index = find_voice( registry.get<source_state>( entity ).voice ); index < voices.size() )
        {
            stop_voice( index );
        }
    }

    void audio_world::impl::apply_restarts()
    {
        for( const entt::entity entity : restarts )
        {
            source_state* state = registry.valid( entity ) ? registry.try_get<source_state>( entity ) : nullptr;
            if( state == nullptr )
            {
                continue;   // まだ鳴らしていない(か、消えた)
            }
            if( const std::size_t index = find_voice( state->voice ); index < voices.size() )
            {
                stop_voice( index );
            }
            *state = {};
        }
        restarts.clear();
    }

    // 最後まで鳴ったボイスを忘れる(上限で止めたボイスは止めたときに忘れてある)。ループしない音源は鳴り終わったことにする
    void audio_world::impl::forget_finished_voices()
    {
        for( std::size_t i = voices.size(); i-- > 0; )
        {
            const playing_voice& v = voices[ i ];
            if( device.playing( v.id ) )
            {
                continue;
            }
            if( v.owner != entt::null && !registry.get<audio_source>( v.owner ).loop )
            {
                registry.get<source_state>( v.owner ).finished = true;
            }
            forget_voice( i );
        }
    }

    void audio_world::impl::update_listener( float delta_time )
    {
        entt::entity found = entt::null;
        for( const entt::entity e : registry.view<audio_listener, scene::transform>() )
        {
            found = e;
            break;
        }
        if( found != listener_entity )
        {
            listener_entity = found;
            listener_motion = {};
        }
        if( found == entt::null )
        {
            listener = {};
            listener_volume = 1.0f;
            return;
        }
        const scene::transform t = scene::world_pose( registry, found );   // 向きも要る(親があれば今のワールドのトランスフォーム)
        listener.velocity = listener_motion.update( t.position, delta_time );
        listener.position = t.position;
        listener.rotation = t.rotation;
        listener_volume = registry.get<audio_listener>( found ).volume;
    }

    // 位置を持つ一回だけ鳴らす音: リスナーが動くので減衰と左右を掛け直す
    void audio_world::impl::update_one_shots()
    {
        for( std::size_t i = voices.size(); i-- > 0; )
        {
            playing_voice& v = voices[ i ];
            if( v.owner != entt::null )
            {
                continue;
            }
            const voice_mix mix = one_shot_mix( v.volume, v.position, v.spatial );
            if( mix.gain <= 0.0f )
            {
                stop_voice( i );
                continue;
            }
            if( mix.pan )
            {
                device.set_pan( v.id, *mix.pan );
            }
            device.set_volume( v.id, mix.gain );
            v.gain = mix.gain;
        }
    }

    // 音源ごとに、鳴らす大きさを求めて再生の位置を進める。ボイスを持つものはそのまま変え、持たないものは大きい順にボイスを割り当てる
    void audio_world::impl::update_sources( float delta_time )
    {
        attach_source_states();
        requests.clear();
        for( auto [ e, source, state ] : registry.view<audio_source, source_state>().each() )
        {
            advance_source( e, source, state, delta_time );
        }
        assign_voices();
    }

    // 新しい音源に状態を付ける
    void audio_world::impl::attach_source_states()
    {
        const auto added = registry.view<audio_source>( entt::exclude<source_state> );
        const std::vector<entt::entity> entities( added.begin(), added.end() );   // 付けると view が変わるので先に集める
        for( const entt::entity e : entities )
        {
            registry.emplace<source_state>( e );
        }
    }

    // 再生の位置を進める。ボイスを持っていれば変え、持っていなければ鳴らす要求を足す
    void audio_world::impl::advance_source( entt::entity e, const audio_source& source, source_state& state, float delta_time )
    {
        if( state.finished )
        {
            return;
        }
        const sound* data = source.sound.get();
        if( data == nullptr || data->frame_count == 0 )
        {
            return;   // 読み込み中か失敗。読み終わってから最初から鳴らす
        }
        const voice_mix mix = source_mix( e, source, state, delta_time );
        const u64 start_frame = static_cast<u64>( state.frame );
        state.frame += static_cast<double>( delta_time ) * mix.pitch * data->sample_rate;
        if( source.loop && state.frame >= static_cast<double>( data->loop_end ) )   // ループの範囲へ戻る
        {
            const double length = static_cast<double>( data->loop_end - data->loop_start );
            state.frame = static_cast<double>( data->loop_start ) + std::fmod( state.frame - static_cast<double>( data->loop_end ), length );
        }
        if( state.voice )
        {
            update_voice( state, mix );
            return;
        }
        if( !source.loop && state.frame >= static_cast<double>( data->frame_count ) )
        {
            state.finished = true;   // ボイスを持たないまま最後まで進んだ
            return;
        }
        if( mix.gain > 0.0f )
        {
            requests.push_back( { e, mix, start_frame } );
        }
    }

    // 鳴っているボイスの大きさ・高さ・左右を変える。聞こえないほど遠ければボイスを手放す(位置だけ進める)
    void audio_world::impl::update_voice( source_state& state, const voice_mix& mix )
    {
        const std::size_t index = find_voice( state.voice );
        NE_ASSERT( index < voices.size() );
        if( mix.gain <= 0.0f )
        {
            stop_voice( index );
            return;
        }
        device.set_volume( state.voice, mix.gain );
        device.set_pitch( state.voice, mix.pitch );
        if( mix.pan )
        {
            device.set_pan( state.voice, *mix.pan );
        }
        voices[ index ].gain = mix.gain;
    }

    // 大きい順にボイスを割り当てる(空かなければボイスを持たないまま位置を進める)
    void audio_world::impl::assign_voices()
    {
        std::sort( requests.begin(), requests.end(), []( const voice_request& a, const voice_request& b ) { return a.mix.gain > b.mix.gain; } );
        virtual_count = 0;
        for( const voice_request& r : requests )
        {
            if( !make_room( r.mix.gain / steal_margin ) )
            {
                ++virtual_count;
                continue;
            }
            const audio_source& source = registry.get<audio_source>( r.entity );
            const voice_id id = device.play(
                source.sound,
                { .volume = r.mix.gain, .pitch = r.mix.pitch, .loop = source.loop, .pan = r.mix.pan, .start_frame = r.start_frame, .bus = source.bus } );
            if( !id )
            {
                ++virtual_count;
                continue;
            }
            registry.get<source_state>( r.entity ).voice = id;
            voices.push_back( { .id = id, .gain = r.mix.gain, .owner = r.entity } );
            ++statistics.started;
        }
    }

    // シーンの最初の music_source の曲を鳴らす(曲が変われば入れ替え、外されたら消す)
    void audio_world::impl::update_music()
    {
        const auto sources = registry.view<music_source>();
        if( sources.begin() == sources.end() )
        {
            if( music_from_scene )
            {
                music.stop( music_crossfade );
                music_from_scene = false;
                scene_music = {};
            }
            return;
        }
        const music_source& source = registry.get<music_source>( *sources.begin() );
        music_crossfade = source.crossfade;
        if( !music_from_scene || scene_music != source.music )
        {
            if( source.music )   // 曲を変えた: 今の曲を消しながら、同じ時間で次を大きくする
            {
                music.play( source.music, { .volume = source.volume,
                                            .loop = source.loop,
                                            .fade_in = music_from_scene ? source.crossfade : source.fade_in,
                                            .crossfade = source.crossfade } );
            }
            else
            {
                music.stop( source.crossfade );
            }
            scene_music = source.music;
        }
        else if( music.current() == source.music )
        {
            music.set_volume( source.volume );
        }
        music_from_scene = true;
    }

    // 一回だけ鳴らす音(位置を持つものは、直前のリスナーからの減衰と左右。ドップラー効果は無し)
    voice_mix audio_world::impl::one_shot_mix( float volume, const std::optional<glm::vec3>& position, const spatial_desc& spatial ) const
    {
        voice_mix mix{ .gain = volume * listener_volume };
        if( position )
        {
            const spatial_result out = spatialize( listener, *position, glm::vec3( 0.0f ), spatial );
            mix.gain *= out.gain;
            mix.pan = out.pan;
        }
        return mix;
    }

    // 音源(位置を持つものは、リスナーからの距離と互いの速さで)
    voice_mix audio_world::impl::source_mix( entt::entity e, const audio_source& source, source_state& state, float delta_time )
    {
        voice_mix mix{ .gain = source.volume * listener_volume, .pitch = source.pitch };
        if( source.positional )
        {
            // 位置だけが要るので、行列の平行移動を読む(transform が無ければリスナーの所で鳴る)
            const glm::vec3 position =
                registry.all_of<scene::transform>( e ) ? glm::vec3( scene::world_matrix( registry, e )[ 3 ] ) : listener.position;
            const spatial_result out = spatialize( listener, position, state.motion.update( position, delta_time ), source.spatial );
            mix.gain *= out.gain;
            mix.pitch *= out.pitch;
            mix.pan = out.pan;
        }
        mix.pitch = std::clamp( mix.pitch, min_pitch, max_pitch );
        return mix;
    }

    bool audio_world::impl::make_room( float gain )
    {
        if( desc.max_voices == 0 )
        {
            return false;
        }
        if( voices.size() < desc.max_voices )
        {
            return true;
        }
        const auto quietest =
            std::min_element( voices.begin(), voices.end(), []( const playing_voice& a, const playing_voice& b ) { return a.gain < b.gain; } );
        if( quietest->gain >= gain )
        {
            return false;
        }
        stop_voice( static_cast<std::size_t>( quietest - voices.begin() ) );   // 音源はボイスを持たずに位置を進める
        ++statistics.stolen;
        return true;
    }

    std::size_t audio_world::impl::find_voice( voice_id id ) const
    {
        if( !id )
        {
            return voices.size();
        }
        const auto it = std::find_if( voices.begin(), voices.end(), [ & ]( const playing_voice& v ) { return v.id == id; } );
        return static_cast<std::size_t>( it - voices.begin() );
    }

    void audio_world::impl::stop_voice( std::size_t index )
    {
        device.stop( voices[ index ].id );
        forget_voice( index );
    }

    void audio_world::impl::forget_voice( std::size_t index )
    {
        const playing_voice& v = voices[ index ];
        if( v.owner != entt::null )
        {
            if( source_state* state = registry.try_get<source_state>( v.owner ); state != nullptr && state->voice == v.id )
            {
                state->voice = {};
            }
        }
        voices[ index ] = voices.back();
        voices.pop_back();
    }

    // ---------------------------------------------------------------------------

    audio_world::audio_world( audio_device& device, scene::scene& world, const world_desc& desc )
        : m_impl( std::make_unique<impl>( device, world, desc ) )
    {
    }

    audio_world::~audio_world() = default;

    bool audio_world::play_one_shot( const sound_asset& sound, const play_desc& play ) { return m_impl->play_one_shot( sound, play ); }
    void audio_world::update( float delta_time ) { m_impl->update( delta_time ); }
    void audio_world::stop_all() { m_impl->stop_all(); }
    music_player& audio_world::music() noexcept { return m_impl->music; }
    u32 audio_world::playing_count() const noexcept { return static_cast<u32>( m_impl->voices.size() ); }
    u32 audio_world::virtual_count() const noexcept { return m_impl->virtual_count; }
    const listener_pose& audio_world::listener() const noexcept { return m_impl->listener; }
    const audio_statistics& audio_world::statistics() const noexcept { return m_impl->statistics; }

    void register_systems( scene::frame_schedule& schedule, audio_world& world )
    {
        schedule.add( scene::frame_stage::audio, [ &world ]( const scene::frame_info& frame ) {
            if( frame.delta_time > 0.0f )   // 時間が止まっている間は進めない
            {
                world.update( frame.delta_time );
            }
        } );
    }
}
