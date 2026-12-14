#include "launcher_view.h"

#include "ne/core/log.h"

#include <string>
#include <utility>

namespace launcher
{
    // 要素の木。C++ は id で引き、文字を書き換え、押されたかを調べ、クラスと状態(selected・checked・disabled・invalid)を付ける。
    // テキストは "@キー"(launcher_texts.cpp の表。ui::document_localizer が今の言語のテキストにする)
    constexpr std::string_view markup_text = R"nui(
<app class="app">
  <sidebar class="sidebar">
    <box id="nav-projects" class="nav"><icon name="list" class="icon"/><text class="nav-label">@nav.projects</text><box id="nav-status" class="dot nav-dot hidden"/></box>
    <box id="nav-create" class="nav"><icon name="plus" class="icon"/><text class="nav-label">@nav.create</text></box>
    <box class="spacer"/>
    <box id="nav-settings" class="nav"><icon name="settings" class="icon"/><text class="nav-label">@nav.settings</text></box>
    <text id="engine-version" class="sidebar-foot"/>
  </sidebar>

  <main class="main">
    <box id="projects-view" class="view">
      <box id="projects-header" class="header"><text class="heading">@projects.title</text></box>
      <box class="divider"/>
      <!-- 検索と並べ方(プロジェクトが 1 つも無ければ隠す) -->
      <box id="projects-tools" class="toolbar">
        <slot id="search-slot" class="slot grow"/>
        <box id="order-choices" class="segmented choices"/>
      </box>
      <box id="cards" class="cards">
        <text id="no-match" class="no-match hidden"/>
        <!-- カードはこの前に並べる(既存のプロジェクトのフォルダを一覧に足す) -->
        <box id="open-row" class="open-row"><icon name="folder-open" class="icon"/><text class="open-row-label">@projects.open_existing</text></box>
      </box>
      <box id="empty" class="empty">
        <text class="empty-title">@projects.empty_title</text>
        <text class="empty-body">@projects.empty_body</text>
        <box class="row">
          <box id="empty-create" class="button primary"><icon name="plus" class="icon"/><text class="button-label">@common.new_project</text></box>
          <box id="empty-open" class="button"><icon name="folder-open" class="icon"/><text class="button-label">@common.open</text></box>
        </box>
      </box>
    </box>

    <box id="create-view" class="view">
      <box id="create-header" class="header"><text class="heading">@create.title</text></box>
      <box class="divider"/>
      <box class="form-scroll">
      <box class="form">
        <box class="field-group">
          <text class="label">@create.name</text>
          <slot id="name-slot" class="slot"/>
          <text id="name-error" class="error"/>
        </box>
        <box class="field-group">
          <text class="label">@create.location</text>
          <box class="row">
            <slot id="parent-slot" class="slot grow"/>
            <box id="choose" class="button"><icon name="folder" class="icon"/><text class="button-label">@common.choose</text></box>
          </box>
          <text id="preview" class="hint"/>
        </box>
        <box class="field-group">
          <text class="label">@create.icon</text>
          <box class="icon-row">
            <image id="icon-preview" class="icon-preview"/>
            <box class="icon-side">
              <text id="icon-name" class="icon-name"/>
              <box class="row">
                <box id="icon-choose" class="button"><icon name="folder-open" class="icon"/><text class="button-label">@common.choose</text></box>
                <box id="icon-reset" class="button ghost"><icon name="x" class="icon"/><text class="button-label">@create.icon_reset</text></box>
              </box>
            </box>
          </box>
          <text class="hint">@create.icon_hint</text>
          <text id="icon-error" class="error"/>
        </box>
        <box id="languages" class="field-group">
          <text class="label">@create.languages</text>
          <!-- ここに language_picker が template "language-picker" を作る -->
        </box>
        <box class="field-group">
          <text id="fonts-summary" class="hint"/>
          <text id="language-error" class="error"/>
        </box>
        <box class="field-group">
          <text class="label">@create.modules</text>
          <!-- project::module_options() の並び。id は module-<id> -->
          <box class="module-options">
            <box id="module-animation" class="module-option">
              <icon name="bone" class="module-icon"/>
              <box class="module-text"><text class="module-name">@create.module_animation</text><text class="module-hint">@create.module_animation_hint</text></box>
              <icon name="check" class="module-check"/>
            </box>
            <box id="module-physics" class="module-option">
              <icon name="cube" class="module-icon"/>
              <box class="module-text"><text class="module-name">@create.module_physics</text><text class="module-hint">@create.module_physics_hint</text></box>
              <icon name="check" class="module-check"/>
            </box>
            <box id="module-nav" class="module-option">
              <icon name="target" class="module-icon"/>
              <box class="module-text"><text class="module-name">@create.module_nav</text><text class="module-hint">@create.module_nav_hint</text></box>
              <icon name="check" class="module-check"/>
            </box>
            <box id="module-audio" class="module-option">
              <icon name="volume" class="module-icon"/>
              <box class="module-text"><text class="module-name">@create.module_audio</text><text class="module-hint">@create.module_audio_hint</text></box>
              <icon name="check" class="module-check"/>
            </box>
          </box>
          <text class="hint">@create.modules_hint</text>
        </box>
        <box class="row">
          <box id="create" class="button primary"><icon name="check" class="icon"/><text class="button-label">@create.create</text></box>
          <text id="create-message" class="error"/>
        </box>
      </box>
      </box>
    </box>

