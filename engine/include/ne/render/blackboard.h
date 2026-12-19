#pragma once

// ブラックボード: render_feature どうしがリソースを受け渡すための、名前付きの型付きスロット。
//
// スロットの「名前・形式・意味」は公開の仕様(ne/render/slots.h)。組み込みの機能を置き換えるときは、
// 元と同じスロットに同じ仕様のリソースを書けば、前後の機能はそのまま動く。
//
// - set():  書く。形式が仕様と違えばエラー(どの機能かはグラフのスコープで分かる)
// - get():  読む。必須のスロットが書かれていなければエラー。任意のスロットのテクスチャなら、既定値で塗った 1x1 の
//           テクスチャを作って返す(書く機能を構成から外しても、読む側は壊れない)
// - find(): 書かれていれば返し、無ければ無効なハンドルを返す(既定値を作らない。既定値では意味が合わない
//           任意のスロット(シャドウ、露出など)は、こちらで読んで無ければその機能なしで描く)
//
// get() は add_pass() の setup の外で呼ぶこと(既定値のパスを追加することがあるため)。
//
// CPU の値のスロット(rg_value_slot<T>): GPU のリソースではなく、後の機能が CPU で使う値(影のカスケードの行列など)を渡す。
// 値は書いた機能が作ってコピーし、フレームの終わり(reset())まで有効。無ければ find() が nullptr を返す。

#include "ne/render/render_graph.h"

#include <array>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ne::render
{
    template <class Handle>
    struct rg_slot
    {
        std::string_view name;
        std::array<rhi::format, 2> formats = {};   // 認める形式(2 つ目は無くてもよい)。1 つ目が unknown なら何でもよい
        bool optional = false;
        std::array<float, 4> default_value = { 0.0f, 0.0f, 0.0f, 0.0f };   // 任意のスロットで、テクスチャが書かれていないときに作るテクスチャの値

        bool accepts( rhi::format format ) const noexcept
        {
            if( formats[ 0 ] == rhi::format::unknown )
            {
                return true;
            }
            return format == formats[ 0 ] || ( formats[ 1 ] != rhi::format::unknown && format == formats[ 1 ] );
        }
    };

    // CPU の値のスロット(名前と型。値の意味はスロットを定義するヘッダーが決める)
    template <class T>
    struct rg_value_slot
    {
        std::string_view name;
    };

    class rg_blackboard final : non_copyable
    {
    public:
        explicit rg_blackboard( render_graph& graph ) : m_graph( graph ) {}

        void reset()
        {
            m_entries.clear();
            m_values.clear();
        }

        void set( const rg_slot<rg_texture>& slot, rg_texture texture );
        void set( const rg_slot<rg_buffer>& slot, rg_buffer buffer );
        void set( const rg_slot<rg_acceleration_structure>& slot, rg_acceleration_structure structure );

        rg_texture get( const rg_slot<rg_texture>& slot );
        rg_buffer get( const rg_slot<rg_buffer>& slot );   // バッファを読む(任意のスロットで書かれていなければ無効なハンドル)
        rg_acceleration_structure get( const rg_slot<rg_acceleration_structure>& slot );   // 加速構造を読む(任意のスロットで書かれていなければ無効なハンドル)

        rg_texture find( const rg_slot<rg_texture>& slot ) const noexcept;
        rg_buffer find( const rg_slot<rg_buffer>& slot ) const noexcept;
        rg_acceleration_structure find( const rg_slot<rg_acceleration_structure>& slot ) const noexcept;

        // CPU の値を書く・読む(同じ名前の値は置き換える。名前が同じで型が違えば find() は nullptr)
        template <class T>
        void set( const rg_value_slot<T>& slot, T value )
        {
            set_value( slot.name, value_key<T>(), std::make_shared<const T>( std::move( value ) ) );
        }
        template <class T>
        const T* find( const rg_value_slot<T>& slot ) const noexcept
        {
            return static_cast<const T*>( find_value( slot.name, value_key<T>() ) );
        }

        template <class Handle>
        bool contains( const rg_slot<Handle>& slot ) const noexcept
        {
            return static_cast<bool>( find( slot ) );
        }

        // どのスロットを、どの機能が書いたか(デバッグ表示用)。文字列はグラフのフレームのアリーナにあり、グラフの次の reset() まで有効
        struct entry
        {
            std::string_view name;
            std::string_view writer;
            rg_texture texture;
            rg_buffer buffer;
            rg_acceleration_structure acceleration_structure;
        };
        const std::vector<entry>& entries() const noexcept { return m_entries; }

    private:
        struct value_entry
        {
            std::string name;
            const void* key = nullptr;
            std::shared_ptr<const void> value;
        };

        // 型ごとの鍵(inline 関数の static はプログラムで1つ)
        template <class T>
        static const void* value_key() noexcept
        {
            static const char k = 0;
            return &k;
        }

        const entry* entry_of( std::string_view name ) const noexcept;
        entry& upsert( std::string_view name );
        void set_value( std::string_view name, const void* key, std::shared_ptr<const void> value );
        const void* find_value( std::string_view name, const void* key ) const noexcept;

        render_graph& m_graph;
        std::vector<entry> m_entries;
        std::vector<value_entry> m_values;
    };
}
