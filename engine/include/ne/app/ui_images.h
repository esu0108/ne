#pragma once

// app::ui_images: .nui の <image src="textures/coin.png"/> のテクスチャを読み、ui::document に同じ名前で登録する
// (ui_screen とエディタのプレビューが使う)。
//
//   app::ui_images images( rt.assets(), rt.textures() );
//   images.request( markup, "ui/main.nui" );          // 読み直したら、そのつど(使わなくなったものは放す)
//   … 毎フレーム …
//   images.update( doc, markup, instance );           // 読み終わったら登録し、作ってある要素の絵を替える
//
// - src は assets/ からのパス(アセットの元のファイルの名前)。アセットに無ければログに出し、場所だけ空ける
// - 読み直したテクスチャ(変換し直した)も update() で替わる
// - テンプレートから作った要素は、作るときに登録してあれば絵が付く(登録より前に作ったものは呼ぶ側が作り直す)
// ゲームスレッドで使う。

#include "ne/core/types.h"
#include "ne/render/gpu_texture.h"
#include "ne/ui/document.h"
#include "ne/ui/markup.h"

#include <string>
#include <string_view>
#include <vector>

namespace ne::asset
{
    class asset_database;
}

namespace ne::app
{
    class ui_images final : non_copyable
    {
    public:
        ui_images( const asset::asset_database& assets, render::texture_assets& textures );

        // markup の <image src> を読み始める(owner はログに出す名前)
        void request( const ui::markup& markup, std::string_view owner );
        // 読み終わった(替わった)テクスチャを doc に登録し、instance の要素の絵を替える。何か替えたら true
        bool update( ui::document& doc, const ui::markup& markup, const ui::markup_instance& instance );

    private:
        struct image
        {
            std::string source;
            render::texture_asset texture;
            u32 registered = rhi::invalid_bindless_index;   // document に登録した bindless
        };

        const asset::asset_database& m_assets;
        render::texture_assets& m_textures;
        std::vector<image> m_images;
    };
}
