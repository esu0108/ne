// 空と大気(Hillaire 2020「A Scalable and Production Ready Sky and Atmosphere Rendering Technique」)。
// C++ とシェーダーが同じ定義を使う(シェーダーは ne.atmosphere の表を作り・描く、C++ は太陽の色とテストに使う)。
//
// 座標: 長さは km。惑星の中心が原点(ワールドの Y が上、1 単位 = 1 m からの変換は render::atmosphere_position())。
// 光の量は「大気の外の太陽の照度 1」あたり(描くときに平行光源の照度を掛ける)。
//
// 表(どれも RGBA16F):
//   透過率       256×64   (高さ r、天頂からの角の cos μ)→ 大気の上までの透過率。μ は地平線より上だけ(Bruneton の割り付け)
//   多重散乱     32×32    (太陽の天頂角の cos、高さ)→ 2 回目以降の散乱の近似(論文 5.5。等方の散乱を何回でも足した形)
//   空の見え方   192×108  カメラの高さ・太陽の天頂角で決まる。横は太陽から測った方位、縦は天頂角(地平線の近くを細かく)
//   空気遠近     方位 32 × 天頂角 32 × 距離 32 を、32×32 の板 32 枚に並べた 256×128(論文は視錐台の格子。ne は向きの格子にして
//                カメラの向きによらず、空の見え方と同じくカメラの高さ・太陽の天頂角が変わったときだけ作る)。rgb = 散乱して届く光、
//                a = 透過率(3 色の平均)
// 散乱を積む関数は、透過率と多重散乱の引き方(lookups)を型で受け取る(シェーダーは GPU の表、C++ は CPU の表
// (render::atmosphere_tables。空を環境光にする)か直接積分)。
#ifndef NE_INTEROP_ATMOSPHERE_H
#define NE_INTEROP_ATMOSPHERE_H

#include "ne/interop/types.h"

#ifdef __HLSL_VERSION
#define NE_ATMOSPHERE_FN
#else
#define NE_ATMOSPHERE_FN inline
#endif

namespace ne
{
    namespace shader
    {
        namespace atmosphere
        {
#ifndef __HLSL_VERSION
            // HLSL の組み込みと同じ名前で書けるように(C++ だけ。この名前空間の中だけに置く)
            using glm::abs;
            using glm::acos;
            using glm::clamp;
            using glm::cos;
            using glm::cross;
            using glm::dot;
            using glm::exp;
            using glm::floor;
            using glm::length;
            using glm::max;
            using glm::min;
            using glm::normalize;
            using glm::pow;
            using glm::sin;
            using glm::sqrt;
            inline float saturate( float x ) { return glm::clamp( x, 0.0f, 1.0f ); }
#endif

            static const float pi = 3.14159265f;
            static const float ground_offset = 0.01f;   // 地面のすぐ上(km。地面にめり込んだ点で積まないように)

            static const uint transmittance_width = 256;
            static const uint transmittance_height = 64;
            static const uint multiple_scattering_size = 32;
            static const uint sky_view_width = 192;
            static const uint sky_view_height = 108;
            static const uint aerial_azimuths = 32;     // 太陽から測った方位 0〜π(左右は対称)
            static const uint aerial_zeniths = 32;      // 天頂角 0〜π
            static const uint aerial_slices = 32;       // 距離(遠いほど粗く。aerial_distance × ( ( i + 1 ) ÷ 32 )²)
            static const uint aerial_columns = 8;       // 板を横に 8 枚、縦に 4 枚
            static const uint aerial_width = aerial_azimuths * aerial_columns;
            static const uint aerial_height = aerial_zeniths * ( aerial_slices / aerial_columns );
            static const uint multiple_scattering_directions = 8;   // 8 × 8 = 64 の向きで平均する

