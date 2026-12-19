// GPU パーティクル(render::particle_system・ne.particles と particles_simulate.hlsl・particles_draw.hlsl)が共有する定義と式。
//
// プール: エミッターごとに区画 [first, first + capacity) を持つ。区画の中は番号(0〜capacity − 1)で指す。
//   パーティクル(particle)・空きの番号のスタック(dead)・生きている番号のリスト(alive)は、どれも区画の同じ場所を使う。
//   カウンタ(particle_counters)はエミッターごとの行(particle_emitter::counter。表の並びが変わっても同じ行)。
// 1 フレームの更新(begin・args は表の行ごと、simulate・emit はルート定数 emitter の行の区画ごと):
//   begin    : 生きている数を 0 に。reset なら空きも 0 に(simulate がすべての番号を積み直す)
//   simulate : 生きているパーティクルを動かし(加速度 + カールノイズ、深度バッファでの衝突)、尽きたら空きへ積む。まだ生きていれば alive へ。
//              reset なら全部を空きへ
//   emit     : spawn 個を空きから取り出して初期化し、alive へ(空きが無ければ出さない)
//   args     : 描画の引数(エミッターの表の番号と、生きている数のインスタンス)
// 生きているかは age < lifetime。尽きたパーティクルは age = lifetime にする(空きに 2 回積まない)
// 光: particle_flag_lit なら描画の VS が板の角ごとに光を求める(太陽 × 影 × 位相 + 環境光。particle_light、b1)。
// 空間: particle_flag_local ならパーティクルの位置・速度はエミッターの空間(描く・当たるときに world でコピーする)。無ければワールド
// 並べ替え(ビューごと。particles_sort.hlsl): アルファのパーティクルを 1 つの列(particle_sort_entry)にまとめ、カメラからの距離の
//   降順(奥から)にバイトニックソートする。アルファのエミッターは列の区間 [sort_offset, sort_offset + capacity) に書く。
//   列の長さ(2 の累乗、particle_sort_block 以上)の残りは空き(キー 0)で、並べると末尾に寄る。
//   init(空きで埋め、描画コマンドを 1 つ用意)→ keys(生きているパーティクルを書き、生きている数を足す)→ local(particle_sort_block 個ずつ
//   groupshared で並べる)→ k ごとに merge(間隔 j ≥ particle_sort_block のステージを 1 つずつ)と local_merge(残りのステージを groupshared で)。
//   描画コマンドの emitter は particle_sorted_emitter(VS は列から表の行とプールの番号を取る)
#ifndef NE_INTEROP_PARTICLES_H
#define NE_INTEROP_PARTICLES_H

#include "ne/interop/environment.h"
#include "ne/interop/types.h"

#ifdef __HLSL_VERSION
#define NE_PARTICLES_FN
#else
#define NE_PARTICLES_FN inline
#include <cmath>
#endif

namespace ne
{
    namespace shader
    {
        static const uint particle_group_size = 64;

        // 出す形(ローカル空間。+Y が出す向き)
        static const uint particle_shape_point = 0;    // 原点から全方向
        static const uint particle_shape_sphere = 1;   // 半径 radius の球の中から、外向き
        static const uint particle_shape_cone = 2;     // 半径 radius の円盤(XZ)から、+Y の周り半角 angle の中
        static const uint particle_shape_box = 3;      // 大きさ box_size の箱の中から、+Y

        static const uint particle_flag_reset = 1;      // 区画を作り直した: 全部を空きにする
        static const uint particle_flag_textured = 2;   // texture を読む(無ければ丸い柔らかい点)
        static const uint particle_flag_alpha = 4;      // アルファで混ぜる(無ければ加算)
        static const uint particle_flag_flipbook_fps = 8;     // フリップブックを毎秒 flipbook_fps コマで繰り返す(無ければ寿命で 1 回)
        static const uint particle_flag_random_frame = 16;    // fps: 始めのコマをパーティクルごとにばらす
        static const uint particle_flag_collide = 32;         // 深度バッファの面に当たる
        static const uint particle_flag_collision_kill = 64;  // 当たったら消える(無ければ跳ね返る)
        static const uint particle_flag_local = 128;          // エミッターの空間で動かす
        static const uint particle_flag_lit = 256;            // 光を受ける(particle_light)

