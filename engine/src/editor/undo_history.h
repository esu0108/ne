#pragma once

// エディタの元に戻す・やり直す(scene_tab が持つ)。ツール(ギズモ・インスペクタ・ヒエラルキー)は registry をそのまま書き換え、
// これがシーンの変化を見て「1 つの操作」にまとめ、前と後を残す。
//
// - 見るもの: 登録したコンポーネントの付け外しと patch(scene::component_changes)、エンティティの作成と破棄。プレハブのパーツの作成と
//   破棄は見ない(ルートから作り直されるもの)。ウィジェットの値の変化は見る
// - 前の状態: 保存するエンティティごとのコピー(scene::entity_state と親)。変わったものだけコピー直す
// - 区切り: update( interacting ) で、interacting(ボタンを押している・入力フィールドを使っている)の間の変化はまとめ、終わったら 1 つにする
// - エンティティは履歴の中の番号(handle)で指す。消して作り直したら、同じ番号を新しいエンティティに付け替える
// - 親と兄弟の並び(ルートならルートの並び)の位置も残す(並べ替えは transform の patch で気づく。scene::set_parent() / move_to_index() が知らせる)
// - undo() / redo(): 前(後)の状態に戻す(作ったものは消し、消したものは作り直して親の元の位置につなぐ)。戻す間の変化は
//   記録しない。新しい操作を残すと、やり直しの履歴は捨てる。limit を超えた古い操作は捨てる
// - 再生: set_recording( false ) の間は記録しない。停止でシーンを作り直したら remap() で番号を付け替え、コピーを作り直す
// - registry はこれより長く生きること(シグナルにつなぐ)

#include "ne/core/types.h"
#include "ne/scene/component_changes.h"
#include "ne/scene/component_registry.h"
#include "ne/scene/entity_state.h"

#include <entt/entity/registry.hpp>
#include <entt/signal/sigh.hpp>

#include <deque>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace ne::editor
{
    enum class undo_kind : u8
    {
        create,      // 作った
        destroy,     // 消した
        reparent,    // 親を付け替えた(値は変えていない)
        reorder,     // 兄弟の並びだけ変えた
        rename,      // 名前(コンポーネント "name")だけ
        transform,   // transform だけ
        component,   // ほかの 1 つのコンポーネント(component に名前)
        edit,        // いくつかのコンポーネント
    };

    struct undo_operation
    {
        static constexpr u32 no_handle = ~0u;

        struct record
        {
            u32 handle = no_handle;
            std::optional<scene::entity_state> before;   // 無ければ作ったもの
            std::optional<scene::entity_state> after;    // 無ければ消したもの
            u32 parent_before = no_handle;
            u32 parent_after = no_handle;
            u32 index_before = 0;   // 兄弟の並びでの位置
            u32 index_after = 0;
        };

        undo_kind kind = undo_kind::edit;
        std::string component;   // kind が component のときの名前
        std::vector<record> records;
    };

    class undo_history final : non_copyable
    {
    public:
        static constexpr std::size_t default_limit = 100;

        undo_history( entt::registry& registry, const scene::component_registry& components, std::size_t limit = default_limit );
        ~undo_history();
        undo_history( undo_history&& ) = delete;
        undo_history& operator=( undo_history&& ) = delete;

        // 今のシーンを前の状態にし、履歴を捨てる(開いた・保存したシーンに戻した)
        void reset();
        // 毎フレーム、ツールがシーンを変えた後に。interacting の間はまとめ、終わったら操作にする
        void update( bool interacting );
        void commit();   // 待っている変化を、今すぐ操作にする(元に戻す・保存・再生の前)

        bool can_undo() const noexcept { return m_position > 0; }
        bool can_redo() const noexcept { return m_position < m_operations.size(); }
        const undo_operation* next_undo() const noexcept { return can_undo() ? &m_operations[ m_position - 1 ] : nullptr; }
        const undo_operation* next_redo() const noexcept { return can_redo() ? &m_operations[ m_position ] : nullptr; }
        // 戻す・やり直す。戻したエンティティのうち最初の、今あるもの(選び直す。無ければ null)
        entt::entity undo();
        entt::entity redo();

        // 再生: プレイしている間は記録しない。停止でシーンを作り直したら、前のエンティティ → 新しいエンティティを渡す
        void set_recording( bool recording );
        void remap( std::span<const std::pair<entt::entity, entt::entity>> moved );

        std::size_t size() const noexcept { return m_operations.size(); }
        entt::entity entity_of( u32 handle ) const noexcept { return handle < m_entities.size() ? m_entities[ handle ] : entt::entity( entt::null ); }

    private:
        struct baseline
        {
            scene::entity_state state;
            u32 parent = undo_operation::no_handle;
            u32 index = 0;
        };

        void on_created( entt::registry&, entt::entity e ) { m_created.push_back( e ); }
        void on_destroyed( entt::registry&, entt::entity e ) { m_destroyed.push_back( e ); }
        bool tracked( entt::entity e ) const;
        u32 handle_of( entt::entity e ) const noexcept;
        u32 assign_handle( entt::entity e );
        u32 parent_handle( entt::entity e ) const;
        baseline capture( const scene::entity_state_codec& codec, entt::entity e, u32 index ) const;
        void refresh_order( const std::unordered_set<u32>& parents );   // 親の子の並びの位置をコピー直す
        void capture_all();   // コピーを今のシーンから作り直す(番号は保つ)
        struct pending_changes
        {
            std::vector<entt::entity> entities;   // 作った・変えた・消したもの(作った順。同じものは 1 回)
            bool structure_changed = false;       // 作った・消したものがある(ルートの並びがずれたかもしれない)
        };
        pending_changes take_pending();
        std::optional<undo_operation::record> record_change( entt::entity e, const scene::entity_state_codec& codec, std::unordered_set<u32>& affected );
        std::vector<entt::entity> changed_parts( const undo_operation& operation ) const;
        void push( undo_operation operation );
        void clear_pending() noexcept;
        void refresh_roots( std::span<const entt::entity> parts, const scene::entity_state_codec& codec );
        entt::entity apply( const undo_operation& operation, bool forward );
        static void classify( undo_operation& operation );

        entt::registry& m_registry;
        const scene::component_registry& m_components;
        std::size_t m_limit;
        scene::component_changes m_changes;
        std::vector<entt::scoped_connection> m_connections;
        std::vector<entt::entity> m_created;
        std::vector<entt::entity> m_destroyed;
        bool m_recording = true;

        std::vector<entt::entity> m_entities;                  // 番号 → 今のエンティティ(消したものは null)
        std::unordered_map<entt::entity, u32> m_handles;       // 今のエンティティ → 番号
        std::unordered_map<u32, baseline> m_baseline;          // 番号 → 前の状態(保存するエンティティと、プレハブのパーツ)
        std::unordered_set<u32> m_parts;                       // プレハブのパーツの番号(値の変化だけ残す)
        std::deque<undo_operation> m_operations;
        std::size_t m_position = 0;                            // ここより前が戻せる操作
    };
}
