// render_graph::execute(): コンパイル済みのグラフを、2 つのキュー(graphics と compute)に記録する。
//
// パスは宣言の順に記録し、キューをまたぐ依存があるところでだけ、依存される側のキューを送信(シグナル)して、
// 依存する側のキューに GPU 上の待機を入れる。
//
// - compute キューのコマンドリストは、graphics 専用の状態(レンダーターゲット・深度・ピクセルシェーダーの読み取りなど)
//   との間の遷移ができない。その遷移は graphics キューで行う:
//   * フレームの最初に compute キューで使い始めるリソース: フレームの先頭で(prepare_compute_first_use)
//   * graphics キューのパスの次に compute キューのパスが使うリソース: graphics のパスの直後で(hand_off_to_compute)
//   * それ以外(compute キューで使った後に、compute で遷移できない状態が必要になる): その場で graphics キューが
//     compute を待って遷移し、compute がそれを待つ(transition_for_compute)
// - バッファは送信の完了で common に戻る(D3D12 の暗黙の状態遷移)ので、送信したら状態を common にする。
// - 加速構造は遷移しない。同じキューの同じ送信の中で、作った後に使う・使った後に作り直すときだけ UAV バリアを入れる
//   (送信をまたげば GPU の上で重ならず、キューをまたげば同期で足りる)。

#include "render/render_graph_impl.h"

#include <algorithm>
#include <array>
#include <span>
#include <vector>

namespace ne::render
{
    namespace
    {
        constexpr u32 graphics_slot = 0;
        constexpr u32 compute_slot = 1;

        constexpr u32 slot_of( queue_type queue ) noexcept
        {
            return queue == queue_type::async_compute ? compute_slot : graphics_slot;
        }

        constexpr rhi::queue_type rhi_queue_of( u32 slot ) noexcept
        {
            return slot == compute_slot ? rhi::queue_type::compute : rhi::queue_type::graphics;
        }

        constexpr rhi::resource_state read_states = rhi::resource_state::shader_resource |
                                                    rhi::resource_state::compute_shader_resource |
                                                    rhi::resource_state::index_buffer | rhi::resource_state::indirect_argument |
                                                    rhi::resource_state::copy_source | rhi::resource_state::depth_read |
                                                    rhi::resource_state::resolve_source;

        bool is_read_state( rhi::resource_state state ) noexcept
        {
            return state != rhi::resource_state::common &&
                   ( static_cast<u32>( state ) & ~static_cast<u32>( read_states ) ) == 0;
        }

        // 今の状態から required へ遷移が必要か。読み取りどうしで、今の状態が required を含んでいれば遷移しない。
        // ただし compute キューは、compute キューで使えない状態(ピクセルシェーダーの読み取りなど)を含む状態のリソースを
        // 使えない(読み取りでも遷移が要る)
        bool needs_transition( rhi::resource_state current, rhi::resource_state required, bool write, bool compute ) noexcept
        {
            if( current == required )
            {
                return false;
            }
            if( compute && !rhi::is_compute_queue_state( current ) )
            {
                return true;
            }
            if( !write && is_read_state( current ) && is_read_state( required ) &&
                ( static_cast<u32>( current ) & static_cast<u32>( required ) ) == static_cast<u32>( required ) )
            {
                return false;
            }
            return true;
        }

        // compute キューのコマンドリストで遷移できるか
        bool compute_can_transition( rhi::resource_state before, rhi::resource_state after ) noexcept
        {
            return rhi::is_compute_queue_state( before ) && rhi::is_compute_queue_state( after );
        }

        // compute キューで使う前に、graphics キューで遷移しておく必要があるか
        bool needs_graphics_transition( rhi::resource_state current, rhi::resource_state required, bool write ) noexcept
        {
            return needs_transition( current, required, write, true ) && !compute_can_transition( current, required );
        }
    }

    // execute() の1回分。キューごとの記録の状態を持ち、パスを順に記録する
    class render_graph::impl::executor final
    {
    public:
        executor( impl& graph, rhi::command_context& commands ) : m_graph( graph ), m_timing( graph.begin_timing() )
        {
            m_queues[ graphics_slot ].commands = &commands;
            if( m_graph.m_view_constants )
            {
                m_view = m_graph.m_device.upload_constants( *m_graph.m_view_constants );   // 1 回だけコピー、両方のキューに置く
                commands.set_view_constants( m_view );
            }
        }

