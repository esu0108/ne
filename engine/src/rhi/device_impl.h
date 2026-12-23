#pragma once

#include "ne/core/pool.h"
#include "ne/rhi/command_context.h"
#include "ne/rhi/device.h"
#include "ne/rhi/swap_chain.h"

#include "rhi/d3d12_common.h"
#include "rhi/descriptor_heap.h"
#include "rhi/queue.h"

#include <array>
#include <atomic>
#include <mutex>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace D3D12MA
{
    class Allocator;
    class Allocation;
}

namespace ne::rhi
{
    // ルートシグネチャのパラメータ番号(command_context.h の説明と対応)
    enum root_parameter : u32
    {
        root_parameter_constants = 0,   // b0 space0
        root_parameter_cbv = 1,         // b1 space0
        root_parameter_view = 2,        // b2 space0(ビューごとの共通の定数)
        root_parameter_srv_table = 3,   // t0 space1(境界なし)
        root_parameter_uav_table = 4,   // u0 space0
        root_parameter_texture_table = 5,   // t0 space2(境界なし、Texture2D)
        root_parameter_texture_array_table = 6,   // t0 space3(境界なし、Texture2DArray)
        root_parameter_texture_cube_table = 7,    // t0 space4(境界なし、TextureCube)
        root_parameter_acceleration_structure_table = 8,   // t0 space5(境界なし、RaytracingAccelerationStructure)
        root_parameter_texture_ms_table = 9,      // t0 space6(境界なし、Texture2DMS。MSAA のテクスチャ)
        root_parameter_count,
    };

    struct pipeline_entry
    {
        com_ptr<ID3D12PipelineState> pso;
        D3D12_PRIMITIVE_TOPOLOGY topology = D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
        bool compute = false;
    };

    struct command_signature_entry
    {
        com_ptr<ID3D12CommandSignature> signature;
        u32 stride = 0;
    };

    struct buffer_entry
    {
        com_ptr<ID3D12Resource> resource;
        D3D12MA::Allocation* allocation = nullptr;
        u64 size = 0;
        buffer_usage usage = buffer_usage::none;
        memory_type memory = memory_type::gpu;
        u32 srv = shader_visible_heap::invalid_index;   // バインドレス番号(ByteAddressBuffer)
        u32 uav = cpu_descriptor_heap::invalid_index;   // RWByteAddressBuffer(シェーダーから見えないヒープ。使うときにコピーする)
        std::byte* mapped = nullptr;
    };

    // レイトレーシングの加速構造(raytracing.cpp)
    struct acceleration_structure_entry
    {
        com_ptr<ID3D12Resource> resource;   // UAV を許したバッファ。ずっと RAYTRACING_ACCELERATION_STRUCTURE の状態
        D3D12MA::Allocation* allocation = nullptr;
        acceleration_structure_kind kind = acceleration_structure_kind::bottom_level;
        u64 size = 0;
        D3D12_GPU_VIRTUAL_ADDRESS address = 0;
        u32 srv = shader_visible_heap::invalid_index;   // TLAS のバインドレス番号
    };

    struct memory_entry
    {
        D3D12MA::Allocation* allocation = nullptr;
        u64 size = 0;
        memory_category category = memory_category::buffers;
    };

    struct texture_entry
    {
        com_ptr<ID3D12Resource> resource;
        D3D12MA::Allocation* allocation = nullptr;
        u32 width = 0;
        u32 height = 0;
        format texture_format = format::unknown;
        u32 rtv = cpu_descriptor_heap::invalid_index;
        u32 dsv = cpu_descriptor_heap::invalid_index;
        u32 dsv_read_only = cpu_descriptor_heap::invalid_index;   // 深度の読み取り専用(depth_read と SRV の併用)
        u32 srv = shader_visible_heap::invalid_index;
        u32 uav = cpu_descriptor_heap::invalid_index;   // RWTexture2D(シェーダーから見えないヒープ。使うときにコピーする)
        texture_usage usage = texture_usage::none;
        texture_dimension dimension = texture_dimension::texture_2d;
        u32 array_size = 1;
        u32 mip_levels = 1;
        u32 sample_count = 1;   // MSAA の見本の数
        std::array<u32, max_texture_array_size> slice_dsvs = filled_invalid<max_texture_array_size>();   // 配列のスライスごとの DSV(0 は dsv)
        std::array<u32, max_texture_uav_mip_levels> mip_uavs = filled_invalid<max_texture_uav_mip_levels>();   // mip ごとの UAV(0 は uav)

        template <std::size_t N>
        static constexpr std::array<u32, N> filled_invalid() noexcept
        {
            std::array<u32, N> a = {};
            a.fill( cpu_descriptor_heap::invalid_index );
            return a;
        }
    };