    <box id="settings-view" class="view">
      <box id="settings-header" class="header"><text class="heading">@settings.title</text><box class="spacer"/><icon name="check" class="header-note-icon"/><text class="header-note">@settings.autosave</text></box>
      <box class="divider"/>
      <box class="form-scroll">
      <box class="settings">
        <!-- カードごとに見出し(アイコン)と行。行は左に名前と説明、右に操作。保存したら行の右にマーク(saved-*)を少し出す -->
        <box class="settings-card">
          <box class="settings-card-head"><icon name="monitor" class="icon"/><text class="section">@settings.display</text></box>
          <box class="setting-row">
            <box class="setting-text"><text class="label">@settings.language</text><text class="hint">@settings.language_hint</text></box>
            <box id="language-choices" class="segmented"/>
            <icon id="saved-language" name="check" class="saved-mark"/>
          </box>
          <box class="setting-divider"/>
          <box class="setting-row">
            <box class="setting-text"><text class="label">@settings.scale</text><text class="hint">@settings.scale_hint</text></box>
            <box id="scale-choices" class="segmented"/>
            <icon id="saved-scale" name="check" class="saved-mark"/>
          </box>
        </box>
        <box class="settings-card">
          <box class="settings-card-head"><icon name="folder" class="icon"/><text class="section">@settings.projects</text></box>
          <box class="setting-row">
            <box class="setting-text"><text class="label">@settings.project_folder</text><text class="hint">@settings.project_folder_hint</text></box>
            <icon id="saved-folder" name="check" class="saved-mark"/>
          </box>
          <box class="row">
            <slot id="folder-slot" class="slot grow"/>
            <box id="folder-choose" class="button"><icon name="folder" class="icon"/><text class="button-label">@common.choose</text></box>
          </box>
        </box>
        <box class="settings-card">
          <box class="settings-card-head">
            <icon name="code" class="icon"/><text class="section">@settings.code_editor</text>
            <box class="spacer"/>
            <icon id="saved-ide" name="check" class="saved-mark"/>
          </box>
          <text class="hint">@settings.code_editor_hint</text>
          <box class="ide-options">
            <box id="ide-visual-studio" class="ide-option">
              <icon name="code" class="ide-icon"/>
              <box class="ide-text"><text class="ide-name">Visual Studio</text><text id="ide-visual-studio-status" class="ide-status"/></box>
              <icon name="check" class="ide-check"/>
            </box>
            <box id="ide-vscode" class="ide-option">
              <icon name="code" class="ide-icon"/>
              <box class="ide-text"><text class="ide-name">VS Code</text><text id="ide-vscode-status" class="ide-status"/></box>
              <icon name="check" class="ide-check"/>
            </box>
          </box>
        </box>
      </box>
      </box>
    </box>