            // 大気(km と 1/km)。C++ は render::to_gpu( atmosphere_settings ) で作る
            struct parameters
            {
                float3 rayleigh_scattering;     // 地面での散乱係数(空気の分子)
                float  bottom_radius;           // 地面(惑星の半径)
                float3 mie_scattering;          // 地面での散乱係数(エアロゾル)
                float  top_radius;              // 大気の上
                float3 mie_extinction;          // 地面での消散係数(散乱 + 吸収)
                float  rayleigh_density_scale;  // 密度 = exp( 高さ × これ )(−1 ÷ スケールハイト)
                float3 absorption_extinction;   // オゾンの吸収係数(密度 1 の所)
                float  mie_density_scale;
                float3 ground_albedo;
                float  mie_phase_g;             // 前方への偏り(Cornette-Shanks)
                float  absorption_center;       // オゾンの層の中心の高さ(密度は中心で 1、± half_width で 0 の三角)
                float  absorption_half_width;
                float  multiple_scattering_factor;   // 多重散乱に掛ける(1 が物理的)
                float  padding;
            };
            NE_SHADER_SIZE( parameters, 96 );

            // 点での媒質
            struct medium
            {
                float3 rayleigh;      // 散乱係数
                float3 mie;
                float3 scattering;    // rayleigh + mie
                float3 extinction;    // 散乱 + mie の吸収 + オゾン
            };

            NE_ATMOSPHERE_FN medium sample_medium( parameters a, float altitude )
            {
                const float rayleigh_density = exp( a.rayleigh_density_scale * altitude );
                const float mie_density = exp( a.mie_density_scale * altitude );
                const float ozone_density = max( 0.0f, 1.0f - abs( altitude - a.absorption_center ) / a.absorption_half_width );
                medium m;
                m.rayleigh = a.rayleigh_scattering * rayleigh_density;
                m.mie = a.mie_scattering * mie_density;
                m.scattering = m.rayleigh + m.mie;
                m.extinction = m.rayleigh + a.mie_extinction * mie_density + a.absorption_extinction * ozone_density;
                return m;
            }

            // 原点を中心とする半径 radius の球と、origin から direction(単位)への光線の、前にある一番近い交点の距離(無ければ −1)
            NE_ATMOSPHERE_FN float ray_sphere( float3 origin, float3 direction, float radius )
            {
                const float b = dot( origin, direction );
                const float c = dot( origin, origin ) - radius * radius;
                const float discriminant = b * b - c;
                if( discriminant < 0.0f )
                {
                    return -1.0f;
                }
                const float s = sqrt( discriminant );
                const float near_t = -b - s;
                const float far_t = -b + s;
                if( far_t < 0.0f )
                {
                    return -1.0f;
                }
                return near_t >= 0.0f ? near_t : far_t;
            }

            // 0〜1 の値と、n 個のテクセルの中心(端のテクセルの中心が 0 と 1)の変換
            NE_ATMOSPHERE_FN float unit_to_texture( float x, uint n )
            {
                return 0.5f / float( n ) + x * ( 1.0f - 1.0f / float( n ) );
            }

            NE_ATMOSPHERE_FN float texture_to_unit( float u, uint n )
            {
                return ( u - 0.5f / float( n ) ) / ( 1.0f - 1.0f / float( n ) );
            }

            // 透過率の表: (高さ r, cos μ)↔ uv(Bruneton 2017 の割り付け。μ は地平線より上)
            NE_ATMOSPHERE_FN float2 transmittance_uv( parameters a, float r, float mu )
            {
                const float h = sqrt( a.top_radius * a.top_radius - a.bottom_radius * a.bottom_radius );
                const float rho = sqrt( max( 0.0f, r * r - a.bottom_radius * a.bottom_radius ) );
                const float discriminant = r * r * ( mu * mu - 1.0f ) + a.top_radius * a.top_radius;
                const float d = max( 0.0f, -r * mu + sqrt( max( 0.0f, discriminant ) ) );   // 大気の上までの距離
                const float d_min = a.top_radius - r;
                const float d_max = rho + h;
                const float x_mu = ( d - d_min ) / ( d_max - d_min );
                const float x_r = rho / h;
                return float2( unit_to_texture( x_mu, transmittance_width ),
                               unit_to_texture( x_r, transmittance_height ) );
            }