    // GPU の使用が終わるまで解放を待つもの
    struct deferred_release
    {
        com_ptr<IUnknown> object;
        D3D12MA::Allocation* allocation = nullptr;
        u32 persistent_descriptor = shader_visible_heap::invalid_index;
        u32 rtv_descriptor = cpu_descriptor_heap::invalid_index;
        u32 dsv_descriptor = cpu_descriptor_heap::invalid_index;
        u32 uav_descriptor = cpu_descriptor_heap::invalid_index;
        u32 dsv_read_only_descriptor = cpu_descriptor_heap::invalid_index;
        std::array<u32, max_texture_array_size> slice_dsv_descriptors = texture_entry::filled_invalid<max_texture_array_size>();
        std::array<u32, max_texture_uav_mip_levels> mip_uav_descriptors =
            texture_entry::filled_invalid<max_texture_uav_mip_levels>();
        std::array<u64, queue_type_count> fences = {};   // キューごとに、この値まで完了したら解放してよい
    };

    // 実体と、それが持つディスクリプタすべての解放の記録(fences は defer_release() が入れる)
    inline deferred_release release_of( const buffer_entry& e )
    {
        deferred_release r;
        r.object = com_ptr<IUnknown>( e.resource.get() );
        r.allocation = e.allocation;
        r.persistent_descriptor = e.srv;
        r.uav_descriptor = e.uav;
        return r;
    }

    inline deferred_release release_of( const texture_entry& e )
    {
        deferred_release r;
        r.object = com_ptr<IUnknown>( e.resource.get() );
        r.allocation = e.allocation;
        r.persistent_descriptor = e.srv;
        r.rtv_descriptor = e.rtv;
        r.dsv_descriptor = e.dsv;
        r.uav_descriptor = e.uav;
        r.dsv_read_only_descriptor = e.dsv_read_only;
        r.slice_dsv_descriptors = e.slice_dsvs;
        r.mip_uav_descriptors = e.mip_uavs;
        return r;
    }

    inline deferred_release release_of( const acceleration_structure_entry& e )
    {
        deferred_release r;
        r.object = com_ptr<IUnknown>( e.resource.get() );
        r.allocation = e.allocation;
        r.persistent_descriptor = e.srv;
        return r;
    }

    // copy キューでの転送
    struct upload_batch
    {
        com_ptr<ID3D12CommandAllocator> allocator;
        u64 fence = 0;   // copy キューのフェンス値。完了したら allocator を再利用できる
    };

    // フレームごとの一時的な転送領域(UPLOAD ヒープ、常時マップ)。定数とバッファの部分更新に使う
    struct transient_constants
    {
        static constexpr u64 alignment = D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT;   // 定数は 256
        static constexpr u64 segment_size = 8u << 20;                                       // 1 フレームあたり 8MB

        com_ptr<ID3D12Resource> resource;
        D3D12MA::Allocation* allocation = nullptr;
        std::byte* mapped = nullptr;
        D3D12_GPU_VIRTUAL_ADDRESS gpu_address = 0;
        u64 segment_begin = 0;
        u64 used = 0;
    };

    struct command_context::impl
    {
        device::impl* owner = nullptr;
        ID3D12GraphicsCommandList* list = nullptr;
        bool compute = false;   // 最後に設定したパイプラインがコンピュートか(ルート引数の設定先)
        bool compute_list = false;   // compute キューのコマンドリスト(描画・レンダーパスは使えない)
        bool in_render_pass = false;   // begin_render_pass() の中
        D3D12_GPU_VIRTUAL_ADDRESS view_constants = 0;   // set_view_constants() で置いた b2(このフレームの間。0 なら無し)

        void bind_view_constants() const;   // view_constants を list のルート引数に置く(リストを開き直したとき)
    };

    struct device::impl
    {
        impl();
        ~impl();

        result<void> initialize( const device_desc& desc );

        // initialize() の段(この順に呼ぶ。device_init.cpp)
        result<void> enable_debug_layers();
        result<void> create_factory_and_adapter();
        result<void> configure_debug_messages();
        result<void> query_caps();
        result<void> create_queues();
        result<void> create_allocator();
        result<void> create_descriptor_heaps();
        result<void> create_root_signature();
        result<void> create_command_lists();
        result<void> create_constant_buffers();

        queue& get_queue( queue_type type ) noexcept { return queues[ static_cast<u32>( type ) ]; }
        queue& graphics_queue() noexcept { return get_queue( queue_type::graphics ); }

        // 転送と一時領域(upload.cpp)
        // dst の dst_offset へ data を転送する(copy キュー)
        result<void> upload_buffer( ID3D12Resource* dst, u64 dst_offset, std::span<const std::byte> data );
        result<void> upload_texture( ID3D12Resource* dst, const D3D12_RESOURCE_DESC& resource_desc,
                                     std::span<const texture_subresource_data> data );
        // copy キューで1回送信する(record に転送元と copy のコマンドリストを渡す)
        template <class F>
        result<void> submit_copy( ID3D12Resource* staging, D3D12MA::Allocation* staging_allocation, F&& record );

