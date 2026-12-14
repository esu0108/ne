#include "ne/app/sub_windows.h"

#include "ne/app/standard_pipeline.h"
#include "ne/core/log.h"
#include "ne/render/render_pipeline.h"
#include "ne/render/renderer.h"
#include "ne/rhi/device.h"
#include "ne/rhi/swap_chain.h"
#include "ne/ui/render_feature.h"

#include <algorithm>
#include <atomic>
#include <format>
#include <optional>

namespace ne::app
{
    struct sub_windows::entry
    {
        enum class state : u8
        {
            requested,   // open() した。メインスレッドが作る
            open,        // 作った
            closing,     // close() した。描画スレッドが片付ける
            released,    // 片付けた。メインスレッドが壊す
        };

        window_id id = no_window;
        std::string title;
        platform::window_desc desc;
        state current = state::requested;
        std::unique_ptr<platform::window> window;   // メインスレッドが作り・壊す
        // 描画スレッド
        std::unique_ptr<rhi::swap_chain> swap_chain;
        std::unique_ptr<render::render_pipeline> pipeline;
        std::unique_ptr<render::renderer> renderer;
        bool failed = false;   // 描くツールを作れなかった(ログに出した。もう試さない)
        const ui::draw_list* ui = nullptr;
        std::array<float, 4> background = {};
        std::atomic<bool> drawn = false;   // 描画スレッドが 1 度描いた(メインスレッドがウィンドウを出す)

        void release_rendering()
        {
            renderer.reset();
            pipeline.reset();
            swap_chain.reset();
        }
    };

    sub_windows::sub_windows() = default;
    sub_windows::~sub_windows() = default;   // 描くツールは release_rendering() で先に捨ててある

    sub_windows::entry* sub_windows::find_entry( window_id id ) const noexcept
    {
        const auto it = std::ranges::find_if( m_entries, [ & ]( const std::unique_ptr<entry>& e ) { return e->id == id; } );
        return it != m_entries.end() ? it->get() : nullptr;
    }

    window_id sub_windows::open( const platform::window_desc& desc )
    {
        auto made = std::make_unique<entry>();
        {
            std::scoped_lock lock( m_mutex );
            made->id = m_next++;
            made->title = std::string( desc.title );
            made->desc = desc;
            made->desc.title = made->title;
            m_entries.push_back( std::move( made ) );
        }
        if( m_wake )
        {
            m_wake();
        }
        std::scoped_lock lock( m_mutex );
        return m_entries.back()->id;
    }

    void sub_windows::close( window_id id )
    {
        std::scoped_lock lock( m_mutex );
        if( entry* e = find_entry( id ) )
        {
            if( e->current == entry::state::requested )
            {
                e->current = entry::state::released;   // まだ作っていない: 描くツールも無い
            }
            else if( e->current == entry::state::open )
            {
                e->current = entry::state::closing;
            }
        }
    }

    platform::window* sub_windows::find( window_id id ) noexcept
    {
        std::scoped_lock lock( m_mutex );
        const entry* e = find_entry( id );
        return e && e->current == entry::state::open ? e->window.get() : nullptr;
    }

    bool sub_windows::is_open( window_id id ) const noexcept
    {
        std::scoped_lock lock( m_mutex );
        const entry* e = find_entry( id );
        return e && ( e->current == entry::state::requested || e->current == entry::state::open );
    }

    bool sub_windows::update_main( platform::window& main )
    {
        std::scoped_lock lock( m_mutex );
        bool changed = false;
        for( auto it = m_entries.begin(); it != m_entries.end(); )
        {
            entry& e = **it;
            if( e.current == entry::state::requested )
            {
                platform::window_desc desc = e.desc;
                desc.owner = main.native_handle();
                desc.visible = false;   // 最初の絵を描いてから出す(白い画面を見せない)
                if( auto made = platform::window::create( desc ); made )
                {
                    e.window = std::move( made ).value();
                    e.window->forward_wake_to( main );   // ツールウィンドウの入力で、眠っているゲームスレッドを起こす
                    e.current = entry::state::open;
                }
                else
                {
                    log_error( "ウィンドウ「{}」を作れません: {}", e.title, made.error().message );
                    e.current = entry::state::released;
                }
                changed = true;
            }
            if( e.current == entry::state::open && e.window && !e.window->visible() && e.drawn.load( std::memory_order_acquire ) )
            {
                e.window->show();
            }
            if( e.current == entry::state::released )
            {
                it = m_entries.erase( it );   // 描画スレッドは片付けてある
                changed = true;
                continue;
            }
            ++it;
        }
        return changed;
    }