            // 戻り値は ( r, μ )
            NE_ATMOSPHERE_FN float2 transmittance_r_mu( parameters a, float2 uv )
            {
                const float x_mu = texture_to_unit( uv.x, transmittance_width );
                const float x_r = texture_to_unit( uv.y, transmittance_height );
                const float h = sqrt( a.top_radius * a.top_radius - a.bottom_radius * a.bottom_radius );
                const float rho = h * x_r;
                const float r = sqrt( rho * rho + a.bottom_radius * a.bottom_radius );
                const float d_min = a.top_radius - r;
                const float d_max = rho + h;
                const float d = d_min + x_mu * ( d_max - d_min );
                const float mu = d == 0.0f ? 1.0f : ( h * h - rho * rho - d * d ) / ( 2.0f * r * d );
                return float2( r, clamp( mu, -1.0f, 1.0f ) );
            }

            // 高さ r から cos μ の向きに大気の上まで積んだ透過率(表を作るとき。C++ は太陽の色にも使う)
            NE_ATMOSPHERE_FN float3 march_transmittance( parameters a, float r, float mu )
            {
                static const uint steps = 40;
                const float3 origin = float3( 0.0f, r, 0.0f );
                const float3 direction = float3( sqrt( max( 0.0f, 1.0f - mu * mu ) ), mu, 0.0f );
                const float t_max = max( 0.0f, ray_sphere( origin, direction, a.top_radius ) );
                const float dt = t_max / float( steps );
                float3 optical_depth = float3( 0.0f, 0.0f, 0.0f );
                for( uint i = 0; i < steps; ++i )
                {
                    const float3 p = origin + direction * ( ( float( i ) + 0.5f ) * dt );
                    optical_depth += sample_medium( a, length( p ) - a.bottom_radius ).extinction * dt;
                }
                return exp( -optical_depth );
            }

            // 中心から r の所で、幾何の地平線(地面に接する向き)の天頂角の cos(地面の上なら負、地面の上・下の端では 0)。
            // 地平線の上下は、光線と球の交差では決めない(km の float では地面のすぐ近くで桁落ちし、上下を取り違える)
            NE_ATMOSPHERE_FN float horizon_cos( parameters a, float r )
            {
                const float ratio = a.bottom_radius / max( r, a.bottom_radius );
                return -sqrt( max( 0.0f, 1.0f - ratio * ratio ) );
            }

            // 中心から r の所から、天頂角の cos が zenith_cos の向きは地面に当たるか
            NE_ATMOSPHERE_FN bool hits_ground( parameters a, float r, float zenith_cos )
            {
                return zenith_cos < horizon_cos( a, r );
            }

            // 点 position から太陽(sun。単位)へ: 惑星の陰(幾何の地平線より下)なら 0
            NE_ATMOSPHERE_FN float planet_shadow( parameters a, float3 position, float3 sun )
            {
                const float r = length( position );
                return hits_ground( a, r, dot( sun, position ) / r ) ? 0.0f : 1.0f;
            }

            // 多重散乱の表: (高さ r, 太陽の天頂角の cos)↔ uv
            NE_ATMOSPHERE_FN float2 multiple_scattering_uv( parameters a, float r, float sun_zenith_cos )
            {
                const float x = saturate( sun_zenith_cos * 0.5f + 0.5f );
                const float y = saturate( ( r - a.bottom_radius ) / ( a.top_radius - a.bottom_radius ) );
                return float2( unit_to_texture( x, multiple_scattering_size ),
                               unit_to_texture( y, multiple_scattering_size ) );
            }

