#pragma once

// GPU パーティクル。生成・更新・描画を GPU で行い、CPU はエミッターごとの「このフレームに出す数」と設定を渡すだけ。
//
// - app::particle_module がシーンの scene::particle_emitter から particle_frame を作り、ビューの parameters に入れる。
// - 状態(パーティクルのプール)は particle_system が持つ(モジュールが 1 つ持ち、どのビューのパイプラインの ne.particles も同じものを使う)。
//   更新は 1 フレーム(particle_frame::frame)に 1 回だけで、最初に描くビューのグラフに足す。描くのはビューごと。
// - パーティクルはワールド空間か、エミッターの空間(particle_space::local。エミッターに付いて行く)で動く。
// - 深度バッファでの衝突は、最初に描くビューの scene_depth を使う(画面の外・隠れた所では当たらない)。
// GPU の形とパスは shaders/interop/particles.h

#include "ne/core/types.h"
#include "ne/render/gpu_texture.h"
#include "ne/render/render_graph.h"
#include "ne/rhi/device.h"
#include "ne/rhi/unique_handle.h"
#include "ne/scene/particle_types.h"

#include <glm/glm.hpp>

#include <array>
#include <memory>
#include <span>

namespace ne::render
{
    // 設定の列挙型は scene の型をそのまま使う(scene/particle_types.h)
    using particle_shape = scene::particle_shape;
    using particle_blend = scene::particle_blend;
    using particle_flipbook_mode = scene::particle_flipbook_mode;
    using particle_collision = scene::particle_collision;
    using particle_space = scene::particle_space;
    using scene::max_particle_curve_keys;

    // 寿命の割合(0〜1)のキーの間を線形に補間する値。count は 1〜max_particle_curve_keys
    // (particle_system が times を 0〜1 に収めて昇順に並べ、count を収める)
    template <class T>
    struct particle_curve
    {
        u32 count = 1;
        std::array<float, max_particle_curve_keys> times = {};
        std::array<T, max_particle_curve_keys> values = {};
    };

    // エミッターの設定。範囲の外の値は particle_system が整えて使う(min > max なら max = min、カーブ、scattering など)
    struct particle_settings
    {
        u32 capacity = 1000;   // 同時に生きていられるパーティクルの数の上限
        particle_shape shape = particle_shape::cone;
        float radius = 0.1f;
        float angle = 0.44f;   // cone の形の半角(ラジアン)
        glm::vec3 box_size = glm::vec3( 1.0f );
        float speed_min = 1.0f;   // 初速の最小(m/s)
        float speed_max = 2.0f;
        float lifetime_min = 1.0f;   // 寿命の最小(秒)
        float lifetime_max = 2.0f;
        glm::vec3 acceleration = glm::vec3( 0.0f );   // 加速度(ワールド、m/s²。重力など)
        float drag = 0.0f;                            // 空気の抵抗(1/s。大きいほど早く遅くなる)
        float noise_strength = 0.0f;                  // カールノイズによる加速度の強さ(m/s²。0 なら使わない)
        float noise_frequency = 0.5f;                 // カールノイズの細かさ(1/m)
        float noise_scroll = 0.3f;                    // カールノイズを時間で流す速さ
        particle_collision collision = particle_collision::none;
        float bounce = 0.3f;
        float friction = 0.1f;
        float collision_thickness = 0.5f;             // 深度の面の後ろ何 m までを当たりとみなすか(m)
        particle_space space = particle_space::world;
        particle_curve<float> size = { .count = 1, .times = {}, .values = { 0.1f } };             // 大きさ(板の一辺、m)の寿命による変化
        particle_curve<glm::vec4> color = { .count = 1, .times = {}, .values = { glm::vec4( 1.0f ) } };   // 色(線形 RGBA。明るさの倍率を掛けた値)の寿命による変化
        float rotation_min = 0.0f;                    // 出すときの板の角度の最小(ラジアン)
        float rotation_max = 0.0f;
        float spin_min = 0.0f;                        // 板の回る速さの最小(ラジアン/秒)
        float spin_max = 0.0f;
        texture_asset texture;                        // 板に貼るテクスチャ(空か読めていなければ丸い柔らかい点)
        u32 flipbook_columns = 1;                     // フリップブックの列の数(テクスチャを縦横に分けたコマ。1 × 1 ならフリップブックなし)
        u32 flipbook_rows = 1;
        particle_flipbook_mode flipbook_mode = particle_flipbook_mode::over_life;
        float flipbook_fps = 10.0f;
        bool flipbook_random_start = false;           // fps のとき: 始めのコマをパーティクルごとにばらす
        particle_blend blend = particle_blend::additive;
        float soft_distance = 0.2f;                   // 後ろの面に近い所を薄くする幅(m)
        bool lit = false;                             // 光を受ける(太陽・影・ライトプローブか環境光)
        float scattering = 0.0f;                      // 光を受けるとき: 位相関数の g(−0.9〜0.9。正なら逆光で明るい)
        float emission = 0.0f;                        // 光を受けるとき: 光と関係なく出す明るさ(色に掛ける)
    };

