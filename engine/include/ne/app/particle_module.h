#pragma once

// GPU パーティクルのモジュール(runtime_module.h。ne/render/particles.h)。
//
//     desc.modules.push_back( &ne::app::particle_module::type );   // app::standard_modules() に入っている
//
// - コンポーネント scene::particle_emitter と、テクスチャを読む関数を runtime::components() に登録する。
// - ゲームスレッド(extract): エミッターごとに、このフレームに出す数を決める(毎秒の数 × シーンの経過時間。端数は次へ持ち越す。
//   burst は時計が進み始めて初めて見たときに 1 回)。シーンの時計が止まっている間(エディタで再生していない・一時停止)は出さない。
// - 描画スレッド(prepare_view): render::particle_frame をビューに入れる。パーティクルの状態(render::particle_system)はここが 1 つ持つ。
// - clear_scene(): シーンが替わった(エディタの再生を止めた)ら、パーティクルを全部消す。

#include "ne/app/frame_pipeline.h"
#include "ne/app/runtime_module.h"
#include "ne/render/particles.h"

#include <entt/entity/entity.hpp>

#include <array>
#include <memory>
#include <unordered_map>
#include <vector>

namespace ne::scene
{
    class component_registry;
    struct particle_emitter;
}

namespace ne::app
{
    // エミッター(エンティティ)ごとにモジュールが覚えておくこと
    struct particle_emitter_state
    {
        float carry = 0.0f;         // 出し切れなかった粒子の端数(0〜1。次のフレームに繰り越す)
        bool started = false;       // burst を出した
        bool warned_keys = false;   // キーが多すぎると知らせた(1 回だけ知らせる)
    };

    // 経過時間 delta_time で出す数(0 以下なら 0。state を進める)
    u32 particles_to_spawn( const scene::particle_emitter& emitter, particle_emitter_state& state, float delta_time );

    // 描画の設定(キーを time の順に並べて先頭から 4 つ、色に明るさを掛ける)
    render::particle_settings particle_settings_from( const scene::particle_emitter& emitter );

    // scene::particle_emitter(と、その列挙型)を登録する
    void register_particle_components( scene::component_registry& components );

    class particle_module final : public runtime_module
    {
    public:
        static const module_type type;

        explicit particle_module( runtime& rt );
        ~particle_module() override;

        void extract( const module_extract_context& context ) override;
        void prepare_view( u32 packet_index, render::render_view& view ) override;
        void clear_scene() override;

        // 計測値(描画スレッドで読む)
        const render::particle_statistics& statistics() const noexcept { return m_system->statistics(); }

    private:
        struct packet
        {
            u64 frame = 0;
            u64 generation = 0;
            float delta_time = 0.0f;
            float time = 0.0f;
            std::vector<render::particle_emitter_frame> emitters;
        };

        std::unique_ptr<render::particle_system> m_system;              // 描画スレッド
        std::unordered_map<entt::entity, particle_emitter_state> m_emitters;   // ゲームスレッド
        u64 m_generation = 0;                                            // ゲームスレッド。clear_scene() で進める
        double m_time = 0.0;                                             // ゲームスレッド。シーンの時計(clear_scene() で 0)
        std::array<packet, frame_packet_count> m_packets;
    };
}