            // 空の見え方の表の角度: view_zenith_cos = 視線と真上、light_view_cos = 水平にコピーした視線と太陽(1 で太陽の方)
            struct sky_angles
            {
                float view_zenith_cos;
                float light_view_cos;
            };

            // 地平線の天頂角(view_height の所から見て、地面に接する向き)
            NE_ATMOSPHERE_FN float horizon_zenith( parameters a, float view_height )
            {
                return acos( horizon_cos( a, view_height ) );
            }

            NE_ATMOSPHERE_FN sky_angles sky_view_angles( parameters a, float view_height, float2 uv )
            {
                const float x = texture_to_unit( uv.x, sky_view_width );
                const float y = texture_to_unit( uv.y, sky_view_height );
                const float horizon = horizon_zenith( a, view_height );   // 上半分: 0〜horizon、下半分: horizon〜π
                const float beta = pi - horizon;
                sky_angles angles;
                if( y < 0.5f )
                {
                    float c = 1.0f - 2.0f * y;
                    c = 1.0f - c * c;   // 地平線の近くを細かく
                    angles.view_zenith_cos = cos( horizon * c );
                }
                else
                {
                    float c = y * 2.0f - 1.0f;
                    c = c * c;
                    angles.view_zenith_cos = cos( horizon + beta * c );
                }
                const float s = x * x;   // 太陽の近くを細かく
                angles.light_view_cos = -( s * 2.0f - 1.0f );
                return angles;
            }

            NE_ATMOSPHERE_FN float2 sky_view_uv( parameters a, bool ground, float view_zenith_cos, float light_view_cos, float view_height )
            {
                const float horizon = horizon_zenith( a, view_height );
                const float beta = pi - horizon;
                const float zenith = acos( clamp( view_zenith_cos, -1.0f, 1.0f ) );
                float y;
                if( !ground )
                {
                    const float c = sqrt( saturate( 1.0f - zenith / horizon ) );
                    y = ( 1.0f - c ) * 0.5f;
                }
                else
                {
                    const float c = sqrt( saturate( ( zenith - horizon ) / beta ) );
                    y = c * 0.5f + 0.5f;
                }
                const float x = sqrt( saturate( -light_view_cos * 0.5f + 0.5f ) );
                return float2( unit_to_texture( x, sky_view_width ), unit_to_texture( y, sky_view_height ) );
            }

            // 空気遠近の格子: テクセル (方位 i, 天頂角 j) の角度と、角度 → 板の中の uv(0〜1)
            NE_ATMOSPHERE_FN sky_angles aerial_angles( uint azimuth, uint zenith )
            {
                sky_angles angles;
                angles.light_view_cos = cos( pi * float( azimuth ) / float( aerial_azimuths - 1 ) );
                angles.view_zenith_cos = cos( pi * float( zenith ) / float( aerial_zeniths - 1 ) );
                return angles;
            }

            NE_ATMOSPHERE_FN float2 aerial_uv( float view_zenith_cos, float light_view_cos )
            {
                const float u = acos( clamp( light_view_cos, -1.0f, 1.0f ) ) / pi;
                const float v = acos( clamp( view_zenith_cos, -1.0f, 1.0f ) ) / pi;
                return float2( unit_to_texture( u, aerial_azimuths ), unit_to_texture( v, aerial_zeniths ) );
            }

            // 板 slice の距離(km)。遠いほど粗い
            NE_ATMOSPHERE_FN float aerial_slice_distance( uint slice, float max_distance )
            {
                const float s = float( slice + 1 ) / float( aerial_slices );
                return max_distance * s * s;
            }

            // 距離 → 板の番号(小数。0 の板より手前は負、−1 で距離 0)
            NE_ATMOSPHERE_FN float aerial_slice( float distance, float max_distance )
            {
                return sqrt( saturate( distance / max_distance ) ) * float( aerial_slices ) - 1.0f;
            }

