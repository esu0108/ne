#pragma once

// ランチャーの下の出力とビルド: 状態(待機中・ビルド中・完了・失敗)、ninja の [n/m] から求めた進み具合、警告とエラーの数(押すと
// それだけを出す。もう一度押すと全部)、コピー(見えている行)、ログ(色分け。build_log.h。見えている行だけを作る ui::virtual_list)。
// ビルドは別のスレッドで動かし(build_job)、止められる。起動したゲームとエディタは待たない。
//
// - 出力はプロジェクト一覧のページだけに出す(set_visible())。ほかのページにいる間に終わった結果は、左の帯の点に残す(見るまで)
// - 1 フレームの順: update()(出力を引き取る)→ interaction::process() → process() → refresh() → document::update()

#include "ne/project/build.h"
#include "ne/project/project.h"

#include "build_log.h"
#include "launcher_view.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ne::ui
{
    class virtual_list;
}

namespace launcher
{
    // 別のスレッドのビルド(project::background_build。テストでは代わりのもの)
    class build_job
    {
    public:
        virtual ~build_job() = default;
        virtual bool finished() const noexcept = 0;
        virtual bool succeeded() const noexcept = 0;   // finished() の後に意味がある
        virtual void stop() = 0;
        virtual std::vector<std::string> take_output() = 0;   // 前に引き取った後に届いた行
    };

    // target をビルドし、成功したら after を起動する(project::background_build。texts は出力に足す行と cl の出力の言語)
    std::unique_ptr<build_job> start_background_build( const ne::project::project_info& target, ne::project::configuration config,
                                                       std::optional<ne::project::executable_kind> after, const ne::project::messages& texts );

    class build_output final : ne::non_copyable
    {
    public:
        // copy_text: 見えている行をクリップボードへ(書けたら true)
        build_output( const page_context& context, std::function<bool( std::string_view )> copy_text );
        ~build_output();

        void start( std::unique_ptr<build_job> build, std::string name );   // 前のもの(終わっている)は壊す。name は「space_shooter(Debug)」
        bool building() const noexcept { return m_job && !m_job->finished(); }

        void update( float delta_time );   // 出力を引き取って数え、進み具合を読む。終わっていたら結果の行に色を付ける
        void process();                    // 止める・消す・絞り込み・コピー
        void refresh();                    // 下の帯と左の帯の点を今の状態に
        void update_list( ne::ui::node focus );
        void set_visible( bool visible );  // プロジェクト一覧のページにいるか
        void push( std::string text, log_kind kind );

        // 調べる用
        ne::u32 warnings() const noexcept { return m_warnings; }
        ne::u32 errors() const noexcept { return m_errors; }
        const build_log& log() const noexcept { return m_log; }
        bool result_unseen() const noexcept { return m_result_unseen; }
        ne::ui::node node( std::string_view id ) const { return m_context.view.find( id ); }

    private:
        void apply( const list_change& change );

        page_context m_context;
        std::function<bool( std::string_view )> m_copy_text;
        build_log m_log;
        std::unique_ptr<ne::ui::virtual_list> m_list;
        std::unique_ptr<build_job> m_job;
        ne::ui::node m_output, m_divider, m_nav_status;
        ne::ui::node m_status_dot, m_status, m_progress, m_progress_fill, m_progress_label, m_stop, m_clear, m_empty;
        ne::ui::node m_warning_filter, m_warning_count, m_error_filter, m_error_count, m_copy, m_copy_label;
        std::optional<ne::project::build_progress> m_progress_value;
        std::string m_name;
        std::string m_result;    // 終わったビルドの結果の行
        ne::u32 m_warnings = 0;
        ne::u32 m_errors = 0;
        float m_copied_left = 0.0f;   // 「コピーしました」を出す残りの秒
        bool m_stopping = false;
        bool m_reported = false;
        bool m_visible = true;
        bool m_result_unseen = false;   // ほかのページにいる間に終わった結果を、まだ見ていない
    };
}
