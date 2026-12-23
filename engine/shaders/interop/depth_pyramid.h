// depth_pyramid.hlsl と、深度のピラミッドを作る機能(ne.reflections)が共有する定義。
// 段の大きさと受け持ちは ne/interop/screen_trace.h(level 1〜。テクスチャの mip m が level m + 1)
#ifndef NE_INTEROP_DEPTH_PYRAMID_H
#define NE_INTEROP_DEPTH_PYRAMID_H

#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        static const uint depth_pyramid_group_size = 8;        // 8x8 スレッド。1 スレッドが読む段の 2x2 から 1 セルを作る
        static const uint depth_pyramid_levels_per_pass = 4;   // 1 回のディスパッチで書く段(グループの中で 8x8 → 1x1)

        // ルート定数(b0)。書く段は u0〜u3、2 回目からの読む段は u4
        struct depth_pyramid_constants
        {
            uint source;          // 1 回目: scene_depth のバインドレス番号。2 回目から: invalid_index(u4 を読む)
            uint source_width;    // 読む段の大きさ
            uint source_height;
            uint levels;          // このディスパッチで書く段の数(1〜depth_pyramid_levels_per_pass)
            uint farthest;        // 0: セルの一番手前(reversed-Z なので最大)、1: 一番奥(最小。隠れているかを調べる)
            uint padding0;
            uint padding1;
            uint padding2;
        };
        NE_SHADER_SIZE( depth_pyramid_constants, 32 );
    }
}

#endif