        static const uint particle_curve_keys = 4;   // 色・大きさのキーの数の上限

        struct particle
        {
            float3 position;   // ワールド(particle_flag_local ならエミッターの空間)
            float  age;        // 秒。lifetime 以上なら空き
            float3 velocity;   // m/s(position と同じ空間)
            float  lifetime;
            float  rotation;   // 板の角度(ラジアン)
            float  spin;       // ラジアン/秒
            uint   frame;      // フリップブックの始めのコマ
            uint   padding;
        };
        NE_SHADER_SIZE( particle, 48 );

        struct particle_counters
        {
            uint dead;    // 空きのスタックの数
            uint alive;   // このフレームの生きている数(begin で 0 から)
            uint padding0;
            uint padding1;
        };
        NE_SHADER_SIZE( particle_counters, 16 );

        // エミッターの表の 1 行(毎フレーム送る)
        struct particle_emitter
        {
            affine_rows world;       // 出す形のローカル → ワールド
            affine_rows inverse_world;   // ワールド → ローカル(particle_flag_local の衝突)
            float4 color_values[ particle_curve_keys ];   // 線形 RGBA。明るさの倍率は掛けてある
            float4 color_times;      // キーの寿命の割合(昇順。color_keys 個)
            float4 size_values;      // 板の一辺(m)
            float4 size_times;
            float3 acceleration;     // m/s²(パーティクルと同じ空間。local なら CPU がコピーしてある)
            float  drag;             // 1/s(速さに exp( −drag × dt ) を掛ける)
            float3 box_size;
            uint   shape;            // particle_shape_*
            float  radius;
            float  angle;            // cone の半角(ラジアン)
            float  speed_min;
            float  speed_max;
            float  lifetime_min;
            float  lifetime_max;
            float  rotation_min;     // ラジアン
            float  rotation_max;
            float  spin_min;         // ラジアン/秒
            float  spin_max;
            uint   color_keys;       // 1〜particle_curve_keys
            uint   size_keys;
            uint   first;            // 区画の先頭
            uint   capacity;
            uint   spawn;            // このフレームに出す数
            uint   seed;
            uint   texture;          // バインドレス(particle_flag_textured のとき)
            float  soft_distance;    // 後ろの面との距離でぼかす幅(m。0 ならぼかさない)
            uint   flags;            // particle_flag_*
            uint   counter;          // particle_counters の行
            uint   flipbook_columns; // 1 以上
            uint   flipbook_rows;
            float  flipbook_fps;
            float  noise_strength;   // カールノイズの加速度(m/s²。0 なら使わない)
            float  noise_frequency;  // 1/m(パーティクルの空間の位置に掛ける)
            float  noise_scroll;     // 時間で流す速さ
            float  bounce;           // 面の向きの速さに掛ける
            float  friction;         // 面に沿う速さを減らす割合
            float  collision_thickness;   // 面の奥のこの幅(m)までを当たったとみなす
            float  scattering;       // 光を受けるとき: Henyey-Greenstein の g(正なら光の進む向きへ多く散らばる)
            float  emission;         // 光を受けるとき: 光と関係なく出す明るさ(色に掛ける)
            uint   sort_offset;      // アルファ: 並べ替えの列の区間の始め
        };
        NE_SHADER_SIZE( particle_emitter, 368 );

        // 更新のパスのルート定数(b0)。UAV は u0 = particle、u1 = dead、u2 = alive、u3 = particle_counters、u4 = particle_draw_command。
        // 衝突はビューの定数(b2。最初に描くビュー)と depth を使う
        struct particle_simulate_constants
        {
            uint  emitters;        // particle_emitter の表
            uint  emitter;         // simulate・emit: 表の行
            uint  emitter_count;   // 表の行の数
            float delta_time;
            float time;            // シーンの時計(秒。ノイズを流す)
            uint  depth;           // scene_depth(衝突。無ければ invalid_index)
            uint  padding0;
            uint  padding1;
        };
        NE_SHADER_SIZE( particle_simulate_constants, 32 );

        // 描画の 1 コマンド(command_signature: b0 の 0 番を 1 つ + draw)
        struct particle_draw_command
        {
            uint emitter;          // particle_draw_constants::emitter
            uint vertex_count;     // 4(三角形のストリップの板)
            uint instance_count;   // 生きている数
            uint first_vertex;
            uint first_instance;
        };
        NE_SHADER_SIZE( particle_draw_command, 20 );