        void run()
        {
            prepare_compute_first_use();
            for( u32 pass = 0; pass < m_graph.m_passes.size(); ++pass )
            {
                if( !m_graph.m_passes[ pass ].plan.culled )
                {
                    record_pass( pass );
                }
            }
            finish();
        }

    private:
        struct queue_record
        {
            rhi::command_context* commands = nullptr;   // compute キューは使うときに開く
            u32 submission = 0;          // 記録中の送信の番号
            bool recorded = false;       // 記録中の送信に、何か記録したか
            std::vector<u64> signals;    // 送信の番号 → シグナルした値
            u64 waited_other = 0;        // もう一方のキューの、待機を入れ済みの値
            bool view_bound = false;     // ビューの定数(b2)を置いた
        };

        // =====================================================================
        // フレームの流れ
        // =====================================================================

        // フレームの先頭: compute キューで使い始めるリソースのうち、compute で遷移できないものを graphics で遷移する
        void prepare_compute_first_use()
        {
            for( u32 index = 0; index < m_graph.m_resources.size(); ++index )
            {
                resource_node& resource = m_graph.m_resources[ index ];
                if( resource.plan.first_pass == no_index || m_graph.m_passes[ resource.plan.first_pass ].plan.exec_queue != queue_type::async_compute )
                {
                    continue;
                }
                const std::span<const access_record> accesses = accesses_of( m_graph.m_passes[ resource.plan.first_pass ] );
                const auto first = std::find_if( accesses.begin(), accesses.end(),
                                                 [ & ]( const access_record& access ) { return access.resource == index; } );
                if( first == accesses.end() )
                {
                    continue;
                }
                rhi::resource_state* state = nullptr;
                if( resource.imported )
                {
                    state = &resource.state;
                }
                else if( resource.plan.first_user && resource.plan.pool_index != no_index )
                {
                    state = &m_graph.pooled_state( resource );
                }
                if( state && needs_graphics_transition( *state, first->plan.state, is_write( first->access ) ) )
                {
                    transition_on_graphics( resource, *state, first->plan.state );
                }
            }
        }

        void record_pass( u32 index )
        {
            const pass_node& pass = m_graph.m_passes[ index ];
            const u32 slot = slot_of( pass.plan.exec_queue );
            m_current_pass = index;

            begin_transient_lifetimes( pass, index );
            synchronize_queues( pass, slot );
            if( slot == compute_slot )
            {
                transition_for_compute( pass );
            }

            // ここからパスの中身までを、パスの GPU 時間として計る
            rhi::command_context& commands = commands_of( slot );
            const rhi::gpu_timer timer = m_graph.m_pass_timing ? commands.begin_timer() : rhi::gpu_timer{};
            record_barriers( pass, slot, commands );
            record_body( pass, commands );
            if( timer )
            {
                commands.end_timer( timer );
                m_timing.add( pass.name, pass.scope, pass.plan.exec_queue, timer );
            }
            m_queues[ slot ].recorded = true;
            if( slot == compute_slot )
            {
                ++m_graph.m_statistics.async_passes;
            }

            record_usage( pass, slot );
            if( slot == graphics_slot )
            {
                hand_off_to_compute( pass );
            }
            end_transient_lifetimes( pass, index );
        }

        // compute キューの残りを送信して graphics キューと合流し、インポートしたリソースを指定の状態に戻す
        void finish()
        {
            queue_record& compute = m_queues[ compute_slot ];
            if( compute.recorded )
            {
                submit( compute_slot );
            }
            if( !compute.signals.empty() )
            {
                wait_for( graphics_slot, static_cast<u32>( compute.signals.size() - 1 ) );
            }

            m_barriers.clear();
            for( resource_node& resource : m_graph.m_resources )
            {
                if( resource.imported && resource.has_final_state && resource.state != resource.final_state )
                {
                    m_barriers.push_back( transition( resource, resource.state, resource.final_state ) );
                    resource.state = resource.final_state;
                }
            }
            issue_barriers( commands_of( graphics_slot ) );
        }

