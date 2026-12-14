#pragma once

// テクスチャに描くビューの描く先(frame_packet::offscreen_views)。エディタのシーンのパネルなど、UI の中に 3D を描くときに使う。
//
//   app::view_target target( rt.device() );
//   // ゲームスレッド、毎フレーム(パネルが隠れていても呼ぶ。今の大きさを渡せばよい)
//   target.resize( panel_size, frame );   // 物理ピクセル。変われば作り直す
//   frame.packet.offscreen_views.push_back( { .pipeline = 0, .target = target.target(), .view = …, .lens = … } );
//   doc.set_image( panel_image, { .texture = target.bindless(), .size = … } );   // UI(スワップチェーンのビュー)に画像として出す
//
// - 前のテクスチャは、それを使ったパケットを描画スレッドが描き終えるまで(frame_context::rendered で分かる)残してから破棄する。
//   すぐに破棄すると、まだ描いていないパケットが消えたテクスチャを指す
// - 形式は r8g8b8a8_unorm_srgb(SDR。UI がそのまま画像として読める)。描画スレッドは、描き終えたテクスチャを shader_resource の
//   状態に戻す(同じフレームの後のビューの UI が読める)
// - ゲームスレッドで使う。作り直すときの rhi::device の作成・破棄は、描画中のフレームが終わるまで待つ(device のロック)

#include "ne/app/application.h"
#include "ne/core/types.h"
#include "ne/render/render_target.h"
#include "ne/rhi/device.h"

#include <glm/glm.hpp>

#include <string>
#include <string_view>
#include <vector>

namespace ne::app
{
    class view_target final : non_copyable
    {
    public:
        static constexpr rhi::format format = rhi::format::r8g8b8a8_unorm_srgb;

        explicit view_target( rhi::device& device, std::string_view name = "view_target" );
        ~view_target();
        view_target( view_target&& ) = delete;
        view_target& operator=( view_target&& ) = delete;

        // 大きさを合わせる(物理ピクセル)。0 を含むならテクスチャを捨てる。作れなければ空のまま(ログに出す)。
        // 描き終えたフレーム(frame.rendered)を見て、退けたテクスチャを破棄する
        void resize( glm::uvec2 extent, const frame_context& frame );
        bool valid() const noexcept { return static_cast<bool>( m_texture ); }
        glm::uvec2 size() const noexcept { return m_size; }
        rhi::texture_handle texture() const noexcept { return m_texture; }
        u32 bindless() const noexcept { return m_bindless; }   // UI の画像(image_content::texture)に渡す
        render::render_target target() const noexcept;        // offscreen_view::target に入れる(空なら描かない)
        u64 id() const noexcept { return m_id; }              // offscreen_view::view_key に入れる(ビューごとに違う。大きさを変えても同じ)

    private:
        struct retired
        {
            rhi::texture_handle texture;
            u64 frame = 0;   // このフレームのパケットからは使わない
        };
        void retire( u64 frame ) noexcept;


        rhi::device& m_device;
        std::string m_name;
        u64 m_id;
        rhi::texture_handle m_texture;
        u32 m_bindless = 0;
        glm::uvec2 m_size = glm::uvec2( 0 );
        std::vector<retired> m_retired;
        u64 m_rendered = 0;   // 描き終えたフレームの番号 + 1(0 は「まだ無い」)
    };
}
