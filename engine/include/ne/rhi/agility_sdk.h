#pragma once

// DirectX Agility SDK を有効にするためのエクスポート。
//
// D3D12 ランタイムは「実行ファイル」がエクスポートするこの2つの値を見て、
// 実行ファイルの隣の D3D12/ フォルダにある D3D12Core.dll を読み込む。
// 静的ライブラリの中に置くとリンク時に捨てられることがあるため、
// 実行ファイルのソース(main.cpp など)のグローバルスコープで1回だけ書く。
//
//     NE_AGILITY_SDK_EXPORTS()
//
// D3D12/ への DLL の配置は、CMake の ne_deploy_runtime() が行う。

#define NE_AGILITY_SDK_EXPORTS()                                                              \
    extern "C"                                                                                \
    {                                                                                         \
        __declspec( dllexport ) extern const unsigned int D3D12SDKVersion = NE_D3D12_SDK_VERSION; \
        __declspec( dllexport ) extern const char* D3D12SDKPath = ".\\D3D12\\";                \
    }