        // =====================================================================
        // パスの手順(record_pass() が順に呼ぶ)
        // =====================================================================

        // 一時リソースは、使い始めるときに実体の今の状態を引き継ぐ(重ねて置いたものは、ここで使い替える)
        void begin_transient_lifetimes( const pass_node& pass, u32 index )
        {
            for( const access_record& access : accesses_of( pass ) )
            {
                resource_node& resource = resource_of( access );
                if( resource.imported || resource.plan.first_pass != index || resource.plan.pool_index == no_index || resource.aliasing_barrier )
                {
                    continue;
                }
                resource.state = m_graph.pooled_state( resource );
                resource.last_write_uav = false;
                if( resource.plan.placed )
                {
                    resource.aliasing_barrier = m_graph.activate_placement( resource );
                }
            }
        }

        // 1. キュー間の同期: もう一方のキューの使用を待つ
        void synchronize_queues( const pass_node& pass, u32 slot )
        {
            for( const access_record& access : accesses_of( pass ) )
            {
                const resource_node& resource = resource_of( access );
                const bool write = is_write( access.access );
                sync_resource( slot, resource, write || needs_transition( resource.state, access.plan.state, write, slot == compute_slot ) );
            }
        }

        // 2. compute キューで遷移できないものは、graphics キューが compute の使用を待ってから遷移して渡す
        void transition_for_compute( const pass_node& pass )
        {
            for( const access_record& access : accesses_of( pass ) )
            {
                resource_node& resource = resource_of( access );
                if( needs_graphics_transition( resource.state, access.plan.state, is_write( access.access ) ) )
                {
                    sync_resource( graphics_slot, resource, true );
                    transition_on_graphics( resource, resource.state, access.plan.state );
                    wait_for( compute_slot, m_queues[ graphics_slot ].submission );
                }
            }
        }

        // 3. このキューのバリア(aliasing、使い始めの discard、UAV、状態遷移)
        void record_barriers( const pass_node& pass, u32 slot, rhi::command_context& commands )
        {
            m_barriers.clear();
            for( const access_record& access : accesses_of( pass ) )
            {
                resource_node& resource = resource_of( access );
                if( resource.aliasing_barrier )
                {
                    const rhi::resource_barrier barrier = rhi::resource_barrier::aliasing( target_of( resource ) );
                    m_barriers.push_back( barrier );
                    resource.aliasing_barrier = false;
                    ++m_graph.m_statistics.aliasing_barriers;
                }
            }
            discard_first_use( pass, slot, commands );
            m_structure_barriers.clear();
            for( const access_record& access : accesses_of( pass ) )
            {
                resource_node& resource = resource_of( access );
                if( resource.kind == resource_kind::acceleration_structure )
                {
                    add_structure_barrier( resource, access, slot );
                    continue;
                }
                if( access.access == rg_access::unordered_access && resource.state == rhi::resource_state::unordered_access )
                {
                    // 同じキューで UAV への書き込みが続くときだけ UAV バリア(別のキューなら同期で足りる)
                    if( resource.last_write_uav && resource.touch_queue == slot )
                    {
                        const rhi::resource_barrier barrier = rhi::resource_barrier::uav( target_of( resource ) );
                        m_barriers.push_back( barrier );
                    }
                    resource.last_write_uav = false;   // 同じパスで2回入れない
                    continue;
                }
                if( needs_transition( resource.state, access.plan.state, is_write( access.access ), slot == compute_slot ) )
                {
                    m_barriers.push_back( transition( resource, resource.state, access.plan.state ) );
                    resource.state = access.plan.state;
                    resource.hazard_queue = static_cast<u8>( slot );
                    resource.hazard_submission = m_queues[ slot ].submission;
                }
            }
            issue_barriers( commands );
            for( const rhi::acceleration_structure_handle structure : m_structure_barriers )
            {
                commands.uav_barrier( structure );
            }
            m_graph.m_statistics.barriers += static_cast<u32>( m_structure_barriers.size() );
        }

