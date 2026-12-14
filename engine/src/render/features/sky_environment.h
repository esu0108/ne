#pragma once

// ne.atmosphere の空を環境光にする(engine/src/render/features の中だけで読む)。
// 大気・太陽が変わったら、CPU で地面から見た空のパノラマを積み(atmosphere_sky_panorama())、キューブマップと SH にして GPU に送る
// (bake_environment()、create_gpu_environment())。初めの 1 回はその場で作り(最初のフレームから空の環境光)、その後はジョブで
// 作って出来たら差し替える(作っている間は前の環境)。ジョブシステムが無ければいつもその場で作る。
// 透過率・多重散乱の表は大気が変わったときだけ作り直す。
// 環境の GUID は大気と太陽から決める(同じ空なら起動し直しても同じ。ライトプローブがベイクし直さない)

#include "ne/core/guid.h"
#include "ne/job/job.h"
#include "ne/render/atmosphere.h"
#include "ne/render/environment.h"
#include "ne/render/environment_bake.h"

#include <memory>
#include <optional>

namespace ne::render::features
{
    class sky_environment
    {
    public:
        sky_environment( rhi::device& device, job::scheduler* jobs ) noexcept : m_device( device ), m_jobs( jobs ) {}
        ~sky_environment();   // 作っている途中なら待つ

        // 今の大気・太陽の空の環境(作れなければ nullptr)
        std::shared_ptr<const gpu_environment> update( const atmosphere_lighting& lighting );

        // 空の値(太陽は 0.25 度、照度は 0.1% より小さい違いを同じとみなす)
        struct key
        {
            shader::atmosphere::parameters parameters{};
            glm::vec3 sun_direction = glm::vec3( 0.0f, 1.0f, 0.0f );
            glm::vec3 sun_illuminance = glm::vec3( 0.0f );

            static key of( const atmosphere_lighting& lighting ) noexcept;
            bool same_atmosphere( const key& other ) const noexcept;
            bool close_to( const key& other ) const noexcept;
            guid id() const noexcept;
        };

    private:
        struct baked_sky
        {
            key sky;
            std::shared_ptr<const atmosphere_tables> tables;
            baked_environment environment;
        };

        // ジョブで作る(submit の前に sky・tables を入れ、done() の後に output を読む)
        class bake_task final : public job::task
        {
        public:
            key sky;
            std::shared_ptr<const atmosphere_tables> tables;
            std::optional<baked_sky> output;

        protected:
            void execute( job::range, u32 ) override { output = bake( sky, std::move( tables ) ); }
        };

        static baked_sky bake( const key& sky, std::shared_ptr<const atmosphere_tables> tables );
        void finish( baked_sky&& baked );

        rhi::device& m_device;
        job::scheduler* m_jobs = nullptr;
        std::shared_ptr<const atmosphere_tables> m_tables;
        std::shared_ptr<const gpu_environment> m_environment;
        std::optional<key> m_shown;   // m_environment の空
        bake_task m_task;
        bool m_baking = false;
    };
}
