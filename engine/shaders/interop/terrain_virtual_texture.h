// 地形の見た目をためて使い回す仕組み(RVT。ne.terrain。説明は ne/terrain/render_features.h)。C++ とシェーダーが同じ定義を使う。
//
// - レベル L(0 〜 levels − 1)のテクセルの大きさは texel × 2^L。1 ページは page_texels × page_texels テクセル
// - ページの番号は、ワールドの x, z をページの大きさで割って切り捨てたものに page_bias を足した uint(負の座標も扱う)
// - レベルごとに table_size × table_size のページ表。カメラの周りの窓(window: 一番小さいページの番号)のページだけを持ち、
//   ページ p は表の (p & (table_size − 1)) に入る(窓がずれても、窓に残ったページの場所は変わらない)
// - 表の 1 つ(entry): 0 なら空。そうでなければ (枠の番号 + 1) | ページの番号の上位(table_size で割った値の下位 10 ビット)。
//   上位を比べ、同じ場所に入った前の窓のページと見分ける
// - ページの中身は、枠(slot)ごとに縁 border テクセルを足した slot_texels × slot_texels を、アトラスに slots_x 個ずつ並べる
#ifndef NE_INTEROP_TERRAIN_VIRTUAL_TEXTURE_H
#define NE_INTEROP_TERRAIN_VIRTUAL_TEXTURE_H

#include "ne/interop/types.h"

#ifdef __HLSL_VERSION
#define NE_TERRAIN_VT_FN
#else
#define NE_TERRAIN_VT_FN inline
#include <cmath>
#endif

namespace ne
{
    namespace shader
    {
        namespace terrain_vt
        {
#ifndef __HLSL_VERSION
            using glm::floor;
            inline float exp2( float x ) { return std::exp2( x ); }
#endif

            static const uint page_texels = 128;                         // 1 ページの一辺(テクセル)
            static const uint border = 4;                                // 枠の縁(テクセル。フィルタが隣のページを読まない)
            static const uint slot_texels = page_texels + border * 2u;   // 枠の一辺
            static const uint table_size = 64;                           // 1 レベルの表の一辺(ページ)
            static const uint table_entries = table_size * table_size;
            static const uint max_levels = 14;
            static const uint max_slots = 4095;                          // 枠の数の上限(表の下位 12 ビット)
            static const uint page_bias = 32768;                         // ページの番号に足す値(table_size の倍数)
            static const uint group = 8;                                 // ページを作るコンピュートのグループの一辺
            static const uint list_group = 64;                           // 表・枠を 1 つずつ見るコンピュートのグループ
            static const uint max_far_covers = 2;                        // ためる遠くの森の色の覆いの数
            static const uint request_words = max_levels * table_entries / 32u;   // ページの要求(1 ビット = 表の 1 つ)

            // ne.terrain のフレームの定数(terrain_frame::vt)。table が invalid_index なら使わない(遠景の層、プリパスなし)
            struct frame
            {
                uint table;          // 表(g_buffers。レベルの順に table_entries 個ずつ)
                uint color;          // アトラス(g_textures): rgb = √(草地でない所の色 ÷ 2)、a = 草地の重み
                uint tint;           // rgb = 草地の色に掛ける倍率 ÷ 2、a = 葉の立つ割合
                uint normal;         // r10g10b10a2: rg = 法線(上向きの半球の八面体)、b = 粗さ
                uint surface;        // r = AO、g = specular、b = patch の割合、a = 遠くの森の覆い 0
                uint vary;           // rgb = ムラの倍率 ÷ 2、a = 遠くの森の覆い 1
                uint levels;
                uint slots_x;        // アトラスの横に並ぶ枠の数
                float texel;         // レベル 0 のテクセルの大きさ(メートル)
                float atlas_inverse; // 1 ÷ アトラスの一辺(テクセル)
                uint far_covers;     // 遠くの森の色の覆いの番号(下位 8 ビットが 0、次の 8 ビットが 1。0xFF なら無し)
                uint jobs;           // ページを作る仕事(bake が読む。g_buffers)
                uint4 padding;
                uint4 windows[ max_levels / 2u ];   // レベル L の窓は windows[ L / 2 ] の xy(L が偶数)か zw(奇数)
            };
            NE_SHADER_SIZE( frame, 64 + 112 );

            // ページを作る仕事(g_buffers。assign が書き、bake が読む)
            struct job
            {
                uint slot;
                uint level;
                uint2 page;
            };
            NE_SHADER_SIZE( job, 16 );

            // 枠の作り直しのフラグ(slot_state::flags。地形の書き換えた所の表 dirty の値も同じ)
            static const uint stale_now = 1u;    // 地形・マスの塗り・覆いを書き換えた: すぐ作り直す(要るページの次)
            static const uint stale_slow = 2u;   // 水の計算で水際が見た目に出るだけ動いた: 1 フレーム refresh ページずつ順に作り直す

            // 枠(g_buffers。32 バイト)
            struct slot_state
            {
                uint entry;   // 表に書いた値(0 なら空き)
                uint index;   // 表の場所(レベル × table_entries + 表の中の場所)
                uint used;    // 最後に要ると言われたフレーム
                uint flags;   // 作り直しのフラグ(stale_*)
                uint2 page;   // 入っているページ
                uint level;
                uint padding;
            };
            NE_SHADER_SIZE( slot_state, 32 );

