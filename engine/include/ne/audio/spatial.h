#pragma once

// 位置を持つ音の計算(ステレオの定位)。OS とデバイスに依存しない計算だけを置く(audio_world が使う)。
//
// - 距離による減衰: min_distance までは 1、max_distance で 0(rolloff の曲線)
// - 左右: リスナーの右方向への成分から等パワーのパン(中央で左右とも 1/√2)。前後は区別しない
// - ドップラー効果: 音源とリスナーの、互いを結ぶ向きの速さから再生の速さの倍率を求める(音速 343 m/s)

#include "ne/core/types.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace ne::audio
{
    inline constexpr float speed_of_sound = 343.0f;   // 音の速さ(m/s)

    enum class rolloff : u8
    {
        inverse,   // 近くで急に、遠くでゆっくり小さくなる(1/距離 の形を max_distance で 0 になるように直したもの)
        linear,    // min_distance から max_distance まで直線で
        none,      // 小さくならない(max_distance より遠くでも鳴る)
    };

    struct spatial_desc
    {
        float min_distance = 1.0f;    // 減衰の始まる距離(m。これより近いと減衰せず、左右も中央へ寄せる)
        float max_distance = 40.0f;   // これより遠いと聞こえない(rolloff::none を除く)
        rolloff curve = rolloff::inverse;
        float doppler = 1.0f;         // ドップラー効果の強さ(0 で無し)
    };

    // リスナー(カメラなど)。向きは -Z が前、+X が右(カメラと同じ)
    struct listener_pose
    {
        glm::vec3 position = glm::vec3( 0.0f );
        glm::quat rotation = glm::quat( 1.0f, 0.0f, 0.0f, 0.0f );
        glm::vec3 velocity = glm::vec3( 0.0f );
    };

    struct stereo_gains
    {
        float left = 0.0f;
        float right = 0.0f;
    };

    struct spatial_result
    {
        float gain = 0.0f;   // 距離による減衰(0〜1。音量に掛ける)
        float pan = 0.0f;    // 左右の位置(-1 左〜1 右)
        float pitch = 1.0f;  // ドップラー効果による再生の速さの倍率
    };

    // 距離による減衰(0〜1)
    float attenuation( float distance, const spatial_desc& desc ) noexcept;

    // 等パワーのパン(left² + right² = 1)
    stereo_gains pan_gains( float pan ) noexcept;

    // to_source: リスナーから音源への単位ベクトル。速さは音速の半分で切り詰める
    float doppler_ratio( const glm::vec3& to_source, const glm::vec3& source_velocity, const glm::vec3& listener_velocity,
                         float factor ) noexcept;

    spatial_result spatialize( const listener_pose& listener, const glm::vec3& source_position, const glm::vec3& source_velocity,
                               const spatial_desc& desc ) noexcept;
}
