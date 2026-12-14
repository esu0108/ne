#pragma once

// エディタのコマンドの表(editor_app.cpp が作る): コマンドごとに、すること・押せるかと、キーの割り当て。
// メニュー・タイトルバーのボタン(editor_shell::commands())もキーも、この表から動かす。
//
//   editor_commands commands;
//   commands.add( editor_command::copy, [ & ]( const editor_action& ) { copy(); }, [ & ] { return !selected.empty(); } );
//   commands.bind( editor_command::copy, { platform::key::c, { .control = true } }, key_scope::scene );
//   commands.run( shell.commands() );
//   commands.handle_keys( keys, key_stage::tools );
//
// - キーは修飾キー(Ctrl・Shift・Alt)がちょうど同じときだけ(Ctrl+V と Ctrl+Shift+V は別のコマンド)
// - 押せないコマンドは、メニューからもキーからも動かない

#include "editor_command.h"
#include "ne/core/types.h"
#include "ne/platform/input.h"

#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne::editor
{
    struct key_modifiers
    {
        bool control = false;
        bool shift = false;
        bool alt = false;
        friend bool operator==( const key_modifiers&, const key_modifiers& ) = default;
    };

    struct key_chord
    {
        platform::key key{};
        key_modifiers modifiers;
    };

    // キーが効く所
    enum class key_scope : u8
    {
        viewport,             // シーンのパネルに渡したキー(入力フィールドに打っている間・ゲームが使う間は来ない)。Tab・X
        scene,                // 同じキーで、最後に押したのがシーンのパネル(ヒエラルキーを押していればそちら)。Ctrl+C・Delete
        scene_or_hierarchy,   // 同じキーで、最後に押したのがシーンかヒエラルキー。F
        window,               // ウィンドウのキー(入力フィールドに打っている間も。ゲーム・確認の間は効かない)。Ctrl+S
        editing,              // ウィンドウのキー(入力フィールドに打っている間・ゲーム・確認の間は効かない)。Ctrl+Z。元に戻すの記録の後
    };

    // キーを見る時: tools はツールを動かした後(editing 以外)、history は元に戻すの記録をまとめた後(editing)
    enum class key_stage : u8
    {
        tools,
        history,
    };

    struct key_state
    {
        const platform::input_state& viewport;   // シーンのパネルに渡した入力
        const platform::input_state& window;     // ウィンドウの入力そのまま
        bool scene_active = false;               // 最後に押したのがシーンのパネル
        bool hierarchy_active = false;           // 最後に押したのがヒエラルキーのパネル
        bool typing = false;                     // 入力フィールドに打っている
        bool blocked = false;                    // ゲームが入力を受けている・確認を出している
    };

    class editor_commands final : non_copyable
    {
    public:
        using action = std::function<void( const editor_action& )>;
        using predicate = std::function<bool()>;

        // 同じコマンドを足し直すと置き換える。enabled が空なら、いつでも押せる
        void add( editor_command command, action action_fn, predicate is_enabled = {} );
        void bind( editor_command command, key_chord chord, key_scope scope ) { bind( editor_action{ .command = command }, chord, scope ); }
        void bind( editor_action bound, key_chord chord, key_scope scope );   // 引数の付いた頼み(ワークスペースの切り替えなど)

        bool enabled( editor_command command ) const;
        bool run( const editor_action& a );   // 押せないか、無いコマンドなら false
        void run( std::span<const editor_action> actions );

        // そのフレームに押されたキーのコマンド(押せないものも含む。並びは bind() の順)
        std::vector<editor_command> pressed( const key_state& keys, key_stage stage ) const;
        void handle_keys( const key_state& keys, key_stage stage );

    private:
        struct entry
        {
            editor_command command;
            action run;
            predicate enabled;
        };

        struct binding
        {
            editor_action action;
            key_chord chord;
            key_scope scope;
        };

        const entry* find( editor_command command ) const noexcept;

        std::vector<entry> m_entries;
        std::vector<binding> m_bindings;
    };
}
