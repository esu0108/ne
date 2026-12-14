#pragma once

// runtime に足すモジュール。フレームの流れに加わるもの(環境光、ライトプローブ、アニメーション、音、物理、ナビゲーション)はモジュールにし、
// 使うものだけを runtime_desc::modules で足す。足さないモジュールのコードは、どこからも参照されないので実行ファイルに入らない。
//
//     desc.modules = { &ne::app::environment_module::type, &ne::app::animation_module::type };
//     auto& sky = rt.module<ne::app::environment_module>().assets().load( id );
//
// モジュールは自分のコンポーネントとアセットを読む関数を、作るときに runtime::components() へ登録する(エディタがシーンを読む前に
// 要るので、シーンに保存するコンポーネントはモジュールで登録する。物理は app::physics_module、ナビゲーションは app::nav_module、
// 音は app::audio_module、アニメーションは app::animation_module)。シーンの world(物理・ナビ・音・アニメーション)もモジュールが持ち、
// 作るときに runtime::schedule() のステージへ登録する(アプリやエディタは world を作らない)。
//
// 呼ばれる時点(app::run()。どれも既定は何もしない):
//   ゲームスレッド: extract()       update() とステージの後、シーンの差分を取り出した後。パケットごとの場所に描画へ渡すものを集める
//   描画スレッド:   update_assets() 描く前。読み込みの終わったアセットを最終処理する
//                   prepare_view()  そのパケットを描くビューに入れる
//                   loading_count() 読み込み中の数(render_result::loading に足す)
//                   asset_revision() 読み込んであるアセットの値を入れた・入れ替えた回数(asset_loader::revision() の和)。
//                                    変われば全ビューを描き直す
//   ゲームスレッド: clear_scene()    runtime::clear_scene() がシーンのエンティティを全部消した後(シーンを閉じる・切り替える、
//                                    エディタの再生を止める)。シーンにつないだ状態(鳴っているボイス、障害物の穴、群衆など)を消す
//   破棄の前:       release_scene()  runtime を壊すとき、シーンより先に(シーンにつないだものを手放す)
// 同じパケットの extract() と prepare_view() は重ならない(パケットはゲームスレッドと描画スレッドが交互に使う)。

#include "ne/core/result.h"
#include "ne/core/types.h"

#include <entt/entity/fwd.hpp>

#include <memory>
#include <string_view>

namespace ne::render
{
    struct render_view;
}

namespace ne::scene
{
    struct scene_delta;
}

namespace ne::app
{
    class runtime;
    struct frame_packet;

    // ゲームスレッドで描画へ渡すものを集めるときの入力
    struct module_extract_context
    {
        const entt::registry& registry;
        const frame_packet& packet;   // アプリがこのフレームに書いたパケット
        u32 packet_index = 0;         // パケットの番号(0 〜 frame_packet_count - 1)
        scene::scene_delta& delta;    // 取り出したシーンの差分(モジュールが足してよい)
        u64 frame = 0;                // フレームの番号
        float delta_time = 0.0f;      // シーンの時計が進んだ秒数(エディタで再生していない・一時停止中は 0)
    };

    class runtime_module
    {
    public:
        virtual ~runtime_module() = default;

        virtual void extract( const module_extract_context& context ) { (void)context; }
        virtual void update_assets() {}
        virtual void prepare_view( u32 packet_index, render::render_view& view ) { (void)packet_index; (void)view; }
        virtual u32 loading_count() const { return 0; }
        virtual u64 asset_revision() const { return 0; }
        virtual void clear_scene() {}
        virtual void release_scene() {}
    };

    // モジュールの種類: 名前と作り方の組。モジュールのクラスは static const module_type type を持つ(runtime::module<T>() が引く)
    struct module_type
    {
        using create_function = result<std::unique_ptr<runtime_module>> ( * )( runtime& rt );

        std::string_view name;
        create_function create = nullptr;
    };
}
