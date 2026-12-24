#pragma once

// アセットの読み込みの土台。GUID で要求すると loading 状態の asset<T> を返し、ファイルの読み込みと前処理(stage)は
// ワーカーで、最終処理(finish)は所有スレッドの update() で行う。同じ GUID は1回だけ読み、全参照で共有する。
// 参照が無くなったものは update() で捨てる(読み込み中なら終わってから)。
// reload() は読んであるものを読み直す(変換し直したとき)。最終処理が終わるまで前の値のまま、最終処理が終わったら update() で入れ替える(前の値は destroy())。
// replace() は、ファイルの代わりに渡した中身で読み直す(エディタが保存していない値を見せる)。同じ GUID の読み直しは、
// 後から頼んだものが勝つ(先に頼んだものが後に最終処理が終わっても入れ替えない)。
// create() は、ファイルの無いアセットを、渡した中身から作る(ゲームが実行中に作る形など)。後の流れは load() と同じ。
// 読み直せなければ前の値のまま(ログに出す)。入れ替えるので、値を読むのは所有スレッドだけにする型で使う。
//
// 型ごとの違いは、継承した側が次の関数で書く:
//   stage( file, id )          ワーカー。読んだファイルを検証し、最終処理に渡すもの(Staged)を作る。スレッドセーフに書く
//   finish( staged, source )   所有スレッド。値(T)を作る。まだ作れないなら nullopt(次の update() でもう一度呼ばれる)
//   destroy( value )           所有スレッド。値を捨てる前の後片付け(GPU のリソースの破棄など。既定は何もしない)
//   staged_bytes( staged )     所有スレッド。1 回の update() の上限(upload_budget)に数える大きさ(既定は 0)
//
// 継承した側のデストラクタは、最初に shutdown() を呼ぶ(読み込み中のジョブを待ち、残っている値を destroy() する。
// 土台のデストラクタからは、継承した側の関数を呼べないため)。
//
// スレッド: load() はどのスレッドから呼んでもよい。update() は所有スレッド(1 つ)から呼ぶ。
// 両者は内部のロックで排他する(finish() の間はロックを持たない)。
//
// ファイルを読んで検証するだけのアセットは file_assets.h、GPU へ送るものは render/gpu_texture.h と render/mesh_assets.h。

#include "ne/asset/asset.h"
#include "ne/asset/asset_database.h"
#include "ne/core/assert.h"
#include "ne/core/log.h"
#include "ne/core/result.h"
#include "ne/core/types.h"
#include "ne/job/job.h"
#include "ne/platform/platform.h"