        // 描画のルート定数(b0)。emitter はコマンドが書き換える
        struct particle_draw_constants
        {
            uint emitter;
            uint emitters;
            uint particles;
            uint alive;
            uint depth;       // scene_depth(ソフトパーティクル。無ければ invalid_index)
            uint sorted;      // 並べた列(particle_sort_entry。emitter が particle_sorted_emitter のとき)
            uint padding0;
            uint padding1;
        };
        NE_SHADER_SIZE( particle_draw_constants, 32 );

        // 並べ替え
        static const uint particle_sort_block = 2048;              // groupshared で並べる数(スレッドは半分)
        static const uint particle_sort_group_size = 1024;
        static const uint particle_sort_max = 1048576;             // 列の長さの上限(2^20)
        static const uint particle_sort_index_bits = 22;           // 中身の下位: プールの番号(上位 10 ビットは表の行)
        static const uint particle_sort_max_rows = 1024;           // 表の行の上限
        static const uint particle_sort_max_pool = 4194304;        // プールの上限(2^22)
        static const uint particle_sorted_emitter = 0xFFFFFFFFu;   // 描画コマンドの emitter: 並べた列を使う

        // 列の 1 項目
        struct particle_sort_entry
        {
            uint key;       // カメラからの距離(正の float のビット列。1 以上)。0 は空き
            uint payload;   // 表の行 << particle_sort_index_bits | プールの番号
        };
        NE_SHADER_SIZE( particle_sort_entry, 8 );

        // 並べ替えのルート定数(b0)。UAV は u0 = 列、u1 = 描画コマンド(particle_draw_command 1 つ)
        struct particle_sort_constants
        {
            uint emitters;      // particle_emitter の表
            uint first_row;     // keys: アルファの最初の表の行
            uint row_count;     // keys: 表の行の数
            uint length;        // 列の長さ(2 の累乗)
            uint used;          // keys: アルファの区間の合計(スレッドの数)
            uint k;             // merge・local_merge: 並べる塊の大きさ
            uint j;             // merge: 比べる間隔
            uint counters;
            uint particles;
            uint alive;
            uint padding0;
            uint padding1;
        };
        NE_SHADER_SIZE( particle_sort_constants, 48 );

        // 重ねるパスのルート定数(b0): 出力(u0)= レイヤー.rgb + scene_color.rgb × (1 − レイヤー.a)
        struct particle_compose_constants
        {
            uint scene;    // scene_color
            uint layer;    // パーティクルを描いたレイヤー(premultiplied。0 から描いた)
            uint width;
            uint height;
        };
        NE_SHADER_SIZE( particle_compose_constants, 16 );

        // 光を受けるパーティクルの描画の定数(b1)。光を受けるエミッターがあるときだけ置く
        struct particle_light
        {
            float3 light_direction;     // 光が進む向き(正規化済み)
            uint   shadow_cascades;     // スロット shadow_cascades。invalid_index なら影なし
            float3 light_illuminance;   // 照度(線形 RGB)
            uint   shadow_map;          // スロット directional_shadow
            uint   light_probes;        // スロット light_probes。invalid_index ならプローブなし(環境光だけ)
            uint   light_probe_index;   // スロット light_probe_index
            uint   padding0;
            uint   padding1;
            environment_light environment;
        };
        NE_SHADER_SIZE( particle_light, 240 );

        // ---- 共有の式 ----
        namespace particles
        {
#ifndef __HLSL_VERSION
            using glm::dot;
            using std::cos;
            using std::exp;
            using std::floor;
            using std::max;
            using std::min;
            using std::pow;
            using std::sin;
            using std::sqrt;
#endif

            // 出す所と向き(ローカル空間。向きは長さ 1)
            struct spawn_point
            {
                float3 position;
                float3 direction;
            };

            NE_PARTICLES_FN float3 uniform_direction( float u, float v )
            {
                const float z = 1.0f - 2.0f * u;
                const float r = sqrt( max( 1.0f - z * z, 0.0f ) );
                const float phi = 6.28318530718f * v;
                return float3( r * cos( phi ), z, r * sin( phi ) );
            }

