#pragma once

// ui::immediate: 即時型の UI(デバッグ用。Dear ImGui の代わり)。
//
//   gui.begin_frame( input, dt );
//   if( gui.begin_window( "統計" ) )
//   {
//       gui.text( std::format( "FPS {:.0f}", fps ) );
//       if( gui.button( "リセット" ) ) { ... }
//       gui.checkbox( "影", shadows );
//       gui.slider( "露出", exposure, -4.0f, 4.0f );
//   }
//   gui.end_window();                     // begin_window() が false でも呼ぶ
//   gui.end_frame( viewport, dpi_scale );   // 呼ばれなかったウィジェットを消し、レイアウトを求める
//   gui.paint( draw_list );
//
// - 中身は保持型の ui::document。呼び出しを ID で要素に対応させ、前のフレームと同じ要素を使い回す(作り直さない)。
//   文字は変わったときだけ並べ直す。そのフレームに呼ばれなかったウィジェットの要素は end_frame() で消す。
//   呼ぶ順が変わったら要素の順も並べ替える。
// - ID: ラベルの文字列と ID の積み重ね(ウィンドウ、push_id)から作る。"保存##2" の ## より後は表示しない区別用。
//   ラベルの無いウィジェット(text、begin_row など)は、コンテナの中の順番で決める。同じ ID を1フレームに2回使うとログに出す。
// - 見た目は組み込みのスタイルシート(style() で規則を足せる)。クラス: window、window-title、window-content、button、
//   checkbox、check-box、slider、slider-track、slider-fill、slider-input、separator、header、field、t(文字)、muted。
// - 入力の判定は前のフレームのレイアウトで行う(ui::interaction と同じ)。ゲームは wants_pointer() / wants_keyboard() が
//   true の間、その入力を使わない。キーボード・ゲームパッドでのフォーカスの移動は既定で使わない(ゲームの操作とぶつかるため)。
// - ウィンドウ: 題名の帯をドラッグして動かす、▾ で折りたたむ、右下をドラッグして大きさを変える、押すと手前に出る。
//   位置・大きさ・折りたたみは、ウィンドウが消えてもプロセスの間は覚えておく。
// - スライダー: 押した位置・ドラッグで値を変える。Ctrl を押しながらクリックすると数値を入力できる(Enter で決め、Esc でやめる)。
// - グラフ(plot_lines / plot_histogram)、進み具合(progress_bar)、文字の入力フィールド(input_text。IME は text_input_area() を
//   window::set_text_input() に渡す)、選択肢(combo。押すと一覧を ui_root のポップアップのレイヤーに出す。外を押す・コンボボックスをもう一度押す・Esc で閉じる)、表(begin_table / table_row。列の幅は比で決める)、
//   色の見本(color_swatch)。
// - 右クリックのメニュー(ui::context_menu):
//       gui.plot_lines( "フレーム", values );
//       if( gui.begin_context_menu() )            // 直前のウィジェットを右クリック(Shift+F10)したら開く。開いている間 true
//       {
//           if( gui.menu_item( "リセット" ) ) { ... }
//           gui.menu_item( "一時停止", paused );   // チェック(選ぶと反転)
//           if( gui.begin_menu( "表示" ) ) { gui.menu_item( "線" ); gui.end_menu(); }
//           gui.menu_separator();
//           gui.end_context_menu();
//       }
//   メニューは ui_root のポップアップのレイヤーに出し、開いている間のポインタ・キーは ui_root がそこへ渡す(ほかのウィジェットには来ない)。
//   開いている間は wants_pointer() / wants_keyboard() も true。選んだフレームに、その項目の
//   menu_item() が true を返す(項目の ID はメニューの ID とラベル・子のメニューのラベルの積み重ね)。
//
// スレッド: ゲームスレッドで使う。描画スレッドへは paint() した draw_list を渡す。

#include "ne/core/types.h"
#include "ne/platform/input.h"
#include "ne/ui/context_menu.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/plot.h"
#include "ne/ui/style_sheet.h"
#include "ne/ui/ui_root.h"