#include <atomic>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ne::asset
{
    struct asset_loader_desc
    {
        std::string_view type;    // マニフェストの種類("texture" など)。違う種類の GUID は failed にする
        std::string_view label;   // ログに出すアセットの種類の名前(「テクスチャ」など)
        // true なら要求した順に最終処理する(前のものの読み込みが終わるまで、後のものを最終処理しない)。false なら読み終わった順
        bool ordered = false;
        // 1 回の update() で最終処理を始める量の目安(staged_bytes() の合計。超えた分は次の update() に回す。最低1つは最終処理する)。
        // 0 なら上限なし
        u64 upload_budget = 0;
    };

    template <class T, class Staged>
    class asset_loader : public asset_storage<T>
    {
    public:
        // 見つからない GUID・種類の違う GUID は failed 状態で返す(エラーはログに出す)
        asset<T> load( const guid& asset_id )
        {
            std::scoped_lock lock( m_mutex );
            if( const u32 found = this->find( asset_id ); found != asset_storage_base::invalid_index )
            {
                return this->make_reference( found );
            }
            const u32 index = this->allocate_slot( asset_id );
            if( index == asset_storage_base::invalid_index )
            {
                log_error( "{}のスロットが足りません: {}", m_label, asset_id.to_string() );
                return {};
            }
            asset<T> reference = this->make_reference( index );

            const asset_entry* entry = m_database.find( asset_id );
            if( !entry || entry->type != m_type )
            {
                if( entry )
                {
                    log_error( "{}ではありません: {} ({})", m_label, entry->source, entry->type );
                }
                else
                {
                    log_error( "アセットが見つかりません: {}", asset_id.to_string() );
                }
                this->set_state( index, asset_state::failed );
                return reference;
            }

            auto request = std::make_unique<load_request>();
            request->path = entry->path;
            request->source = entry->source;
            submit( std::move( request ), index, asset_id );
            return reference;
        }

        // 一覧に無いアセットを、contents(ファイルと同じ形。中の GUID は asset_id)から作る。name はログに出す名前。
        // asset_id はほかと重ならないもの(guid::generate()。もう読んであるなら空を返す)。どのスレッドから呼んでもよい
        asset<T> create( const guid& asset_id, std::string name, std::vector<std::byte> contents )
        {
            std::scoped_lock lock( m_mutex );
            if( this->find( asset_id ) != asset_storage_base::invalid_index )
            {
                log_error( "{}の GUID がほかのアセットと重なっています: {}", m_label, name );
                return {};
            }
            const u32 index = this->allocate_slot( asset_id );
            if( index == asset_storage_base::invalid_index )
            {
                log_error( "{}のスロットが足りません: {}", m_label, name );
                return {};
            }
            asset<T> reference = this->make_reference( index );
            auto request = std::make_unique<load_request>();
            request->source = std::move( name );
            request->contents = std::move( contents );
            submit( std::move( request ), index, asset_id );
            return reference;
        }

        // 読み直す(読んでいない GUID・一覧に無い GUID は何もしない)。どのスレッドから呼んでもよい
        void reload( const guid& asset_id ) { request_reload( asset_id, std::nullopt ); }

        // 読んである(読んでいる途中の)ものを全部読み直す(読み方の設定を変えたとき)。どのスレッドから呼んでもよい
        void reload_all()
        {
            std::scoped_lock lock( m_mutex );
            for( u32 index = 0; index < this->slot_count(); ++index )
            {
                if( this->allocated( index ) && this->state( index ) != asset_state::failed )
                {
                    submit_reload( index, std::nullopt );
                }
            }
        }
        // ファイルの代わりに contents(ファイルと同じ形)で読み直す(読んでいない GUID・一覧に無い GUID は何もしない)。
        // どのスレッドから呼んでもよい
        void replace( const guid& asset_id, std::vector<std::byte> contents ) { request_reload( asset_id, std::move( contents ) ); }

        // 所有スレッドから呼ぶ。読み終わったものを最終処理して ready にし、参照が無くなったものを捨てる
        void update()
        {
            // 1. 読み終わった要求を、最終処理を待つ列へ移す(上限まで)
            {
                std::scoped_lock lock( m_mutex );
                u64 bytes = 0;
                bool taken = false;
                for( auto it = m_requests.begin(); it != m_requests.end(); )
                {
                    load_request& request = **it;
                    const bool over_budget = m_upload_budget != 0 && taken && bytes >= m_upload_budget;
                    if( !request.done() || over_budget )
                    {
                        if( m_ordered )
                        {
                            break;
                        }
                        ++it;
                        continue;
                    }
                    if( request.staged )
                    {
                        bytes += staged_bytes( *request.staged );
                    }
                    taken = true;
                    m_pending.push_back( std::move( *it ) );
                    it = m_requests.erase( it );
                }
                m_pending_count = static_cast<u32>( m_pending.size() );   // 最終処理の間に load() が数え直しても減らないように
            }

            // 2. 最終処理する(ロックは持たない。まだ作れないものは列に残す)
            for( auto it = m_pending.begin(); it != m_pending.end(); )
            {
                load_request& request = **it;
                if( !request.staged )
                {
                    log_error( "{}を読み込めません: {}: {}", m_label, request.source, request.error );
                    if( !request.reload )
                    {
                        this->set_state( request.index, asset_state::failed );
                        ++m_revision;
                    }
                }
                else
                {
                    result<std::optional<T>> finished = finish( *request.staged, request.source );
                    if( !finished )
                    {
                        log_error( "{}を用意できません: {}: {}", m_label, request.source, finished.error().message );
                        if( !request.reload )
                        {
                            this->set_state( request.index, asset_state::failed );
                            ++m_revision;
                        }
                    }
                    else if( !finished.value() )
                    {
                        ++it;   // まだ(次の update() でもう一度)
                        continue;
                    }
                    else if( !still_wanted( request ) )
                    {
                        destroy( *finished.value() );   // 読み直している間に捨てたスロット・後から頼んだものがもう入っている
                    }
                    else
                    {
                        discard( request.index );   // 読み直したなら前の値
                        this->set_value( request.index, std::move( *finished.value() ) );
                        m_applied_serial[ request.index ] = request.serial;
                        ++m_revision;
                    }
                }
                it = m_pending.erase( it );
            }

            // 3. 参照が無くなったものを捨てる
            std::scoped_lock lock( m_mutex );
            m_pending_count = static_cast<u32>( m_pending.size() );
            count_loading();
            this->collect( [ & ]( u32 index ) {
                discard( index );
                m_applied_serial.erase( index );
            } );
        }

        // update() で値を入れた(読み直しで入れ替えたものを含む)・失敗にした・edit_loaded() で書き換えた回数。update() のスレッドから。
        // 前に見た値と違えば、読み込んであるものの見た目が変わった
        u64 revision() const noexcept { return m_revision; }

        // 読み込み中(最終処理を待っているものを含む)の数。どのスレッドから呼んでもよい
        u32 loading_count() const noexcept { return m_loading.load( std::memory_order_relaxed ); }

    protected:
        asset_loader( const asset_database& database, job::scheduler& jobs, const asset_loader_desc& desc )
            : m_database( database ),
              m_jobs( jobs ),
              m_type( desc.type ),
              m_label( desc.label ),
              m_ordered( desc.ordered ),
              m_upload_budget( desc.upload_budget )
        {
        }

        ~asset_loader() { NE_ASSERT( m_shut_down ); }   // 継承した側のデストラクタが shutdown() を呼んでいない

        // 読み込み中のジョブを待ち、残っている値を destroy() して捨てる。参照が残っていたら警告を出す
        void shutdown()
        {
            for( const auto& request : m_requests )
            {
                m_jobs.wait( *request );
            }
            m_requests.clear();
            m_pending.clear();
            for( u32 index = 0; index < this->slot_count(); ++index )
            {
                if( !this->allocated( index ) )
                {
                    continue;
                }
                if( this->ref_count( index ) != 0 )
                {
                    log_warning( "{} {} の参照が残ったまま破棄します(参照 {})", m_label, this->id( index ).to_string(), this->ref_count( index ) );
                }
                discard( index );
            }
            m_shut_down = true;
        }

        // 読んである値ごとに fn( 値 )。fn は値を書き換えたら true を返す(1 つでもあれば revision() が進む)。update() のスレッドから
        template <class Fn>
        void edit_loaded( Fn&& fn )
        {
            bool edited = false;
            {
                std::scoped_lock lock( m_mutex );
                for( u32 index = 0; index < this->slot_count(); ++index )
                {
                    if( T* loaded = this->allocated( index ) ? this->mutable_value( index ) : nullptr )
                    {
                        edited = fn( *loaded ) || edited;
                    }
                }
            }
            m_revision += edited ? 1 : 0;
        }

        virtual result<Staged> stage( std::vector<std::byte>&& file, const guid& asset_id ) = 0;
        virtual result<std::optional<T>> finish( Staged& staged, std::string_view source ) = 0;
        virtual void destroy( T& ) {}
        virtual u64 staged_bytes( const Staged& ) const { return 0; }

    private:
        struct load_request final : job::task
        {
            asset_loader* owner = nullptr;
            u32 index = 0;
            guid id;
            std::filesystem::path path;
            std::string source;
            std::optional<Staged> staged;   // 成功したとき
            std::string error;
            bool reload = false;            // reload() / replace() の要求(失敗しても前の値のまま)
            u64 serial = 0;                 // 頼んだ順(同じスロットでは大きいものが勝つ)
            std::optional<std::vector<std::byte>> contents;   // replace()・create() の中身(無ければファイルを読む)

            void execute( job::range, u32 ) override
            {
                auto read = contents ? result<std::vector<std::byte>>( std::move( *contents ) ) : platform::read_file( path );
                if( !read )
                {
                    error = read.error().message;
                    return;
                }
                auto made = owner->stage( std::move( read ).value(), id );
                if( !made )
                {
                    error = made.error().message;
                    return;
                }
                staged.emplace( std::move( made ).value() );
            }
        };

        // 読んだものをまだ入れてよいか(スロットを捨てていない・同じ GUID・後から頼んだものが入っていない)。
        // スロットの確保は load() がどのスレッドからでも m_mutex の中で行うので、同じロックで見る
        bool still_wanted( const load_request& request )
        {
            std::scoped_lock lock( m_mutex );
            return this->allocated( request.index ) && this->id( request.index ) == request.id &&
                   request.serial >= m_applied_serial[ request.index ];
        }

        void discard( u32 index )
        {
            if( T* loaded = this->mutable_value( index ) )
            {
                destroy( *loaded );
                this->reset_value( index );
            }
        }

        void request_reload( const guid& asset_id, std::optional<std::vector<std::byte>> contents )
        {
            std::scoped_lock lock( m_mutex );
            if( const u32 index = this->find( asset_id ); index != asset_storage_base::invalid_index )
            {
                submit_reload( index, std::move( contents ) );
            }
        }

        // m_mutex を持って呼ぶ(一覧に無いアセットは何もしない)
        void submit_reload( u32 index, std::optional<std::vector<std::byte>> contents )
        {
            const guid asset_id = this->id( index );
            const asset_entry* entry = m_database.find( asset_id );
            if( !entry || entry->type != m_type )
            {
                return;
            }
            auto request = std::make_unique<load_request>();
            request->path = entry->path;
            request->source = entry->source;
            request->reload = true;
            request->serial = ++m_serial;
            request->contents = std::move( contents );
            submit( std::move( request ), index, asset_id );
        }

        // 要求をスロットに結び付けて、ワーカーへ出す(m_mutex を持って呼ぶ)
        void submit( std::unique_ptr<load_request> request, u32 index, const guid& asset_id )
        {
            request->owner = this;
            request->index = index;
            request->id = asset_id;
            m_jobs.submit( *request );
            m_requests.push_back( std::move( request ) );
            count_loading();
        }

        // m_mutex を持って呼ぶ
        void count_loading() noexcept
        {
            m_loading.store( static_cast<u32>( m_requests.size() ) + m_pending_count, std::memory_order_relaxed );
        }

        const asset_database& m_database;
        job::scheduler& m_jobs;
        std::string m_type;
        std::string m_label;
        bool m_ordered;
        u64 m_upload_budget;
        bool m_shut_down = false;

        std::mutex m_mutex;   // スロットの確保・解放、m_requests、m_pending_count を守る
        std::vector<std::unique_ptr<load_request>> m_requests;   // ワーカーで読んでいる(要求した順)
        std::vector<std::unique_ptr<load_request>> m_pending;    // 最終処理を待っている(update() のスレッドだけが触る)
        u32 m_pending_count = 0;
        std::atomic<u32> m_loading = 0;
        u64 m_serial = 0;                                      // 読み直しを頼んだ数(m_mutex で守る)
        std::unordered_map<u32, u64> m_applied_serial;         // スロット → 入れた読み直しの serial(update() のスレッドだけ)
        u64 m_revision = 0;                                    // revision()(update() のスレッドだけ)
    };
}
