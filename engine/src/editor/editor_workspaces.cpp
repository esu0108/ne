#include "editor_workspaces.h"

#include <algorithm>

namespace ne::editor
{
    namespace
    {
        constexpr std::string_view layout_header = "workspace ";   // 配置のファイル: 「workspace 名前」の次の行が配置

        constexpr panel_info panels_in_order[] = {
            { panels::scene, "panel.scene" },         { panels::game, "panel.game" },       { panels::hierarchy, "panel.hierarchy" },
            { panels::inspector, "panel.inspector" }, { panels::console, "panel.console" }, { panels::assets, "panel.assets" },
            { panels::profiler, "panel.profiler" },
        };

        // シーン: 左にヒエラルキー、真ん中にシーンとゲーム、右にインスペクタ、下にコンソールとアセット
        ui::dock_layout scene_layout()
        {
            ui::dock_layout l;
            l.dock( panels::scene, ui::dock_layout::none, ui::dock_side::center );
            l.dock( panels::game, l.group_of( panels::scene ), ui::dock_side::center );
            l.dock( panels::console, l.group_of( panels::scene ), ui::dock_side::bottom, 0.28f );
            l.dock( panels::assets, l.group_of( panels::console ), ui::dock_side::center );
            l.dock( panels::hierarchy, ui::dock_layout::none, ui::dock_side::left, 0.18f );
            l.dock( panels::inspector, ui::dock_layout::none, ui::dock_side::right, 0.24f );
            l.activate( panels::scene );
            l.activate( panels::console );
            return l;
        }

        // レンダーパイプライン: 真ん中にゲーム(開いたパイプラインは左に並ぶ)、下に GPU プロファイラとコンソール
        ui::dock_layout pipeline_layout()
        {
            ui::dock_layout l;
            l.dock( panels::game, ui::dock_layout::none, ui::dock_side::center );
            l.dock( panels::profiler, l.group_of( panels::game ), ui::dock_side::bottom, 0.38f );
            l.dock( panels::console, l.group_of( panels::profiler ), ui::dock_side::center );
            l.activate( panels::profiler );
            return l;
        }

        // UI: アセットとコンソール。開いた UI のファイル(.nui・.nss)はその上に並ぶ(document_kinds.cpp)
        ui::dock_layout ui_layout()
        {
            ui::dock_layout l;
            l.dock( panels::assets, ui::dock_layout::none, ui::dock_side::center );
            l.dock( panels::console, l.group_of( panels::assets ), ui::dock_side::center );
            l.activate( panels::assets );
            return l;
        }

        // ローカライズ: アセットとコンソール。文字の表(strings のフォルダ)はその上に開く(document_kinds.cpp)
        ui::dock_layout localization_layout()
        {
            ui::dock_layout l;
            l.dock( panels::assets, ui::dock_layout::none, ui::dock_side::center );
            l.dock( panels::console, l.group_of( panels::assets ), ui::dock_side::center );
            l.activate( panels::assets );
            return l;
        }

        // オーディオ: アセットとコンソール。開いた音(sound_document)はその上に並ぶ(document_kinds.cpp)
        ui::dock_layout audio_layout()
        {
            ui::dock_layout l;
            l.dock( panels::assets, ui::dock_layout::none, ui::dock_side::center );
            l.dock( panels::console, l.group_of( panels::assets ), ui::dock_side::center );
            l.activate( panels::assets );
            return l;
        }

        // モデル: アセットとコンソール。開いたモデル(mesh_document)はその上に並ぶ(document_kinds.cpp)
        ui::dock_layout model_layout()
        {
            ui::dock_layout l;
            l.dock( panels::assets, ui::dock_layout::none, ui::dock_side::center );
            l.dock( panels::console, l.group_of( panels::assets ), ui::dock_side::center );
            l.activate( panels::assets );
            return l;
        }

        // マテリアル: アセットとコンソール。開いたマテリアル(material_document)はその上に並ぶ(document_kinds.cpp)
        ui::dock_layout material_layout()
        {
            ui::dock_layout l;
            l.dock( panels::assets, ui::dock_layout::none, ui::dock_side::center );
            l.dock( panels::console, l.group_of( panels::assets ), ui::dock_side::center );
            l.activate( panels::assets );
            return l;
        }

        // 入力: 真ん中にゲーム(プレイしながら値を見る。開いた割り当ては右に並ぶ)、下にアセットとコンソール
        ui::dock_layout input_layout()
        {
            ui::dock_layout l;
            l.dock( panels::game, ui::dock_layout::none, ui::dock_side::center );
            l.dock( panels::assets, l.group_of( panels::game ), ui::dock_side::bottom, 0.3f );
            l.dock( panels::console, l.group_of( panels::assets ), ui::dock_side::center );
            l.activate( panels::assets );
            return l;
        }

