#pragma once

// 編集しているレンダーパイプラインを、シーンとゲームのパネルに映す(document_support が 1 つ持ち、pipeline_document が使う)。
//
// - 映す定義は 1 つ: 映している券(client。最後に show() したもの)のもの、無ければ base(ランタイム設定のパイプライン)。
//   シーンのパネルには scene_pipeline() で
//   ツールの機能を足した定義を、ゲームのパネルにはそのまま。定義を変えたら両方を作り直し(app::pipeline_rebuild)、パラメータだけなら
//   両方に set_parameter(app::pipeline_parameter)
// - 券は connect() で受け取る。映している券が hide() するか壊れたら base に戻す。set_base(): ランタイム設定の .nrp が替わった・
//   保存した(どの券も映していなければすぐ映す)
// - レポート(app::pipeline_report。report_index のパイプライン。エディタはゲームのパネル): request_report() で次のパケットに頼み
//   (描かずに返る)、届いたら report() と revision()。作り直した後は自分で頼む。measure() は GPU の時間を測る(描画スレッドがその
//   パネルを数フレーム描いてから返す。パネルが見えていること。届くまで measuring())
// - パケットの番号: 頼み(作り直し・パラメータ・レポート)はパケットに入れた順に描画スレッドが掛ける。next_packet() は次に出すパケットの
//   番号、report_packet() は今のレポートを頼んだパケットの番号(その番号までに出した頼みは、レポートに出ている)
//
//   pipeline_preview::client client = preview.connect();
//   client.show( text );                          // この定義を映す
//   client.set_parameter( "tonemap", "mode", "aces" );
//   // 毎フレーム(editor_app): パケットに頼みを入れ、届いた結果を受け取る
//   preview.exchange( frame.packet, frame.pipeline_reports );

#include "ne/app/application.h"
#include "ne/core/result.h"

#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne::editor
{
    struct pipeline_preview_desc
    {
        std::string base;   // ランタイム設定のパイプラインの定義(今パネルに映っているもの)
        std::function<result<std::string>( std::string_view )> scene_pipeline;   // ゲームの定義 → シーンのパネルの定義(空なら同じ)
        u32 scene_index = 0;   // runtime_desc::view_pipelines の番号
        u32 game_index = 1;
        u32 report_index = 0;  // レポートを頼み、GPU 時間を測るビューのパイプライン(scene_index か game_index)
    };

    class pipeline_preview final : non_copyable
    {
    public:
        // 映す側の券(pipeline_preview より先に壊す)
        class client final : non_copyable
        {
        public:
            client() = default;
            client( client&& other ) noexcept;
            client& operator=( client&& other ) noexcept;
            ~client();

            void show( std::string_view text );   // この定義を映す(この券が映す側になる。レポートも頼む)
            void set_parameter( std::string_view id, std::string_view name, std::string_view value );   // 映しているときだけ渡す
            bool showing() const noexcept;
            void request_report();
            void measure();                       // GPU の時間を測る
            bool measuring() const noexcept;      // 測る頼みのレポートがまだ届いていない
            void hide();                          // 映すのをやめる(映していれば base に戻す。券は返さない)
            void set_base( std::string_view text );   // base を替える(保存したタブがランタイム設定のもの)
            const app::pipeline_report* report() const noexcept;   // 映しているときのレポート
            u64 revision() const noexcept;
            u64 report_packet() const noexcept;
            u64 next_packet() const noexcept;

        private:
            friend class pipeline_preview;
            client( pipeline_preview& preview, u32 id ) noexcept : m_preview( &preview ), m_id( id ) {}
            void release() noexcept;

            pipeline_preview* m_preview = nullptr;
            u32 m_id = 0;
        };

        explicit pipeline_preview( pipeline_preview_desc desc );

        client connect() { return client( *this, ++m_next_client ); }

        const std::string& base() const noexcept { return m_base; }
        const std::string& shown() const noexcept { return m_shown; }   // 今映している定義
        bool idle() const noexcept { return m_owner == 0; }             // どの券も映していない(base を映している)
        void set_base( std::string_view text );

        void request_report() noexcept { m_report_wanted = true; }
        void measure() noexcept { m_measure_wanted = true; }
        bool measuring() const noexcept { return m_measure_wanted || m_measure_tag.has_value(); }
        const app::pipeline_report* report() const noexcept { return m_report ? &*m_report : nullptr; }
        u64 revision() const noexcept { return m_revision; }
        u64 report_packet() const noexcept { return m_report_packet; }
        u64 next_packet() const noexcept { return m_packet + 1; }

        void exchange( app::frame_packet& packet, std::span<const app::pipeline_report> reports );

    private:
        void show( u32 owner, std::string_view text );
        void set_parameter( u32 owner, std::string_view id, std::string_view name, std::string_view value );
        void stop( u32 owner );   // その券が映していれば base に戻す
        void apply( std::string_view text );

        std::function<result<std::string>( std::string_view )> m_scene_pipeline;
        u32 m_scene_index;
        u32 m_game_index;
        u32 m_report_index;
        std::string m_base;
        std::string m_shown;
        u32 m_owner = 0;   // 映している券(0 は無し)
        u32 m_next_client = 0;
        std::vector<app::pipeline_rebuild> m_rebuilds;
        std::vector<app::pipeline_parameter> m_parameters;
        bool m_report_wanted = false;
        bool m_measure_wanted = false;
        std::optional<u64> m_measure_tag;   // 測る頼みを出したパケット(届くまで)
        std::optional<app::pipeline_report> m_report;
        u64 m_revision = 0;
        u64 m_packet = 0;            // 出したパケットの数
        u64 m_report_packet = 0;
    };
}
