#pragma once

// モデルの元ファイル(.gltf・.glb・.fbx)を editor_document として開く(モデルのワークスペースの、アセットの上のタブ)。
// 見せるのはモデルの変換済みのメッシュ(.nmesh。モデルの GUID。ノードのポーズを焼き込んだ 1 つのメッシュ)とスケルトン(.nskel)。
// 直すのは隣のメタファイル(.nmeta)の変換の設定で、元ファイルは変えない。
//
// - 上の帯: 3D と UV の切り替え。3D では見せ方・重ねる線(ワイヤーフレーム・境界・ボーン)・LOD・「全体を映す」、
//   UV では UV の組(2 つあれば)と背景(市松模様・ベースカラー)
// - 真ん中: 3D(mesh_preview_view。左ドラッグで回り、中ボタンのドラッグで動かし、ホイールで寄る)か UV(mesh_uv_view)
// - 右: 中身(mesh_inspection。見出しを押すと畳む): 概要・サブメッシュ(押すと選ぶ。UV で強く描く)・LOD(押すと 3D の LOD)・
//   スキン(ボーンの木。押すと選び、ボーンの重みで見る)・ブレンドシェイプ(重みを試す。保存しない)。その下にいつも変換の設定
// - 変換の設定(optimize・lod_count・lod_reduction・lightmap_uv・lightmap_resolution)は
//   直すと ● が付き、元に戻せる
//   (snapshot_history に設定をコピーする)。保存(「保存して適用」か Ctrl+S)でメタファイルに書き(ほかのキーは残す)、saved を呼ぶ
//   (エディタが変換し直す)。変換し終えるまで「変換中」、終えたら(assets_cooked)読み直す。できなければ(assets_cook_failed)理由を出す
// - ライトマップの UV はスキンのあるメッシュには作れない(フィールドを止める)。「元ファイル」は元ファイルに 2 つ目の UV があるときだけ選べる
// - 変換済みのファイル・スケルトンの読み込みは jobs があればジョブで(終わるまで「読み込み中」。無ければその場で)。読み込み中に変換し終えたら、
//   読み終えてからもう一度読む。元ファイルを調べる(cook::probe_model。重い)のは開いたときと元ファイルが変わったときだけ
// - 上の帯は mesh_toolbar、右の中身は mesh_info_panel、変換の設定のフィールドは mesh_settings_panel。ウィジェットは人がしたことを知らせるだけで、
//   このタブが読み込みと見せ方の状態を持ち、ウィジェットと 3D・UV をつなぐ。見せ方を変えたら、そのときに 3D(mesh_preview_view)へ渡す

#include "ne/asset/meta_file.h"
#include "ne/cook/mesh_settings.h"
#include "ne/render/gpu_texture.h"
#include "ne/render/material_assets.h"
#include "ne/render/mesh_assets.h"
#include "ne/render/mesh_preview.h"
#include "ne/ui/widgets.h"

#include "mesh_info_panel.h"
#include "mesh_inspection.h"
#include "mesh_preview_view.h"
#include "mesh_settings_panel.h"
#include "mesh_toolbar.h"
#include "mesh_uv_view.h"
#include "meta_settings_document.h"
#include "shared_style_sheet.h"
#include "view_target_pool.h"

