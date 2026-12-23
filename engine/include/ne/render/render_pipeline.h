#pragma once

// レンダーパイプライン: 「どの render_feature を、どのフェーズに、どの順で、どの設定で使うか」の定義と、その実体。
//
// - render_pipeline_desc は保存・読み込みできるデータ(エディタで編集する)。1 行が1つの機能:
//       <フェーズ> <id> <種類> [<パラメータ>=<値> ...]
//       例: "output tonemap ne.tonemap mode=neutral bloom_strength=0.05"
//   '#' から行末まではコメント。
// - 種類の名前は feature_registry に登録した作り方で実体にする。使う機能だけを登録する(ne/render/builtin_features.h)。
// - 置き換えは replace( id, 種類 )。組み込みの機能も同じ仕組みで差し替えられる。
// - パラメータは render_feature::parameters() が並べたもの。定義に残るのは、明示的に設定したものだけ。
//
// render_pipeline は描画スレッドから使う。

#include "ne/core/result.h"
#include "ne/render/render_feature.h"

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ne::render
{
    struct render_pipeline_desc
    {
        struct parameter_setting
        {
            std::string name;
            std::string value;
        };
        struct entry
        {
            render_phase phase = render_phase::opaque;
            std::string id;     // 機能の id(構成の中で一意。置き換えるときに指す)
            std::string type;   // 機能の種類の名前(feature_registry に登録した名前)
            std::vector<parameter_setting> parameters;
        };
        std::vector<entry> entries;

        std::string to_text() const;
        static result<render_pipeline_desc> parse( std::string_view text );
    };

    // 機能とパラメータの説明(エディタが描画スレッドから受け取る。render_pipeline::describe())
    struct feature_parameter_info
    {
        std::string name;
        parameter_type type = parameter_type::real;
        double min = 0.0;
        double max = 0.0;
        std::vector<std::string> choices;   // parameter_type::choice のときの選択肢
        std::string value;                  // 今の値(文字。parameter::to_text())
        bool set = false;                   // 定義に書いてある(既定の値のままでない)
        friend bool operator==( const feature_parameter_info&, const feature_parameter_info& ) = default;
    };

    struct feature_info
    {
        render_phase phase = render_phase::opaque;
        std::string id;
        std::string type;
        std::vector<feature_parameter_info> parameters;
        friend bool operator==( const feature_info&, const feature_info& ) = default;
    };

    // 機能の種類: 名前と作り方と置けるフェーズの組。組み込みの機能は ne/render/builtin_features.h、UI は ne/ui/render_feature.h。
    // 登録した種類だけが実行ファイルに入る(登録しない機能のコードは、どこからも参照されない)。
    // phases は置けるフェーズ(エディタはそのフェーズの「＋」にだけ出す。ほかのフェーズに置くとパイプラインを作るときに警告する)
    struct feature_type
    {
        using create_function = result<std::unique_ptr<render_feature>> ( * )( const feature_context& );

        std::string_view name;   // 定義に書く種類の名前(例: "ne.lighting")
        create_function create = nullptr;
        render_phase_set phases = render_phase_set::all();
    };

    // 登録した種類の名前と置けるフェーズ(エディタ向け。app::pipeline_report::types)
    struct feature_type_info
    {
        std::string name;
        render_phase_set phases = render_phase_set::all();
        friend bool operator==( const feature_type_info&, const feature_type_info& ) = default;
    };

    // 機能の種類の名前 → 作り方と置けるフェーズ
    class feature_registry final
    {
    public:
        using factory = std::function<result<std::unique_ptr<render_feature>>( const feature_context& )>;

        // 同じ名前なら作り方とフェーズを置き換える。フェーズを省くとどのフェーズにも置ける
        void add( std::string type, factory factory_fn, render_phase_set allowed = render_phase_set::all() );
        void add( const feature_type& type );
        bool contains( std::string_view type ) const noexcept;
        result<std::unique_ptr<render_feature>> create( std::string_view type, const feature_context& context ) const;
        std::vector<std::string> types() const;
        std::vector<feature_type_info> type_infos() const;
        render_phase_set phases( std::string_view type ) const noexcept;   // その種類を置けるフェーズ(登録していなければどのフェーズでも)

    private:
        struct item
        {
            std::string type;
            factory create;
            render_phase_set phases;
        };
        std::vector<item> m_items;
    };

    class render_pipeline final : non_copyable
    {
    public:
        static result<std::unique_ptr<render_pipeline>> create( const render_pipeline_desc& pipeline_desc,
                                                                const feature_registry& registry,
                                                                const feature_context& context );

        // 機能を追加する(同じ id があれば失敗)。同じフェーズの中では最後に入る
        result<void> add( render_phase phase, std::string_view id, std::string_view type );
        // id の機能を、別の種類の機能に置き換える(パラメータは新しい機能の既定値になる)
        result<void> replace( std::string_view id, std::string_view type );
        // コードで作った機能を、定義に載らない形で差し込む(id が同じなら置き換え。describe() には種類 code_type で出る)
        static constexpr std::string_view code_type = "(code)";
        void set( render_phase phase, std::string_view id, std::unique_ptr<render_feature> feature );
        bool remove( std::string_view id );

        // id の機能のパラメータを文字列で設定する(定義にも残る)
        result<void> set_parameter( std::string_view id, std::string_view name, std::string_view value );
        // id の機能のパラメータの一覧(エディタ向け。直接書き換えた値は定義に残らない)。id が無ければ空
        parameter_list parameters( std::string_view id );

        render_feature* find( std::string_view id ) noexcept;
        bool has_phase( render_phase phase ) const noexcept;   // そのフェーズの機能が 1 つ以上ある
        bool has_type( std::string_view type ) const noexcept;  // その種類の機能がある
        const render_pipeline_desc& desc() const noexcept { return m_desc; }
        // 機能をフェーズの順に、パラメータの今の値と範囲を付けて(エディタ向け。set() で差し込んだ機能も入る)
        std::vector<feature_info> describe();

        // フェーズの順に、各機能の prepare_view() を呼ぶ
        void prepare_view( render_view& view );

        // フェーズの順に、各機能の build() を呼ぶ(グラフのスコープに id を設定する)。opaque の最初の機能の前に、opaque の機能の
        // build_depth()(デプスプリパス)を登録順に呼ぶ
        void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view );
        void publish( view_outputs& outputs );
        void publish_frame( view_outputs& outputs );   // すべての機能の publish_frame() を呼ぶ
        bool waiting() const;                          // どれかの機能が待っている(waiting())

    private:
        render_pipeline( const feature_registry& registry, const feature_context& context )
            : m_registry( registry ), m_context( context )
        {
        }

        struct slot
        {
            render_phase phase;
            std::string id;
            std::string type;
            std::unique_ptr<render_feature> feature;
            std::vector<render_pipeline_desc::parameter_setting> parameters;
        };
        slot* find_slot( std::string_view id ) noexcept;
        void warn_phase( render_phase phase, std::string_view id, std::string_view type ) const;   // 置けないフェーズならログに警告
        void rebuild_desc();

        const feature_registry& m_registry;
        feature_context m_context;
        std::vector<slot> m_slots;
        render_pipeline_desc m_desc;
    };
}