        // このフレームの一時領域に data をコピーし、その位置(リソース先頭からのオフセット)を返す。失敗したら UINT64_MAX
        u64 allocate_transient( std::span<const std::byte> data, u64 alignment );

        // このフレームの一時領域から定数を確保する。失敗したら 0
        D3D12_GPU_VIRTUAL_ADDRESS allocate_constants( std::span<const std::byte> data );

        // 遅延解放(device.cpp)。GPU が使い終わったものを解放する(force なら待たずに全部)
        void defer_release( deferred_release entry );
        void defer_release( com_ptr<IUnknown> object, D3D12MA::Allocation* allocation = nullptr );   // ディスクリプタの無いもの
        void process_deferred( bool force );

        // D3D12 / DXGI の呼び出しの結果を確認する(device.cpp)。どのスレッドから呼んでもよい。what は文字列リテラル。
        //   check():  失敗を呼び出し側がエラーとして返せるとき。成功なら true。デバイスの喪失なら lost を立てる。
        //             それ以外の失敗はログに出すだけ(同じ what は 1 回だけ)
        //   report(): 失敗したら続けられないとき(毎フレームの Reset / Close / Signal / Wait / Present)。
        //             どんな失敗でも lost を立てる。lost は戻らない(作り直しは無い)
        [[nodiscard]] bool check( HRESULT hr, std::string_view what );
        void report( HRESULT hr, std::string_view what );
        std::atomic<bool> lost = false;
        // check / report の中だけで使う
        void lose( HRESULT hr, std::string_view what );   // lost を立て、最初の 1 回だけ理由と DRED の案内を出す
        std::mutex failures_mutex;
        std::unordered_set<std::string_view> reported_failures;   // ログに出した what(同じ失敗を毎フレーム出さない)

        // 機能の問い合わせ(device_init.cpp。D3D12 の機能はすべてこれで問い合わせる)。ID3D12Device16 があれば CheckFeatureSupport1 に Agility SDK のバージョンを渡し、
        // 報告される機能をそのバージョンの範囲に抑える
        HRESULT check_feature( D3D12_FEATURE feature, void* data, UINT size ) const;
        u32 query_highest_shader_model() const;

        template <class T>
        HRESULT check_feature( D3D12_FEATURE feature, T& data ) const
        {
            return check_feature( feature, &data, sizeof( T ) );
        }

        device_desc desc;
        device_caps caps;

        com_ptr<IDXGIFactory6> factory;
        com_ptr<IDXGIAdapter1> adapter;
        com_ptr<ID3D12Device> d3d;
        com_ptr<ID3D12Device16> d3d16;   // CheckFeatureSupport1 用(無ければ空)
        com_ptr<ID3D12Device5> d3d5;     // レイトレーシング(DXR が無ければ空)
        com_ptr<ID3D12Device6> d3d6;     // SetBackgroundProcessingMode 用(無ければ空)
        com_ptr<ID3D12InfoQueue1> info_queue;
        DWORD info_queue_cookie = 0;
        D3D12MA::Allocator* allocator = nullptr;

        std::array<queue, queue_type_count> queues;

        com_ptr<ID3D12RootSignature> root_signature;
        shader_visible_heap shader_heap;
        cpu_descriptor_heap rtv_heap;
        cpu_descriptor_heap dsv_heap;
        cpu_descriptor_heap uav_heap;   // バッファの UAV の元(set_unordered_access でリング領域へコピーする)
        u32 null_uav_descriptor = cpu_descriptor_heap::invalid_index;

        std::array<com_ptr<ID3D12CommandAllocator>, frames_in_flight> command_allocators;
        com_ptr<ID3D12GraphicsCommandList> command_list;

        // 非同期コンピュート(compute キュー)。コマンドリストはフレームで最初に使うときに開く
        std::array<com_ptr<ID3D12CommandAllocator>, frames_in_flight> compute_allocators;
        com_ptr<ID3D12GraphicsCommandList> compute_list;
        bool compute_open = false;

