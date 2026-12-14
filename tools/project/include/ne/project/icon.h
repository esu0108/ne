#pragma once

// ゲームのアイコン(.ico)。プロジェクトの icon/app.ico に置き、ゲームの実行ファイルに埋め込む(ne_add_icon())。
// ランチャーのプロジェクト一覧にも出す。
//
// - 画像は image::rgba8(sRGB の色、不透明度は掛けていない。大きさの変更などは ne/core/image.h)
// - 書く .ico は icon_sizes の大きさを全部持つ。256 は PNG、それより小さいものは 32bit の BMP(Windows の作法)
// - 読むのは PNG・JPEG・BMP・TGA・GIF(1 枚目)と .ico(32bit の BMP か PNG の項目)

#include "ne/core/image.h"
#include "ne/core/result.h"
#include "ne/core/types.h"
#include "ne/project/messages.h"

#include <array>
#include <cstddef>
#include <filesystem>
#include <span>
#include <string_view>
#include <vector>

namespace ne::project
{
    inline constexpr std::array<u32, 8> icon_sizes = { 16, 20, 24, 32, 40, 48, 64, 256 };
    inline constexpr std::string_view icon_file = "icon/app.ico";   // プロジェクトのフォルダからの相対パス
    inline constexpr u32 max_icon_source_size = 8192;               // 読むアイコンの画像の幅と高さの上限(ピクセル)

    // ne の既定のアイコン(tools/icons/ne.ico。ne_project に埋め込んである)
    std::span<const std::byte> default_icon() noexcept;

    // 画像か .ico を読む(.ico なら preferred 以上で一番小さい項目。無ければ一番大きいもの。0 なら一番大きいもの)
    result<image::rgba8> decode_image( std::span<const std::byte> data, u32 preferred = 0, const messages& texts = {} );
    result<image::rgba8> load_image( const std::filesystem::path& path, u32 preferred = 0, const messages& texts = {} );

    // 画像から .ico を作る(正方形でなければ透明の余白を足す。縮めるのは image::color_resize())
    result<std::vector<std::byte>> encode_icon( const image::rgba8& source, const messages& texts = {} );
}
