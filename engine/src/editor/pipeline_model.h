#pragma once

// レンダーパイプラインの定義の編集(pipeline_document が使う。UI と描画から離した、定義だけの操作)。
//
// - 定義の機能はフェーズの順に並べておく(同じフェーズの中の並びが動く順)。足す・外す・動かす(フェーズも変えられる)・id を変える・種類を置き換える
//   (パラメータは捨てる)・パラメータを書く / 消す(既定の値に戻す)
// - id は英小文字・数字・_ だけで、定義の中で一意。足すときに id を渡さなければ、種類の名前の最後の語から作る(ne.tonemap → tonemap、
//   あれば tonemap_2 …)
// - editor_ で始まる id はエディタが足すもの(is_editor_feature_id()。定義には持たず、使わせない)

#include "ne/core/result.h"
#include "ne/render/render_pipeline.h"

#include "editor_pipeline.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ne::editor
{
    class pipeline_model
    {
    public:
        using entry = render::render_pipeline_desc::entry;

        pipeline_model() = default;
        explicit pipeline_model( render::render_pipeline_desc pipeline_desc );

        const render::render_pipeline_desc& desc() const noexcept { return m_desc; }
        std::string text() const { return m_desc.to_text(); }
        result<void> load( std::string_view source );   // 書き間違いがあれば前のまま

        const entry* find( std::string_view id ) const noexcept;
        std::vector<const entry*> in_phase( render::render_phase phase ) const;   // フェーズの中の並び

        // 足した機能の id を返す
        result<std::string> add( render::render_phase phase, std::string_view type, std::string_view id = {} );
        bool remove( std::string_view id );
        // phase の before の前へ(before が無いか、そのフェーズに無ければフェーズの最後)。動かしたら true
        bool move( std::string_view id, render::render_phase phase, std::optional<std::string_view> before = std::nullopt );
        bool move_up( std::string_view id );     // フェーズの中で 1 つ前へ
        bool move_down( std::string_view id );   // フェーズの中で 1 つ後へ
        result<void> rename( std::string_view id, std::string_view new_id );
        result<void> replace( std::string_view id, std::string_view type );
        bool set_parameter( std::string_view id, std::string_view name, std::string_view value );   // 同じなら false
        bool reset_parameter( std::string_view id, std::string_view name );                         // 書いていなければ false
        std::optional<std::string> parameter( std::string_view id, std::string_view name ) const;   // 書いてある値

        std::string unique_id( std::string_view type ) const;
        static bool valid_id( std::string_view id ) noexcept;   // 英小文字・数字・_ だけで、editor_ で始めない

    private:
        entry* find_mutable( std::string_view id ) noexcept;
        void sort();   // フェーズの順に(同じフェーズの中は今の並びのまま)

        render::render_pipeline_desc m_desc;
    };
}