        // 加速構造: 同じキューの同じ送信の中で、前のアクセスか今のアクセスが作成なら UAV バリア(同じパスで1回)
        void add_structure_barrier( const resource_node& resource, const access_record& access, u32 slot )
        {
            const bool same_submission = resource.touch_queue == slot && resource.touch_submission == m_queues[ slot ].submission;
            if( !same_submission || !( resource.last_write_uav || is_write( access.access ) ) )
            {
                return;
            }
            if( std::find( m_structure_barriers.begin(), m_structure_barriers.end(), resource.acceleration_structure ) == m_structure_barriers.end() )
            {
                m_structure_barriers.push_back( resource.acceleration_structure );
            }
        }

        // 描く先にできるのに描く先として使い始めない一時テクスチャを、描く先の状態にして discard する
        // (aliasing バリアの後。compile() が graphics キューのパスだけにしている)
        void discard_first_use( const pass_node& pass, u32 slot, rhi::command_context& commands )
        {
            m_discards.clear();
            for( const access_record& access : accesses_of( pass ) )
            {
                resource_node& resource = resource_of( access );
                if( !resource.plan.discard_first || resource.plan.first_pass != m_current_pass ||
                    std::find( m_discards.begin(), m_discards.end(), resource.texture ) != m_discards.end() )
                {
                    continue;
                }
                const rhi::resource_state target = has_flag( resource.plan.texture_usage, rhi::texture_usage::depth_stencil )
                                                       ? rhi::resource_state::depth_write
                                                       : rhi::resource_state::render_target;
                if( resource.state != target )
                {
                    m_barriers.push_back( transition( resource, resource.state, target ) );
                    resource.state = target;
                    resource.hazard_queue = static_cast<u8>( slot );
                    resource.hazard_submission = m_queues[ slot ].submission;
                }
                m_discards.push_back( resource.texture );
            }
            if( m_discards.empty() )
            {
                return;
            }
            issue_barriers( commands );
            m_barriers.clear();
            for( const rhi::texture_handle texture : m_discards )
            {
                commands.discard( texture );
            }
        }

        // 4. レンダーパスと、パスの中身
        void record_body( const pass_node& pass, rhi::command_context& commands )
        {
            const bool render_pass = pass.color_count > 0 || pass.has_depth;
            if( render_pass )
            {
                begin_render_pass( pass, commands );
            }
            rg_context context( m_graph.m_owner, commands, m_graph.m_device );
            pass.invoke( pass.execute_object, pass.data, context );
            if( render_pass )
            {
                commands.end_render_pass();
            }
        }

        // 5. 使用の記録(次のパスの同期と UAV バリアの判断に使う)
        void record_usage( const pass_node& pass, u32 slot )
        {
            const u32 submission = m_queues[ slot ].submission;
            for( const access_record& access : accesses_of( pass ) )
            {
                resource_node& resource = resource_of( access );
                if( is_write( access.access ) )
                {
                    resource.hazard_queue = static_cast<u8>( slot );
                    resource.hazard_submission = submission;
                    resource.read_submission = { no_index, no_index };
                }
                else
                {
                    resource.read_submission[ slot ] = submission;
                }
                resource.touch_queue = static_cast<u8>( slot );
                resource.touch_submission = submission;
            }
            for( const access_record& access : accesses_of( pass ) )
            {
                resource_of( access ).last_write_uav =
                    access.access == rg_access::unordered_access || access.access == rg_access::acceleration_structure_build;
            }
        }

        // 6. graphics のパスの直後: 次に compute キューのパスが使うリソースを、compute で使える状態にしておく
        void hand_off_to_compute( const pass_node& pass )
        {
            for( const access_record& access : accesses_of( pass ) )
            {
                if( access.plan.next == no_index )
                {
                    continue;
                }
                const access_record& next = m_graph.m_accesses[ access.plan.next ];
                if( next.pass == access.pass || m_graph.m_passes[ next.pass ].plan.exec_queue != queue_type::async_compute )
                {
                    continue;
                }
                resource_node& resource = resource_of( access );
                if( needs_graphics_transition( resource.state, next.plan.state, is_write( next.access ) ) )
                {
                    transition_on_graphics( resource, resource.state, next.plan.state );
                }
            }
        }