            // random は [0, 1) の乱数 4 つ
            NE_PARTICLES_FN spawn_point spawn( uint shape, float radius, float angle, float3 box_size, float4 random )
            {
                spawn_point spawned;
                spawned.position = float3( 0.0f, 0.0f, 0.0f );
                spawned.direction = float3( 0.0f, 1.0f, 0.0f );
                if( shape == particle_shape_point )
                {
                    spawned.direction = uniform_direction( random.x, random.y );
                }
                else if( shape == particle_shape_sphere )
                {
                    const float3 d = uniform_direction( random.x, random.y );
                    spawned.position = d * ( radius * pow( random.z, 1.0f / 3.0f ) );
                    spawned.direction = d;
                }
                else if( shape == particle_shape_cone )
                {
                    const float cos_theta = 1.0f - random.x * ( 1.0f - cos( angle ) );   // 球の帽子の上で一様
                    const float sin_theta = sqrt( max( 1.0f - cos_theta * cos_theta, 0.0f ) );
                    const float phi = 6.28318530718f * random.y;
                    spawned.direction = float3( sin_theta * cos( phi ), cos_theta, sin_theta * sin( phi ) );
                    const float r = radius * sqrt( random.z );   // 円盤の上で一様
                    const float disk = 6.28318530718f * random.w;
                    spawned.position = float3( r * cos( disk ), 0.0f, r * sin( disk ) );
                }
                else
                {
                    spawned.position = float3( ( random.x - 0.5f ) * box_size.x, ( random.y - 0.5f ) * box_size.y, ( random.z - 0.5f ) * box_size.z );
                }
                return spawned;
            }

            // 1 ステップ: 加速度を足し、空気抵抗で弱め、進める。板を回す
            NE_PARTICLES_FN particle step( particle p, float3 acceleration, float drag, float delta_time )
            {
                p.velocity = ( p.velocity + acceleration * delta_time ) * exp( -drag * delta_time );
                p.position = p.position + p.velocity * delta_time;
                p.rotation = p.rotation + p.spin * delta_time;
                p.age = p.age + delta_time;
                return p;
            }

            // 乱数(PCG のハッシュ)
            NE_PARTICLES_FN uint hash( uint value )
            {
                const uint state = value * 747796405u + 2891336453u;
                const uint word = ( ( state >> ( ( state >> 28u ) + 4u ) ) ^ state ) * 277803737u;
                return ( word >> 22u ) ^ word;
            }

            // [0, 1)
            NE_PARTICLES_FN float random01( uint value )
            {
                return float( hash( value ) >> 8u ) * ( 1.0f / 16777216.0f );
            }

            // 勾配ノイズの格子点 (x, y, z) の勾配(各成分 −1〜1)
            NE_PARTICLES_FN float3 lattice_gradient( int x, int y, int z, uint seed )
            {
                const uint h = hash( uint( x ) ^ hash( uint( y ) ^ hash( uint( z ) ^ seed ) ) );
                return float3( float( h & 1023u ), float( ( h >> 10u ) & 1023u ), float( ( h >> 20u ) & 1023u ) ) * ( 2.0f / 1023.0f ) - 1.0f;
            }