    <!-- 出力(プロジェクト一覧のページだけに出す。ほかのページにいる間のビルドの状態は nav-status の点) -->
    <box id="output-divider" class="divider"/>
    <drawer id="output" class="drawer">
      <box class="status-bar">
        <box id="status-dot" class="dot"/>
        <text id="status" class="status"/>
        <box id="progress" class="progress"><box id="progress-fill" class="progress-fill"/></box>
        <text id="progress-label" class="counter"/>
        <box class="spacer"/>
        <box id="warning-filter" class="filter warning"><text id="warning-count" class="filter-label"/></box>
        <box id="error-filter" class="filter error"><text id="error-count" class="filter-label"/></box>
        <box id="copy-log" class="button small ghost"><icon name="copy" class="icon"/><text id="copy-label" class="button-label"/></box>
        <box id="stop" class="button small"><icon name="stop" class="icon"/><text class="button-label">@output.stop</text></box>
        <box id="clear-log" class="button small ghost"><icon name="trash" class="icon"/><text class="button-label">@output.clear</text></box>
      </box>
      <box class="divider"/>
      <box id="log" class="log">
        <text id="log-empty" class="log-empty">@output.empty</text>
      </box>
    </drawer>
  </main>
</app>

<template name="card">
  <box id="card" class="card">
    <box class="card-row">
      <image id="icon" class="card-icon"/>
      <box class="card-text">
        <text id="name" class="card-name"/>
        <text id="path" class="card-path"/>
      </box>
      <box id="badge" class="badge"><text id="version" class="badge-label"/></box>
    </box>
    <box class="actions">
      <box id="run" class="button primary"><icon name="play" class="icon"/><text class="button-label">@card.run</text></box>
      <box id="editor" class="button"><icon name="pencil" class="icon"/><text class="button-label">@card.editor</text></box>
      <box id="build" class="button"><icon name="hammer" class="icon"/><text class="button-label">@card.build</text></box>
      <box id="ide" class="button"><icon name="code" class="icon"/><text id="ide-label" class="button-label"/></box>
      <box class="spacer"/>
      <box id="remove" class="button ghost"><icon name="x" class="icon"/><text class="button-label">@card.remove</text></box>
    </box>
  </box>
</template>

<!-- 対応する言語(language_picker.h)。言語の名前は C++ がその言語の字形にする(lang) -->
<template name="language-picker">
  <box id="chips" class="chips">
    <box id="add" class="chip add-chip"><icon name="plus" class="icon"/><text class="chip-label">@picker.add</text></box>
  </box>
</template>

<!-- 言語の一覧(ui_root のポップアップのレイヤーに作る。位置は C++ が「＋ 言語を追加」に合わせる) -->
<template name="language-popup">
  <box id="popup" class="picker">
    <slot id="search" class="slot"/>
    <box id="list" class="picker-list"/>
    <text id="none" class="hint">@picker.none</text>
  </box>
</template>

<template name="language-chip">
  <box id="chip" class="chip language-chip"><text id="label" class="chip-label"/><text class="chip-remove">×</text></box>
</template>

<!-- 押すと 1 つを選ぶ並びの選択肢(launcher_view.h の choice_group) -->
<template name="choice">
  <box id="choice" class="segment"><text id="label" class="segment-label"/></box>
</template>

<template name="language-row">
  <box id="row" class="picker-row"><text id="native" class="row-name"/><text id="english" class="row-detail"/></box>
</template>
)nui";

    std::string_view launcher_markup() noexcept { return markup_text; }

    choice_group::choice_group( ne::ui::document& doc, const ne::ui::markup& markup, ne::ui::node container, const std::vector<std::string>& labels,
                                const std::vector<std::string>& languages )
        : m_doc( doc )
    {
        for( std::size_t i = 0; i < labels.size(); ++i )
        {
            ne::ui::markup_instance item = markup.instantiate_template( "choice", m_doc, container );
            const ne::ui::node root = item.find( "choice" );
            m_doc.set_text( item.find( "label" ), labels[ i ] );
            if( i < languages.size() && !languages[ i ].empty() )
            {
                m_doc.set_language( root, languages[ i ] );
            }
            m_roots.push_back( root );
            m_items.push_back( std::move( item ) );
        }
    }

    std::optional<std::size_t> choice_group::clicked( const ne::ui::interaction& input ) const noexcept
    {
        for( std::size_t i = 0; i < m_roots.size(); ++i )
        {
            if( input.clicked( m_roots[ i ] ) )
            {
                return i;
            }
        }
        return std::nullopt;
    }

    void choice_group::select( std::size_t index )
    {
        for( std::size_t i = 0; i < m_roots.size(); ++i )
        {
            m_doc.set_state( m_roots[ i ], ne::ui::state_bit::selected, i == index );
        }
    }

    settings_store settings_store::load( std::filesystem::path file_path )
    {
        ne::editor::user_settings settings_values = ne::editor::load_user_settings( file_path );
        return { .values = std::move( settings_values ), .file = std::move( file_path ) };
    }

    bool settings_store::save() const
    {
        if( file.empty() )
        {
            return true;
        }
        if( auto saved = ne::editor::save_user_settings( file, values ); !saved )
        {
            ne::log_warning( "{}", saved.error().message );
            return false;
        }
        return true;
    }

    ne::ui::text_field_options launcher_field_options( ne::ui::clipboard* board, std::string_view placeholder )
    {
        ne::ui::text_field_options options{ .placeholder = std::string( placeholder ) };
        options.board = board;
        options.text.size = 14.0f;
        options.text.style.fill = ne::ui::color::rgb( 0xE6E8EB );
        options.placeholder_color = ne::ui::color::rgb( 0x5B6270 );
        options.caret = ne::ui::color::rgb( 0xE6E8EB );
        options.selection = ne::ui::color::rgba( 0x4C8DFF66 );
        return options;
    }
}