        // ランタイム設定: アセットとコンソール。runtime.nrs(runtime_settings_document)はその上に開く(document_kinds.cpp)
        ui::dock_layout runtime_layout()
        {
            ui::dock_layout l;
            l.dock( panels::assets, ui::dock_layout::none, ui::dock_side::center );
            l.dock( panels::console, l.group_of( panels::assets ), ui::dock_side::center );
            l.activate( panels::assets );
            return l;
        }

        constexpr std::string_view scene_panels[] = { panels::scene, panels::game, panels::hierarchy, panels::inspector, panels::console, panels::assets };
        constexpr std::string_view pipeline_panels[] = { panels::game, panels::profiler, panels::console, panels::assets };
        constexpr std::string_view ui_panels[] = { panels::assets, panels::console };
        constexpr std::string_view localization_panels[] = { panels::assets, panels::console };
        constexpr std::string_view audio_panels[] = { panels::assets, panels::console };
        constexpr std::string_view model_panels[] = { panels::assets, panels::console };
        constexpr std::string_view material_panels[] = { panels::assets, panels::console };
        constexpr std::string_view input_panels[] = { panels::game, panels::assets, panels::console };
        constexpr std::string_view runtime_panels[] = { panels::assets, panels::console };

        constexpr workspace_info workspaces_in_order[] = {
            { workspaces::scene, "workspace.scene", "cube", scene_panels, &scene_layout },
            { workspaces::pipeline, "workspace.pipeline", "layers", pipeline_panels, &pipeline_layout },
            { workspaces::ui, "workspace.ui", "grid", ui_panels, &ui_layout },
            { workspaces::localization, "workspace.localization", "globe", localization_panels, &localization_layout },
            { workspaces::audio, "workspace.audio", "volume", audio_panels, &audio_layout },
            { workspaces::model, "workspace.model", "mesh", model_panels, &model_layout },
            { workspaces::material, "workspace.material", "material", material_panels, &material_layout },
            { workspaces::input, "workspace.input", "gamepad", input_panels, &input_layout },
            { workspaces::runtime, "workspace.runtime", "settings", runtime_panels, &runtime_layout },
        };
    }

    std::span<const panel_info> panel_table() noexcept { return panels_in_order; }

    std::string_view panel_title( std::string_view id ) noexcept
    {
        const auto it = std::ranges::find( panels_in_order, id, &panel_info::id );
        return it != std::end( panels_in_order ) ? it->title : std::string_view();
    }

    std::span<const workspace_info> workspace_table() noexcept { return workspaces_in_order; }

    const workspace_info* find_workspace( std::string_view id ) noexcept
    {
        const auto it = std::ranges::find( workspaces_in_order, id, &workspace_info::id );
        return it != std::end( workspaces_in_order ) ? &*it : nullptr;
    }

    workspace_layouts_read read_workspace_layouts( std::string_view text )
    {
        workspace_layouts_read out;
        std::string_view current;   // 見出しの前の行は読み飛ばす
        std::size_t start = 0;
        while( start < text.size() )
        {
            std::size_t end = text.find( '\n', start );
            end = end == std::string_view::npos ? text.size() : end;
            std::string_view line = text.substr( start, end - start );
            start = end + 1;
            while( !line.empty() && ( line.back() == '\r' || line.back() == ' ' ) )
            {
                line.remove_suffix( 1 );
            }
            if( line.empty() )
            {
                continue;
            }
            if( line.starts_with( layout_header ) )
            {
                current = line.substr( layout_header.size() );
                continue;
            }
            if( !find_workspace( current ) )
            {
                continue;   // 知らないワークスペース(新しいエディタが書いた)
            }
            if( auto loaded = ui::dock_layout::load( line ); !loaded )
            {
                out.errors.push_back( loaded.error().message );
            }
            else if( !loaded.value().empty() )
            {
                out.layouts.push_back( { .workspace = std::string( current ), .layout = std::move( loaded ).value() } );
            }
        }
        return out;
    }

    std::string write_workspace_layouts( std::span<const workspace_layout> layouts )
    {
        std::string out;
        for( const workspace_layout& w : layouts )
        {
            out += layout_header;
            out += w.workspace;
            out += '\n';
            out += w.layout.save();
            out += '\n';
        }
        return out;
    }
}