            // 3D の勾配ノイズの値(.x)と勾配(.yzw)。5 次の補間で、勾配は解析的に求める
            NE_PARTICLES_FN float4 gradient_noise( float3 p, uint seed )
            {
                const float3 cell = float3( floor( p.x ), floor( p.y ), floor( p.z ) );
                const int x = int( cell.x );
                const int y = int( cell.y );
                const int z = int( cell.z );
                const float3 f = p - cell;
                const float3 u = f * f * f * ( f * ( f * 6.0f - 15.0f ) + 10.0f );
                const float3 du = f * f * ( f * ( f - 2.0f ) + 1.0f ) * 30.0f;

                const float3 ga = lattice_gradient( x, y, z, seed );
                const float3 gb = lattice_gradient( x + 1, y, z, seed );
                const float3 gc = lattice_gradient( x, y + 1, z, seed );
                const float3 gd = lattice_gradient( x + 1, y + 1, z, seed );
                const float3 ge = lattice_gradient( x, y, z + 1, seed );
                const float3 gf = lattice_gradient( x + 1, y, z + 1, seed );
                const float3 gg = lattice_gradient( x, y + 1, z + 1, seed );
                const float3 gh = lattice_gradient( x + 1, y + 1, z + 1, seed );

                const float va = dot( ga, f );
                const float vb = dot( gb, f - float3( 1.0f, 0.0f, 0.0f ) );
                const float vc = dot( gc, f - float3( 0.0f, 1.0f, 0.0f ) );
                const float vd = dot( gd, f - float3( 1.0f, 1.0f, 0.0f ) );
                const float ve = dot( ge, f - float3( 0.0f, 0.0f, 1.0f ) );
                const float vf = dot( gf, f - float3( 1.0f, 0.0f, 1.0f ) );
                const float vg = dot( gg, f - float3( 0.0f, 1.0f, 1.0f ) );
                const float vh = dot( gh, f - float3( 1.0f, 1.0f, 1.0f ) );

                // 値 = va + u.x k1 + u.y k2 + u.z k3 + u.x u.y k4 + u.y u.z k5 + u.z u.x k6 + u.x u.y u.z k7
                const float k1 = vb - va;
                const float k2 = vc - va;
                const float k3 = ve - va;
                const float k4 = va - vb - vc + vd;
                const float k5 = va - vc - ve + vg;
                const float k6 = va - vb - ve + vf;
                const float k7 = -va + vb + vc - vd + ve - vf - vg + vh;
                const float value = va + u.x * k1 + u.y * k2 + u.z * k3 + u.x * u.y * k4 + u.y * u.z * k5 + u.z * u.x * k6 + u.x * u.y * u.z * k7;

                // 勾配 = 格子の勾配の補間 + 補間の重みの微分の項
                const float3 gradient = ga + u.x * ( gb - ga ) + u.y * ( gc - ga ) + u.z * ( ge - ga ) + u.x * u.y * ( ga - gb - gc + gd ) +
                                        u.y * u.z * ( ga - gc - ge + gg ) + u.z * u.x * ( ga - gb - ge + gf ) +
                                        u.x * u.y * u.z * ( -ga + gb + gc - gd + ge - gf - gg + gh ) +
                                        du * float3( k1 + u.y * k4 + u.z * k6 + u.y * u.z * k7,
                                                     k2 + u.z * k5 + u.x * k4 + u.z * u.x * k7,
                                                     k3 + u.x * k6 + u.y * k5 + u.x * u.y * k7 );
                return float4( value, gradient.x, gradient.y, gradient.z );
            }

            // 3 つの勾配ノイズを potential とするカールノイズ(発散が 0 の速さの場)。p はノイズの空間の位置
            NE_PARTICLES_FN float3 curl_noise( float3 p )
            {
                const float4 a = gradient_noise( p, 0x1B873593u );
                const float4 b = gradient_noise( p, 0xCC9E2D51u );
                const float4 c = gradient_noise( p, 0x85EBCA6Bu );
                // curl( a, b, c ) = ( ∂c/∂y − ∂b/∂z, ∂a/∂z − ∂c/∂x, ∂b/∂x − ∂a/∂y )
                return float3( c.z - b.w, a.w - c.y, b.y - a.z );
            }

            // ノイズの加速度(位置はパーティクルの空間。時計 time で斜めに流す)
            NE_PARTICLES_FN float3 noise_acceleration( float3 position, float strength, float frequency, float scroll, float time )
            {
                return curl_noise( position * frequency + ( time * scroll ) * float3( 1.0f, 0.7f, 0.4f ) ) * strength;
            }

            // 面に当たったパーティクル: 面(surface。normal は外向き、長さ 1)の少し上へ戻し、面へ向かう速さを bounce 倍で跳ね返し、
            // 面に沿う速さを friction の割合だけ減らす(離れていくパーティクルの速さは変えない)
            struct collision_result
            {
                float3 position;
                float3 velocity;
            };

            NE_PARTICLES_FN collision_result collide( float3 velocity, float3 surface, float3 normal, float bounce, float friction )
            {
                collision_result collided;
                collided.position = surface + normal * 0.005f;
                collided.velocity = velocity;
                const float toward = dot( velocity, normal );
                if( toward < 0.0f )
                {
                    const float3 along = velocity - normal * toward;
                    collided.velocity = along * ( 1.0f - min( max( friction, 0.0f ), 1.0f ) ) - normal * ( toward * bounce );
                }
                return collided;
            }

