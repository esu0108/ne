#include "ne/app/audio_module.h"

#include "ne/app/runtime.h"
#include "ne/audio/audio_device.h"
#include "ne/audio/audio_world.h"
#include "ne/audio/components.h"
#include "ne/audio/sound.h"
#include "ne/scene/component_registry.h"

#include <utility>

namespace ne::app
{
    namespace
    {
        result<std::unique_ptr<runtime_module>> create_audio_module( runtime& rt )
        {
            return std::unique_ptr<runtime_module>( std::make_unique<audio_module>( rt ) );
        }

        // 外のデバイス(runtime_desc::audio_output)が無ければ作る(作れなければ null のデバイス)
        std::unique_ptr<audio::audio_device> own_device( runtime& rt )
        {
            return rt.audio_output() != nullptr ? nullptr : audio::audio_device::create_or_null();
        }
    }

    const module_type audio_module::type{ "ne.audio", &create_audio_module };

    // 壊す順(並びの逆): audio_world → 自分で作ったデバイス(ボイスが音の参照を持つ)→ 音の置き場
    struct audio_module::impl
    {
        explicit impl( runtime& rt )
            : sounds( rt.assets(), rt.jobs() ),
              owned( own_device( rt ) ),
              device( owned ? *owned : *rt.audio_output() ),
              world( std::make_unique<audio::audio_world>( device, rt.scene() ) )
        {
        }

        ~impl()
        {
            world.reset();             // 自分のボイスを止める
            device.release_stopped();  // 分け合うデバイスは音の置き場より長く生きるので、止めたボイスが持つ音の参照をここで手放す
        }

        audio::sound_assets sounds;
        std::unique_ptr<audio::audio_device> owned;   // 自分で作ったデバイス(外のデバイスを使うなら空)
        audio::audio_device& device;
        std::unique_ptr<audio::audio_world> world;
    };

    audio_module::audio_module( runtime& rt ) : m_impl( std::make_unique<impl>( rt ) )
    {
        audio::register_components( rt.components() );
        rt.components().types().asset_loader<audio::sound>( [ this ]( const guid& id ) { return m_impl->sounds.load( id ); } );
        audio::register_systems( rt.schedule(), *m_impl->world );
    }

    audio_module::~audio_module() = default;

    audio::audio_device& audio_module::device() noexcept { return m_impl->device; }
    audio::sound_assets& audio_module::sounds() noexcept { return m_impl->sounds; }
    audio::audio_world& audio_module::world() noexcept { return *m_impl->world; }

    void audio_module::update_assets() { m_impl->sounds.update(); }
    u32 audio_module::loading_count() const { return m_impl->sounds.loading_count(); }
    u64 audio_module::asset_revision() const { return m_impl->sounds.revision(); }

    void audio_module::clear_scene()
    {
        if( m_impl->world )
        {
            m_impl->world->stop_all();
            m_impl->world->update( 0.0f );   // 止めたボイスをデバイスに反映する(時間が止まっている間はステージで進めないので)
        }
    }

    void audio_module::release_scene()
    {
        m_impl->world.reset();
        m_impl->device.release_stopped();
    }
}