#include <format>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ne::ui
{
    class text_field;
    class clipboard;

    using widget_id = u64;

    // 木の項目(immediate::begin_tree_node())
    struct tree_node_options
    {
        bool leaf = false;           // 子が無い(開くマークを出さない)
        bool selected = false;       // 選んでいる見た目にする
        bool default_open = false;   // 初めて出すとき開いておく
    };

    struct tree_node_result
    {
        bool open = false;      // 開いている(子を書いて end_tree_node() を呼ぶ)
        bool clicked = false;   // 名前をクリックした(開くマークのクリックは開閉だけ)
    };

    struct window_options
    {
        glm::vec2 position = glm::vec2( 20.0f );   // 初めて出すときの位置(論理ピクセル)
        glm::vec2 size = glm::vec2( 300.0f, 0.0f );   // 幅・高さ(論理ピクセル。高さ 0 なら中身に合わせる)
        bool collapsed = false;                     // 初めは折りたたんでおく
        bool resizable = true;
        // 決まった場所に置く(ドッキングのパネルの中など): position と size を毎フレームそのまま使い、題名の帯と大きさのつまみを出さず、
        // 動かせない・折りたためない。高さ 0 は使えない(size の高さで切る)。クラス docked
        bool docked = false;
    };

    // グラフ(plot_lines / plot_histogram)
    struct plot_options
    {
        float min = 0.0f;   // 縦の範囲の下端の値(min と max が同じなら値から決める)
        float max = 0.0f;
        float height = 60.0f;   // グラフの高さ(論理ピクセル)
        color line = color::rgb( 0x7CF2B0 );
        color fill = color::rgba( 0x7CF2B030 );   // plot_lines の線の下の塗り(histogram は棒の色に line を使う)
        std::span<const float> guides;   // 目盛りの値(横の点線で描く。呼んだ時点でコピーする)
    };

    struct input_text_options
    {
        u32 max_length = 0;
        std::string_view placeholder;
    };

    struct immediate_settings
    {
        interaction_settings input = { .keyboard_navigation = false, .gamepad_navigation = false };
        ui::clipboard* text_clipboard = nullptr;   // 数値の入力でコピー・貼り付けに使う(nullptr なら使わない)
        // ほかの UI と一緒に使う ui_root(ポインタ・キーボードの振り分けとポップアップのレイヤー)。nullptr なら自分で持つ
        // (この UI だけのとき。begin_frame( input, dt ) に生の入力を渡し、paint() がポップアップのレイヤーも描く)
        ui_root* root = nullptr;
        int order = 100;   // ui_root に登録するときの重なりの順(大きいほど手前)
    };

    namespace detail
    {
        // グラフに描くもの(毎フレーム plot_lines() / plot_histogram() が書き換える)
        struct plot_data
        {
            std::vector<float> values;
            std::vector<float> guides;                   // 目盛り(options.guides のコピー)
            const waveform_summary* summary = nullptr;   // あれば values の代わりに描く
            double first = 0.0;                          // summary の描く範囲
            double count = 0.0;
            plot_options options;
            bool histogram = false;
        };
    }

    class immediate final : non_copyable
    {
    public:
        explicit immediate( text_system& text_engine, const immediate_settings& settings = {} );
        ~immediate();
        immediate( immediate&& ) = delete;
        immediate& operator=( immediate&& ) = delete;

        void set_fonts( const font_library& fonts );   // 系統と言語(font_library.h。immediate より長く生かす)
        // アプリのレイヤーのスタイルシート(組み込みの見た目の後に重なる。同じ詳しさならこちらが勝つ)。規則を足したら style_changed() を呼ぶ
        style_sheet& style() noexcept { return m_sheet; }
        void style_changed() noexcept { m_sheet.touch(); }

        // --- 1 フレーム ---
        // 自分の ui_root のとき: 生の入力を渡す(end_frame() まで生かしておく)
        void begin_frame( const platform::input_state& frame_input, float delta_time );
        // 共有の ui_root のとき: root.begin_frame() の後に呼ぶ(入力は root.input( layer() ))
        void begin_frame( float delta_time );
        // viewport は物理ピクセル、scale は DPI の倍率
        void end_frame( glm::vec2 viewport, float scale );
        void paint( draw_list& list ) const;

        // begin_frame() の直後から使える(ゲームの UI に入力を渡すか決めるため)
        bool wants_pointer() const noexcept;    // ポインタがウィンドウの上にある、か押している(capturing)
        bool capturing() const noexcept { return m_ui.capturing(); }   // 押したまま(要素かスクロールバー。interaction::capturing)
        bool wants_keyboard() const noexcept;   // 文字・数値を入力している(フォーカスが入力フィールドにある)か、右クリックのメニューを出している
        // このフレームにウィンドウの上を押した。ゲームの UI はフォーカスを外す(両方の入力フィールドに文字が入らないように)
        bool took_press() const noexcept { return m_took_press; }
        // IME の候補ウィンドウの位置(キャレット。物理ピクセル)。入力していなければ無し。end_frame() の後に使う
        std::optional<rect> text_input_area() const noexcept;
        bool wants_text_input() const noexcept { return text_input_area().has_value(); }   // IME を使うか(window::set_text_input)
        // 入力フィールドが変換中のままフォーカスを失い、変換中の文字列をそのフィールドに確定した(window::cancel_composition() を呼ぶ)
        bool committed_composition() const noexcept;
        platform::cursor_shape cursor() const noexcept { return m_ui.cursor(); }
        bool animating() const noexcept { return m_doc.animating() || m_ui.animating() || m_menu->animating(); }

        // ID の積み重ねに文字列を足す(同じラベルのウィジェットを区別する)
        void push_id( std::string_view id );
        void push_id( i64 id );
        void pop_id();

        // --- フォントの系統 ---
        // 後に置くウィジェットの字を、set_fonts() で渡した font_library の系統 family にする(pop_font() まで。入れ子にできる)。
        // ウィジェットごとに覚えていて、系統が変わったときだけ並べ直す
        void push_font( std::string_view family );
        void pop_font();

        // --- ウィンドウと並べ方 ---
        // 中身を描くなら true(折りたたんでいれば false)。どちらでも end_window() を呼ぶ。
        // open を渡すと × を出し、押すと *open を false にする
        bool begin_window( std::string_view title, const window_options& options = {}, bool* open = nullptr );
        void end_window();
        void begin_row();   // ウィジェットを横に並べ始める(end_row() まで)
        void end_row();
        void separator();
        // 折りたためる見出し。開いていれば true(中身は続けて呼ぶ。入れ子にはしない)
        bool collapsing_header( std::string_view label, bool default_open = false );
        // 木の項目。open なら子(ウィジェットやさらに木の項目)を続けて書き、end_tree_node() を呼ぶ。子は字下げして並ぶ
        tree_node_result begin_tree_node( std::string_view label, const tree_node_options& options = {} );
        void end_tree_node();

        // 文字を出す
        void text( std::string_view content );
        template <class... Args>
        void text( std::format_string<Args...> format, Args&&... args )
        {
            text( std::string_view( std::format( format, std::forward<Args>( args )... ) ) );
        }
        void text_muted( std::string_view content );   // 文字を薄い色で出す
        void label_value( std::string_view label, std::string_view value );   // 左に名前、右に値を出す
        bool button( std::string_view label );   // ボタン(押したら true)
        bool checkbox( std::string_view label, bool& value );   // チェックボックス(変えたら true)
        // 値を変えたら true。decimals は値を表示する小数点以下の桁数
        bool slider( std::string_view label, float& value, float min, float max, int decimals = 3 );
        bool slider( std::string_view label, int& value, int min, int max );
        // 範囲の無い数: 左右にドラッグすると 1 ピクセルあたり speed だけ増減する。Ctrl+クリックで数値を入力する。変えたら true
        bool drag_float( std::string_view label, float& value, float speed = 0.01f, int decimals = 3 );
        bool drag_int( std::string_view label, int& value, float speed = 0.1f );
        // 折れ線のグラフ(values は呼んだ時点でコピーする)。samples のバージョンは first / count で一部を出す(paint() まで生かしておく)
        void plot_lines( std::string_view label, std::span<const float> values, const plot_options& options = {} );
        void plot_lines( std::string_view label, const waveform_summary& samples, double first, double count, const plot_options& options = {} );
        void plot_histogram( std::string_view label, std::span<const float> values, const plot_options& options = {} );
        void progress_bar( float fraction, std::string_view overlay = {} );   // 進み具合のバー(fraction は 0〜1)
        bool input_text( std::string_view label, std::string& value, const input_text_options& options = {} );   // 文字の入力フィールド(変えたら true)
        bool combo( std::string_view label, int& index, std::span<const std::string_view> items );   // コンボボックス(選んだら true)
        // 表: begin_table() の後に table_row() を行の数だけ呼ぶ。列の幅は weights の比(空なら等しく)
        void begin_table( std::string_view id, std::span<const float> weights = {} );
        void table_row( std::span<const std::string_view> cells, bool header = false );
        void end_table();
        void color_swatch( std::string_view label, color value );

        // --- 右クリックのメニュー ---
        // 直前のウィジェット(last_node())が右クリック・Shift+F10・アプリケーションキーで求められたら開き、開いている間 true。
        // true なら中身を書いて end_context_menu() を呼ぶ。id は同じウィジェットに2つ付けるときの区別
        bool begin_context_menu( std::string_view id = {} );
        void end_context_menu();
        bool menu_item( std::string_view label, std::string_view shortcut = {}, bool enabled = true );   // メニューの項目(選んだら true)
        bool menu_item( std::string_view label, bool& checked, bool enabled = true );                     // チェックのあるメニューの項目(選んだら checked を反転して true)
        // 子のメニュー: 開いているかによらず中身を書く(乗ったときにすぐ出せるように)。true なら end_menu() を呼ぶ
        bool begin_menu( std::string_view label, bool enabled = true );
        void end_menu();
        void menu_separator();
        bool context_menu_open() const noexcept { return m_menu->is_open(); }

        // --- 拡張・テスト用 ---
        document& doc() noexcept { return m_doc; }
        const document& doc() const noexcept { return m_doc; }
        interaction& input() noexcept { return m_ui; }
        ui::context_menu& menu() noexcept { return *m_menu; }
        // 開いている選択肢の一覧(ポップアップのレイヤーの要素。無ければ無効)と行
        node combo_list() const noexcept;
        node combo_row( std::size_t index ) const noexcept;
        ui_layer layer() const noexcept { return m_layer; }   // ui_root に登録したレイヤー
        ui_root& root() noexcept { return *m_root; }
        // 直前に呼んだウィジェットの一番外の要素
        node last_node() const noexcept { return m_last; }
        u32 id_conflicts() const noexcept { return m_id_conflicts; }   // 同じ ID を同じフレームに 2 回使った回数
        u32 created_count() const noexcept { return m_created; }      // 作った要素の数(ウィジェットの一番外の要素。通算)
        std::size_t widget_count() const noexcept { return m_widgets.size(); }
        // 今のコンテナの中に、ID で使い回す要素を置く(無ければ make で作る)。ウィジェットを足すときに使う
        node place( widget_id id, const std::function<node( node parent )>& make );
        widget_id make_id( std::string_view label ) const noexcept;

    private:
        enum class kind : u8
        {
            window,
            row,
            separator,
            header,
            tree,
            text,
            label_value,
            button,
            checkbox,
            slider,
            drag,
            plot,
            progress,
            input,
            combo,
            table,
            table_row,
            swatch,
            custom,
        };

        struct widget
        {
            kind type = kind::custom;
            node root;
            node parts[ 4 ];   // ウィジェットごとの中の要素
            u64 frame = 0;     // 最後に呼ばれたフレーム
            node toggle;        // window: 折りたたむマーク
            node caption;       // window: 題名
            int applied_closable = -1;   // window: × を出しているか(前のフレーム)
            bool open = false;   // header、combo(一覧を出している)
            float shown = -1.0f;   // slider・progress: 表示している割合(変わったときだけ書き換える)。drag: 前のフレームのポインタの x
            float drag_remainder = 0.0f;   // drag_int: まだ整数にならない増減
            color shown_color = color::transparent();   // swatch
            std::unique_ptr<text_field> field;   // input
            detail::plot_data plot;              // plot
            std::vector<node> items;    // table_row のマス(文字の要素)
            std::string family;         // 字の系統(push_font())。変わったときだけ書き換える
        };

        struct window_state
        {
            glm::vec2 position = glm::vec2( 0.0f );
            glm::vec2 size = glm::vec2( 0.0f );
            bool collapsed = false;
            // 前のフレームにスタイルへ書いた値(変わったときだけ書き換える)
            glm::vec2 applied_position = glm::vec2( -1e9f );
            glm::vec2 applied_size = glm::vec2( -1.0f );
            float applied_limit = -1.0f;
            int applied_collapsed = -1;
        };

        struct container
        {
            node parent;
            node next;   // この位置に来るはずの子(順番が違えば、置く要素をこの前へ動かす)
            widget_id id = 0;
            u32 auto_index = 0;
        };

        // 数値の入力(Ctrl+クリックしたスライダー)
        struct value_edit
        {
            widget_id id = 0;
            std::unique_ptr<text_field> field;
            u64 created_frame = 0;   // 作ったフレーム(次のフレームから入力を渡す)
        };

        widget* find_or_create( widget_id id, kind type, bool& created );
        // slider() の段
        void process_slider_edit( float& value, float min, float max );
        void drag_slider( widget_id id, node track, float& value, float min, float max );
        void begin_slider_edit( widget_id id, node track, float value );
        // drag_float() / drag_int() の中身(integer なら整数ずつ動かす)
        bool drag_number( std::string_view label, float& value, float speed, int decimals, bool integer );
        void drag_value( widget& w, widget_id id, float& value, float speed, bool integer );
        // begin_window() の段
        void build_window( widget& w, window_state& st, std::string_view title );
        void handle_window_input( widget& w, window_state& st, const window_options& options, bool* open );
        void apply_window_style( widget& w, window_state& st, const window_options& options, bool closable );
        template <class Make>
        widget* use( widget_id id, kind type, Make&& make );
        bool can_place() const noexcept;
        widget_id auto_id( kind type ) noexcept;
        void put( node n );   // 今のコンテナの位置に置く
        void apply_font_family( widget& w );   // ウィジェットの字の要素を、今の系統(push_font())にする
        node create_text( node parent, std::string_view utf8, std::string_view classes );
        void finish_edit( bool apply, float& value, float min, float max );
        static std::string_view display_label( std::string_view label ) noexcept;

        style_sheet m_sheet;   // m_doc より先に作り、後に破棄する
        document m_doc;
        interaction m_ui;
        immediate_settings m_settings;
        std::unordered_map<widget_id, widget> m_widgets;
        std::unordered_map<widget_id, window_state> m_windows;
        std::vector<container> m_containers;
        std::vector<std::string> m_font_families;   // push_font() の積み重ね
        std::vector<widget_id> m_ids;
        std::vector<widget_id> m_window_stack;
        struct table_state
        {
            std::vector<float> weights;   // 列の幅の比
            u32 rows = 0;                 // 見出しを除いた行の数(縞に使う)
        };
        std::vector<table_state> m_tables;   // 入れ子の表
        value_edit m_edit;
        const platform::input_state* m_input = nullptr;
        float m_delta_time = 0.0f;
        float m_scale = 1.0f;
        glm::vec2 m_viewport = glm::vec2( 1920.0f, 1080.0f );   // 論理ピクセル(前のフレーム)
        u64 m_frame = 0;
        node m_last;
        u32 m_id_conflicts = 0;
        u32 m_created = 0;
        bool m_in_frame = false;
        bool m_took_press = false;

        // ui_root(渡されなければ自分で持つ)と右クリックのメニュー(ポップアップのレイヤー)
        std::unique_ptr<ui_root> m_own_root;
        ui_root* m_root = nullptr;
        ui_layer m_layer = no_layer;
        std::unique_ptr<ui::context_menu> m_menu;
        class combo_popup;
        std::unique_ptr<combo_popup> m_combo;       // 選択肢の一覧(ポップアップのレイヤー。開くのは1つだけ)
        widget_id m_menu_owner = 0;                // 開いているメニューの ID
        std::optional<event> m_menu_request;        // このフレームに開く(end_context_menu で)
        std::optional<u32> m_menu_selected;         // このフレームに選んだ項目
        std::vector<ui::menu_item> m_menu_items;        // このフレームに書いた中身
        std::vector<std::vector<ui::menu_item>*> m_menu_stack;   // 書いているコンテナ(子のメニューの入れ子)
        std::vector<widget_id> m_menu_ids;          // 項目の ID の積み重ね
        u64 m_menu_frame = 0;                       // 所有者の begin_context_menu() を最後に呼んだフレーム
    };
}