            // 位相関数(cos_theta = 視線と太陽の向きの cos。1 で太陽を見ている)
            NE_ATMOSPHERE_FN float rayleigh_phase( float cos_theta )
            {
                return 3.0f / ( 16.0f * pi ) * ( 1.0f + cos_theta * cos_theta );
            }

            NE_ATMOSPHERE_FN float mie_phase( float g, float cos_theta )
            {
                const float k = 3.0f / ( 8.0f * pi ) * ( 1.0f - g * g ) / ( 2.0f + g * g );
                return k * ( 1.0f + cos_theta * cos_theta ) / pow( max( 1e-6f, 1.0f + g * g - 2.0f * g * cos_theta ), 1.5f );
            }

            // 光線に沿って積んだもの
            struct march
            {
                float3 luminance;       // 散乱して届いた光(太陽の照度 1 あたり)
                float3 throughput;      // ここまでの透過率
                float3 scattering_sum;  // 等方に 1 回散乱した光の割合(多重散乱の表を作るとき。論文の f_ms)
            };

            NE_ATMOSPHERE_FN march begin_march()
            {
                march m;
                m.luminance = float3( 0.0f, 0.0f, 0.0f );
                m.throughput = float3( 1.0f, 1.0f, 1.0f );
                m.scattering_sum = float3( 0.0f, 0.0f, 0.0f );
                return m;
            }

            // 長さ dt の区間を 1 つ積む(position は区間の中の見本の点)。mie_rayleigh が false なら等方の位相(多重散乱の表)。
            // lookups は transmittance( a, r, μ ) と multiple_scattering( a, r, 太陽の天頂角の cos ) を持つ
            template <typename lookups_type>
            NE_ATMOSPHERE_FN march march_step( parameters a, lookups_type lookups, march state, float3 position, float dt, float3 sun,
                                               float cos_theta, bool mie_rayleigh )
            {
                const float r = length( position );
                const float3 up = position / r;
                const float sun_zenith_cos = dot( sun, up );
                const medium m = sample_medium( a, r - a.bottom_radius );
                const float3 sun_transmittance = lookups.transmittance( a, r, sun_zenith_cos ) * planet_shadow( a, position, sun );
                const float3 phase_scattering = mie_rayleigh ? m.mie * mie_phase( a.mie_phase_g, cos_theta ) + m.rayleigh * rayleigh_phase( cos_theta )
                                                             : m.scattering / ( 4.0f * pi );
                const float3 multiple = lookups.multiple_scattering( a, r, sun_zenith_cos );
                const float3 source = sun_transmittance * phase_scattering + multiple * m.scattering;
                const float3 extinction = max( m.extinction, float3( 1e-7f, 1e-7f, 1e-7f ) );
                const float3 sample_transmittance = exp( -extinction * dt );
                // 区間の中で透過率が変わるのを解析的に積む(Hillaire 2015)
                state.luminance += state.throughput * ( source - source * sample_transmittance ) / extinction;
                state.scattering_sum += state.throughput * ( m.scattering - m.scattering * sample_transmittance ) / extinction;
                state.throughput *= sample_transmittance;
                return state;
            }

