#pragma once

// レンダーグラフの中身(engine/src/render だけが読む)。公開の API は ne/render/render_graph.h。
//
// - rg_resource_pool::impl: 一時リソースの実体のプール。テクスチャとバッファの違いは texture_kind / buffer_kind
//   (鍵の比べ方、作り方)だけで、探す・使い回す・置く・集める処理は pool_items<Kind> に1回だけ書く。
// - render_graph::impl: 宣言(リソース・パス・アクセス)と、compile() / execute() の作業用の状態。

#include "ne/render/render_graph.h"

#include "ne/core/log.h"
#include "ne/core/string_map.h"
#include "ne/rhi/unique_handle.h"

#include <algorithm>
#include <array>
#include <bit>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ne::render
{
    inline constexpr u32 rg_no_index = 0xFFFFFFFFu;

    namespace detail
    {
        // グラフの中で共有する小さな関数(render_graph.cpp)
        const char* access_name( rg_access access ) noexcept;
        std::string scope_prefix( std::string_view scope );   // エラーの文の先頭(スコープの名前)
        inline u8 queue_bit( queue_type queue ) noexcept { return static_cast<u8>( 1u << static_cast<u32>( queue ) ); }
    }

    // =========================================================================
    // プール
    // =========================================================================

    // エイリアシング: 区分ごとに1つの GPU メモリを持ち、その中の決まった場所に実体を置く
    struct pool_placement
    {
        bool placed = false;
        rhi::memory_category category = rhi::memory_category::buffers;
        u64 offset = 0;
        u64 size = 0;          // メモリの上での大きさ
        u64 activation = 0;    // 最後に使い始めた順番(同じ場所の別の実体と比べて aliasing バリアの要否を決める)
    };

    // 実体1つの、種類によらない部分
    struct pool_slot
    {
        // テクスチャの状態はフレームをまたいで残る。バッファはフレームの先頭で common に戻る
        rhi::resource_state state = rhi::resource_state::common;
        u64 last_used_frame = 0;
        u8 frame_queues = 0;   // このフレームで使ったリソースのキュー(1 << queue_type)
        bool in_use = false;
        pool_placement place;
    };

    struct texture_kind
    {
        using handle = rhi::texture_handle;
        struct key
        {
            rg_texture_desc desc;
            rhi::texture_usage usage = rhi::texture_usage::none;
        };
        static constexpr const char* label = "テクスチャ";

        static bool same( const key& a, const key& b ) noexcept;
        // used がこのフレームで使われたとき、old は大きさだけが違う古いもの(リサイズで要らなくなった)か
        static bool resized( const key& used, const key& old ) noexcept;
        // memory が有効なら、その offset に置く。state に最初の状態を入れる
        static result<handle> create( rhi::device& device, const key& k, std::string_view debug_name, rhi::memory_handle memory, u64 offset,
                                      rhi::resource_state& state );
        static rhi::memory_requirements requirements( rhi::device& device, const key& k );
    };

    struct buffer_kind
    {
        using handle = rhi::buffer_handle;
        struct key
        {
            u64 size = 0;   // 丸めた大きさ(make())
            rhi::buffer_usage usage = rhi::buffer_usage::shader_resource;
        };
        static constexpr const char* label = "バッファ";

        // 大きさを 2 の累乗(256 以上)に丸める(少しずつ大きさの違うバッファを使い回せるように)
        static key make( u64 size, rhi::buffer_usage usage ) noexcept;
        static bool same( const key& a, const key& b ) noexcept { return a.size == b.size && a.usage == b.usage; }
        static bool resized( const key& used, const key& old ) noexcept { return used.usage == old.usage && used.size != old.size; }
        static result<handle> create( rhi::device& device, const key& k, std::string_view debug_name, rhi::memory_handle memory, u64 offset,
                                      rhi::resource_state& state );
        static rhi::memory_requirements requirements( rhi::device& device, const key& k );
    };

    // このフレームで既に使った実体を、別のリソースが使い回してよいか。同じフレームで使い回すのは、どちらも同じ1つのキューだけで
    // 使う場合に限る(別のキューは並んで動くので、パスの順で寿命が重ならなくても、GPU の上では重なりうる)
    inline bool pool_shareable( const pool_slot& slot, u64 frame, u8 queues ) noexcept
    {
        if( slot.last_used_frame != frame )
        {
            return true;
        }
        return slot.frame_queues == queues && std::has_single_bit( static_cast<u32>( queues ) );
    }

    // 実体を取る要求(何を、どの名前で、どのフレームに)
    template <class Key>
    struct pool_request
    {
        const Key& key;
        std::string_view name;
        u64 frame = 0;
    };

    // 取った実体の番号(作れなければ rg_no_index)と、このフレームで最初にこの実体を使うか
    struct pool_acquired
    {
        u32 index = rg_no_index;
        bool first_user = false;
    };

    // 1 つの種類の実体の一覧
    template <class Kind>
    struct pool_items
    {
        using request = pool_request<typename Kind::key>;

        using kind_type = Kind;

        struct item : pool_slot
        {
            rhi::unique_handle<typename Kind::handle> handle;
            typename Kind::key key;
        };
        struct cached_requirements
        {
            typename Kind::key key;
            rhi::memory_requirements requirements;
        };

        std::vector<item> items;
        std::vector<cached_requirements> requirement_cache;
        u64 changes = 0;   // items を足したり捨てたりした回数(番号がずれたことを compile() の使い回しが見分ける)

        // 空いている実体を探す。無ければ作る
        pool_acquired acquire( rhi::device& device, const request& r, u8 queues )
        {
            for( u32 i = 0; i < items.size(); ++i )
            {
                item& found = items[ i ];
                if( !found.in_use && !found.place.placed && Kind::same( found.key, r.key ) && pool_shareable( found, r.frame, queues ) )
                {
                    return take( i, r.frame, queues );
                }
            }
            return add( device, r, queues, {}, {} );
        }

        // 前のフレームの compile() が取った実体を、このフレームでも使う(実体の一覧が変わっていないこと)
        typename Kind::handle reacquire( u32 index, u64 frame, u8 queues ) noexcept
        {
            NE_ASSERT( index < items.size() );
            item& found = items[ index ];
            mark_used( found, frame, found.place.placed ? found.frame_queues : queues );
            return found.handle.get();
        }

        // エイリアシング用: memory の決まった場所(place)に置いた実体を探す。無ければ作る
        pool_acquired acquire_placed( rhi::device& device, const request& r, const pool_placement& place, rhi::memory_handle memory )
        {
            for( u32 i = 0; i < items.size(); ++i )
            {
                item& found = items[ i ];
                if( !found.in_use && found.place.placed && found.place.category == place.category && found.place.offset == place.offset &&
                    Kind::same( found.key, r.key ) )
                {
                    return take( i, r.frame, found.frame_queues );   // 置いた実体はキューで使い回しを決めない
                }
            }
            pool_placement placed = place;
            placed.placed = true;
            return add( device, r, 0, placed, memory );
        }

        // メモリの要件(同じ鍵は1回だけ rhi に尋ねる)
        rhi::memory_requirements requirements( rhi::device& device, const typename Kind::key& key )
        {
            for( const cached_requirements& entry : requirement_cache )
            {
                if( Kind::same( entry.key, key ) )
                {
                    return entry.requirements;
                }
            }
            return requirement_cache.emplace_back( key, Kind::requirements( device, key ) ).requirements;
        }

        // 条件に合う実体を捨てる(GPU の使用が終わってから rhi が解放する)
        template <class Predicate>
        void discard_if( Predicate&& predicate )
        {
            if( std::erase_if( items, predicate ) > 0 )
            {
                ++changes;
            }
        }

        // マークの付いた実体を捨てる(marked[ i ] が items[ i ] に対応する)
        void discard_marked( const std::vector<bool>& marked )
        {
            if( std::find( marked.begin(), marked.end(), true ) == marked.end() )
            {
                return;
            }
            ++changes;
            std::vector<item> kept;
            kept.reserve( items.size() );
            for( std::size_t i = 0; i < items.size(); ++i )
            {
                if( !marked[ i ] )
                {
                    kept.push_back( std::move( items[ i ] ) );
                }
            }
            items = std::move( kept );
        }

    private:
        // このフレームで使ったマーク(collect() と pool_shareable() が見る)
        static void mark_used( item& used, u64 frame, u8 queues ) noexcept
        {
            used.last_used_frame = frame;
            used.frame_queues = queues;
        }

        // 見つけた実体を使い始める
        pool_acquired take( u32 index, u64 frame, u8 queues ) noexcept
        {
            item& found = items[ index ];
            const bool first_user = found.last_used_frame != frame;
            found.in_use = true;
            mark_used( found, frame, queues );
            return { index, first_user };
        }

        pool_acquired add( rhi::device& device, const request& r, u8 queues, const pool_placement& place, rhi::memory_handle memory )
        {
            item created;
            auto handle = Kind::create( device, r.key, std::format( "rg.{}", r.name ), memory, place.offset, created.state );
            if( !handle )
            {
                log_error( "レンダーグラフの一時{} {} を作成できません: {}", Kind::label, r.name, handle.error().message );
                return {};
            }
            created.handle = rhi::unique_handle<typename Kind::handle>( device, handle.value() );
            created.key = r.key;
            mark_used( created, r.frame, queues );
            created.in_use = true;
            created.place = place;
            items.push_back( std::move( created ) );
            ++changes;
            return { static_cast<u32>( items.size() - 1 ), true };
        }
    };

    // フレームをまたぐテクスチャの実体1枚と、その GPU の上の状態
    struct persistent_texture_slot
    {
        rhi::unique_texture texture;
        rhi::resource_state state = rhi::resource_state::common;
    };

    // 2 枚を交互に使うテクスチャ(render_graph::history_texture())
    struct history_texture_entry
    {
        std::array<persistent_texture_slot, 2> slots;
        rg_texture_desc desc;
        rhi::texture_usage usage = rhi::texture_usage::none;
        u32 latest = 0;       // 前のフレームに書いた方(previous)
        bool valid = false;   // latest に中身があるか
        u64 last_used_frame = 0;
    };

    // 1 枚を使い続けるテクスチャ(render_graph::persistent_texture())
    struct persistent_texture_entry
    {
        persistent_texture_slot slot;
        rg_texture_desc desc;
        rhi::texture_usage usage = rhi::texture_usage::none;
        bool valid = false;
        u64 writes = 0;       // 中身が残ったフレームの数
        u64 last_used_frame = 0;
    };

    // フレームをまたいで中身を残すバッファ(render_graph::persistent_buffer())
    struct persistent_buffer_entry
    {
        rhi::unique_buffer buffer;
        rg_buffer_desc desc;
        bool valid = false;
        u64 last_used_frame = 0;
    };

    struct rg_resource_pool::impl
    {
        explicit impl( rhi::device& owner ) : device( owner ) {}

        struct memory_block
        {
            rhi::unique_memory memory;
            u64 size = 0;
        };

        // 区分のメモリの確保(足りなければ作り直す。中の実体は捨てる)
        bool reserve_memory( rhi::memory_category category, u64 size );
        rhi::memory_handle memory( rhi::memory_category category ) const noexcept { return blocks[ static_cast<u32>( category ) ].memory.get(); }
        // 置いた実体を使い始める。同じ場所に重なる別の実体が後に使われていれば true(aliasing バリアが要る)
        bool activate( pool_placement& place );
        void release_all() noexcept;   // すべての実体を空きにする
        void begin_frame() noexcept;   // バッファの状態を common に戻す(D3D12 の暗黙の状態遷移)
        void collect( u64 frame );     // 使われなくなった実体を捨てる
        // 実体の一覧とメモリの世代。変わると、前のフレームの compile() の結果(実体の番号と格納先)は使えない
        u64 generation() const noexcept { return textures.changes + buffers.changes + memory_changes; }

        // すべての実体の、種類によらない部分に fn( const pool_slot& ) を呼ぶ
        template <class Fn>
        void for_each_slot( Fn&& fn ) const
        {
            for( const auto& item : textures.items )
            {
                fn( static_cast<const pool_slot&>( item ) );
            }
            for( const auto& item : buffers.items )
            {
                fn( static_cast<const pool_slot&>( item ) );
            }
        }

        rhi::device& device;
        pool_items<texture_kind> textures;
        pool_items<buffer_kind> buffers;
        // 鍵は「スコープ.名前」(string_view で引ける)。unordered_map の要素は動かないので、グラフはフレームの間ポインタで持つ
        // (捨てるのは collect() だけ)
        string_map<history_texture_entry> history_textures;
        string_map<persistent_texture_entry> persistent_textures;
        string_map<persistent_buffer_entry> persistent_buffers;
        std::array<memory_block, rhi::memory_category_count> blocks = {};
        u64 activation = 0;
        u64 memory_changes = 0;
        u32 max_idle_frames = 60;
        std::vector<bool> texture_discard;   // collect() の作業領域(捨てるマーク)
        std::vector<bool> buffer_discard;
    };

    // =========================================================================
    // グラフ
    // =========================================================================

    struct render_graph::impl
    {
        impl( render_graph& owner, rhi::device& device, rg_resource_pool::impl& pool ) : m_owner( owner ), m_device( device ), m_pool( pool ) {}

        static constexpr u32 no_index = rg_no_index;

        enum class resource_kind : u8
        {
            texture,
            buffer,
            acceleration_structure,   // 取り込んだものだけ。状態はいつも common のまま(遷移しない)で、UAV バリアだけを入れる
        };

        // compile() の結果。宣言(node)の中に持ち、宣言が前のフレームと同じなら前の結果をコピーする(render_graph_plan.cpp)
        struct resource_plan
        {
            u32 first_pass = no_index;
            u32 last_pass = 0;
            rhi::texture_usage texture_usage = rhi::texture_usage::none;
            rhi::buffer_usage buffer_usage = rhi::buffer_usage::none;
            u8 queues = 0;                 // 使うキュー(1 << queue_type)
            bool needed = false;
            bool first_user = false;       // このフレームで最初に実体を使う一時リソース
            bool placed = false;           // エイリアシングで置いた
            bool discard_first = false;    // 描く先にできるのに、最初のアクセスが描く先でない(使い始めにグラフが discard する)
            u32 pool_index = no_index;     // 一時リソースの実体(プールの番号)
        };

        struct pass_plan
        {
            queue_type exec_queue = queue_type::graphics;   // 実際のキュー(graphics か compute)
            bool culled = false;
        };

        struct access_plan
        {
            u32 next = no_index;   // 同じリソースへの次のアクセス
            rhi::resource_state state = rhi::resource_state::common;   // 遷移先(連続する読み取りはまとめる)
        };

        // 前のフレームの compile() の結果と、それを作った宣言の署名
        struct cached_plan
        {
            bool valid = false;
            std::vector<u64> signature;
            u64 pool_generation = 0;   // 結果を作り終えたときのプールの世代(実体の番号がずれていないか)
            std::vector<resource_plan> resources;
            std::vector<pass_plan> passes;
            std::vector<access_plan> accesses;
            rg_statistics statistics;   // compile() が数えるもの
        };

        // 宣言の node(resource_node / access_record / target_record / pass_node)のメンバーは3つに分ける:
        //   計画の入力  compile() の結果を左右する宣言。write_signature() に全部入れる(足したら署名にも足す)
        //   記録の入力  execute() とエラーの文だけが読む宣言(名前、クリアの値など)。署名に入れない
        //   plan        compile() の結果(前のフレームと署名が同じならコピーする)
        // ほかは execute() の途中の状態

        // テクスチャとバッファで共通の追跡(状態、寿命、キュー間の同期)を1つの型で持つ
        struct resource_node
        {
            // 計画の入力(定義は一時リソースのものだけ)
            resource_kind kind = resource_kind::texture;
            bool imported = false;
            rg_texture_desc texture_desc;
            rg_buffer_desc buffer_desc;
            rhi::texture_usage persistent_usage = rhi::texture_usage::none;   // history_texture(): 実体が作られた用途

            // 記録の入力(名前はフレームのアリーナにコピーしたもの)
            std::string_view name;
            rhi::swap_chain* back_buffer = nullptr;
            rhi::resource_state final_state = rhi::resource_state::common;
            bool has_final_state = false;

            resource_plan plan;

            // 実体(インポートしたもの、または compile() でプールの plan.pool_index から取ったもの)
            rhi::texture_handle texture;
            rhi::buffer_handle buffer;
            rhi::acceleration_structure_handle acceleration_structure;

            // execute() の途中の状態(state はインポートしたものなら取り込んだときの状態から始まる)
            rhi::resource_state state = rhi::resource_state::common;
            bool aliasing_barrier = false; // 使い始めに aliasing バリアが要る
            // キュー間の同期のための記録(送信の番号はキューごと)
            bool last_write_uav = false;   // 直前のアクセスが UAV(か加速構造の作成)か
            u8 hazard_queue = 0;           // 最後に書き込んだか状態を変えたキュー
            u32 hazard_submission = no_index;
            std::array<u32, 2> read_submission = { no_index, no_index };   // キューごとの最後の読み取り
            u8 touch_queue = 0;            // 最後に使ったキュー(バッファの状態の減衰に使う)
            u32 touch_submission = no_index;
        };

        struct access_record
        {
            // 計画の入力(pass はパスごとのアクセスの数から決まるので、署名には数を入れる)
            resource_kind kind;
            u32 resource;
            rg_access access;
            u32 pass = 0;

            access_plan plan;
        };

        struct target_record
        {
            // 計画の入力
            u32 texture = no_index;
            rhi::load_op load = rhi::load_op::load;

            // 記録の入力(読み取り専用の深度はアクセスの種類 depth_read で計画に入る)
            std::array<float, 4> clear_color = {};
            float clear_depth = 0.0f;
            bool read_only = false;
            u32 array_slice = 0;
            bool raw_view = false;
        };

        struct pass_node
        {
            // 計画の入力
            queue_type queue = queue_type::graphics;
            u32 first_access = 0;
            u32 access_count = 0;
            std::array<target_record, rhi::command_context::max_color_attachments> colors = {};
            u32 color_count = 0;
            target_record depth;
            bool has_depth = false;
            bool side_effect = false;

            // 記録の入力(名前とスコープはフレームのアリーナにコピーしたもの)
            std::string_view name;
            std::string_view scope;
            void* execute_object = nullptr;
            const void* data = nullptr;
            render_graph::pass_function invoke = nullptr;

            pass_plan plan;
        };

        // パスの GPU 時間: フレームごとに、計ったパスとタイマーを rhi の結果が届くまで持つ
        // passes は前に使った要素(名前の文字列)を書き直して使い回す(毎フレームの確保を避ける)。有効なのは先頭の used 個
        struct timing_record
        {
            u64 frame_number = ~0ull;
            std::vector<rg_pass_timing> passes;
            std::vector<rhi::gpu_timer> timers;
            std::size_t used = 0;

            void add( std::string_view name, std::string_view scope, queue_type queue, rhi::gpu_timer timer )
            {
                if( used == passes.size() )
                {
                    passes.emplace_back();
                }
                rg_pass_timing& p = passes[ used++ ];
                p.name.assign( name );
                p.scope.assign( scope );
                p.queue = queue;
                p.milliseconds = 0.0f;
                p.start_ms = 0.0f;
                timers.push_back( timer );
            }
        };

        // このフレームで使った、フレームをまたぐリソース。execute() の後に中身を残す(commit_persistent())
        struct persistent_use
        {
            history_texture_entry* history = nullptr;      // どれか1つ
            persistent_texture_entry* texture = nullptr;
            persistent_buffer_entry* buffer = nullptr;
            u32 written = no_index;   // 書いたリソースの番号(history は current)
        };

        class executor;   // execute() の中身(render_graph_executor.cpp)

        // --- 宣言 ---
        void reset();
        rg_texture import_texture( std::string_view debug_name, rhi::texture_handle texture, rhi::resource_state current, rhi::resource_state final_state );
        rg_buffer import_buffer( std::string_view debug_name, rhi::buffer_handle buffer, rhi::resource_state current );
        rg_texture import_back_buffer( std::string_view debug_name, rhi::swap_chain& target );
        rg_acceleration_structure import_acceleration_structure( std::string_view debug_name, rhi::acceleration_structure_handle structure );
        rg_texture_history history_texture( std::string_view debug_name, const rg_texture_desc& texture_desc, rhi::texture_usage usage );
        rg_persistent_texture persistent_texture( std::string_view debug_name, const rg_texture_desc& texture_desc, rhi::texture_usage usage );
        rg_persistent_buffer persistent_buffer( std::string_view resource_name, const rg_buffer_desc& graph_desc );
        // フレームをまたぐテクスチャの実体を作る(作れなければエラーを記録して false)
        bool create_persistent_texture( persistent_texture_slot& slot, std::string_view debug_name, std::string_view key,
                                        const rg_texture_desc& graph_desc, rhi::texture_usage usage );
        std::string_view persistent_key( std::string_view debug_name );   // 「スコープ.名前」(フレームのアリーナ)
        // 表から鍵の要素を引く(無ければ作る。ある鍵では確保しない)
        template <class Entry>
        static Entry& persistent_entry( string_map<Entry>& entries, std::string_view key )
        {
            if( const auto it = entries.find( key ); it != entries.end() )
            {
                return it->second;
            }
            return entries.try_emplace( std::string( key ) ).first->second;
        }
        u32 find_imported( u64 key ) const noexcept;   // 取り込んだリソースの番号(無ければ no_index)
        bool used_this_frame( u64 last_used_frame, std::string_view key );
        const rg_texture_desc& desc( rg_texture texture ) const;
        const rg_buffer_desc& desc( rg_buffer buffer ) const;
        std::string_view name( rg_texture texture ) const;
        void set_scope( std::string_view scope );
        void error( std::string_view message );
        u32 add_resource( resource_node&& node );
        void record_access( u32 pass, resource_kind kind, u32 resource, rg_access access );
        bool valid( resource_kind kind, u32 index ) const noexcept;
        u32 begin_pass( std::string_view debug_name, queue_type queue );

        // --- compile(render_graph_compile.cpp) ---
        result<void> compile();
        result<void> fail_compile();   // m_errors をまとめたエラーを返す
        // 前のフレームの結果の使い回し(render_graph_plan.cpp)
        void write_signature( std::vector<u64>& out ) const;   // 計画の入力を並べる
        bool reuse_plan( const std::vector<u64>& signature );   // 署名とプールの世代が前と同じなら、結果をコピーして実体を取る
        void store_plan( std::vector<u64>& signature );          // signature は中身を渡す(空になる)
        void reacquire_pooled( resource_node& resource );        // plan.pool_index の実体を、このフレームでも使う
        void cull_passes();
        void choose_queues();
        std::pair<u32, u32> graphics_neighbors( u32 first, u32 end ) const;
        void compute_lifetimes();
        void track_lifetime( u32 pass, const access_record& access );
        static bool initializes( const pass_node& pass, const access_record& access ) noexcept;
        static void add_usage( resource_node& resource, const access_record& access ) noexcept;
        void check_mixed_accesses( const pass_node& pass );
        void check_persistent_usage();
        void plan_target_initialization();
        void plan_states();
        void allocate_resources();
        // エイリアシング: 候補(区分 × キューの組の中の場所)
        struct alias_candidate
        {
            u32 resource;
            rhi::memory_requirements requirements;
            u32 group;   // 区分 × 2 + キュー(0: graphics、1: compute)
            u64 offset = 0;
        };
        using alias_groups = std::array<u64, rhi::memory_category_count * 2>;
        void plan_aliasing();
        std::vector<alias_candidate> collect_alias_candidates();
        bool starts_as_target( u32 resource ) const noexcept;
        alias_groups place_alias_candidates( std::vector<alias_candidate>& candidates ) const;
        void reserve_alias_memory( const alias_groups& size, alias_groups& base, std::array<bool, rhi::memory_category_count>& reserved );
        void place_aliased( const alias_candidate& c, u64 offset );
        std::string describe( resource_kind kind, u32 index ) const;
        static const char* kind_name( resource_kind kind ) noexcept;
        // 一時リソースの実体をプールから取り、ハンドルを入れる(place があれば、その決まった場所に)。取れなければ false
        bool acquire_pooled( resource_node& resource, const pool_placement* place );
        pool_slot& pooled( const resource_node& resource );   // 実体の、種類によらない部分

        // --- execute ---
        void execute( rhi::command_context& commands );
        bool written( u32 resource ) const noexcept;   // 残ったパスがリソースに書いたか
        void commit_persistent();
        // 一時リソースの実体の、フレームをまたいで残る状態と、エイリアシングの使い始め(aliasing バリアが要るか)
        rhi::resource_state& pooled_state( const resource_node& resource );
        bool activate_placement( const resource_node& resource );
        timing_record& begin_timing();   // 届いた結果を pass_timings() に移し、このフレームの記録を始める

        render_graph& m_owner;
        rhi::device& m_device;
        rg_resource_pool::impl& m_pool;
        frame_arena m_arena;
        u64 m_frame = 0;

        std::vector<resource_node> m_resources;
        std::vector<pass_node> m_passes;
        std::vector<access_record> m_accesses;
        std::vector<std::pair<u64, u32>> m_imported;   // 実体のハンドル → リソース番号(重複の取り込みを防ぐ。数十個なので並べて探す)
        std::vector<persistent_use> m_persistent;
        bool m_history_invalid = false;

        bool m_in_setup = false;   // add_pass() の setup を実行中(begin_pass() から end_pass() まで)
        std::string_view m_scope;   // フレームのアリーナにコピーしたもの
        std::vector<std::string> m_errors;
        bool m_compiled = false;
        cached_plan m_cached_plan;
        std::vector<u64> m_signature;   // 署名の作業領域(フレームをまたいで容量を使い回す)
        bool m_plan_cache_enabled = true;
        bool m_async_compute = true;
        std::optional<shader::view_constants> m_view_constants;   // set_view_constants()(reset() で消える)
        bool m_aliasing = true;
        bool m_pass_timing = true;
        rg_statistics m_statistics;
        std::array<timing_record, rhi::frames_in_flight> m_timing_records;
        std::vector<rg_pass_timing> m_pass_timings;
    };
}
