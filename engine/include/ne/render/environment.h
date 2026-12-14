#pragma once

// 環境光(IBL): スペキュラはプリフィルタしたキューブマップと共通の BRDF の表(split-sum。ne/asset/brdf_lut_format.h)、ディフューズは SH(照度 ÷ π)。
// アセットは .nibl(ne/asset/environment_format.h。ne_cook が HDR のパノラマ(.hdr / .exr)から作る)。
//
// シーンの scene::environment_light を app::run() が environment_lighting にして view.parameters に入れ、
// ne.lighting / ne.forward が使う(無ければ render_view::light の半球の環境光)。背景(何も描かれていない所)は
// ne.environment_background がキューブマップの mip 0 で描く。背景には環境光とは別の環境を使える(environment_lighting::background)。
// 環境はアセットか、実行中に作ったもの(ne.atmosphere の空。environment_source)。

#include "ne/asset/asset.h"
#include "ne/asset/asset_database.h"
#include "ne/asset/asset_loader.h"
#include "ne/asset/environment_file.h"
#include "ne/interop/sh.h"
#include "ne/job/job.h"
#include "ne/rhi/device.h"

#include <memory>

#include <glm/glm.hpp>

#include <array>
#include <cstddef>
#include <optional>
#include <vector>

namespace ne::render
{
    static_assert( asset::environment_format::sh_count == shader::sh9_count );

    // GPU に送った環境
    struct gpu_environment
    {
        static constexpr std::string_view asset_type = "environment";   // インスペクタがアセットのフィールドに入れられるものを選ぶ

        guid id;
        rhi::texture_handle cube;       // プリフィルタしたキューブマップ(全 mip。g_cube_textures[] で読む)
        u32 cube_bindless = rhi::invalid_bindless_index;
        u32 face_size = 0;
        u32 mip_count = 0;
        std::array<glm::vec3, shader::sh9_count> irradiance_sh = {};   // 照度 ÷ π の SH(ne の向き。基底は ne/interop/sh.h)
    };

    using environment_asset = asset::asset<gpu_environment>;

    result<gpu_environment> create_gpu_environment( rhi::device& device, const asset::environment_file_view& file, std::string_view debug_name );
    void destroy_gpu_environment( rhi::device& device, gpu_environment& environment );

    struct baked_environment;

    // CPU で作った環境(ne/render/environment_bake.h)を GPU に送る(半精度のキューブマップ)。
    // 戻り値を捨てると、GPU が使い終わってからキューブマップを解放する(device はそれより長く生きていること)
    result<std::shared_ptr<const gpu_environment>> create_gpu_environment( rhi::device& device, const baked_environment& baked, const guid& id,
                                                                           std::string_view debug_name );

    // 環境のアセット(種類 "environment")。読み込みの流れは texture_assets と同じ(検証はワーカー、GPU への転送は update())。
    // スレッド: load() はどのスレッドからでも。update() は rhi を使うスレッドから
    class environment_assets final : public asset::asset_loader<gpu_environment, std::vector<std::byte>>
    {
    public:
        environment_assets( rhi::device& device, const asset::asset_database& database, job::scheduler& jobs );
        ~environment_assets();

    private:
        result<std::vector<std::byte>> stage( std::vector<std::byte>&& file, const guid& asset_id ) override;
        result<std::optional<gpu_environment>> finish( std::vector<std::byte>& file, std::string_view source ) override;
        void destroy( gpu_environment& environment ) override;
        u64 staged_bytes( const std::vector<std::byte>& file ) const override;

        rhi::device& m_device;
    };

    // 環境 1 つ: アセット(強参照。描いている間に解放されない)か、実行中に作ったもの(ne.atmosphere の空)
    class environment_source
    {
    public:
        environment_source() = default;
        environment_source( environment_asset environment ) noexcept : m_asset( std::move( environment ) ) {}
        environment_source( std::shared_ptr<const gpu_environment> generated ) noexcept : m_generated( std::move( generated ) ) {}

        const gpu_environment* get() const noexcept { return m_generated ? m_generated.get() : m_asset.get(); }   // 環境(読み終わっていなければ nullptr)
        bool loading() const noexcept { return !m_generated && m_asset.state() == asset::asset_state::loading; }
        explicit operator bool() const noexcept { return m_generated || m_asset; }

    private:
        environment_asset m_asset;
        std::shared_ptr<const gpu_environment> m_generated;
    };

    // 環境と、それに掛ける明るさ・回す角度(Y 軸の周り。ラジアン。上から見て反時計回り)
    struct environment_layer
    {
        environment_source environment;
        float intensity = 1.0f;
        float rotation = 0.0f;
    };

    // view.parameters に入れる環境光。読み込み中の環境は使わない
    struct environment_lighting
    {
        environment_layer lighting;                    // ディフューズとスペキュラの環境光に使う環境
        // 背景(何も描かれていない所)。無ければ lighting を描く。読み込み中は背景を描かない
        // (render_view::background の色。環境光の環境に一瞬切り替わらない)
        std::optional<environment_layer> background;
    };

    // 背景に描く環境と、その明るさ・回転
    struct environment_background
    {
        const gpu_environment* environment = nullptr;
        float intensity = 1.0f;
        float rotation = 0.0f;
    };

    // 背景に描く環境(background か lighting。読み終わっていなければ値なし)
    inline std::optional<environment_background> background_of( const environment_lighting& lighting ) noexcept
    {
        const environment_layer& layer = lighting.background ? *lighting.background : lighting.lighting;
        const gpu_environment* environment = layer.environment.get();
        return environment ? std::optional( environment_background{ environment, layer.intensity, layer.rotation } ) : std::nullopt;
    }
}
