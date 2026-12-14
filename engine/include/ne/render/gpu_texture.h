#pragma once

// GPU に転送したテクスチャ(gpu_texture)と、テクスチャのアセットの読み込み(texture_assets)。

#include "ne/asset/asset.h"
#include "ne/asset/asset_database.h"
#include "ne/asset/asset_loader.h"
#include "ne/asset/texture_file.h"
#include "ne/core/result.h"
#include "ne/job/job.h"
#include "ne/rhi/device.h"

#include <cstddef>
#include <optional>
#include <string_view>
#include <vector>

namespace ne::render
{
    // GPU に転送したテクスチャ(全 mip)。シェーダーはバインドレス番号で g_textures[] から読む
    struct gpu_texture
    {
        static constexpr std::string_view asset_type = "texture";   // インスペクタがアセットのフィールドに入れられるものを選ぶ

        guid id;
        rhi::texture_handle texture;
        u32 bindless = rhi::invalid_bindless_index;
        u32 width = 0;
        u32 height = 0;
        u32 mip_count = 0;
        asset::texture_format::usage usage = asset::texture_format::usage::base_color;
        u64 content_hash = 0;   // ファイルの中身のハッシュ(同じ GUID でも作り直せば変わる。ライトプローブが静的な物の変化を見分ける)
    };

    result<gpu_texture> create_gpu_texture( rhi::device& device, const asset::texture_file_view& file, std::string_view debug_name );
    void destroy_gpu_texture( rhi::device& device, gpu_texture& texture );

    using texture_asset = asset::asset<gpu_texture>;

    // テクスチャのアセット。読み込みの流れは asset/asset_loader.h: GUID で要求すると loading 状態の asset<gpu_texture> を返し、
    // ファイルの読み込みと検証はワーカーで、GPU への転送(copy キュー)は update() で行う(読み終わった順。
    // 1 回の update() で転送する量の目安は 64 MiB)。
    //
    // スレッド: load() はどのスレッドから呼んでもよい(内部のロックで排他する)。update() は rhi を使うスレッドから呼ぶ
    // 読み込んで検証したテクスチャ(ワーカーで中身のハッシュも求める)
    struct staged_texture
    {
        std::vector<std::byte> file;
        u64 content_hash = 0;
    };

    class texture_assets final : public asset::asset_loader<gpu_texture, staged_texture>
    {
    public:
        texture_assets( rhi::device& device, const asset::asset_database& database, job::scheduler& jobs );
        ~texture_assets();   // 読み込み中のジョブを待ち、残っているテクスチャをすべて破棄する

    private:
        result<staged_texture> stage( std::vector<std::byte>&& file, const guid& asset_id ) override;
        result<std::optional<gpu_texture>> finish( staged_texture& staged, std::string_view source ) override;
        void destroy( gpu_texture& texture ) override;
        u64 staged_bytes( const staged_texture& staged ) const override;

        rhi::device& m_device;
    };
}