            // Henyey-Greenstein の位相関数(球の上で積分すると 1)。cos_angle は光の進む向きと散らばる向きの cos
            NE_PARTICLES_FN float henyey_greenstein( float cos_angle, float g )
            {
                const float g2 = g * g;
                const float denominator = max( 1.0f + g2 - 2.0f * g * cos_angle, 1e-6f );
                return ( 1.0f - g2 ) * 0.0795774715f / ( denominator * sqrt( denominator ) );   // 1 / 4π
            }

            // バイトニックソート(降順): 間隔 j のステージの t 番目の組の、前の方の番号(相手は + j)
            NE_PARTICLES_FN uint bitonic_first( uint t, uint j )
            {
                return ( t & ~( j - 1u ) ) * 2u + ( t & ( j - 1u ) );
            }

            // 塊 k の中の first(列の番号)の組を入れ替えるか。(first & k) == 0 の塊は降順、そうでなければ昇順にする(最後の k = 列の長さで全体が降順)
            NE_PARTICLES_FN bool bitonic_swap( uint first_key, uint second_key, uint first, uint k )
            {
                return ( first & k ) == 0u ? first_key < second_key : first_key > second_key;
            }

            NE_PARTICLES_FN uint sort_payload( uint row, uint index )
            {
                return ( row << particle_sort_index_bits ) | index;
            }

            NE_PARTICLES_FN uint sort_row( uint payload )
            {
                return payload >> particle_sort_index_bits;
            }

            NE_PARTICLES_FN uint sort_index( uint payload )
            {
                return payload & ( ( 1u << particle_sort_index_bits ) - 1u );
            }

            // 寿命のうちの割合(0〜1)
            NE_PARTICLES_FN float life( particle p )
            {
                return p.lifetime > 0.0f ? min( p.age / p.lifetime, 1.0f ) : 1.0f;
            }

            // キー times(昇順、count 個)の間の、t での補間の位置: 前のキーの番号(.x)と割合(.y)。範囲の外は端のキー(割合 0)
            NE_PARTICLES_FN float2 curve_segment( float4 times, uint count, float t )
            {
                if( count <= 1u || t <= times.x )
                {
                    return float2( 0.0f, 0.0f );
                }
                for( uint i = 1u; i < count; ++i )
                {
                    if( t <= times[ i ] )
                    {
                        const float span = times[ i ] - times[ i - 1u ];
                        return float2( float( i - 1u ), span > 1e-6f ? ( t - times[ i - 1u ] ) / span : 1.0f );
                    }
                }
                return float2( float( count - 1u ), 0.0f );
            }

            NE_PARTICLES_FN float curve( float4 times, float4 values, uint count, float t )
            {
                const float2 at = curve_segment( times, count, t );
                const uint i = uint( at.x );
                const float next = i + 1u < count ? values[ i + 1u ] : values[ i ];
                return values[ i ] + ( next - values[ i ] ) * at.y;
            }

            NE_PARTICLES_FN float4 color_curve( particle_emitter e, float t )
            {
                const float2 at = curve_segment( e.color_times, e.color_keys, t );
                const uint i = uint( at.x );
                const float4 next = i + 1u < e.color_keys ? e.color_values[ i + 1u ] : e.color_values[ i ];
                return e.color_values[ i ] + ( next - e.color_values[ i ] ) * at.y;
            }

            // フリップブックのコマ(0〜columns × rows − 1)。寿命で 1 回か、毎秒 fps コマ(start から)で繰り返す
            NE_PARTICLES_FN uint flipbook_frame( uint columns, uint rows, bool by_time, float fps, float life_ratio, float age, uint start )
            {
                const uint frames = max( columns * rows, 1u );
                if( by_time )
                {
                    return ( uint( max( age * fps, 0.0f ) ) + start ) % frames;
                }
                return min( uint( life_ratio * float( frames ) ), frames - 1u );
            }

            // コマ frame の、板の上の位置 corner(0〜1。左上が 0)の UV(コマは左上から横へ並ぶ)
            NE_PARTICLES_FN float2 flipbook_uv( uint frame, uint columns, uint rows, float2 corner )
            {
                const uint c = max( columns, 1u );
                const uint r = max( rows, 1u );
                return float2( ( float( frame % c ) + corner.x ) / float( c ), ( float( ( frame / c ) % r ) + corner.y ) / float( r ) );
            }
        }
    }
}

#undef NE_PARTICLES_FN

#endif
