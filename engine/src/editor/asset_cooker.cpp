#include "asset_cooker.h"

#include "ne/asset/meta_file.h"

#include "asset_path.h"

#include "ne/asset/source_types.h"
#include "ne/cook/cook.h"
#include "ne/cook/environment_baker.h"
#include "ne/cook/model_folder.h"
#include "ne/core/file.h"
#include "ne/core/log.h"
#include "ne/core/utf8.h"

#include <algorithm>
#include <format>
#include <iterator>
#include <system_error>
#include <utility>

namespace ne::editor
{
    asset_cooker::asset_cooker( std::filesystem::path source_root, asset::asset_database& database, const text_catalog& texts,
                                std::function<void()> wake, baker_factory make_baker )
        : m_source_root( std::move( source_root ) ),
          m_database( database ),
          m_texts( texts ),
          m_wake( std::move( wake ) ),
          m_make_baker( std::move( make_baker ) ),
          m_thread( [ this ] { run(); } )
    {
    }

    asset_cooker::~asset_cooker()
    {
        {
            const std::scoped_lock lock( m_mutex );
            m_stop = true;
            m_queue.clear();
        }
        m_signal.notify_all();
        m_thread.join();
    }

    bool asset_cooker::request( std::string_view source )
    {
        if( m_source_root.empty() || source.empty() )
        {
            return false;
        }
        if( !m_make_baker && asset::source_type_of( utf8_to_path( source ) ) == "environment" )
        {
            log_info( "{}", m_texts.format( "assets.cook_later", source ) );   // ベイクできない: 次のビルド(ne_cook)で変換する
            return false;
        }
        {
            const std::scoped_lock lock( m_mutex );
            if( std::ranges::find( m_queue, source ) != m_queue.end() )
            {
                return true;
            }
            if( m_current == source )
            {
                m_current_again = true;   // 変換し始めた後に変わったかもしれない: 終わったら積み直す
                return true;
            }
            m_queue.emplace_back( source );
            ++m_total;
        }
        m_signal.notify_all();
        return true;
    }

    void asset_cooker::request_missing()
    {
        {
            const std::scoped_lock lock( m_mutex );
            m_scan = true;
        }
        m_signal.notify_all();
    }

    // 変換のスレッド: 元ファイルの置き場をたどる(大きなプロジェクトでもエディタを止めない)
    std::vector<std::string> asset_cooker::find_missing() const
    {
        std::vector<std::string> missing;
        std::error_code ec;
        if( m_source_root.empty() || !std::filesystem::is_directory( m_source_root, ec ) )
        {
            return missing;
        }
        std::vector<std::filesystem::path> files;
        for( auto it = std::filesystem::recursive_directory_iterator( m_source_root, std::filesystem::directory_options::skip_permission_denied, ec );
             !ec && it != std::filesystem::recursive_directory_iterator(); it.increment( ec ) )
        {
            if( it->is_regular_file( ec ) && asset::is_source_file( it->path() ) )
            {
                files.push_back( it->path().lexically_normal() );
            }
        }
        for( const std::filesystem::path& file : files )
        {
            std::string source = asset_path::of_file( m_source_root, file );
            if( !source.empty() && m_database.find_by_source( source ) == nullptr )
            {
                missing.push_back( std::move( source ) );
            }
        }
        std::ranges::sort( missing );   // 名前の順(ファイルシステムの順によらない)
        return missing;
    }

    cook_results asset_cooker::poll()
    {
        std::vector<outcome> done;
        {
            const std::scoped_lock lock( m_mutex );
            done.swap( m_done );
        }
        cook_results results;
        for( outcome& o : done )
        {
            if( o.entries.empty() )
            {
                log_warning( "{}", m_texts.format( "assets.error_cook", o.error ) );
                results.failed.push_back( { .source = std::move( o.source ), .id = o.id, .message = std::move( o.error ) } );
                continue;
            }
            log_info( "{}", m_texts.format( "assets.log_cooked", o.source ) );
            std::ranges::move( o.entries, std::back_inserter( results.cooked ) );
        }
        return results;
    }

    bool asset_cooker::busy() const
    {
        const std::scoped_lock lock( m_mutex );
        return m_scan || m_scanning || !m_current.empty() || !m_queue.empty();
    }

    float asset_cooker::fraction_locked() const noexcept
    {
        return m_total == 0 ? 0.0f : ( static_cast<float>( m_finished ) + m_file_fraction ) / static_cast<float>( m_total );
    }

    cook_status asset_cooker::status() const
    {
        const std::scoped_lock lock( m_mutex );
        return { .done = m_finished, .total = m_total, .source = m_current, .step = m_step, .fraction = fraction_locked() };
    }

    std::string asset_cooker::describe( const cook_status& cook_state ) const
    {
        if( !cook_state.active() )
        {
            return {};
        }
        const std::size_t number = std::min( cook_state.done + 1, cook_state.total );
        const int percent = static_cast<int>( cook_state.fraction * 100.0f );
        return m_texts.format( "cook.status", number, cook_state.total, asset_path::name( cook_state.source ), cook_state.step, percent );
    }

