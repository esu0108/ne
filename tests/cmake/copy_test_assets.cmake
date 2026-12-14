# テストのアセットを 1 つのフォルダに揃える(tests/CMakeLists.txt の ne_test_assets が、ビルドのたびに cmake -P で呼ぶ)。
# 時刻が同じファイルはコピーしない。
#   -D ASSETS=<tests/assets>  -D DOWNLOADS=<取ってきたアセットのフォルダ>  -D FONT=<Noto Sans JP>  -D DESTINATION=<揃えるフォルダ>
file( COPY "${ASSETS}/" DESTINATION "${DESTINATION}" )
file( COPY "${DOWNLOADS}/" DESTINATION "${DESTINATION}" )
file( COPY "${FONT}" DESTINATION "${DESTINATION}/fonts" )
