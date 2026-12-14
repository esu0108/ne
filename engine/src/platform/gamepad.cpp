#include "ne/platform/gamepad.h"

#include "ne/core/log.h"
#include "ne/platform/window.h"

#include <windows.h>
#include <Xinput.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

namespace ne::platform
{
    namespace
    {
        // WM_DEVICECHANGE を知らせる先(プロセスに1つ)
        std::atomic<gamepad_service::impl*> g_service = nullptr;

        float stick_axis( SHORT v ) noexcept
        {
            return std::max( static_cast<float>( v ) / 32767.0f, -1.0f );
        }
    }

    struct gamepad_service::impl
    {
        gamepad_desc desc;
        gamepad_accumulator accumulator;

        // 読み取りのスレッドへの知らせ(control が立つと起きる)
        HANDLE control = nullptr;
        HANDLE timer = nullptr;
        std::thread thread;

        std::mutex mutex;   // 下の要求を守る
        bool quit = false;
        bool rescan = true;   // 最初に全部の番号を調べる
        bool enabled = true;
        std::chrono::microseconds interval{ 4000 };
        window* wake_target = nullptr;
        struct vibration_request
        {
            bool pending = false;
            float low = 0.0f;
            float high = 0.0f;
            std::chrono::steady_clock::time_point stop_at{};   // 既定値なら止めない
        };
        std::array<vibration_request, max_gamepads> vibration{};

        std::atomic<u32> connected = 0;

        // 読み取りのスレッドだけが使う
        std::array<DWORD, max_gamepads> packets{};
        std::array<std::chrono::steady_clock::time_point, max_gamepads> stop_at{};
        std::array<bool, max_gamepads> vibrating{};

        void signal()
        {
            SetEvent( control );
        }

        gamepad_reading normalize( const XINPUT_GAMEPAD& g ) const
        {
            gamepad_reading r;
            r.connected = true;
            r.buttons = g.wButtons;
            r.left_stick = apply_stick_deadzone( glm::vec2( stick_axis( g.sThumbLX ), stick_axis( g.sThumbLY ) ), desc.left_stick_deadzone );
            r.right_stick = apply_stick_deadzone( glm::vec2( stick_axis( g.sThumbRX ), stick_axis( g.sThumbRY ) ), desc.right_stick_deadzone );
            r.left_trigger = apply_trigger_threshold( static_cast<float>( g.bLeftTrigger ) / 255.0f, desc.trigger_threshold );
            r.right_trigger = apply_trigger_threshold( static_cast<float>( g.bRightTrigger ) / 255.0f, desc.trigger_threshold );
            return r;
        }

        // 1 つの番号を読む。変わったら true
        bool poll( u32 index )
        {
            XINPUT_STATE state = {};
            const DWORD status = XInputGetState( index, &state );
            const u32 bit = 1u << index;
            const bool was_connected = ( connected.load( std::memory_order_relaxed ) & bit ) != 0;
            if( status != ERROR_SUCCESS )
            {
                if( was_connected )
                {
                    connected.fetch_and( ~bit, std::memory_order_relaxed );
                    accumulator.set( index, {} );
                    vibrating[ index ] = false;
                    log_info( "ゲームパッド {} が外れました", index );
                    return true;
                }
                return false;
            }
            if( !was_connected )
            {
                connected.fetch_or( bit, std::memory_order_relaxed );
                log_info( "ゲームパッド {} がつながりました", index );
            }
            else if( state.dwPacketNumber == packets[ index ] )
            {
                return false;   // 変わっていない
            }
            packets[ index ] = state.dwPacketNumber;
            accumulator.set( index, normalize( state.Gamepad ) );
            return true;
        }

        void vibrate( u32 index, float low, float high )
        {
            XINPUT_VIBRATION v = { .wLeftMotorSpeed = static_cast<WORD>( std::clamp( low, 0.0f, 1.0f ) * 65535.0f ),
                                   .wRightMotorSpeed = static_cast<WORD>( std::clamp( high, 0.0f, 1.0f ) * 65535.0f ) };
            XInputSetState( index, &v );
            vibrating[ index ] = low > 0.0f || high > 0.0f;
        }

