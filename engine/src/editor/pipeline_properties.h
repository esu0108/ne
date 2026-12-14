#pragma once

// レンダーパイプラインのタブの右の列(pipeline_document が作る): 選んだ機能の id・種類・フェーズ・パラメータ・削除。
//
// - 定義は変えない。操作は頼み(requests())にして pipeline_document が定義に掛ける
// - show() は毎フレーム: 機能(定義の行)と、その説明(種類・パラメータの型・範囲・今の値。無ければ読み込み中)と、選べる種類。
//   機能・種類・フェーズ・パラメータの並び(名前・型・範囲・選択肢)・選べる種類が変わったときだけ作り直し、ほかは値だけ書き換える
//   (操作しているウィジェットはそのまま)
// - id の入力フィールドは Enter か外を押すと rename。種類のドロップダウンは replace、フェーズは set_phase(フェーズの最後へ)
// - パラメータ: bool はチェック、整数・小数は数のフィールド、選択肢はドロップダウン、色は R G B。定義に書いてある値の行はマーク(pl-set)。
//   右クリックで「既定に戻す」(書いてあるときだけ)

#include "ne/editor/text_catalog.h"
#include "ne/render/render_pipeline.h"
#include "ne/ui/context_menu.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/style_sheet.h"
#include "ne/ui/text_field.h"
#include "ne/ui/widgets.h"

#include "field_commit.h"
#include "pipeline_model.h"
#include "shared_style_sheet.h"

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne::ui
{
    class clipboard;
}

namespace ne::editor
{
    enum class properties_request_kind : u8
    {
        rename,            // value: 新しい id
        replace,           // value: 新しい種類
        set_phase,         // phase の最後へ
        set_parameter,     // name に value
        reset_parameter,   // name を既定に
        remove,
    };

    struct properties_request
    {
        properties_request_kind kind = properties_request_kind::rename;
        std::string id;     // 機能
        std::string name;   // パラメータ
        std::string value;
        render::render_phase phase = render::render_phase::opaque;
    };

    class pipeline_properties final : non_copyable
    {
    public:
        pipeline_properties( ui::document& doc, ui::interaction& input, ui::ui_root& root, ui::clipboard* clipboard, ui::node parent,
                             const text_catalog& texts );
        ~pipeline_properties();
        pipeline_properties( pipeline_properties&& ) = delete;
        pipeline_properties& operator=( pipeline_properties&& ) = delete;

        // types は足せる種類と置けるフェーズ(種類のドロップダウンは今のフェーズに置ける種類だけ、フェーズのドロップダウンはその種類を置けるフェーズだけ)
        void show( const pipeline_model::entry* entry, const render::feature_info* info, std::span<const render::feature_type_info> types );
        void process();
        std::span<const properties_request> requests() const noexcept { return m_requests; }
        bool typing() const noexcept { return m_id_field && m_id_field->focused(); }
        bool interacting() const;   // 数のフィールドをドラッグ・入力している(元に戻すでまとめる)
        u32 rebuilds() const noexcept { return m_rebuilds; }   // 作り直した回数(テスト用)

        // 調べる・テスト用
        static std::string_view style_text() noexcept;
        ui::node parameter_row( std::string_view name ) const noexcept;
        ui::node parameter_control( std::string_view name, std::size_t index = 0 ) const noexcept;   // チェック・数のフィールド(色は 0〜2)・ドロップダウン
        bool marked( std::string_view name ) const;
        ui::text_field* id_field() noexcept { return m_id_field.get(); }
        ui::node remove_button() const noexcept { return m_remove; }
        std::span<const std::string> type_items() const noexcept { return m_type_items; }
        std::span<const render::render_phase> phase_items() const noexcept { return m_phase_items; }
        ui::node phase_warning() const noexcept { return m_phase_warning; }   // 置けないフェーズにあるときの注意(無ければ無効)
        ui::context_menu& menu() noexcept { return m_menu; }

    private:
        struct parameter_editor
        {
            render::feature_parameter_info shape;   // 名前・型・範囲・選択肢(値は使わない)
            ui::node row;
            std::unique_ptr<ui::checkbox> check;
            std::vector<std::unique_ptr<ui::number_field>> numbers;
            std::unique_ptr<ui::dropdown> choice;
            bool busy() const;
        };
        // 作り直すかを決める形
        struct layout_key
        {
            std::string id;
            std::string type;
            render::render_phase phase = render::render_phase::opaque;
            bool described = false;
            std::vector<render::feature_parameter_info> parameters;   // 値は空にしておく
            std::vector<render::feature_type_info> types;
            friend bool operator==( const layout_key&, const layout_key& ) = default;
        };

        static layout_key key_of( const pipeline_model::entry* entry, const render::feature_info* info,
                                  std::span<const render::feature_type_info> types );
        void rebuild( const pipeline_model::entry* entry, const render::feature_info* info );
        void show_values( const pipeline_model::entry& entry, const render::feature_info& info );
        ui::node add_row( std::string_view label );
        void emit_parameter( const parameter_editor& p );

        ui::document& m_doc;
        ui::interaction& m_input;
        ui::ui_root& m_root;
        ui::clipboard* m_clipboard;
        const text_catalog& m_texts;
        shared_style_sheet m_sheet;
        ui::node m_box;
        ui::context_menu m_menu;
        std::optional<layout_key> m_key;
        std::vector<std::string> m_type_items;
        std::vector<render::render_phase> m_phase_items;
        ui::node m_phase_warning;
        std::unique_ptr<ui::text_field> m_id_field;
        field_commit m_id_commit;   // Enter か外を押すと決める
        std::unique_ptr<ui::dropdown> m_type;
        std::unique_ptr<ui::dropdown> m_phase;
        std::vector<parameter_editor> m_parameters;
        ui::node m_remove;
        std::string m_menu_target;   // 右クリックしたパラメータ
        std::vector<properties_request> m_requests;
        u32 m_rebuilds = 0;
    };
}
