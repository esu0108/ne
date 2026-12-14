#pragma once

// オフスクリーンのビューを足す部品(view_target_pool、タブのプレビュー、撮る・焼くツール)のテストのフレーム。
// next() は前のフレームまで描き終えたものとして frame_context を作り(入力は空)、body に渡し、足されたビューを返す。
// 描き終えた結果(drawn)は frame だけ埋めて渡す(撮った面など、frame_outputs は呼ぶ側が入れる)

#include "ne/app/application.h"
#include "ne/app/input_focus.h"
#include "ne/core/types.h"
#include "ne/platform/input.h"

#include <span>
#include <utility>
#include <vector>

namespace ne::test
{
    class offscreen_frames final
    {
    public:
        template <class Body>
        std::vector<app::offscreen_view> next( Body&& body, app::render_result drawn = {} )
        {
            app::frame_packet packet;
            app::input_focus focus;
            const platform::input_state no_input;
            drawn.frame = m_number == 0 ? 0 : m_number - 1;
            app::frame_context context{ .number = m_number,
                                        .input = no_input,
                                        .focus = focus,
                                        .packet = packet,
                                        .rendered = m_number == 0 ? std::span<const app::render_result>() : std::span( &drawn, 1 ) };
            ++m_number;
            body( context );
            return std::move( packet.offscreen_views );
        }

    private:
        u64 m_number = 0;
    };
}
