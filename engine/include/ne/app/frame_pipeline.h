#pragma once

// 3 段のフレームパイプライン: ゲームがフレーム N、描画がフレーム N-1、GPU がフレーム N-2 を並行して処理する。
//
//   メインスレッド : Win32 のメッセージ処理だけを行う(ウィンドウのドラッグ・リサイズ中も他の段は止まらない)
//   ゲームスレッド : game( frame, packet ) で system を更新し、描画に渡すもの(差分、カメラなど)を packet 番目の
//                    フレームパケットに書く
//   描画スレッド   : render( frame, packet ) でパケットを受け取り、rhi のコマンドを記録して提出する
//                    (rhi はこのスレッドだけが使う。GPU は rhi のフレームのフェンスで最大2フレーム遅れて追いかける)
//
// フレームパケットは frame_packet_count(2)個を順番に使う。packet 番目のパケットは、ゲームが書いている間は
// 描画が読まず、描画が読み終わるまでゲームは次に書かない(ロックはパケットの受け渡しのときだけ)。
//
// ゲームスレッドと描画スレッドはジョブシステムの外部スレッドとして登録されるので、どちらからも parallel_for() を
// 呼べる(ジョブシステムは external_threads を 2 以上にして作ること)。

#include "ne/core/function_ref.h"
#include "ne/core/types.h"
#include "ne/job/job.h"

namespace ne::app
{
    inline constexpr u32 frame_packet_count = 2;

    struct frame_pipeline_callbacks
    {
        // ゲームスレッド。false を返すと、そのフレームのパケットは描画に渡さずに停止する
        function_ref<bool( u64 frame, u32 packet )> game;

        // 描画スレッド。ゲームが書き終えたパケットを、フレームの順に1つずつ処理する
        function_ref<void( u64 frame, u32 packet )> render;

        // メインスレッド。メッセージを処理するたびに呼ぶ。false を返すと停止を要求する(ウィンドウを閉じたときなど)
        function_ref<bool()> main;
    };

    // パイプラインを動かし、停止するまで戻らない(呼んだスレッドがメインスレッドになる)。
    // 停止の要求後、描画スレッドは書き終わったパケットを処理し終えてから終わる。
    // 戻った時点で両スレッドは終了しており、そこで作られたものはメインスレッドから安全に破棄できる
    void run_frame_pipeline( job::scheduler& jobs, const frame_pipeline_callbacks& callbacks );
}
