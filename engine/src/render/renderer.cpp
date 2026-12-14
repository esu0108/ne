#include "ne/render/renderer.h"

#include "ne/core/log.h"
#include "ne/render/slots.h"
#include "ne/render/view_constants.h"

#include <algorithm>

namespace ne::render
{
    void resolve_output( output_settings& output, const rhi::swap_chain& target ) noexcept
    {
        output.mode = target.hdr() ? output_mode::hdr10 : output_mode::sdr;
        const rhi::display_info& display = target.display();
        if( output.paper_white <= 0.0f )
        {
            output.paper_white = display.sdr_white > 0.0f ? display.sdr_white : 200.0f;
        }
        if( output.ui_white <= 0.0f )
        {
            output.ui_white = output.paper_white;
        }
        if( output.peak <= 0.0f )
        {
            output.peak = display.max_luminance > 0.0f ? display.max_luminance : 1000.0f;
        }
        output.peak = std::max( output.peak, output.paper_white );   // 紙の白より暗い最大は意味が無い
    }

    renderer::renderer( rhi::device& device ) : m_device( device ), m_pool( device ), m_graph( device, m_pool ), m_blackboard( m_graph ) {}

    renderer::~renderer()
    {
        m_graph.reset();   // execute のラムダ(フレームのアリーナ)を先に破棄する
    }

    render_target render_target::back_buffer( rhi::swap_chain& target ) noexcept
    {
        return { .swap_chain = &target, .width = target.width(), .height = target.height(), .format = target.view_format() };
    }

    void resolve_output( output_settings& output ) noexcept
    {
        output.mode = output_mode::sdr;
        if( output.paper_white <= 0.0f )
        {
            output.paper_white = 200.0f;
        }
        if( output.ui_white <= 0.0f )
        {
            output.ui_white = output.paper_white;
        }
        if( output.peak <= 0.0f )
        {
            output.peak = 1000.0f;
        }
        output.peak = std::max( output.peak, output.paper_white );
    }

    result<void> renderer::render( rhi::swap_chain& target, render_pipeline& pipeline, render_view view, view_outputs* outputs )
    {
        // 先にフレームを始める(このフレーム番号を前に使ったフレームの GPU の完了を待つ)。build() の中で upload ヒープの
        // フレームごとの領域に書く機能(ne.ui)が、GPU がまだ読んでいる前のフレームの中身を書き換えないように
        rhi::command_context& commands = m_device.begin_frame();
        result<void> drawn = draw( commands, render_target::back_buffer( target ), pipeline, std::move( view ), outputs );
        m_device.end_frame();
        return drawn;
    }

    result<void> renderer::draw( rhi::command_context& commands, const render_target& target, render_pipeline& pipeline, render_view view,
                                 view_outputs* outputs )
    {
        m_graph.reset();
        m_blackboard.reset();
        if( !target.valid() )
        {
            return make_error( "描く先がありません" );
        }

        view.width = target.width;
        view.height = target.height;
        output_settings output = view.parameters.get<output_settings>();   // 0 の値と mode を決めて入れ直す
        if( target.swap_chain )
        {
            resolve_output( output, *target.swap_chain );
        }
        else
        {
            resolve_output( output );
        }
        view.parameters.set( output );
        view.frame_index = m_frame_index++;
        pipeline.prepare_view( view );   // ジッターなど
        view.history_reset = !m_previous_camera.has_value();
        if( view.history_reset )
        {
            m_graph.invalidate_history();   // フレームをまたぐリソース(TAA の履歴、露出など)の前の中身を使わない
        }
        view.previous_camera = m_previous_camera.value_or( view.camera );
        m_previous_camera = view.camera;
        m_graph.set_view_constants( make_view_constants( view ) );   // ビューごとに 1 回。全部のパスが b2 で読む

        if( output.mode == output_mode::hdr10 && !pipeline.has_phase( render_phase::compose ) )
        {
            const std::string message = "HDR10 で出すには compose のフェーズの機能(ne.compose)が要ります";
            if( message != m_last_error )
            {
                m_last_error = message;
                log_error( "{}", message );
            }
            return make_error( message );
        }

        m_graph.set_scope( "ne.renderer" );
        const rg_texture final_output = target.swap_chain
                                            ? m_graph.import_back_buffer( "back_buffer", *target.swap_chain )
                                            : m_graph.import_texture( "view_target", target.texture, target.state, rhi::resource_state::shader_resource );
        m_blackboard.set( slots::final_output, final_output );
        pipeline.build( m_graph, m_blackboard, view );
        if( outputs != nullptr )
        {
            pipeline.publish( *outputs );
        }

        auto compiled = m_graph.compile();
        if( !compiled )
        {
            if( compiled.error().message != m_last_error )
            {
                m_last_error = compiled.error().message;
                log_error( "{}", m_last_error );
            }
            return compiled.error();
        }
        m_last_error.clear();
        m_graph.execute( commands );
        return {};
    }
}