            // origin から direction へ、大気の中を(地面か大気の上か t_limit まで)積む(origin は大気の中: enter())。見本の数は距離で
            // min_samples〜max_samples(近いほど少ない。区間は 2 乗で奥ほど長い)。ground なら地面に当たった所の反射も足す(多重散乱の表)
            template <typename lookups_type>
            NE_ATMOSPHERE_FN march integrate( parameters a, lookups_type lookups, float3 origin, float3 direction, float3 sun, float t_limit,
                                              float min_samples, float max_samples, bool mie_rayleigh, bool ground )
            {
                march state = begin_march();
                const float r0 = length( origin );
                const bool ground_hit = hits_ground( a, r0, dot( direction, origin ) / r0 );
                float t_max = 0.0f;
                if( ground_hit )
                {
                    // 地面までの距離(接する向きの近くで判別式が負に丸められても、接点までの距離になる)
                    const float b = dot( origin, direction );
                    t_max = max( 0.0f, -b - sqrt( max( 0.0f, b * b - ( r0 * r0 - a.bottom_radius * a.bottom_radius ) ) ) );
                }
                else
                {
                    t_max = ray_sphere( origin, direction, a.top_radius );
                    if( t_max < 0.0f )
                    {
                        return state;   // 大気に入らない
                    }
                }
                const bool reaches_ground = ground_hit && t_max <= t_limit;
                t_max = min( t_max, t_limit );

                const float sample_count = min_samples + ( max_samples - min_samples ) * saturate( t_max * 0.01f );
                const float floor_count = max( 1.0f, floor( sample_count ) );
                const float t_floor = t_max * floor_count / sample_count;
                const float cos_theta = dot( sun, direction );
                const uint count = uint( floor_count );
                for( uint s = 0; s < count; ++s )
                {
                    float t0 = float( s ) / floor_count;
                    float t1 = float( s + 1 ) / floor_count;
                    t0 = t_floor * t0 * t0;
                    t1 = s + 1 == count ? t_max : t_floor * t1 * t1;
                    const float t = t0 + ( t1 - t0 ) * 0.3f;   // 区間の中の見本の位置
                    state = march_step( a, lookups, state, origin + direction * t, t1 - t0, sun, cos_theta, mie_rayleigh );
                }

                if( ground && reaches_ground )
                {
                    const float3 p = origin + direction * t_max;
                    const float r = length( p );
                    const float3 up = p / r;
                    const float sun_zenith_cos = dot( sun, up );
                    const float3 sun_transmittance = lookups.transmittance( a, r, sun_zenith_cos );
                    state.luminance += sun_transmittance * state.throughput * saturate( sun_zenith_cos ) * a.ground_albedo / pi;
                }
                return state;
            }

            // 大気の外にいれば、大気の上まで進める(入らなければ false)
            struct ray_start
            {
                float3 position;
                bool inside;
            };

            NE_ATMOSPHERE_FN ray_start enter( parameters a, float3 position, float3 direction )
            {
                ray_start start;
                start.position = position;
                start.inside = true;
                if( length( position ) > a.top_radius )
                {
                    const float t = ray_sphere( position, direction, a.top_radius );
                    start.inside = t >= 0.0f;
                    if( start.inside )
                    {
                        start.position = position + direction * t - normalize( position ) * ground_offset;
                    }
                }
                return start;
            }

            // 高さ view_height、太陽の天頂角の cos sun_zenith_cos の所から、角度 angles の向きの空(地面の反射は入れない)
            template <typename lookups_type>
            NE_ATMOSPHERE_FN float3 sky_luminance( parameters a, lookups_type lookups, float view_height, float sun_zenith_cos, sky_angles angles )
            {
                const float view_zenith_sin = sqrt( max( 0.0f, 1.0f - angles.view_zenith_cos * angles.view_zenith_cos ) );
                const float3 direction = float3( view_zenith_sin * angles.light_view_cos,
                                                 view_zenith_sin * sqrt( max( 0.0f, 1.0f - angles.light_view_cos * angles.light_view_cos ) ),
                                                 angles.view_zenith_cos );
                const float3 sun = float3( sqrt( max( 0.0f, 1.0f - sun_zenith_cos * sun_zenith_cos ) ), 0.0f, sun_zenith_cos );   // 真上が +Z
                const ray_start start = enter( a, float3( 0.0f, 0.0f, view_height ), direction );
                if( !start.inside )
                {
                    return float3( 0.0f, 0.0f, 0.0f );
                }
                return integrate( a, lookups, start.position, direction, sun, 9.0e6f, 4.0f, 14.0f, true, false ).luminance;
            }