        // ループの1回分の設定と振動の要求
        struct loop_settings
        {
            bool scan = false;
            bool enabled = false;
            std::chrono::microseconds interval{};
            std::array<vibration_request, max_gamepads> requests{};
        };

        // このスレッドのループ: 設定を受け取る → 読む → 振動 → 変わったら知らせる → 眠る
        void run()
        {
            while( const std::optional<loop_settings> settings = take_settings() )
            {
                bool changed = false;
                if( settings->enabled )
                {
                    changed = poll_all( settings->scan );
                }
                else if( const u32 mask = connected.exchange( 0, std::memory_order_relaxed ); mask != 0 )
                {
                    release_all( mask );
                    changed = true;
                }
                const bool any_vibration = update_vibration( settings->requests, settings->enabled );
                if( changed )
                {
                    // ウィンドウが外された直後に起こさないよう、ロックを持ったまま(wake は PostMessage だけで待たない)
                    std::scoped_lock lock( mutex );
                    if( wake_target )
                    {
                        wake_target->wake();
                    }
                }
                // つながっていれば間隔ごとに、そうでなければ知らせが来るまで眠る
                sleep( settings->enabled && ( connected.load( std::memory_order_relaxed ) != 0 || any_vibration ), settings->interval );
            }
            for( u32 i = 0; i < max_gamepads; ++i )   // 終わるときは振動を止める
            {
                if( vibrating[ i ] )
                {
                    vibrate( i, 0.0f, 0.0f );
                }
            }
        }

        // ロックを持って、ループの1回分の設定と振動の要求を受け取る。終わるなら無し
        std::optional<loop_settings> take_settings()
        {
            std::scoped_lock lock( mutex );
            if( quit )
            {
                return std::nullopt;
            }
            loop_settings settings{ .scan = std::exchange( rescan, false ), .enabled = enabled, .interval = interval };
            for( u32 i = 0; i < max_gamepads; ++i )
            {
                settings.requests[ i ] = vibration[ i ];
                vibration[ i ].pending = false;
            }
            return settings;
        }

        // つながっている番号を読む(つながっていない番号は、知らせがあったときだけ調べる)。変わったら true
        bool poll_all( bool scan )
        {
            bool changed = false;
            const u32 mask = connected.load( std::memory_order_relaxed );
            for( u32 i = 0; i < max_gamepads; ++i )
            {
                if( scan || ( mask & ( 1u << i ) ) != 0 )
                {
                    changed |= poll( i );
                }
            }
            return changed;
        }

        // 無効にしたら、押したままに見えないよう全部離す(有効に戻すと調べ直す)
        void release_all( u32 mask )
        {
            for( u32 i = 0; i < max_gamepads; ++i )
            {
                if( ( mask & ( 1u << i ) ) != 0 )
                {
                    accumulator.set( i, {} );
                    if( vibrating[ i ] )
                    {
                        vibrate( i, 0.0f, 0.0f );
                    }
                }
            }
        }

        // 要求どおりに振動させ、時間が来たら止める。振動しているものがあれば true
        bool update_vibration( const std::array<vibration_request, max_gamepads>& requests, bool is_enabled )
        {
            const auto now = std::chrono::steady_clock::now();
            bool any_vibration = false;
            for( u32 i = 0; i < max_gamepads; ++i )
            {
                if( requests[ i ].pending && ( connected.load( std::memory_order_relaxed ) & ( 1u << i ) ) != 0 )
                {
                    vibrate( i, is_enabled ? requests[ i ].low : 0.0f, is_enabled ? requests[ i ].high : 0.0f );
                    stop_at[ i ] = requests[ i ].stop_at;
                }
                if( vibrating[ i ] && stop_at[ i ] != std::chrono::steady_clock::time_point{} && now >= stop_at[ i ] )
                {
                    vibrate( i, 0.0f, 0.0f );
                }
                any_vibration |= vibrating[ i ];
            }
            return any_vibration;
        }

        void sleep( bool polling, std::chrono::microseconds wait_interval )
        {
            if( polling )
            {
                LARGE_INTEGER due = {};
                due.QuadPart = -static_cast<LONGLONG>( wait_interval.count() ) * 10;   // 100ns 単位、相対
                SetWaitableTimer( timer, &due, 0, nullptr, nullptr, FALSE );
                const HANDLE handles[] = { control, timer };
                WaitForMultipleObjects( 2, handles, FALSE, INFINITE );
            }
            else
            {
                WaitForSingleObject( control, INFINITE );
            }
        }
    };

