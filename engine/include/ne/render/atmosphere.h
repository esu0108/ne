#pragma once

// 空と大気(Hillaire 2020)を描く機能 ne.atmosphere(after_lighting)の値。式と表の形は ne/interop/atmosphere.h。
//
// 大気の値(atmosphere_settings)は ne.atmosphere のパラメータ(レンダーパイプラインの定義・render_pipeline::set_parameter())。
// ne.atmosphere は prepare_view() で、その値とビューの平行光源(太陽)から atmosphere_lighting を作ってビューに入れる
// (apply_atmosphere())。パラメータ enabled が false なら何もしない。
// ne.atmosphere は何も描かれていない所に空と太陽の円盤を描き(ne.lighting が描いた背景は使わない)、描かれた物には空気遠近を掛ける。
// 表は、透過率と多重散乱は大気が変わったとき、空の見え方と空気遠近はカメラの高さ・太陽の天頂角が変わったときだけ作り直す
// (どちらもカメラの向きによらない)。
// パラメータ sky_lighting なら、シーンに環境光の環境(environment_light::environment)が無いとき、地面から見た空を環境光
// (environment_lighting::lighting)にする(シーンの環境があればそれが勝つ)。CPU で同じ式を積み
// (atmosphere_tables、atmosphere_sky_panorama())、キューブマップと SH にする(ne/render/environment_bake.h)。

#include "ne/core/types.h"
#include "ne/interop/atmosphere.h"

#include <glm/glm.hpp>

#include <vector>

namespace ne::render
{
    struct render_view;
    struct environment_panorama;

    // 大気の値(既定は地球)。km と 1/km
    struct atmosphere_settings
    {
        float ground_height = 0.0f;         // 地面(惑星の表面)のワールドの高さ(m)
        float planet_radius = 6360.0f;      // 惑星の半径(km)
        float atmosphere_height = 100.0f;   // 大気の厚さ(km)
        glm::vec3 rayleigh_scattering = glm::vec3( 0.005802f, 0.013558f, 0.033100f );   // レイリー散乱の係数(1/km。空気の分子による散乱で、空が青くなる)
        float rayleigh_scale_height = 8.0f;
        glm::vec3 mie_scattering = glm::vec3( 0.003996f );   // ミー散乱の係数(1/km。エアロゾルによる散乱で、地平線の霞と太陽の周りの明るさになる)
        glm::vec3 mie_absorption = glm::vec3( 0.000444f );
        float mie_scale_height = 1.2f;
        float mie_anisotropy = 0.8f;                         // ミー散乱の前方への偏り(0 で等方。1 に近いほど光の進む向きに散る)
        glm::vec3 ozone_absorption = glm::vec3( 0.000650f, 0.001881f, 0.000085f );   // オゾンのレイヤーの中心での吸収係数(1/km。夕方の空の色になる)
        float ozone_center = 25.0f;   // オゾンの層の中心の高さ(km)
        float ozone_width = 30.0f;    // オゾンのレイヤーの厚さ(km。中心で最も濃い三角の分布)
        glm::vec3 ground_albedo = glm::vec3( 0.3f );   // 地面の反射率(多重散乱に入る)
        float multiple_scattering = 1.0f;              // 多重散乱に掛ける倍率(1 が物理的に正しい値)
        float sun_angular_radius = 0.004669f;          // 太陽の円盤の半径(ラジアン。0.2675 度。0 なら描かない)
        bool tint_sun = true;                          // 太陽の光を、大気を通って届く分(夕方は赤く暗い)にする
    };

    // 大気の値をシェーダーの形にする
    shader::atmosphere::parameters to_gpu( const atmosphere_settings& settings ) noexcept;

    // ビューに大気を入れる: 太陽はビューの平行光源(照度は大気の外の値として扱う)。tint_sun なら平行光源をカメラの所の透過率で減らす
    void apply_atmosphere( const atmosphere_settings& settings, render_view& view );

    struct atmosphere_lighting
    {
        shader::atmosphere::parameters parameters{};   // 大気の値(シェーダーの形。単位は km と 1/km)
        float ground_height = 0.0f;                     // 地面(惑星の表面)のワールドの高さ(m)
        glm::vec3 sun_direction = glm::vec3( 0.0f, 1.0f, 0.0f );   // 太陽への向き(単位。平行光源の進む向きの逆)
        glm::vec3 sun_illuminance = glm::vec3( 0.0f );             // 大気の外での太陽の照度(線形 RGB)
        float sun_angular_radius = 0.0f;                           // 太陽の円盤の半径(ラジアン。0 なら描かない)
    };

    // ワールドの位置(m)→ 大気の座標(km。惑星の中心が原点。軸はワールドと同じ)
    glm::vec3 atmosphere_position( const atmosphere_lighting& lighting, const glm::vec3& world_position ) noexcept;

    // 大気の座標の position から太陽(sun。単位)へ、大気の外から届く割合(惑星の陰なら 0)。CPU で直接積む
    glm::vec3 atmosphere_sun_transmittance( const shader::atmosphere::parameters& parameters, const glm::vec3& position,
                                            const glm::vec3& sun ) noexcept;

    // CPU の透過率・多重散乱の表(GPU の表と同じ大きさ・割り付け・式)。作るのに数十 ms かかる
    class atmosphere_tables
    {
    public:
        explicit atmosphere_tables( const shader::atmosphere::parameters& values );

        const shader::atmosphere::parameters& parameters() const noexcept { return m_parameters; }
        glm::vec3 transmittance( float r, float mu ) const noexcept;                         // 高さ r から cos μ の向きに大気の上まで
        glm::vec3 multiple_scattering( float r, float sun_zenith_cos ) const noexcept;       // 高さ r・太陽の天頂角の cos から、2 回目より後の散乱(多重散乱)の量

    private:
        shader::atmosphere::parameters m_parameters{};
        std::vector<glm::vec3> m_transmittance;
        std::vector<glm::vec3> m_multiple_scattering;
    };

    // 地面(atmosphere.ground_height)から見た空の放射輝度のパノラマ(ne/render/environment_bake.h の割り付け)。
    // 太陽の照度(大気の外)を掛ける。太陽の円盤は入れない(平行光源が受け持つ)。地平線より下は地面で反射した光
    environment_panorama atmosphere_sky_panorama( const atmosphere_tables& tables, const atmosphere_lighting& lighting, u32 width, u32 height );
}
