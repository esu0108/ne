#pragma once

// .nprobes(ボリュームのインデックス)と .nbrick(ブリック)の読み書き。形式は ne/asset/light_probe_format.h

#include "ne/asset/chunk_file.h"
#include "ne/asset/light_probe_format.h"
#include "ne/core/result.h"

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace ne::asset
{
    // ボリュームのインデックスをコピーせずに参照するビュー。open() でチャンクの大きさと並びを確認する
    class light_probe_file_view
    {
    public:
        static result<light_probe_file_view> open( std::span<const std::byte> data )
        {
            using namespace light_probe_format;

            auto file = chunk_file::view::open( data, magic, version, "ライトプローブ" );
            if( !file )
            {
                return file.error();
            }
            light_probe_file_view view;
            view.m_file = file.value();
            const std::span<const volume_info> infos = view.m_file.chunk<volume_info>( chunk_info );
            if( infos.size() != 1 )
            {
                return make_error( "ライトプローブのファイルに LINF がありません" );
            }
            view.m_info = infos[ 0 ];
            for( const u32 count : view.m_info.counts )
            {
                if( count == 0 || count > max_axis_probes )
                {
                    return make_error( "ライトプローブの数が不正です(各軸 1 以上 16384 まで)" );
                }
            }
            if( view.total_bricks() > max_bricks )
            {
                return make_error( "ライトプローブのブリックが多すぎます(1 つのボリュームに 1048576 まで)" );
            }
            const std::span<const brick_entry> brick_entries = view.bricks();
            if( brick_entries.size() != view.m_info.brick_count )
            {
                return make_error( "ライトプローブのファイルのブリックの数が合いません" );
            }
            for( std::size_t i = 0; i < brick_entries.size(); ++i )
            {
                if( brick_entries[ i ].index >= view.total_bricks() || ( i > 0 && brick_entries[ i ].index <= brick_entries[ i - 1 ].index ) )
                {
                    return make_error( "ライトプローブのファイルのブリックの番号が範囲の外か、小さい順に並んでいません" );
                }
            }
            if( view.is_inline() )
            {
                if( view.probes().size() != u64{ brick_entries.size() } * brick_bytes )
                {
                    return make_error( "ライトプローブのファイルのプローブの値の大きさがブリックの数と合いません" );
                }
                if( view.m_file.chunk<lighting_info>( chunk_lighting ).size() != brick_entries.size() )
                {
                    return make_error( "ライトプローブのファイルの LLIT の数がブリックの数と合いません" );
                }
                const u64 static_count = view.statics().size();
                for( const brick_entry& b : brick_entries )
                {
                    if( u64{ b.static_first } + b.static_count > static_count )
                    {
                        return make_error( "ライトプローブのファイルの静的な物の範囲が LSTA の外です" );
                    }
                }
            }
            else
            {
                for( const brick_entry& b : brick_entries )
                {
                    if( !b.brick.valid() )
                    {
                        return make_error( "ライトプローブのインデックスのブリックに GUID がありません" );
                    }
                }
            }
            return view;
        }

        guid asset_guid() const noexcept { return m_file.asset_guid(); }
        const light_probe_format::volume_info& info() const noexcept { return m_info; }
        bool is_inline() const noexcept { return ( m_info.flags & light_probe_format::volume_inline ) != 0; }
        u64 total_bricks() const noexcept
        {
            using light_probe_format::bricks_along;
            return u64{ bricks_along( m_info.counts[ 0 ] ) } * bricks_along( m_info.counts[ 1 ] ) * bricks_along( m_info.counts[ 2 ] );
        }
        std::span<const light_probe_format::brick_entry> bricks() const noexcept
        {
            return m_file.chunk<light_probe_format::brick_entry>( light_probe_format::chunk_bricks );
        }
        // 元ファイルだけ: ブリックの順に brick_bytes ずつ
        std::span<const std::byte> probes() const noexcept { return m_file.bytes( light_probe_format::chunk_probes ); }
        std::span<const std::byte> probes_of( std::size_t brick ) const noexcept
        {
            return probes().subspan( brick * light_probe_format::brick_bytes, light_probe_format::brick_bytes );
        }
        std::span<const light_probe_format::static_signature> statics() const noexcept
        {
            return m_file.chunk<light_probe_format::static_signature>( light_probe_format::chunk_static );
        }
        std::span<const light_probe_format::static_signature> statics_of( std::size_t brick ) const noexcept
        {
            const light_probe_format::brick_entry& b = bricks()[ brick ];
            return statics().subspan( b.static_first, b.static_count );
        }
        std::optional<light_probe_format::lighting_info> lighting_of( std::size_t brick ) const noexcept
        {
            if( ( bricks()[ brick ].flags & light_probe_format::brick_lighting ) == 0 )
            {
                return std::nullopt;
            }
            return m_file.chunk<light_probe_format::lighting_info>( light_probe_format::chunk_lighting )[ brick ];
        }

    private:
        chunk_file::view m_file;
        light_probe_format::volume_info m_info = {};
    };

    // ブリックのファイル(.nbrick)のビュー
    class light_probe_brick_view
    {
    public:
        static result<light_probe_brick_view> open( std::span<const std::byte> data )
        {
            using namespace light_probe_format;

            auto file = chunk_file::view::open( data, brick_magic, version, "ライトプローブのブリック" );
            if( !file )
            {
                return file.error();
            }
            light_probe_brick_view view;
            view.m_file = file.value();
            const std::span<const brick_info> infos = view.m_file.chunk<brick_info>( chunk_brick_info );
            if( infos.size() != 1 )
            {
                return make_error( "ライトプローブのブリックに LBIN がありません" );
            }
            view.m_info = infos[ 0 ];
            if( view.probes().size() != brick_bytes )
            {
                return make_error( "ライトプローブのブリックのプローブの値の大きさが合いません" );
            }
            if( view.statics().size() != view.m_info.static_count )
            {
                return make_error( "ライトプローブのブリックの静的な物の数が合いません" );
            }
            if( !view.m_file.bytes( chunk_lighting ).empty() && view.m_file.chunk<lighting_info>( chunk_lighting ).size() != 1 )
            {
                return make_error( "ライトプローブのブリックの LLIT が壊れています" );
            }
            return view;
        }

        guid asset_guid() const noexcept { return m_file.asset_guid(); }
        const light_probe_format::brick_info& info() const noexcept { return m_info; }
        std::span<const std::byte> probes() const noexcept { return m_file.bytes( light_probe_format::chunk_probes ); }
        std::span<const light_probe_format::static_signature> statics() const noexcept
        {
            return m_file.chunk<light_probe_format::static_signature>( light_probe_format::chunk_static );
        }
        std::optional<light_probe_format::lighting_info> lighting() const noexcept
        {
            const auto l = m_file.chunk<light_probe_format::lighting_info>( light_probe_format::chunk_lighting );
            return l.size() == 1 ? std::optional( l[ 0 ] ) : std::nullopt;
        }

    private:
        chunk_file::view m_file;
        light_probe_format::brick_info m_info = {};
    };

    // 1 つのブリックの中身(ファイルに書くとき)
    struct light_probe_brick_contents
    {
        u32 index = 0;
        std::span<const std::byte> probes;   // プローブのデータ(brick_bytes バイト)
        std::span<const light_probe_format::static_signature> statics;
        std::optional<light_probe_format::lighting_info> lighting;
    };

    // インデックスに書く中身。inline なら bricks と contents が同じ数・同じ順(元ファイル)、そうでなければ bricks の GUID だけ(変換後)
    struct light_probe_file_contents
    {
        light_probe_format::volume_info info = {};   // ボリュームの情報(brick_count と flags は書くときに直す)
        std::span<const light_probe_format::brick_entry> bricks;   // index の小さい順。static_first / static_count・brick_lighting は直す
        std::span<const light_probe_brick_contents> contents;       // ブリックの中身(inline のときだけ)
        bool inline_bricks = false;
    };

    inline std::vector<std::byte> write_light_probe_file( const light_probe_file_contents& contents, const guid& id )
    {
        using namespace light_probe_format;
        volume_info info = contents.info;
        info.brick_count = static_cast<u32>( contents.bricks.size() );
        info.flags = contents.inline_bricks ? ( info.flags | volume_inline ) : ( info.flags & ~volume_inline );
        std::vector<brick_entry> entries( contents.bricks.begin(), contents.bricks.end() );
        std::vector<std::byte> probes;
        std::vector<static_signature> statics;
        std::vector<lighting_info> lighting;
        if( contents.inline_bricks )
        {
            probes.reserve( entries.size() * brick_bytes );
            for( std::size_t i = 0; i < entries.size(); ++i )
            {
                const light_probe_brick_contents& c = contents.contents[ i ];
                probes.insert( probes.end(), c.probes.begin(), c.probes.end() );
                probes.resize( ( i + 1 ) * brick_bytes );   // 足りなければ 0 で埋める
                entries[ i ].static_first = static_cast<u32>( statics.size() );
                entries[ i ].static_count = static_cast<u32>( c.statics.size() );
                statics.insert( statics.end(), c.statics.begin(), c.statics.end() );
                entries[ i ].flags = c.lighting ? ( entries[ i ].flags | brick_lighting ) : ( entries[ i ].flags & ~brick_lighting );
                lighting.push_back( c.lighting.value_or( lighting_info{} ) );
                entries[ i ].brick = {};
            }
        }
        else
        {
            for( brick_entry& e : entries )
            {
                e.static_first = 0;
                e.static_count = 0;
            }
        }
        chunk_file::writer writer;
        writer.add_value( chunk_info, info );
        writer.add( chunk_bricks, std::span<const brick_entry>( entries ) );
        if( contents.inline_bricks )
        {
            writer.add( chunk_probes, std::span<const std::byte>( probes ) );
            writer.add( chunk_static, std::span<const static_signature>( statics ) );
            writer.add( chunk_lighting, std::span<const lighting_info>( lighting ) );
        }
        return writer.finish( magic, version, id );
    }

    inline std::vector<std::byte> write_light_probe_brick( const light_probe_brick_contents& contents, const guid& id )
    {
        using namespace light_probe_format;
        const brick_info info{ .index = contents.index, .static_count = static_cast<u32>( contents.statics.size() ), .reserved = {} };
        std::vector<std::byte> probes( contents.probes.begin(), contents.probes.end() );
        probes.resize( brick_bytes );
        chunk_file::writer writer;
        writer.add_value( chunk_brick_info, info );
        writer.add( chunk_probes, std::span<const std::byte>( probes ) );
        writer.add( chunk_static, contents.statics );
        if( contents.lighting )
        {
            writer.add_value( chunk_lighting, *contents.lighting );
        }
        return writer.finish( brick_magic, version, id );
    }

    // 元ファイル(inline)の、1 つのブリックの中身を取り出す
    inline light_probe_brick_contents brick_contents_of( const light_probe_file_view& view, std::size_t brick )
    {
        return { .index = view.bricks()[ brick ].index,
                 .probes = view.probes_of( brick ),
                 .statics = view.statics_of( brick ),
                 .lighting = view.lighting_of( brick ) };
    }
}