#include "ne/job/job.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ne::editor
{
    inline constexpr std::string_view model_document_kind = "model";   // 開くもの(元ファイルの種類。変換するとインデックスの種類は mesh)

    // 元に戻すの状態(文字)との行き来
    std::string mesh_settings_state( const cook::mesh_settings& settings );
    cook::mesh_settings mesh_settings_from_state( std::string_view state );

    struct mesh_document_desc
    {
        const document_host& host;
        std::string panel;
        std::filesystem::path file;
        // 変換済みのファイルを探す(無ければ設定だけ)。ワーカーの読み込みが引くので、どのスレッドからも引ける asset_database
        // (タブの asset_services はアセットのパネルの一覧で、UI のスレッドだけ)
        const asset::asset_database* assets = nullptr;
        render::mesh_assets* meshes = nullptr;            // 3D(meshes と targets があれば描く)
        view_target_pool* targets = nullptr;
        render::texture_assets* textures = nullptr;       // UV の背景のベースカラー(無ければ色だけ)
        render::material_assets* materials = nullptr;     // スロットの既定のマテリアル(変換済みのメッシュの。無ければエンジンの既定)
        job::scheduler* jobs = nullptr;                   // 読み込み(無ければその場で)
        cook_request saved;   // 保存した(エディタが変換し直す)
    };

    class mesh_document final : public meta_settings_document<cook::mesh_settings>
    {
    public:
        using view_mode = mesh_view_mode;

        explicit mesh_document( mesh_document_desc desc );
        ~mesh_document() override;
        mesh_document( mesh_document&& ) = delete;
        mesh_document& operator=( mesh_document&& ) = delete;

        std::span<const std::string> panels() const noexcept override { return m_panels; }
        std::string title() const override;
        std::string file_name() const override;
        std::string status() const override;
        void update( float delta_time ) override;
        void process( const editor_frame& frame ) override;
        bool typing() const override { return m_info->typing() || m_settings_panel->typing(); }
        bool interacting() const override { return m_settings_panel->dragging(); }
        void submit_views( app::frame_context& frame, bool visible ) override;
        void assets_cooked( std::span<const asset::asset_entry> cooked ) override;
        void assets_cook_failed( std::span<const cook_failure> failed ) override;

        // 変換の設定(settings()・set_settings()・meta_problem())
        mesh_settings_limits limits() const noexcept;   // スキンが無いか、元ファイルに 2 つ目の UV があるか

        // 見せ方(保存しない)
        void set_view_mode( view_mode next );
        void set_display( render::mesh_preview_mode next );
        void set_overlays( const mesh_overlays& next );
        void set_lod( u32 level );
        void select_bone( i32 skin );        // スキンのジョイントの番号(-1 で選ばない)
        void select_submesh( i32 submesh );  // -1 で選ばない
        void set_morph_weight( u32 target, float weight );
        void reset_morphs();                 // 全部 0 に
        void set_uv_set( u32 set );
        void set_uv_background( uv_background choice );
        void frame_all();                    // 全体を映す

        // 調べる・テスト用
        view_mode mode() const noexcept { return m_mode; }
        render::mesh_preview_mode display() const noexcept { return m_display; }
        const mesh_overlays& overlays() const noexcept { return m_overlays; }
        u32 lod() const noexcept { return m_lod; }
        i32 selected_bone() const noexcept { return m_bone; }
        i32 selected_submesh() const noexcept { return m_submesh; }
        std::span<const float> morph_weights() const noexcept { return m_morph_weights; }
        u32 uv_set() const noexcept { return m_uv_set; }
        uv_background background() const noexcept { return m_background; }
        bool loading() const noexcept { return m_load != nullptr; }
        const std::optional<mesh_inspection>& inspection() const noexcept { return m_inspection; }
        const std::optional<cook::model_probe>& probe() const noexcept { return m_probe; }
        const std::string& load_problem() const noexcept { return m_load_problem; }   // 変換済みのメッシュが無い・読めない
        bool cooking() const noexcept { return m_cooking; }                             // 保存して、変換し終えるのを待っている
        const std::string& apply_problem() const noexcept { return m_apply_problem; }   // 保存か変換ができなかった(頼めなかった)
        mesh_preview_view* preview() noexcept { return m_preview.get(); }
        mesh_uv_view& uv_view() noexcept { return *m_uv; }
        mesh_info_panel& info() noexcept { return *m_info; }
        mesh_settings_panel& settings_panel() noexcept { return *m_settings_panel; }
        bool wireframe_truncated() const noexcept { return m_wire_truncated; }
        mesh_toolbar& toolbar() noexcept { return *m_toolbar; }
        ui::node side() const noexcept { return m_side; }   // 右の列(スクロールする)
        static std::string_view style_text() noexcept;

    private:
        struct load_task;
        void settings_changed() override;     // フィールドと注意にコピーする
        void after_save( bool on ) override;
        void start_load();
        void finish_load();
        void take_loaded( load_task& done );   // 読んだものを受け取る(問題の文・調べた元ファイル)
        void fit_view_state();        // 見せ方を読んだ中身に収める
        void show_loaded( bool new_mesh );   // 読んだ中身をウィジェット・3D・UV にコピーする
        void show_settings();         // 設定をフィールドにコピーする
        void show_toolbar();          // 見せ方を帯と真ん中にコピーする
        void show_message();          // 帯の下の注意
        void push_preview();          // 見せ方を 3D に渡す(変わったものだけ描き直す)
        void refresh_lines();         // 重ねる線を作り直す
        void refresh_uv();            // UV の辺と背景
        void resolve_materials();     // 見ているメッシュのスロットの既定のマテリアル(変換済みのファイルの)を読む
        void process_toolbar();
        void process_info();
        void process_model( const editor_frame& frame );

        ui::document& m_doc;
        ui::interaction& m_input;
        ui::ui_root& m_root;
        const text_catalog& m_texts;
        const asset::asset_database* m_assets;
        render::texture_assets* m_textures;
        render::material_assets* m_materials;
        job::scheduler* m_jobs;
        std::vector<std::string> m_panels;
        shared_style_sheet m_sheet;

        // 変換(メタファイルの GUID が変換済みのメッシュ)
        bool m_cooking = false;
        std::string m_apply_problem;
        bool m_status_changed = false;   // 保存で変わった(次の update() でフィールドと注意にコピーする)

        // 読み込み
        std::unique_ptr<load_task> m_load;
        bool m_reload_pending = false;   // 読み込み中に変換し終えた(読み終えたらもう一度読む)
        std::optional<mesh_inspection> m_inspection;
        std::optional<cook::model_probe> m_probe;
        std::filesystem::file_time_type m_probed_time{};   // 調べたときの元ファイルの更新の時刻
        std::string m_load_problem;
        guid m_loaded_id;

        // 見せ方
        view_mode m_mode = view_mode::model;
        render::mesh_preview_mode m_display = render::mesh_preview_mode::material;
        mesh_overlays m_overlays;
        u32 m_lod = 0;
        i32 m_bone = -1;
        i32 m_submesh = -1;
        std::vector<float> m_morph_weights;
        u32 m_uv_set = 0;
        uv_background m_background = uv_background::checker;
        bool m_wire_truncated = false;
        std::vector<render::material_asset> m_slot_materials;   // 見ているメッシュのスロットごと
        bool m_materials_shown = true;                       // 読み終えたマテリアルを UV の背景にコピーした
        std::optional<render::texture_asset> m_base_color;   // UV の背景のテクスチャ
        bool m_base_color_shown = false;                     // 読み終えた(か失敗した)テクスチャを UV の背景にコピーした
        glm::vec2 m_middle_cursor = glm::vec2( -1.0f );     // 中ボタンで動かしている間の前のカーソル(動かしていなければ負)

        // ウィジェット
        std::unique_ptr<mesh_toolbar> m_toolbar;
        ui::node m_message;
        ui::node m_image_box;
        ui::node m_image;
        u32 m_image_texture = 0;
        glm::vec2 m_image_size = glm::vec2( 0.0f );
        std::unique_ptr<mesh_preview_view> m_preview;
        std::unique_ptr<mesh_uv_view> m_uv;
        ui::node m_side;
        std::unique_ptr<mesh_info_panel> m_info;
        std::unique_ptr<mesh_settings_panel> m_settings_panel;
    };
}