    void asset_cooker::progressed( const cook::cook_progress& progress )
    {
        {
            const std::scoped_lock lock( m_mutex );
            m_file_fraction = std::clamp( progress.fraction, m_file_fraction, 1.0f );   // 戻らない
            switch( progress.stage )
            {
            case cook::cook_stage::read: m_step = m_texts( "cook.read" ); break;
            case cook::cook_stage::animation: m_step = m_texts( "cook.animation" ); break;
            case cook::cook_stage::build: m_step = m_texts( "cook.build" ); break;
            case cook::cook_stage::write: m_step = m_texts( "cook.write" ); break;
            }
            const int percent = static_cast<int>( fraction_locked() * 100.0f );
            if( percent == m_shown_percent && m_step == m_shown_step )
            {
                return;   // 起こすのは見せるものが変わったときだけ
            }
            m_shown_percent = percent;
            m_shown_step = m_step;
        }
        request_wake();
    }

    void asset_cooker::request_wake()
    {
        if( m_wake )
        {
            m_wake();
        }
    }

    void asset_cooker::wait_idle()
    {
        std::unique_lock lock( m_mutex );
        m_signal.wait( lock, [ this ] { return m_stop || ( !m_scan && !m_scanning && !m_waking && m_current.empty() && m_queue.empty() ); } );
    }

    void asset_cooker::run()
    {
        std::unique_lock lock( m_mutex );
        while( true )
        {
            m_signal.wait( lock, [ this ] { return m_stop || m_scan || !m_queue.empty(); } );
            if( m_stop )
            {
                return;
            }
            if( m_scan )   // 起動したとき: 無いものを積む(積むのは request()。ロックを外して)
            {
                m_scan = false;
                m_scanning = true;
                lock.unlock();
                for( const std::string& source : find_missing() )
                {
                    request( source );
                }
                lock.lock();
                m_scanning = false;
                m_signal.notify_all();   // wait_idle()
                continue;
            }
            m_current = std::move( m_queue.front() );
            m_queue.pop_front();
            m_current_again = false;
            m_file_fraction = 0.0f;
            m_step.clear();
            const std::string source = m_current;
            lock.unlock();
            outcome finished = cook( source );
            lock.lock();
            if( std::exchange( m_current_again, false ) )
            {
                m_queue.push_back( m_current );   // 古い設定の結果は出さず、もう一度(データベースは新しい結果で上書きされる)
                ++m_total;
            }
            else
            {
                m_done.push_back( std::move( finished ) );
            }
            m_current.clear();
            ++m_finished;
            m_file_fraction = 0.0f;
            if( m_queue.empty() )   // まとまりが終わった
            {
                m_finished = 0;
                m_total = 0;
                m_shown_percent = -1;
                m_shown_step.clear();
            }
            // 終わったことを知らせてから wait_idle() を返す(知らせを受けた側が、待ち終えた後の状態を見られるように)
            m_waking = true;
            lock.unlock();
            request_wake();
            lock.lock();
            m_waking = false;
            m_signal.notify_all();   // wait_idle()
        }
    }

    // 変換のスレッド: モデルのフォルダに足りないもの(Materials/ の .nmat とメタファイルの material.<名前>、画像のテクスチャ)を足し、
    // 足したアセットを積む。足すものが無ければ何も書かない(取り込みで作ったフォルダ)
    void asset_cooker::complete_model_folder( const std::string& source )
    {
        auto changes = cook::update_model_folder( m_source_root, source );
        if( !changes )
        {
            log_warning( "{}", changes.error().message );   // 変換は続ける(足りないスロットは既定のマテリアル。cook が警告する)
            return;
        }
        for( const std::string& warning : changes->warnings )
        {
            log_warning( "{}", warning );
        }
        for( const asset::asset_entry& entry : changes->entries )
        {
            if( entry.source != source )
            {
                request( entry.source );
            }
        }
    }

    // 変換のスレッド: 変換して、データベースに足し、マニフェストを書き直す(モデルは先にフォルダに足りないものを足す)
    asset_cooker::outcome asset_cooker::cook( const std::string& source )
    {
        if( asset::source_type_of( utf8_to_path( source ) ) == "model" )
        {
            complete_model_folder( source );
        }
        if( !m_baker && m_make_baker && asset::source_type_of( utf8_to_path( source ) ) == "environment" )
        {
            m_baker = m_make_baker();   // 初めての環境: ベイクするものを作る
        }
        const std::filesystem::path output_dir = m_database.directory();
        auto cooked = cook::cook_asset( m_source_root / utf8_to_path( source ),
                                        { .source_root = m_source_root,
                                          .output_dir = output_dir,
                                          .environment = m_baker.get(),
                                          .progress = [ this ]( const cook::cook_progress& progress ) { progressed( progress ); } } );
        if( !cooked )
        {
            // タブが自分のものか見分けられるように、メタファイルの GUID を添える(変換できたときの GUID と同じ)
            const auto meta = asset::meta_file::load( asset::meta_path_for( m_source_root / utf8_to_path( source ) ) );
            return { .source = source, .error = cooked.error().message, .id = meta ? meta->id() : guid{} };
        }
        outcome out{ .source = source };
        out.entries.push_back( cook::manifest_entry( cooked.value(), output_dir ) );
        for( const cook::cooked_asset& sub : cooked.value().sub_assets )
        {
            out.entries.push_back( cook::manifest_entry( sub, output_dir ) );
        }
        for( const asset::asset_entry& entry : out.entries )
        {
            (void)m_database.add_or_replace( entry );
        }
        const std::vector<const asset::asset_entry*> entries = m_database.entries();
        if( auto written = write_file_atomically( output_dir / asset::manifest_file_name, asset::manifest_text( output_dir, entries ) ); !written )
        {
            log_warning( "{}", written.error().message );   // データベースには足した(この起動の間は使える)
        }
        return out;
    }
}
