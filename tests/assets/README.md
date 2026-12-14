# tests/assets

テストが読むアセットのうち、ne のファイルと、取ってくるアセットのメタファイル(`.nmeta`)と `.nmat`。ゲームのアセットではない。
ほかの人のモデル・音・フォントはリポジトリに入れず、CMake の構成のときに `build/_deps/test_assets/` に取ってくる(`tests/CMakeLists.txt`)。
ビルドのたびに `ne_test_assets` がこのフォルダと取ってきたものを 1 つのフォルダに揃え、テストの `NE_TEST_ASSETS` はそこを指す。

ne のファイル:

- `models/torus.gltf`・`plane.gltf`・`cube.gltf`: モデルの変換のテスト。
- `sounds/tone_loop.ogg`: ストリーミングの音のテスト(ne のテストのために作った 2 秒の正弦波。44.1 kHz ステレオ。コメントに
  LOOPSTART=22050 と LOOPLENGTH=44100。メタファイルは stream=true)。
- `ui/inventory.nui`・`inventory.nss`: 要素の木とスタイルシートのテスト。

取ってくるもの(ライセンスは `THIRD_PARTY_NOTICES.md`):

- `models/water_bottle/`: Khronos glTF-Sample-Assets の WaterBottle。テクスチャとマテリアル、LOD のテスト。
- `models/fox/`: Khronos glTF-Sample-Assets の Fox。スキンとアニメーションのテスト。
- `sounds/elec_wood.wav`: Adafruit-Sound-Samples の `sonic-pi/elec_wood.wav`(22.05 kHz ステレオ)。音の変換のテスト。
- `fonts/NotoSansJP.ttf`: 言語の表(`cmake/ne_languages.cmake`)の Noto Sans JP と同じもの。文字・レイアウト・フォントの変換のテスト。

GUID はメタファイルにあるので、動かしたり名前を変えたりするときはメタファイルも一緒にする。
