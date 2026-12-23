#include "water_waves.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>
#include <optional>
#include <span>

namespace ne::terrain
{
    namespace
    {
        constexpr u32 band_count = 12;          // 波長の帯の数
        constexpr u32 band_split = 4;           // 帯 1 つを分ける波の数
        constexpr float band_decay = 0.72f;     // 帯ごとの波長の比
        constexpr float wind_angle = 0.6f;      // 風の向き(ラジアン。x から z へ)
        constexpr float wind_spread = 2.2f;     // 波の向きを散らす幅(ラジアン。風の向きの ±63°)
        constexpr float amplitude_scale = 0.28f;   // 振幅 = 険しさ × 波長 × これ(÷ √band_split)
        constexpr float gravity = 9.81f;
        constexpr float two_pi = 2.0f * std::numbers::pi_v<float>;
        static_assert( band_count * band_split <= shader::terrain_max_waves );

        // 0〜1 の擬似乱数(整数から)
        float hash( u32 n ) noexcept
        {
            n = ( n << 13u ) ^ n;
            n = n * ( n * n * 15731u + 789221u ) + 1376312589u;
            return static_cast<float>( n & 0x7fffffffu ) / 2147483647.0f;
        }

        // 散らす前の値(波長・向き・位相)
        struct wave_seed
        {
            float length;
            float angle;
            float phase;
        };

        // 帯 band の part 番目の波。longest は一番長い帯の波長
        wave_seed seed_of( u32 band, u32 part, float longest ) noexcept
        {
            const u32 seed = 1000u + band * 31u + part * 7u;
            const float band_length = longest * std::pow( band_decay, static_cast<float>( band ) );
            return { .length = band_length * std::pow( band_decay, hash( seed + 1u ) - 0.5f ),   // 帯の中に散らす(隣の帯とつながる)
                     .angle = wind_angle + ( hash( seed + 2u ) - 0.5f ) * wind_spread,
                     .phase = hash( seed + 3u ) * two_pi };
        }

        // 険しさ(一番長い波の高さの目安 ÷ その波長)
        float steepness_of( const water_look& look ) noexcept
        {
            return std::max( look.wave_height, 0.0f ) / std::max( look.wave_length, 0.1f );
        }

        // 波長 length の波 1 つの傾きの振幅(振幅 × 波数)
        float steep_of( float steepness, float length ) noexcept
        {
            const float amplitude = steepness * length * amplitude_scale / std::sqrt( static_cast<float>( band_split ) );
            return amplitude * ( two_pi / length );
        }

        // 帯と波を回して表を作る。make( 種 ) が波を返す(無い波は空。power_after は後で入れる)
        template <typename Make>
        wave_list make_list( const water_look& look, Make&& make )
        {
            wave_list list;
            const float longest = std::max( look.wave_length, 0.1f );
            for( u32 band = 0; band < band_count; ++band )
            {
                for( u32 part = 0; part < band_split; ++part )
                {
                    if( const std::optional<shader::terrain_wave> wave = make( seed_of( band, part, longest ) ) )
                    {
                        list.waves[ list.count++ ] = *wave;
                    }
                }
            }
            // 長い順に並べ、後ろから傾きの 2 乗を足していく(interop/wave_range.h が、計算の要る範囲を探すのに使う)
            const std::span<shader::terrain_wave> waves = std::span( list.waves ).first( list.count );
            std::ranges::stable_sort( waves, std::ranges::greater{}, &shader::terrain_wave::wave_length );
            float power = 0.0f;
            for( auto wave = waves.rbegin(); wave != waves.rend(); ++wave )
            {
                power += wave->steep * wave->steep;
                wave->power_after = power;
            }
            return list;
        }
    }

    wave_list water_waves( const water_look& look )
    {
        const float steepness = steepness_of( look );
        return make_list( look, [ & ]( const wave_seed& seed ) -> std::optional<shader::terrain_wave> {
            const float k = two_pi / seed.length;
            return shader::terrain_wave{ .direction = { std::cos( seed.angle ), std::sin( seed.angle ) },
                                         .k = k,
                                         .omega = std::sqrt( gravity * k ) * look.wave_speed,
                                         .phase = seed.phase,
                                         .steep = steep_of( steepness, seed.length ),
                                         .wave_length = seed.length,
                                         .power_after = 0.0f };
        } );
    }

    wave_list caustics_waves( const water_look& look, float size )
    {
        const float steepness = steepness_of( look );
        const float shortest = std::max( look.caustics_shortest_wave, 0.0f );
        return make_list( look, [ & ]( const wave_seed& seed ) -> std::optional<shader::terrain_wave> {
            // 大きさの中の波の数(x, z)
            const glm::vec2 cycles = glm::round( glm::vec2( std::cos( seed.angle ), std::sin( seed.angle ) ) * ( size / seed.length ) );
            const float count = glm::length( cycles );
            if( count < 1.0f )
            {
                return std::nullopt;   // 繰り返しより長い
            }
            const float length = size / count;   // 丸めた後の波長
            const float keep = shortest > 0.0f ? std::clamp( ( length - 0.5f * shortest ) / shortest, 0.0f, 1.0f ) : 1.0f;
            const float steep = steep_of( steepness, length ) * keep;
            if( steep <= 0.0f )
            {
                return std::nullopt;
            }
            const float k = two_pi / length;
            return shader::terrain_wave{ .direction = cycles / count,
                                         .k = k,
                                         .omega = std::sqrt( gravity * k ) * look.wave_speed,
                                         .phase = seed.phase,
                                         .steep = steep,
                                         .wave_length = length,
                                         .power_after = 0.0f };
        } );
    }

    float slope_deviation( std::span<const shader::terrain_wave> waves ) noexcept
    {
        float variance = 0.0f;
        for( const shader::terrain_wave& wave : waves )
        {
            variance += 0.5f * wave.steep * wave.steep;
        }
        return std::sqrt( variance );
    }

    void wave_tables::update( const water_look& look, float caustics_size )
    {
        const settings now{ .wave_height = look.wave_height,
                            .wave_length = look.wave_length,
                            .wave_speed = look.wave_speed,
                            .shortest_wave = look.caustics_shortest_wave,
                            .caustics_size = caustics_size };
        if( now == m_settings )
        {
            return;
        }
        m_settings = now;
        m_surface = water_waves( look );
        m_caustics = caustics_waves( look, caustics_size );
    }
}