    namespace detail
    {
        void notify_device_change()
        {
            if( gamepad_service::impl* s = g_service.load( std::memory_order_acquire ) )
            {
                {
                    std::scoped_lock lock( s->mutex );
                    s->rescan = true;
                }
                s->signal();
            }
        }
    }

    result<std::unique_ptr<gamepad_service>> gamepad_service::create( const gamepad_desc& desc )
    {
        auto state = std::make_unique<impl>();
        state->desc = desc;
        state->enabled = desc.enabled;
        state->interval = std::max( desc.interval, std::chrono::microseconds( 500 ) );   // set_interval() と同じ下限(0 で空回りしない)
        state->control = CreateEventW( nullptr, FALSE, FALSE, nullptr );
        // 高い精度のタイマー(Windows 10 1803 以降)。無ければ普通のタイマー
        state->timer = CreateWaitableTimerExW( nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS );
        if( !state->timer )
        {
            state->timer = CreateWaitableTimerExW( nullptr, nullptr, 0, TIMER_ALL_ACCESS );
        }
        if( !state->control || !state->timer )
        {
            if( state->control )
            {
                CloseHandle( state->control );
            }
            if( state->timer )
            {
                CloseHandle( state->timer );
            }
            return make_error( "ゲームパッドの読み取りの準備に失敗しました" );
        }
        impl* expected = nullptr;
        if( !g_service.compare_exchange_strong( expected, state.get(), std::memory_order_acq_rel ) )
        {
            CloseHandle( state->control );
            CloseHandle( state->timer );
            return make_error( "gamepad_service はプロセスに1つだけ作れます" );
        }
        state->thread = std::thread( [ s = state.get() ] { s->run(); } );
        return std::unique_ptr<gamepad_service>( new gamepad_service( std::move( state ) ) );
    }

    gamepad_service::gamepad_service( std::unique_ptr<impl> state ) : m_impl( std::move( state ) ) {}

    gamepad_service::~gamepad_service()
    {
        g_service.store( nullptr, std::memory_order_release );
        {
            std::scoped_lock lock( m_impl->mutex );
            m_impl->quit = true;
        }
        m_impl->signal();
        if( m_impl->thread.joinable() )
        {
            m_impl->thread.join();
        }
        CloseHandle( m_impl->control );
        CloseHandle( m_impl->timer );
    }

    gamepad_states gamepad_service::read()
    {
        return m_impl->accumulator.read();
    }

    void gamepad_service::set_enabled( bool on )
    {
        {
            std::scoped_lock lock( m_impl->mutex );
            if( m_impl->enabled == on )
            {
                return;
            }
            m_impl->enabled = on;
            m_impl->rescan = on;   // 無効の間につながったかもしれない
        }
        m_impl->signal();
    }

    bool gamepad_service::enabled() const noexcept
    {
        std::scoped_lock lock( m_impl->mutex );
        return m_impl->enabled;
    }

    void gamepad_service::set_interval( std::chrono::microseconds interval )
    {
        std::scoped_lock lock( m_impl->mutex );
        m_impl->interval = std::max( interval, std::chrono::microseconds( 500 ) );
    }

    u32 gamepad_service::connected_mask() const noexcept
    {
        return m_impl->connected.load( std::memory_order_relaxed );
    }

    void gamepad_service::set_vibration( u32 index, float low, float high, std::chrono::milliseconds duration )
    {
        if( index >= max_gamepads )
        {
            return;
        }
        {
            std::scoped_lock lock( m_impl->mutex );
            impl::vibration_request& r = m_impl->vibration[ index ];
            r.pending = true;
            r.low = low;
            r.high = high;
            r.stop_at = duration.count() > 0 ? std::chrono::steady_clock::now() + duration : std::chrono::steady_clock::time_point{};
        }
        m_impl->signal();
    }

    void gamepad_service::stop_vibration( u32 index )
    {
        set_vibration( index, 0.0f, 0.0f );
    }

    void gamepad_service::set_wake_window( window* target )
    {
        std::scoped_lock lock( m_impl->mutex );
        m_impl->wake_target = target;
    }
}
