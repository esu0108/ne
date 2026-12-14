// 偽のゲームパッド(テスト用)。ne/platform/gamepad.h を、XInput を使わずに実装する。つながっているパッドは無い

#include "ne/platform/gamepad.h"

namespace ne::platform
{
    struct gamepad_service::impl
    {
        gamepad_accumulator pads;
        bool enabled = true;
    };

    result<std::unique_ptr<gamepad_service>> gamepad_service::create( const gamepad_desc& desc )
    {
        auto state = std::make_unique<impl>();
        state->enabled = desc.enabled;
        return std::unique_ptr<gamepad_service>( new gamepad_service( std::move( state ) ) );
    }

    gamepad_service::gamepad_service( std::unique_ptr<impl> state ) : m_impl( std::move( state ) ) {}

    gamepad_service::~gamepad_service() = default;

    gamepad_states gamepad_service::read() { return m_impl->pads.read(); }
    void gamepad_service::set_enabled( bool on ) { m_impl->enabled = on; }
    bool gamepad_service::enabled() const noexcept { return m_impl->enabled; }
    void gamepad_service::set_interval( std::chrono::microseconds ) {}
    u32 gamepad_service::connected_mask() const noexcept { return 0; }
    void gamepad_service::set_vibration( u32, float, float, std::chrono::milliseconds ) {}
    void gamepad_service::stop_vibration( u32 ) {}
    void gamepad_service::set_wake_window( window* ) {}
}
