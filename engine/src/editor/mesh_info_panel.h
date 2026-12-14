#pragma once

// メッシュのタブの右の中身(mesh_document が使う。見た目は mesh_panel_style.h)。
// 段は見出しを押すと畳む: 概要・サブメッシュ・LOD・スキン(ボーンの木)・ブレンドシェイプ(重みのフィールドと「全部 0 に」)。
// ボーンの木は子のあるボーンのマーク(▸/▾)を押すと子孫を畳む(名前を押すと選ぶ)。畳んだボーンは名前で覚え、読み直しても畳んだまま。最初は全部開く
//
//   panel.show( inspected, weights );            // 読み直したら(段を作り直す。畳んだかは残す)
//   panel.show_selection( submesh, lod, bone );  // 選んだ行のマーク
//   panel.process( frame );  const mesh_info_events& e = panel.events();   // 押された行・直した重み(次の process() で消える)

#include "foldable_section.h"
#include "mesh_inspection.h"

#include "ne/editor/text_catalog.h"
#include "ne/ui/style_sheet.h"
#include "ne/ui/widgets.h"

#include "shared_style_sheet.h"

#include <array>
#include <set>
#include <string>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace ne::editor
{
    // process() で人がしたこと
    struct mesh_info_events
    {
        std::optional<i32> submesh;   // 押したサブメッシュの行(選んでいる行をもう一度押したら -1)
        std::optional<u32> lod;       // 押した LOD の行
        std::optional<i32> bone;      // 押したボーンのスキンのジョイントの番号(選んでいるボーンをもう一度押したら -1)
        std::optional<std::pair<u32, float>> morph;   // 直したブレンドシェイプの重み(ターゲット、重み)
        bool reset_morphs = false;    // 「全部 0 に」
    };

    class mesh_info_panel final : non_copyable
    {
    public:
        enum class section : u8
        {
            overview,
            submeshes,
            lods,
            skin,
            morphs,
        };
        static constexpr std::size_t section_count = 5;

        mesh_info_panel( ui::document& doc, ui::interaction& input, const text_catalog& texts, ui::clipboard* clipboard, ui::node parent );
        ~mesh_info_panel();

        void show( const mesh_inspection* inspected, std::span<const float> morph_weights );   // 無ければ空
        void show_selection( i32 submesh, u32 lod, i32 bone );
        void show_morph_weights( std::span<const float> weights );   // 打ち込んでいないフィールドにコピーする
        void show_morph_weight( u32 target, float weight );

        void process();
        const mesh_info_events& events() const noexcept { return m_events; }
        bool typing() const;

        void toggle( section which );
        bool collapsed( section which ) const noexcept { return m_collapsed[ static_cast<std::size_t>( which ) ]; }
        ui::node heading( section which ) const noexcept { return m_sections[ static_cast<std::size_t>( which ) ].heading(); }
        std::span<const ui::node> submesh_rows() const noexcept { return m_submesh_rows; }
        std::span<const ui::node> lod_rows() const noexcept { return m_lod_rows; }
        std::span<const ui::node> bone_rows() const noexcept { return m_bone_rows; }
        ui::node bone_fold_button( std::size_t joint ) const noexcept { return joint < m_bones.size() ? m_bones[ joint ].fold : ui::node{}; }   // 子が無ければ無効
        void toggle_bone( std::size_t joint );   // 子孫を畳む・開く(子が無ければ何もしない)
        bool bone_folded( std::size_t joint ) const;
        bool bone_hidden( std::size_t joint ) const noexcept;   // 先祖が畳まれて隠れている

    private:
        ui::node add_section( section which );
        void add_row( ui::node parent, std::string_view label, std::string_view value, bool sub = false );
        void build_overview( const mesh_inspection& inspected );
        void build_skin( const mesh_inspection& inspected );
        void build_morphs( const mesh_inspection& inspected, std::span<const float> morph_weights );
        void show_bone_folds();   // 畳んだボーンのマークと、隠れる行

        ui::document& m_doc;
        ui::interaction& m_input;
        const text_catalog& m_texts;
        ui::clipboard* m_clipboard;
        shared_style_sheet m_sheet;
        ui::node m_root;
        std::array<foldable_section, section_count> m_sections{};
        std::array<bool, section_count> m_collapsed{};   // 作り直しても残す
        std::vector<ui::node> m_submesh_rows;
        std::vector<ui::node> m_lod_rows;
        // ボーンの木の行(ジョイントの順)
        struct bone_row
        {
            std::string key;          // 畳んだかを覚える名前(名前が無ければ "#番号")
            i32 parent = -1;
            i32 skin = -1;            // スキンのジョイントの番号(使わないジョイントは -1)
            ui::node fold;            // 畳むマーク(子が無ければ無効)
            ui::node fold_icon;
            bool hidden = false;
        };
        std::vector<ui::node> m_bone_rows;
        std::vector<bone_row> m_bones;
        std::set<std::string, std::less<>> m_folded_bones;   // 作り直しても残す
        std::vector<std::unique_ptr<ui::number_field>> m_morph_fields;
        ui::node m_reset_morphs;
        i32 m_selected_submesh = -1;
        i32 m_selected_bone = -1;
        mesh_info_events m_events;
    };
}