        // GPU の時間の計測(device_timers.cpp)。タイマー1つがタイムスタンプ2つ。フレームごとに max_gpu_timers 個の範囲を持ち、
        // end_timer() でその場で読み戻し用のバッファへ書き出す(書いたキューのコマンドリストで)。
        // 読み戻し用のバッファはキューごとに分ける(2 つのキューが同じバッファへ同時に書かないように)
        struct timer_frame
        {
            u64 frame_number = ~0ull;   // この範囲を最後に使ったフレーム(~0 なら未使用)
            u32 count = 0;
            std::array<u8, max_gpu_timers> compute = {};   // compute キューで計ったか(周波数を選ぶ)
            // キューごとの時計の合わせ(GetClockCalibration。このフレームを記録し始めたとき): GPU のタイムスタンプと CPU の QPC の組
            std::array<u64, 2> gpu_calibration = {};
            std::array<u64, 2> cpu_calibration = {};
            bool calibrated = false;
        };
        struct timer_set
        {
            com_ptr<ID3D12QueryHeap> heap;
            std::array<com_ptr<ID3D12Resource>, 2> readback;          // graphics / compute キュー
            std::array<D3D12MA::Allocation*, 2> allocation = {};
            std::array<const u64*, 2> ticks = {};                     // 常時マップ
            std::array<double, 2> ticks_per_ms = {};     // graphics / compute キュー
            std::array<timer_frame, frames_in_flight> frames;
            std::vector<float> completed_ms;             // GPU の完了を待ち終えた最新のフレームの結果
            std::vector<float> completed_begin_ms;       // 同じフレームの開始の時刻(最初のタイマーの開始が 0)
            double cpu_ticks_per_ms = 0.0;               // QPC
            u64 completed_frame = 0;
            gpu_timer frame_timer;                       // フレーム全体(begin_frame 〜 end_frame)
        };
        timer_set timers;
        void create_timers();    // 失敗したら計測なし(タイマーは無効になる)
        void collect_timers();   // begin_frame() で、このフレームの範囲を前回使ったフレームの結果を読む
        void calibrate_timers( timer_frame& frame );   // キューごとの時計の合わせを取る(取れなければ calibrated が false)
        gpu_timer begin_timer( ID3D12GraphicsCommandList* list, bool compute );
        void end_timer( ID3D12GraphicsCommandList* list, gpu_timer timer );
        u32 timer_query( u32 timer ) const noexcept { return ( frame_index * max_gpu_timers + timer ) * 2; }

        u64 compute_last_signal = 0;        // compute キューの、このフレームで最後にシグナルした値
        u64 graphics_waited_compute = 0;    // graphics キューに待機を入れ済みの compute の値
        u64 compute_waited_copy_fence = 0;  // compute キューに待機を入れ済みの copy の値
        u64 previous_frame_fence = 0;       // 前のフレームの終わりに graphics キューでシグナルした値
        void prepare_list( ID3D12GraphicsCommandList* list, bool graphics );   // フレームの流れ(device.cpp)
        void execute_list( queue_type type );   // Close して送信する(copy の転送を待ってから)
        std::array<u64, frames_in_flight> frame_fences = {};
        u64 frame_number = 0;
        u32 frame_index = 0;
        bool in_frame = false;
        // リソース(プール・ディスクリプタのヒープ・解放待ちの列・キュー)を守る。device の作成・破棄・ハンドルの問い合わせ・submit() などと、スワップチェーンの作り直しが取る。
        // 描画スレッドは begin_frame() から end_frame() まで持つ(記録中の pool の参照を守る。中の作成・破棄は同じスレッドなので再帰で通る)。
        // ほかのスレッドの作成・破棄は、描画中のフレームが終わるまで待つ
        std::recursive_mutex resource_mutex;
        std::unique_lock<std::recursive_mutex> frame_lock;

        pool<pipeline_tag, pipeline_entry> pipelines;
        pool<buffer_tag, buffer_entry> buffers;
        pool<texture_tag, texture_entry> textures;
        pool<memory_tag, memory_entry> memories;
        pool<command_signature_tag, command_signature_entry> command_signatures;
        pool<acceleration_structure_tag, acceleration_structure_entry> acceleration_structures;

        // copy キューでの転送
        std::vector<upload_batch> upload_batches;
        com_ptr<ID3D12GraphicsCommandList> copy_list;
        u64 pending_copy_fence = 0;   // graphics キューが待つべき copy キューのフェンス値
        u64 waited_copy_fence = 0;    // graphics キューに待機を入れ済みの値

        transient_constants constants;
        std::vector<deferred_release> deferred;
        std::vector<swap_chain::impl*> present_list;   // このフレームで描画したスワップチェーン

        command_context::impl context_impl;
        command_context context;
        command_context::impl compute_context_impl;
        command_context compute_context;
    };

    // 定数
    inline constexpr u32 persistent_descriptor_capacity = 1u << 16;   // 常駐領域
    inline constexpr u32 transient_descriptor_capacity = 1u << 14;    // リング領域(全フレーム合計)
    inline constexpr u32 rtv_descriptor_capacity = 1024;
    inline constexpr u32 dsv_descriptor_capacity = 256;
    inline constexpr u32 uav_descriptor_capacity = 4096;
}