            // 表と枠を管理するコンピュート(clear・begin・parents・mark・invalidate・victims・assign)の定数(b1)。
            // バッファは UAV: u0 表、u1 枠、u2 ページの要求、u3 レベルごとの要るページ、u4 使える枠と作り直す枠、u5 仕事
            struct update
            {
                uint levels;
                uint slot_count;
                uint frame;          // フレームの番号(1 から)
                uint keep;           // この数のフレームのあいだ要ると言われなかった枠を使い回す
                uint budget;         // 1 フレームに作るページの数の上限
                uint pin_level;      // このレベルから上は、地形の範囲のページをいつも置く
                float texel;
                uint refresh;        // 1 フレームに作り直す、水際の動いているページの数の上限
                float2 terrain_min;  // 地形の範囲(ワールドの x, z)
                float2 terrain_max;
                // 書き換えた所の表(invalidate)。地形の格子をタイル(dirty_tile メートル四方)に分け、1 バイトずつ stale_* を入れたもの
                uint dirty;          // g_buffers の番号(無ければ invalid_index)
                uint dirty_tiles_x;  // 行のバイト数は 4 の倍数に切り上げ
                uint dirty_tiles_z;
                float dirty_tile;
                float2 dirty_origin;
                uint2 padding;
                uint4 dirty_bounds;  // 書き換えたタイルを囲む範囲(x0, z0, x1, z1。x1・z1 は含まない)
                uint4 windows[ max_levels / 2u ];
            };
            NE_SHADER_SIZE( update, 96 + 112 );

            // レベル level のページの一辺(メートル)
            NE_TERRAIN_VT_FN float page_size( float texel, uint level )
            {
                return texel * exp2( float( level ) ) * float( page_texels );
            }

            // ワールドの x, z の入っているページの番号
            NE_TERRAIN_VT_FN uint2 page_of( float2 xz, float texel, uint level )
            {
                const float2 p = floor( xz / page_size( texel, level ) ) + float( page_bias );
                return uint2( uint( p.x < 0.0f ? 0.0f : p.x ), uint( p.y < 0.0f ? 0.0f : p.y ) );
            }

            // ページ page を含む、1 つ粗いレベルのページの番号
            NE_TERRAIN_VT_FN uint2 parent_page( uint2 page )
            {
                return uint2( ( page.x + page_bias ) >> 1u, ( page.y + page_bias ) >> 1u );
            }

            // カメラの x, z を真ん中にした窓(一番小さいページの番号)
            NE_TERRAIN_VT_FN uint2 window_of( float2 camera, float texel, uint level )
            {
                return page_of( camera, texel, level ) - uint2( table_size / 2u, table_size / 2u );
            }

            NE_TERRAIN_VT_FN bool in_window( uint2 page, uint2 window )
            {
                return page.x - window.x < table_size && page.y - window.y < table_size;
            }

            // ページの表の中の場所(レベルの先頭から)
            NE_TERRAIN_VT_FN uint table_place( uint2 page )
            {
                return ( page.y & ( table_size - 1u ) ) * table_size + ( page.x & ( table_size - 1u ) );
            }

            // 表の中の場所 place に入る、窓 window の中のページ
            NE_TERRAIN_VT_FN uint2 page_at( uint place, uint2 window )
            {
                const uint mask = table_size - 1u;
                const uint2 t = uint2( place & mask, place / table_size );
                return window + uint2( ( t.x - window.x ) & mask, ( t.y - window.y ) & mask );
            }

            // ページの番号の上位(table_size で割った値の下位 10 ビットずつ)
            NE_TERRAIN_VT_FN uint page_tag( uint2 page )
            {
                return ( ( page.x / table_size ) & 1023u ) | ( ( ( page.y / table_size ) & 1023u ) << 10u );
            }

            NE_TERRAIN_VT_FN uint make_entry( uint slot, uint2 page )
            {
                return ( slot + 1u ) | ( page_tag( page ) << 12u );
            }

            // 表の値が page のものなら、その枠の番号。違えば max_slots(枠の番号にならない値)
            NE_TERRAIN_VT_FN uint entry_slot( uint entry, uint2 page )
            {
                const uint slot = entry & 0xFFFu;
                return slot != 0u && ( entry >> 12u ) == page_tag( page ) ? slot - 1u : max_slots;
            }

            NE_TERRAIN_VT_FN uint2 window_at( const uint4 windows[ max_levels / 2u ], uint level )
            {
                const uint4 w = windows[ level / 2u ];
                return ( level & 1u ) != 0u ? uint2( w.z, w.w ) : uint2( w.x, w.y );
            }

            // 要求 index(レベル × table_entries + 表の中の場所)のページを含む、粗いレベルのページを全部要求する。
            // 1 つ粗いレベルの窓は細かいレベルの窓を含むので、親はいつも窓の中にある。
            // 途中で要求済みのページに着いたら止まる: その先は、そのページから始めた呼び出しか、そのページを要求した呼び出しがたどる
            // (だから、要求のあるページ全部について呼ぶ)。
            // Marks が持つもの: bool mark( uint index ): 要求し、前から要求されていたかを返す
            template <typename Marks>
            NE_TERRAIN_VT_FN void mark_parents( Marks marks, uint index, uint levels, const uint4 windows[ max_levels / 2u ] )
            {
                const uint level = index / table_entries;
                uint2 page = page_at( index % table_entries, window_at( windows, level ) );
                for( uint l = level + 1u; l < levels; ++l )
                {
                    page = parent_page( page );
                    if( marks.mark( l * table_entries + table_place( page ) ) )
                    {
                        break;
                    }
                }
            }
        }
    }
}

#endif
