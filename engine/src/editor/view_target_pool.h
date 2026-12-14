#pragma once

// 開いて閉じる対象(マテリアルのタブなど)が使う、テクスチャに描くビューの描く先(app::view_target)の置き場。document_support が 1 つ持つ。
//
// view_target をタブと一緒に壊すと、まだ描いていないパケットが消えたテクスチャを指す(view_target の破棄はフレームループの後だけ)。
// だからタブは借りて返し、返したものは置き場が持ち続ける:
//
//   app::view_target& target = pool.acquire();   // 返したものがあれば使い回す
//   …
//   pool.release( target );                      // タブを閉じた
//   pool.update( frame );                        // 毎フレーム(ゲームスレッド): 返したもののテクスチャを、描き終えてから捨てる
//
// 使い回した描く先は前のテクスチャを持っていることがある(中身は前の絵)。借りた側は、描く先のテクスチャが変わったら描き直す。

#include "ne/app/application.h"
#include "ne/app/view_target.h"
#include "ne/rhi/device.h"

#include <memory>
#include <string>
#include <vector>

namespace ne::editor
{
    class view_target_pool final : non_copyable
    {
    public:
        view_target_pool( rhi::device& device, std::string name );

        app::view_target& acquire();
        void release( app::view_target& target );
        void update( const app::frame_context& frame );

        std::size_t created() const noexcept { return m_targets.size(); }   // 作った数(テスト用)

    private:
        rhi::device& m_device;
        std::string m_name;
        std::vector<std::unique_ptr<app::view_target>> m_targets;
        std::vector<app::view_target*> m_free;
    };
}
