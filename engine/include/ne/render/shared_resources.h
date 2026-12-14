#pragma once

// shared_resources: 描画の機能どうしで共有する、変わらないリソースの置き場(feature_context::shared で機能に渡る)。
// 作るのはここだけ: 最初に要ったときに作り、所有者(この置き場と、受け取った機能)がみな消えたときに消える。
// runtime は 1 つを全部のパイプラインに渡す。
//   brdf_lut(): スペキュラの環境光の BRDF の表(ne.lighting・ne.forward・マテリアルとメッシュの確認が使う)

#include "ne/core/result.h"
#include "ne/core/types.h"
#include "ne/rhi/device.h"
#include "ne/rhi/unique_handle.h"

#include <filesystem>
#include <memory>
#include <mutex>

namespace ne::render
{
    // 共有のテクスチャ(持っている間は消えない)
    struct shared_texture
    {
        std::shared_ptr<const rhi::unique_texture> texture;
        u32 bindless = rhi::invalid_bindless_index;
    };

    class shared_resources final : non_copyable
    {
    public:
        // スペキュラの BRDF の表(<shader_directory>/ne.brdf_lut.bin)。初めて呼ばれたときに読む(読めなければエラーを返し、次にまた試す)
        result<shared_texture> brdf_lut( rhi::device& device, const std::filesystem::path& shader_directory );

    private:
        std::mutex m_mutex;
        shared_texture m_brdf_lut;
    };
}