    bool sub_windows::prepare( rhi::device& device, const render::feature_registry& registry, const std::filesystem::path& shaders,
                               std::span<const window_frame> frames )
    {
        m_drawing.clear();
        std::vector<entry*> closing;
        {
            std::scoped_lock lock( m_mutex );
            for( const std::unique_ptr<entry>& e : m_entries )
            {
                if( e->current == entry::state::closing )
                {
                    closing.push_back( e.get() );
                }
            }
        }
        if( !closing.empty() )
        {
            device.wait_idle();   // 前のフレームがスワップチェーンを使い終えてから捨てる(閉じるのはたまなので待ってよい)
            for( entry* e : closing )
            {
                e->release_rendering();
            }
            {
                std::scoped_lock lock( m_mutex );
                for( entry* e : closing )
                {
                    e->current = entry::state::released;
                }
            }
            if( m_wake )
            {
                m_wake();
            }
        }

        for( const window_frame& frame : frames )
        {
            entry* e = nullptr;
            {
                std::scoped_lock lock( m_mutex );
                e = find_entry( frame.id );
                if( e && e->current != entry::state::open )
                {
                    e = nullptr;   // 作る前・閉じた後(メインスレッドは open の間は壊さない)
                }
            }
            if( !e || e->failed || !e->window || e->window->minimized() )
            {
                continue;
            }
            platform::window& window = *e->window;
            const platform::window::size size = window.client_size();
            if( size.width == 0 || size.height == 0 )
            {
                continue;
            }
            bool needs_draw = frame.changed;
            if( !e->swap_chain )
            {
                auto made = device.create_swap_chain( { .window = window.native_handle(),
                                                        .width = size.width,
                                                        .height = size.height,
                                                        .vsync = false,
                                                        .debug_name = "ne.sub_window" } );
                auto desc = render::render_pipeline_desc::parse( ui_pipeline );
                std::unique_ptr<render::render_pipeline> pipeline;
                if( made && desc )
                {
                    if( auto created = render::render_pipeline::create( desc.value(), registry, { device, shaders } ); created )
                    {
                        pipeline = std::move( created ).value();
                    }
                    else
                    {
                        log_error( "ウィンドウ「{}」の描き方を作れません: {}", e->title, created.error().message );
                    }
                }
                else if( !made )
                {
                    log_error( "ウィンドウ「{}」のスワップチェーンを作れません: {}", e->title, made.error().message );
                }
                if( !made || !pipeline )
                {
                    e->failed = true;
                    continue;
                }
                e->swap_chain = std::move( made ).value();
                e->pipeline = std::move( pipeline );
                e->renderer = std::make_unique<render::renderer>( device );
                e->renderer->set_pass_timing( false );
                needs_draw = true;
            }
            if( window.consume_resize() || e->swap_chain->width() != size.width || e->swap_chain->height() != size.height )
            {
                if( auto resized = e->swap_chain->resize( size.width, size.height ); !resized )
                {
                    log_error( "ウィンドウ「{}」の大きさを変えられません: {}", e->title, resized.error().message );
                    continue;
                }
                needs_draw = true;
            }
            needs_draw = window.consume_redraw() || needs_draw;
            if( needs_draw )
            {
                e->ui = frame.ui;
                e->background = frame.background;
                m_drawing.push_back( e );
            }
        }
        return !m_drawing.empty();
    }

    void sub_windows::draw( rhi::command_context& commands )
    {
        for( entry* e : m_drawing )
        {
            render::render_view view;
            view.background = e->background;
            view.parameters.set( ui::ui_overlay{ e->ui } );
            (void)e->renderer->draw( commands, render::render_target::back_buffer( *e->swap_chain ), *e->pipeline, std::move( view ) );
            if( !e->drawn.exchange( true, std::memory_order_acq_rel ) && m_wake )
            {
                m_wake();   // メインスレッドがウィンドウを出す(このフレームの end_frame() で Present する)
            }
        }
        m_drawing.clear();
    }

    void sub_windows::release_rendering()
    {
        m_drawing.clear();
        std::scoped_lock lock( m_mutex );
        for( const std::unique_ptr<entry>& e : m_entries )
        {
            e->release_rendering();
        }
    }
}
