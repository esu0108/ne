#pragma once

// ファイルを読んで検証するだけで使えるアセット(GPU に送らないもの)のストレージ。音・スケルトン・アニメーションのクリップが使う。
//
// 読み込みの流れは asset_loader.h(GUID で要求すると loading 状態の asset<T> を返し、ファイルの読み込みと検証(T::load)は
// ワーカーで行う。読み終わったものは update() で ready にする。参照が無くなったものは update() で解放する)。
//
// T に必要なもの:
//   static constexpr std::string_view asset_type   マニフェストの種類("sound" など)
//   static constexpr std::string_view label        ログに出す名前(「音」など)
//   static result<T> load( std::vector<std::byte> file, const guid& id )   ワーカーで呼ぶ(スレッドセーフに)
//
// スレッド: load() はどのスレッドから呼んでもよい。update() は所有スレッド(ゲームスレッド)から呼ぶ。

#include "ne/asset/asset_loader.h"

#include <cstddef>
#include <optional>
#include <string_view>
#include <vector>

namespace ne::asset
{
    template <class T>
    class file_assets final : public asset_loader<T, T>
    {
    public:
        file_assets( const asset_database& database, job::scheduler& jobs )
            : asset_loader<T, T>( database, jobs, { .type = T::asset_type, .label = T::label } )
        {
        }

        ~file_assets() { this->shutdown(); }   // 読み込み中のジョブを待つ

    private:
        result<T> stage( std::vector<std::byte>&& file, const guid& asset_id ) override { return T::load( std::move( file ), asset_id ); }
        result<std::optional<T>> finish( T& staged, std::string_view ) override { return std::optional<T>( std::move( staged ) ); }
    };
}
