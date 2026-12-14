#pragma once

// エディタの中でアセットを変換する(取り込んだもの・新規作成したもの・起動したときにまだ変換していないもの)。
// ビルドを待たずにシーンに置ける。
//
//   asset_cooker cooker( source_root, rt.editable_assets(), texts, [ & ] { window.wake(); } );
//   shell.set_progress( cooker.status() );   // 毎フレーム: ステータスバーの進み具合
//   cooker.request( "models/box.gltf" );
//   const cook_results results = cooker.poll();   // 毎フレーム(ゲームスレッド)。アセットのパネルが一覧を直す
//
// - 専用のスレッドで 1 つずつ cook::cook_asset()。出力はデータベースのフォルダ(ビルドと同じ。キャッシュのキーも同じなので、
//   次のビルドはこの分の変換を省く)
// - 変換できたら、データベースに足し(子アセットのスケルトン・アニメーションも)、マニフェストを書き直す(次に起動したときにもある)。
//   どちらも変換のスレッドで(asset_database は同時に読んでよい)
// - 進み具合: status()(どのスレッドからでもよい)。積んだまとまりの中で終わった数・全体の数と、今のファイルの段階(cook_progress)。
//   まとまりが全部終わったら数を 0 に戻す。全体の ％ か段階が変わるたび・1 つ終わるたびに wake を呼ぶ(変換のスレッド。エディタを起こす)
// - poll() は前回から変換できたものの項目と、できなかった元ファイル。ログ(できた・できない)もそこで出す
// - 同じ元ファイルは重ねて積まない(元ファイルは変えない決まり: 変えたものは別のファイルとして取り込む)。ただし変換中のものを
//   頼まれたら(タブが設定を変えて保存し直した)、変換し終えてから積み直す。古い設定の結果は poll() に出さない(新しい結果だけ出す)
// - 環境(.hdr / .exr)は make_baker が作るものでベイクする(Windows のエディタは GPU。エディタのデバイスで、描画スレッドに記録させる)。
//   無ければ変換せず、次のビルド(ne_cook)で変換する(ログで知らせる)
// - モデルは変換の前に cook::update_model_folder() でフォルダに足りないもの(マテリアルの .nmat とメタファイルの material.<名前>、
//   画像のテクスチャ)を足し、足したものも積む(手で置いた・取り込み直したモデル。ビルドの変換は元ファイルを書かないので、ここで足す)
// - 壊すと、変換中のものが終わるのを待つ(積んだ残りは捨てる)

#include "cook_failure.h"

#include "ne/asset/asset_database.h"
#include "ne/core/types.h"
#include "ne/editor/text_catalog.h"

#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace ne::cook
{
    struct cook_progress;
    class environment_baker;
}

namespace ne::editor
{
    struct cook_status
    {
        std::size_t done = 0;    // 積んだまとまりの中で終わった数
        std::size_t total = 0;   // まとまりの数(0 なら変換していない)
        std::string source;      // 変換中の元ファイル
        std::string step;        // 今の段階(テキスト。「スケルトンとアニメーション」など。cook::cook_stage)
        float fraction = 0.0f;   // 全体の進み具合(0〜1。終わった数 + 今のファイルの進み具合)

        bool active() const noexcept { return total > 0; }
    };

    class asset_cooker final : non_copyable
    {
    public:
        // database(ランタイムのものなら runtime::editable_assets())は壊すまで生かす
        // make_baker: 環境(.hdr / .exr)をベイクするもの(cook::environment_baker)を作る(変換のスレッドで、初めて環境を変換するときに
        // 1 度)。無ければ環境は次のビルドで変換する
        using baker_factory = std::function<std::unique_ptr<cook::environment_baker>()>;
        asset_cooker( std::filesystem::path source_root, asset::asset_database& database, const text_catalog& texts,
                      std::function<void()> wake = {}, baker_factory make_baker = {} );
        ~asset_cooker();
        asset_cooker( asset_cooker&& ) = delete;
        asset_cooker& operator=( asset_cooker&& ) = delete;

        // 元ファイル(元ファイルの置き場からの相対。'/' で区切る)を積む
        // 変換される(積んだ・積んである・変換中)なら true。置き場が無い・ベイクできない環境(次のビルド)なら false
        bool request( std::string_view source );
        // 元ファイルの置き場の中で、データベースに無い元ファイルを全部積む(起動したとき)。置き場をたどるのも変換のスレッド
        void request_missing();

        cook_results poll();
        bool busy() const;
        cook_status status() const;
        // ステータスバーに出す文字(「変換中 2/5 box.gltf ― 作成 ― 42%」。変換していなければ空)
        std::string describe( const cook_status& cook_state ) const;
        void wait_idle();   // 積んだものが全部終わるまで待つ(テスト)

    private:
        struct outcome
        {
            std::string source;
            std::vector<asset::asset_entry> entries;   // 変換できたもの(元ファイルの分が先頭)。空なら error
            std::string error;
            guid id;   // できなかったときの、メタファイルの GUID
        };

        void run();
        std::vector<std::string> find_missing() const;
        outcome cook( const std::string& source );
        void complete_model_folder( const std::string& source );
        void progressed( const cook::cook_progress& progress );   // 変換のスレッド
        void request_wake();   // wake を呼ぶ(ロックを持たずに)
        float fraction_locked() const noexcept;

        std::filesystem::path m_source_root;
        asset::asset_database& m_database;
        const text_catalog& m_texts;
        std::function<void()> m_wake;
        baker_factory m_make_baker;
        std::unique_ptr<cook::environment_baker> m_baker;   // 変換のスレッドだけが使う(初めて環境を変換するときに作る)

        mutable std::mutex m_mutex;
        std::condition_variable m_signal;   // 積んだ・終わった・止める(変換のスレッドと wait_idle())
        std::deque<std::string> m_queue;
        std::string m_current;   // 変換中(無ければ空)
        bool m_current_again = false;   // 変換中に頼まれた(終わったら積み直す)
        std::vector<outcome> m_done;
        std::size_t m_finished = 0;   // まとまりの中で終わった数
        std::size_t m_total = 0;      // まとまりの数
        float m_file_fraction = 0.0f; // 今のファイルの進み具合
        std::string m_step;
        int m_shown_percent = -1;     // 前に wake を呼んだときの ％ と段階
        std::string m_shown_step;
        bool m_scan = false;       // request_missing() を頼まれた
        bool m_scanning = false;   // 置き場をたどっている
        bool m_waking = false;     // 1 つ終わったことを知らせている(wait_idle() はその後に返す)
        bool m_stop = false;
        std::thread m_thread;   // 最後に作る(上のものを使う)
    };
}
