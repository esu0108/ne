#pragma once

// HarfBuzz を使う部分(src/ui だけが読む)。HarfBuzz のオブジェクトの所有者を RAII で包む。

#include "ne/ui/font.h"

#include <hb-gpu.h>
#include <hb-ot.h>
#include <hb.h>

#include <memory>
#include <mutex>
#include <utility>
#include <vector>

namespace ne::ui::harfbuzz
{
    struct blob_deleter { void operator()( hb_blob_t* p ) const noexcept { hb_blob_destroy( p ); } };
    struct face_deleter { void operator()( hb_face_t* p ) const noexcept { hb_face_destroy( p ); } };
    struct font_deleter { void operator()( hb_font_t* p ) const noexcept { hb_font_destroy( p ); } };
    struct buffer_deleter { void operator()( hb_buffer_t* p ) const noexcept { hb_buffer_destroy( p ); } };
    struct gpu_draw_deleter { void operator()( hb_gpu_draw_t* p ) const noexcept { hb_gpu_draw_destroy( p ); } };

    using unique_blob = std::unique_ptr<hb_blob_t, blob_deleter>;
    using unique_face = std::unique_ptr<hb_face_t, face_deleter>;
    using unique_font = std::unique_ptr<hb_font_t, font_deleter>;
    using unique_buffer = std::unique_ptr<hb_buffer_t, buffer_deleter>;
    using unique_gpu_draw = std::unique_ptr<hb_gpu_draw_t, gpu_draw_deleter>;
}

namespace ne::ui
{
    // フォントの中身。hb_font は読み終わった後は書き換えないので、複数のスレッドから同時に使ってよい
    struct font::impl
    {
        std::vector<std::byte> file;   // .nfont の中身(face が DATA チャンクを指す)か、元のフォントのファイル
        harfbuzz::unique_face face;
        harfbuzz::unique_font font;    // 大きさは units_per_em(位置と輪郭はフォントの単位)

        // 太さと傾きを変えたフォント(初めて使う組のときに作る。作った後は書き換えないので、返したものはロックなしで使ってよい)。
        // key は font_variant_key() の値(0 なら font そのもの)
        hb_font_t* variant( u16 key ) const;

        mutable std::mutex variants_mutex;
        mutable std::vector<std::pair<u16, harfbuzz::unique_font>> variants;
        float base_weight = 400.0f;
        bool variable = false;
    };

    // 求めた太さと斜体を、フォントの変種と字のキャッシュの鍵にする。下の 15 bit が太さ(整数に丸め、wght 軸の範囲に収める。
    // 軸の無いフォントは base より太いときだけ。base と同じなら 0)、一番上の bit が斜体
    inline constexpr u16 font_variant_italic = 0x8000;
    u16 font_variant_key( const font& f, float weight, bool italic ) noexcept;
}
