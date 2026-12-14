#pragma once

// ランチャーが出すアイコン(プロジェクトの icon/app.ico と、新しいプロジェクトで選んだ画像)のテクスチャ。
// パスごとに 1 つ作って持ち、ファイルが変わっていれば作り直す。読めなければ ne の既定のアイコン(ne/project/icon.h)。
// テクスチャは mip を持つ(大きな絵を小さく出してもちらつかない)。使わなくなったものは keep_only() で捨てる。
// ゲームスレッドで使う(rhi の作成と破棄はどのスレッドでもよい。破棄は GPU が使い終わってから)

#include "ne/core/image.h"
#include "ne/rhi/device.h"
#include "ne/ui/style.h"

#include <filesystem>
#include <span>
#include <string>
#include <unordered_map>

namespace launcher
{
    class icon_textures
    {
    public:
        explicit icon_textures( ne::rhi::device& device );
        ~icon_textures();
        icon_textures( const icon_textures& ) = delete;
        icon_textures& operator=( const icon_textures& ) = delete;

        // path のアイコン(空なら既定のもの)。読めなければ既定のものを返し、ok を false にする
        ne::ui::image_content get( const std::filesystem::path& path, bool* ok = nullptr );
        // paths に無いものを捨てる(既定のものは残す)
        void keep_only( std::span<const std::filesystem::path> paths );

    private:
        struct entry
        {
            ne::rhi::texture_handle texture;   // 無効なら読めなかった(既定のものを返す)
            ne::u32 bindless = 0;
            std::filesystem::file_time_type write_time;
        };

        entry make( const ne::image::rgba8& source );
        void release( entry& e );
        ne::ui::image_content content( const entry& e ) const;

        ne::rhi::device& m_device;
        entry m_default;
        std::unordered_map<std::string, entry> m_entries;   // キーは UTF-8 のパス
    };
}
