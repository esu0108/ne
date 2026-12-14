#pragma once

// GPU パーティクルの設定の列挙型(scene::particle_emitter のフィールド。描画は render::particle_settings で同じ型を使う)

#include "ne/core/types.h"

namespace ne::scene
{
    enum class particle_shape : u8
    {
        point,    // 原点から全方向に出す
        sphere,   // 半径 radius の球の中から外向きに出す
        cone,     // 半径 radius の円盤(XZ)から、+Y の周り半角 angle の中
        box,      // 大きさ box_size のボックスの中から +Y に出す
    };

    enum class particle_blend : u8
    {
        additive,   // 加算する(炎・火花など)
        alpha,      // アルファで混ぜる(煙など。ビューごとに奥から並べて描く)
    };

    // フリップブック(テクスチャを縦横に分けたコマ)の進め方
    enum class particle_flipbook_mode : u8
    {
        over_life,   // 寿命の間に全コマを 1 回通す
        fps,         // 毎秒 flipbook_fps コマで繰り返す
    };

    // パーティクルが深度バッファの面に当たったとき
    enum class particle_collision : u8
    {
        none,     // 当たらない
        bounce,   // 跳ね返る(bounce・friction を使う)
        kill,     // 消える
    };

    // パーティクルを動かす空間
    enum class particle_space : u8
    {
        world,   // ワールドで動かす(出した後はエミッターに付いて行かない)
        local,   // エミッターに付いて行く(位置・速度はエミッターの空間。拡大・縮小も掛かる)
    };

    inline constexpr u32 max_particle_curve_keys = 4;   // 色・大きさのキーのうち使う数の上限(time の順に先頭から)
}