    // 1 つのエミッターのこのフレーム
    struct particle_emitter_frame
    {
        u64 id = 0;                        // フレームをまたいで同じエミッターに同じ値(app はエンティティ)
        glm::mat4 world = glm::mat4( 1.0f );   // 出す形のローカル → ワールドの行列
        u32 spawn = 0;                     // このフレームに出す数
        particle_settings settings;
    };

    class particle_system;

    // ビューの parameters に入れる型
    struct particle_frame
    {
        particle_system* system = nullptr;
        u64 frame = 0;             // フレームの番号(同じ値のフレームは 1 回だけ更新する)
        u64 generation = 0;        // シーンの世代(変わったらパーティクルを全部消す。シーンを読み直したとき)
        float delta_time = 0.0f;   // このフレームに進んだシーンの時間(秒。止めている間は 0)
        float time = 0.0f;         // シーンの時計(秒。ノイズを流すのに使う)
        std::span<const particle_emitter_frame> emitters;
    };

    // 更新のパスのパイプライン(ne.particles が作って渡す。particles_simulate.hlsl)
    struct particle_pipelines
    {
        rhi::pipeline_handle begin;
        rhi::pipeline_handle simulate;
        rhi::pipeline_handle emit;
        rhi::pipeline_handle args;
    };

    // ビューのグラフに取り込んだ、描くもの。コマンドは加算のものが先、アルファのものが後
    struct rg_particles
    {
        rg_buffer emitters;    // interop の particle_emitter の表
        rg_buffer particles;
        rg_buffer alive;
        rg_buffer commands;    // 描画のコマンドのバッファ(particle_draw_command の並び)
        u32 additive = 0;      // 先頭から並ぶ、加算のコマンドの数
        u32 alpha = 0;         // 加算に続く、アルファのコマンドの数
        rg_buffer counters;    // particle_counters(並べ替えが生きている数を読む)
        u32 sort_length = 0;   // アルファを並べ替える列の長さ(2 の累乗。0 なら並べ替えない)
        u32 sort_used = 0;     // 並べ替えの列のうち、アルファの区間の合計
        bool lit = false;      // 光を受けるエミッターがある(描画が particle_light を置く)

        explicit operator bool() const noexcept { return additive + alpha > 0; }
    };

    struct particle_statistics
    {
        u32 emitters = 0;
        u32 capacity = 0;      // エミッターの区画の合計(同時に生きられるパーティクルの数)
        u32 pool = 0;          // プールの大きさ(パーティクルの数)
        u32 spawned = 0;       // このフレームに出そうとした数
        u32 resets = 0;        // このフレームに作り直した区画の数
        u64 simulated_frame = 0;
    };

    class particle_system final : non_copyable
    {
    public:
        explicit particle_system( rhi::device& device );
        ~particle_system();

        // frame をまだ更新していなければ更新のパスを graph に足し、描くもの(このフレームの最後に更新した状態)を取り込んで返す。
        // depth はこのビューの scene_depth(衝突。無ければ当たらない)。何も無ければ空
        rg_particles add_passes( render_graph& graph, const particle_frame& frame, const particle_pipelines& pipelines, rg_texture depth );

        const particle_statistics& statistics() const noexcept;

    private:
        struct impl;
        std::unique_ptr<impl> m_impl;
    };
}