        // 7. 使い終わった一時リソースの状態を実体に戻す(次に同じ実体を使うリソースが引き継ぐ)
        void end_transient_lifetimes( const pass_node& pass, u32 index )
        {
            for( const access_record& access : accesses_of( pass ) )
            {
                const resource_node& resource = resource_of( access );
                if( !resource.imported && resource.plan.last_pass == index && resource.plan.pool_index != no_index )
                {
                    m_graph.pooled_state( resource ) = resource.state;
                }
            }
        }

        // =====================================================================
        // キュー
        // =====================================================================

        rhi::command_context& commands_of( u32 slot )
        {
            queue_record& queue = m_queues[ slot ];
            if( !queue.commands )
            {
                queue.commands = &m_graph.m_device.compute_context();
                if( m_view && !queue.view_bound )
                {
                    queue.commands->set_view_constants( m_view );   // rhi は開き直したリストにも置き直すので、1 回でよい
                    queue.view_bound = true;
                }
            }
            return *queue.commands;
        }

        // slot のキューを送信する。そのキューで使ったバッファは common に戻る
        void submit( u32 slot )
        {
            queue_record& queue = m_queues[ slot ];
            queue.signals.push_back( m_graph.m_device.submit( rhi_queue_of( slot ) ) );
            for( resource_node& resource : m_graph.m_resources )
            {
                if( resource.kind != resource_kind::buffer || resource.touch_queue != slot ||
                    resource.touch_submission != queue.submission )
                {
                    continue;
                }
                resource.state = rhi::resource_state::common;
                resource.last_write_uav = false;
                if( !resource.imported && resource.plan.pool_index != no_index && resource.plan.last_pass <= m_current_pass )
                {
                    m_graph.pooled_state( resource ) = rhi::resource_state::common;
                }
            }
            ++queue.submission;
            queue.recorded = false;
            if( slot == compute_slot )
            {
                queue.commands = nullptr;   // 次に使うときに開き直す
            }
        }

        // slot のキューの、これから記録するコマンドが、もう一方のキューの送信 submission までの完了を待つようにする
        void wait_for( u32 slot, u32 submission )
        {
            if( submission == no_index )
            {
                return;
            }
            const u32 other = 1 - slot;
            if( submission >= m_queues[ other ].signals.size() )
            {
                submit( other );
            }
            const u64 value = m_queues[ other ].signals[ submission ];
            if( value <= m_queues[ slot ].waited_other )
            {
                return;
            }
            if( m_queues[ slot ].recorded )
            {
                submit( slot );   // 待機はそれ以後に送信するコマンドにだけ効く
            }
            m_graph.m_device.queue_wait( rhi_queue_of( slot ), rhi_queue_of( other ), value );
            m_queues[ slot ].waited_other = value;
            ++m_graph.m_statistics.queue_waits;
        }

        // resource を slot のキューで使う前に、もう一方のキューの使用を待つ(changes: 書き込みか状態の変更)
        void sync_resource( u32 slot, const resource_node& resource, bool changes )
        {
            const u32 other = 1 - slot;
            if( changes )
            {
                wait_for( slot, resource.read_submission[ other ] );
            }
            if( resource.hazard_queue == other )
            {
                wait_for( slot, resource.hazard_submission );
            }
        }

        // =====================================================================
        // バリア
        // =====================================================================

        // バリアなどの対象にするリソース(バックバッファはスワップチェーンの今のもの)
        static rhi::resource_ref target_of( const resource_node& resource ) noexcept
        {
            NE_ASSERT( resource.kind != resource_kind::acceleration_structure );   // 加速構造は遷移しない
            if( resource.back_buffer )
            {
                return rhi::resource_ref::back_buffer( *resource.back_buffer );
            }
            return resource.kind == resource_kind::texture ? rhi::resource_ref( resource.texture ) : rhi::resource_ref( resource.buffer );
        }

        static rhi::resource_barrier transition( const resource_node& resource, rhi::resource_state before, rhi::resource_state after )
        {
            return rhi::resource_barrier::transition( target_of( resource ), before, after );
        }

        void issue_barriers( rhi::command_context& commands )
        {
            if( !m_barriers.empty() )
            {
                commands.barriers( m_barriers );
                m_graph.m_statistics.barriers += static_cast<u32>( m_barriers.size() );
            }
        }