            // 多重散乱の表の uv の値(論文 5.5): その点で等方に散乱した光が、周り(64 の向き)から 2 回目として届く量 L と、
            // 1 回散乱して戻る割合 f を平均し、何回でも散乱した合計 L ÷ ( 1 − f ) にする。lookups は透過率だけ引く
            template <typename lookups_type>
            NE_ATMOSPHERE_FN float3 multiple_scattering_at( parameters a, lookups_type lookups, float2 uv )
            {
                const uint n = multiple_scattering_size;
                const float sun_zenith_cos = texture_to_unit( uv.x, n ) * 2.0f - 1.0f;
                const float height_unit = saturate( texture_to_unit( uv.y, n ) );
                const float r = a.bottom_radius + ground_offset + height_unit * ( a.top_radius - a.bottom_radius - 2.0f * ground_offset );
                const float3 origin = float3( 0.0f, 0.0f, r );
                const float3 sun = float3( sqrt( saturate( 1.0f - sun_zenith_cos * sun_zenith_cos ) ), 0.0f, sun_zenith_cos );   // 真上が +Z

                const uint k = multiple_scattering_directions;
                float3 luminance = float3( 0.0f, 0.0f, 0.0f );
                float3 scattering = float3( 0.0f, 0.0f, 0.0f );
                for( uint i = 0; i < k; ++i )
                {
                    for( uint j = 0; j < k; ++j )
                    {
                        const float theta = 2.0f * pi * ( float( i ) + 0.5f ) / float( k );
                        const float phi = acos( 1.0f - 2.0f * ( float( j ) + 0.5f ) / float( k ) );   // 球の上で一様
                        const float3 direction = float3( cos( theta ) * sin( phi ), sin( theta ) * sin( phi ), cos( phi ) );
                        const march m = integrate( a, lookups, origin, direction, sun, 9.0e6f, 20.0f, 20.0f, false, true );
                        luminance += m.luminance;
                        scattering += m.scattering_sum;
                    }
                }
                const float count = float( k * k );
                luminance /= count;   // 4π ÷ 数 × 等方の位相 1 ÷ 4π
                scattering /= count;
                return luminance / max( 1.0f - scattering, float3( 1e-4f, 1e-4f, 1e-4f ) ) * a.multiple_scattering_factor;
            }

            // 大気の座標の origin から direction(単位)を見たときに届く光(太陽の照度 1 あたり。太陽の円盤は入れない)。
            // 地平線より下は、地面で反射した光も足す(環境光のキューブマップ。軸はどれでもよい)
            template <typename lookups_type>
            NE_ATMOSPHERE_FN float3 environment_luminance( parameters a, lookups_type lookups, float3 origin, float3 direction, float3 sun )
            {
                return integrate( a, lookups, origin, direction, sun, 9.0e6f, 4.0f, 14.0f, true, true ).luminance;
            }

            // 視線 direction を、真上 up と太陽 sun に対する角度にする(真上・真下を見ているときの方位は何でもよい)
            NE_ATMOSPHERE_FN sky_angles view_angles( float3 up, float3 sun, float3 direction )
            {
                sky_angles angles;
                angles.view_zenith_cos = dot( direction, up );
                const float3 side = cross( up, direction );
                const float side_length = length( side );
                if( side_length < 1e-5f )
                {
                    angles.light_view_cos = 1.0f;
                    return angles;
                }
                const float3 s = side / side_length;
                const float3 forward = cross( s, up );   // 視線を水平にコピーした向き
                const float2 sun_on_plane = float2( dot( sun, forward ), dot( sun, s ) );
                const float plane_length = length( sun_on_plane );
                angles.light_view_cos = plane_length < 1e-5f ? 1.0f : sun_on_plane.x / plane_length;
                return angles;
            }
        }
    }
}

#undef NE_ATMOSPHERE_FN

#endif
