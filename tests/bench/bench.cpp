// 計測の仕組み(bench.h)の中身と、ne_bench の main: 登録した計測を名前で選んで動かし、表と 1 行 1 計測の文字で出す。
// --save で結果をファイルに書き、--compare で前の結果と比べて差を % で出す。
//
//   ne_bench                       全部
//   ne_bench ui/ editor/scene      名前にどれかを含むものだけ
//   ne_bench --list                名前の一覧
//   ne_bench --iterations 50 --warmup 5 --save after.txt --compare tests/bench/baseline.txt
//
// 準備で使うツール(tests/support、tests/runtime/renderer/renderer_fixture.h)の REQUIRE は、テストの外の確認として動かす
// (失敗したら場所を出して止める)

#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include "bench.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace ne::bench
{
    namespace
    {
        struct entry
        {
            std::string_view name;
            bench_function function = nullptr;
        };

        std::vector<entry>& entries()
        {
            static std::vector<entry> registered;
            return registered;
        }
    }

    registrar::registrar( std::string_view name, bench_function function ) noexcept { entries().push_back( { name, function } ); }

    void state::count( std::string_view name, double value )
    {
        if( !counting() )
        {
            return;
        }
        for( auto& [ counter_name, total ] : m_counters )
        {
            if( counter_name == name )
            {
                total += value;
                return;
            }
        }
        m_counters.emplace_back( std::string( name ), value );
    }

    void state::begin_sample() noexcept
    {
        m_start_allocations = allocations();
        m_start = std::chrono::steady_clock::now();
    }

    void state::end_sample()
    {
        const auto end = std::chrono::steady_clock::now();
        const allocation_counts after = allocations();
        if( counting() )
        {
            m_samples.push_back( { .microseconds = std::chrono::duration<double, std::micro>( end - m_start ).count(),
                                   .allocations = after.count - m_start_allocations.count,
                                   .bytes = after.bytes - m_start_allocations.bytes } );
        }
    }

    namespace
    {
        // 1 つの計測の結果(1 行)
        struct measurement
        {
            std::string name;
            double median_us = 0.0;
            double min_us = 0.0;
            double allocs = 0.0;   // 1 回あたり
            double bytes = 0.0;
            std::vector<std::pair<std::string, double>> counters;   // 1 回あたり
        };

        measurement summarize( std::string_view name, const state& s )
        {
            measurement out{ .name = std::string( name ) };
            std::vector<double> times;
            for( const sample& one : s.samples() )
            {
                times.push_back( one.microseconds );
                out.allocs += static_cast<double>( one.allocations );
                out.bytes += static_cast<double>( one.bytes );
            }
            if( times.empty() )
            {
                return out;
            }
            std::ranges::sort( times );
            const std::size_t half = times.size() / 2;
            out.median_us = times.size() % 2 != 0 ? times[ half ] : ( times[ half - 1 ] + times[ half ] ) * 0.5;
            out.min_us = times.front();
            const double n = static_cast<double>( times.size() );
            out.allocs /= n;
            out.bytes /= n;
            for( const auto& [ counter_name, total ] : s.counters() )
            {
                out.counters.emplace_back( counter_name, total / n );
            }
            return out;
        }

        std::string_view build_name() noexcept
        {
#if defined( __SANITIZE_ADDRESS__ )
            constexpr bool asan = true;
#elif defined( __has_feature )
#if __has_feature( address_sanitizer )
            constexpr bool asan = true;
#else
            constexpr bool asan = false;
#endif
#else
            constexpr bool asan = false;
#endif
            if constexpr( is_debug_build )
            {
                return asan ? "Debug(ASan)" : "Debug";
            }
            else
            {
                return asan ? "Release(ASan)" : "Release";
            }
        }

        // 1 行 1 計測: 名前 中央値 最小 確保の回数 バイト数 [名前=値 …]
        std::string to_line( const measurement& m )
        {
            std::string line = std::format( "{} {:.1f} {:.1f} {:.1f} {:.0f}", m.name, m.median_us, m.min_us, m.allocs, m.bytes );
            for( const auto& [ counter_name, value ] : m.counters )
            {
                line += std::format( " {}={:.6g}", counter_name, value );
            }
            return line;
        }

        std::optional<measurement> from_line( const std::string& line )
        {
            if( line.empty() || line.front() == '#' )
            {
                return std::nullopt;
            }
            std::istringstream in( line );
            measurement m;
            if( !( in >> m.name >> m.median_us >> m.min_us >> m.allocs >> m.bytes ) )
            {
                return std::nullopt;
            }
            std::string extra;
            while( in >> extra )
            {
                if( const std::size_t equal = extra.find( '=' ); equal != std::string::npos )
                {
                    m.counters.emplace_back( extra.substr( 0, equal ), std::strtod( extra.c_str() + equal + 1, nullptr ) );
                }
            }
            return m;
        }

        std::map<std::string, measurement, std::less<>> read_measurements( const std::string& path, bool& ok )
        {
            std::map<std::string, measurement, std::less<>> out;
            std::ifstream in( path );
            ok = static_cast<bool>( in );
            std::string line;
            while( std::getline( in, line ) )
            {
                if( std::optional<measurement> m = from_line( line ) )
                {
                    out.emplace( m->name, std::move( *m ) );
                }
            }
            return out;
        }

        // 前との差(前が 0 なら、同じなら空、違えば "new")
        std::string change( double before, double now )
        {
            if( before == 0.0 )
            {
                return now == 0.0 ? std::string( "" ) : std::string( "new" );
            }
            return std::format( "{:+.1f}%", ( now - before ) / before * 100.0 );
        }

        void print( std::string_view text ) { std::fwrite( text.data(), 1, text.size(), stdout ); }

        void print_table( const std::vector<measurement>& results, const std::map<std::string, measurement, std::less<>>* previous )
        {
            std::size_t width = 4;
            for( const measurement& m : results )
            {
                width = std::max( width, m.name.size() );
            }
            if( previous )
            {
                print( std::format( "{:<{}}  {:>11} {:>8}  {:>11}  {:>9} {:>8}  {:>11} {:>8}  {}\n", "name", width, "median_us", "diff", "min_us",
                                    "allocs", "diff", "bytes", "diff", "counters" ) );
            }
            else
            {
                print( std::format( "{:<{}}  {:>11}  {:>11}  {:>9}  {:>11}  {}\n", "name", width, "median_us", "min_us", "allocs", "bytes", "counters" ) );
            }
            for( const measurement& m : results )
            {
                std::string counters;
                for( const auto& [ counter_name, value ] : m.counters )
                {
                    counters += std::format( "{}={:.6g} ", counter_name, value );
                }
                const measurement* before = nullptr;
                if( previous )
                {
                    if( const auto found = previous->find( m.name ); found != previous->end() )
                    {
                        before = &found->second;
                    }
                }
                if( before )
                {
                    print( std::format( "{:<{}}  {:>11.1f} {:>8}  {:>11.1f}  {:>9.1f} {:>8}  {:>11.0f} {:>8}  {}\n", m.name, width, m.median_us,
                                        change( before->median_us, m.median_us ), m.min_us, m.allocs, change( before->allocs, m.allocs ), m.bytes,
                                        change( before->bytes, m.bytes ), counters ) );
                }
                else if( previous )
                {
                    print( std::format( "{:<{}}  {:>11.1f} {:>8}  {:>11.1f}  {:>9.1f} {:>8}  {:>11.0f} {:>8}  {}\n", m.name, width, m.median_us, "-",
                                        m.min_us, m.allocs, "-", m.bytes, "-", counters ) );
                }
                else
                {
                    print( std::format( "{:<{}}  {:>11.1f}  {:>11.1f}  {:>9.1f}  {:>11.0f}  {}\n", m.name, width, m.median_us, m.min_us, m.allocs, m.bytes,
                                        counters ) );
                }
            }
        }

        struct options
        {
            std::vector<std::string> filters;   // 名前にどれかを含むもの(空なら全部)
            u32 warmup = 3;
            u32 iterations = 20;
            std::string save;
            std::string compare;
            bool list = false;
        };

        bool selected( const options& o, std::string_view name )
        {
            return o.filters.empty() ||
                   std::ranges::any_of( o.filters, [ & ]( const std::string& f ) { return name.find( f ) != std::string_view::npos; } );
        }

        std::optional<options> parse( int argc, char** argv )
        {
            options o;
            for( int i = 1; i < argc; ++i )
            {
                const std::string_view arg = argv[ i ];
                const bool has_value = i + 1 < argc;
                if( arg == "--list" )
                {
                    o.list = true;
                }
                else if( ( arg == "--iterations" || arg == "--warmup" ) && has_value )
                {
                    const long value = std::strtol( argv[ ++i ], nullptr, 10 );
                    if( value < 0 || ( arg == "--iterations" && value == 0 ) )
                    {
                        return std::nullopt;
                    }
                    ( arg == "--iterations" ? o.iterations : o.warmup ) = static_cast<u32>( value );
                }
                else if( arg == "--save" && has_value )
                {
                    o.save = argv[ ++i ];
                }
                else if( arg == "--compare" && has_value )
                {
                    o.compare = argv[ ++i ];
                }
                else if( arg.starts_with( "--" ) )
                {
                    return std::nullopt;
                }
                else
                {
                    o.filters.emplace_back( arg );
                }
            }
            return o;
        }

        constexpr std::string_view usage = "ne_bench [名前の一部 ...] [--iterations N] [--warmup N] [--save file] [--compare file] [--list]\n";

        int run( const options& o )
        {
            std::vector<entry> chosen;
            for( const entry& e : entries() )
            {
                if( selected( o, e.name ) )
                {
                    chosen.push_back( e );
                }
            }
            std::ranges::sort( chosen, {}, &entry::name );
            if( o.list )
            {
                for( const entry& e : chosen )
                {
                    print( std::format( "{}\n", e.name ) );
                }
                return 0;
            }
            if( chosen.empty() )
            {
                print( "合う計測がありません(--list で一覧)\n" );
                return 1;
            }

            std::map<std::string, measurement, std::less<>> previous;
            if( !o.compare.empty() )
            {
                bool ok = false;
                previous = read_measurements( o.compare, ok );
                if( !ok )
                {
                    print( std::format( "比べるファイルを読めません: {}\n", o.compare ) );
                    return 1;
                }
            }

            const std::string header = std::format( "# ne_bench {}  warmup {}  iterations {}", build_name(), o.warmup, o.iterations );
            print( header + "\n" );
            std::vector<measurement> results;
            for( const entry& e : chosen )
            {
                std::fprintf( stderr, "%.*s ...\n", static_cast<int>( e.name.size() ), e.name.data() );
                state s( o.warmup, o.iterations );
                e.function( s );
                if( s.samples().size() != o.iterations )
                {
                    print( std::format( "{}: measure() を呼んでいません\n", e.name ) );
                    return 1;
                }
                results.push_back( summarize( e.name, s ) );
            }

            print( "\n" );
            print_table( results, o.compare.empty() ? nullptr : &previous );
            print( "\n# name median_us min_us allocs bytes [counter=value ...]\n" );
            std::string lines;
            for( const measurement& m : results )
            {
                lines += to_line( m ) + "\n";
            }
            print( lines );

            if( !o.save.empty() )
            {
                std::ofstream out( o.save, std::ios::binary | std::ios::trunc );
                out << header << "\n# name median_us min_us allocs bytes [counter=value ...]\n" << lines;
                if( !out )
                {
                    print( std::format( "書けません: {}\n", o.save ) );
                    return 1;
                }
            }
            return 0;
        }

        // 準備の REQUIRE が失敗したら、場所を出して止める
        void assert_failed( const doctest::AssertData& data )
        {
            std::fprintf( stderr, "準備に失敗しました: %s(%d): %s\n", data.m_file, data.m_line, data.m_expr );
            std::fflush( stdout );
            std::fflush( stderr );
            std::_Exit( 2 );
        }
    }
}

int main( int argc, char** argv )
{
    doctest::Context context;
    context.setAsDefaultForAssertsOutOfTestCases();
    context.setAssertHandler( ne::bench::assert_failed );

    const std::optional<ne::bench::options> parsed = ne::bench::parse( argc, argv );
    if( !parsed )
    {
        ne::bench::print( ne::bench::usage );
        return 1;
    }
    return ne::bench::run( *parsed );
}