        // graphics キューで state から after へ遷移して、compute キューへ渡す
        void transition_on_graphics( resource_node& resource, rhi::resource_state& state, rhi::resource_state after )
        {
            const rhi::resource_barrier barrier = transition( resource, state, after );
            commands_of( graphics_slot ).barriers( std::span( &barrier, 1 ) );
            ++m_graph.m_statistics.barriers;
            state = after;
            m_queues[ graphics_slot ].recorded = true;
            resource.hazard_queue = graphics_slot;
            resource.hazard_submission = m_queues[ graphics_slot ].submission;
            resource.read_submission = { no_index, no_index };
        }

        void begin_render_pass( const pass_node& pass, rhi::command_context& commands ) const
        {
            std::array<rhi::color_attachment, rhi::command_context::max_color_attachments> colors;
            for( u32 c = 0; c < pass.color_count; ++c )
            {
                const resource_node& target = m_graph.m_resources[ pass.colors[ c ].texture ];
                colors[ c ].target = target_of( target );
                colors[ c ].load = pass.colors[ c ].load;
                colors[ c ].clear_color = pass.colors[ c ].clear_color;
                colors[ c ].raw_view = pass.colors[ c ].raw_view;
            }
            rhi::render_pass_desc desc;
            desc.colors = std::span<const rhi::color_attachment>( colors.data(), pass.color_count );
            if( pass.has_depth )
            {
                desc.depth.texture = m_graph.m_resources[ pass.depth.texture ].texture;
                desc.depth.load = pass.depth.load;
                desc.depth.clear_depth = pass.depth.clear_depth;
                desc.depth.read_only = pass.depth.read_only;
                desc.depth.array_slice = pass.depth.array_slice;
            }
            commands.begin_render_pass( desc );
        }

        // =====================================================================

        std::span<const access_record> accesses_of( const pass_node& pass ) const
        {
            return std::span( m_graph.m_accesses ).subspan( pass.first_access, pass.access_count );
        }

        resource_node& resource_of( const access_record& access ) { return m_graph.m_resources[ access.resource ]; }

        impl& m_graph;
        timing_record& m_timing;
        std::array<queue_record, 2> m_queues;
        std::vector<rhi::resource_barrier> m_barriers;
        std::vector<rhi::texture_handle> m_discards;   // discard_first_use() の作業用
        std::vector<rhi::acceleration_structure_handle> m_structure_barriers;   // record_barriers() の作業用
        u32 m_current_pass = 0;
        rhi::frame_constants m_view;   // ビューの定数(b2)。graphics と compute のキューで同じものを置く
    };

    void render_graph::impl::execute( rhi::command_context& commands )
    {
        NE_ASSERT( m_compiled );
        if( !m_compiled )
        {
            return;
        }
        m_compiled = false;
        executor( *this, commands ).run();
        commit_persistent();
    }

    bool render_graph::impl::written( u32 resource ) const noexcept
    {
        for( const pass_node& pass : m_passes )
        {
            if( pass.plan.culled )
            {
                continue;
            }
            for( u32 a = pass.first_access; a < pass.first_access + pass.access_count; ++a )
            {
                const access_record& access = m_accesses[ a ];
                if( access.resource == resource && is_write( access.access ) )
                {
                    return true;
                }
            }
        }
        return false;
    }

    // フレームをまたぐリソース: execute() の終わりに、取り込んだテクスチャはどちらも final_state(shader_resource)に
    // なっている。中身を残すのは書いたものだけ(2 枚のテクスチャは書いた方が次のフレームの previous になる)
    void render_graph::impl::commit_persistent()
    {
        for( const persistent_use& use : m_persistent )
        {
            const bool kept = written( use.written );
            if( use.history != nullptr )
            {
                use.history->slots[ 0 ].state = rhi::resource_state::shader_resource;
                use.history->slots[ 1 ].state = rhi::resource_state::shader_resource;
                if( kept )
                {
                    use.history->latest = 1 - use.history->latest;
                    use.history->valid = true;
                }
            }
            else if( use.texture != nullptr )
            {
                use.texture->slot.state = rhi::resource_state::shader_resource;
                if( kept )
                {
                    use.texture->valid = true;
                    ++use.texture->writes;
                }
            }
            else if( kept )
            {
                use.buffer->valid = true;
            }
        }
    }
}
