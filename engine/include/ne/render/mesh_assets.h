#pragma once

// メッシュのアセットの読み込み(mesh_assets): ファイルの読み込みはワーカー、GPU への転送は描画スレッドの update()。

#include "ne/asset/asset.h"
#include "ne/asset/asset_database.h"
#include "ne/asset/asset_loader.h"
#include "ne/job/job.h"
#include "ne/render/gpu_mesh.h"
#include "ne/rhi/device.h"

#include <cstddef>
#include <optional>
#include <string_view>
#include <vector>

namespace ne::render
{
    using mesh_asset = asset::asset<gpu_mesh>;

    // 読み終わったメッシュのファイル(mesh_assets の最終処理を待つもの)
    struct staged_mesh
    {
        std::vector<std::byte> file;
        u64 file_hash = 0;   // ファイルの中身のハッシュ(ワーカーで求める)
    };

    // メッシュのアセット。読み込みの流れは asset/asset_loader.h: GUID で要求すると、すぐに loading 状態の asset<gpu_mesh> を返し、
    // ファイルの読み込みと検証はジョブシステムのワーカーで行う。
    // GPU バッファの作成(copy キューへの転送)は、フレーム境界の update() で、rhi を使うスレッド(描画スレッド)が行う
    // (要求した順。1 回の update() で転送する量の目安は 64 MiB)。
    //
    // メッシュはマテリアルを持たない(マテリアルのスロットの名前だけ。描くマテリアルは material_assets)。
    //
    // 同じ GUID は1回だけ読み込み、全参照で共有する。参照が無くなったメッシュは update() で解放する
    // (GPU の使用が終わってから、rhi の遅延破棄で解放される)。
    //
    // スレッド: load() はゲームスレッド、update() は描画スレッド(rhi を使うスレッド)から呼んでよい。
    // 両者は内部のロックで排他する(GPU への転送中はロックを持たない)。
    class mesh_assets final : public asset::asset_loader<gpu_mesh, staged_mesh>
    {
    public:
        mesh_assets( rhi::device& device, const asset::asset_database& database, job::scheduler& jobs );
        ~mesh_assets();   // 読み込み中のジョブを待ち、残っているメッシュをすべて破棄する

    private:
        result<staged_mesh> stage( std::vector<std::byte>&& file, const guid& asset_id ) override;
        result<std::optional<gpu_mesh>> finish( staged_mesh& staged, std::string_view source ) override;
        void destroy( gpu_mesh& mesh ) override;
        u64 staged_bytes( const staged_mesh& staged ) const override;

        rhi::device& m_device;
    };
}
