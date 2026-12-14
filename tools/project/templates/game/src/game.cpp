// {{name}}: 床の上で箱が回り(シーンは assets/scenes/main.nscene)、画面の左上の UI(assets/ui/main.nui)に対応する言語の名前と、箱を止めるボタンを出す。L で言語を切り替える。
// Tab かゲームパッドの Start で、キー・十字キーでボタンを選ぶ(Enter・A で押す、Esc・B でやめる)。Esc で終わる(エディタでは停止)。
// キーとボタンの割り当ては assets/input/game.ninput(ランタイム設定 runtime.nrs が指す。アクションの名前で聞く)。

#include "game.h"

#include "ne/app/camera_input.h"
#include "ne/app/game_input.h"
{{module_includes}}
#include "ne/app/runtime_settings.h"
#include "ne/app/standard_pipeline.h"
#include "ne/app/ui_fonts.h"
#include "ne/app/ui_screen.h"
#include "ne/app/ui_strings.h"
#include "ne/core/language_catalog.h"
#include "ne/scene/camera.h"
#include "ne/scene/components.h"
#include "ne/scene/hierarchy.h"
#include "ne/scene/scene.h"
#include "ne/ui/document.h"

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>

namespace
{
    // 画面の UI: assets/ui/main.nui(要素の木)と main.nss(見た目)。左上のパネルに、ゲームの名前、対応する言語の名前、箱を止めるボタンを出す。
    // 文字は "@キー" で書き、assets/strings/<言語>.ntxt(game::languages ごと)で訳す。L で言語を切り替える。
    // エディタからプレイしている間は、UI レイアウトのワークスペースで直して保存するとすぐ変わる(実行ファイルでは読み直さない)。
    // 1 フレーム: process()(読み直し・入力)→ ゲームが押されたものを聞く → draw()(並べて描く)
    class hud
    {
    public:
        static ne::result<std::unique_ptr<hud>> create( ne::app::runtime& rt )
        {
            std::unique_ptr<hud> h( new hud( rt ) );
            // assets/ からの相対パス(game.h)。"@キー" の文字は m_strings で訳す
            auto screen = ne::app::ui_screen::create( rt, game::ui_file, &h->m_fonts.library(), &h->m_strings.table() );
            if( !screen )
            {
                return screen.error();
            }
            h->m_screen = std::move( screen ).value();
            h->m_screen->on_rebuild( [ self = h.get() ] { self->bind(); } );   // main.nui を直して作り直したら、要素を引き直す
            h->bind();
            return h;
        }

        // 読み直し・入力(UI の上のポインタは UI が取り、ゲームには渡らない)。キー・十字キーで選んでいる間に Esc か B でやめる
        void process( ne::app::frame_context& frame )
        {
            m_fonts.update();     // 読み終わったフォントを系統 "body" に足す
            m_strings.update();   // 書き換えた .ntxt を読み直す(エディタからプレイするときだけ)
            m_screen->process( frame );
            if( m_screen->navigation() && m_screen->cancelled() )
            {
                m_screen->set_navigation( false );
            }
        }

        // キー・十字キーで UI を選び始める(選んでいる間はキーとゲームパッドを UI が取る。最初はボタン)
        void start_navigation() { m_screen->set_navigation( true, "spin" ); }

        void next_language()
        {
            m_language = ( m_language + 1 ) % std::size( game::languages );
            m_strings.set_language( game::languages[ m_language ] );   // 文字(main.nui の "@キー")とフォントを一緒に
            show_language();
        }

        bool spin_clicked() const noexcept { return m_screen->clicked( "spin" ); }   // id で聞く(読み直しても引き直さなくてよい)

        void draw( ne::app::frame_context& frame, ne::app::runtime& rt, bool spinning )
        {
            if( const ne::ui::node label = m_screen->find( "spin-label" ); label.valid() )
            {
                m_screen->doc().set_text( label, m_strings.text( spinning ? "hud.stop" : "hud.spin" ) );   // C++ で書く文字も表から
            }
            m_screen->draw( frame, rt.window().dpi_scale() );   // 描く先の大きさ(エディタではゲームのパネル)に並べて描く
        }

    private:
        // フォント: ne の言語とフォントの表(ne/core/language_catalog.h)のうち、assets/fonts にあるもの(作ったときに、対応する言語の
        // 字を出すのに要るものを入れた)。自分で選んだフォントを使うなら、assets に置いて m_fonts.library() に足す
        explicit hud( ne::app::runtime& rt ) : m_fonts( rt ), m_strings( rt, game::languages, &m_fonts ) {}

        // <slot id="content"> に言語の名前の文字を置く
        void bind()
        {
            ne::ui::document& doc = m_screen->doc();
            const ne::ui::node slot = m_screen->find( "content" );
            m_label = slot.valid() ? doc.create_text( slot, "" ) : ne::ui::node{};
            if( m_label.valid() )
            {
                doc.set_classes( m_label, "language" );   // 見た目は main.nss の .language
            }
            show_language();
        }

        void show_language()
        {
            if( !m_label.valid() )
            {
                return;
            }
            // 言語の名前はその言語の字で書く。文は文字の表の hud.language({native} などを埋める)
            const std::string_view tag = game::languages[ m_language ];
            const ne::catalog_language* language = ne::find_catalog_language( tag );
            m_screen->doc().set_text( m_label, m_strings.format( "hud.language", { { "native", std::string( language ? language->native_name : tag ) },
                                                                                   { "english", std::string( language ? language->english_name : tag ) },
                                                                                   { "index", std::to_string( m_language + 1 ) },
                                                                                   { "count", std::to_string( std::size( game::languages ) ) } } ) );
        }

        // 並びの逆の順に壊れる: 画面(document)→ 文字の表 → フォント
        ne::app::ui_fonts m_fonts;
        ne::app::ui_strings m_strings;   // assets/strings/<言語>.ntxt
        std::unique_ptr<ne::app::ui_screen> m_screen;
        ne::ui::node m_label;
        std::size_t m_language = 0;
    };

    // プレイする中身: 箱を回し、カメラから見る(シーンは assets/scenes/main.nscene。エディタで編集できる。名前で探すので、
    // 「{{text:box}}」と「{{text:camera}}」の名前は変えないか、ここと合わせて変える)
    class cube_game final : public ne::app::application
    {
    public:
        static ne::result<std::unique_ptr<ne::app::application>> create( ne::app::runtime& rt )
        {
            const entt::registry& registry = rt.scene().registry();
            const entt::entity box = ne::scene::find_by_name( registry, "{{text:box}}" );
            const entt::entity camera = ne::scene::find_by_name( registry, "{{text:camera}}" );
            if( box == entt::null || camera == entt::null )
            {
                return ne::make_error( "シーンに「{{text:box}}」と「{{text:camera}}」がありません" );
            }
            auto screen = hud::create( rt );
            if( !screen )
            {
                return screen.error();
            }
            auto input = ne::app::game_input::create( rt );   // 入力の割り当て(ランタイム設定 runtime.nrs の .ninput)
            if( !input )
            {
                return input.error();
            }
            return std::unique_ptr<ne::app::application>( new cube_game( rt, std::move( screen ).value(), std::move( input ).value(), box, camera ) );
        }

        bool update( ne::app::frame_context& frame ) override
        {
            m_hud->process( frame );    // 画面の UI が先(UI が取った入力はアクションに入らない)
            m_input->update( frame );
            if( m_input->pressed( "menu" ) )
            {
                m_hud->start_navigation();
            }
            if( m_input->pressed( "language" ) )
            {
                m_hud->next_language();
            }
            if( m_hud->spin_clicked() )
            {
                m_spinning = !m_spinning;
            }
            entt::registry& registry = m_rt.scene().registry();
            if( m_spinning )
            {
                m_angle += frame.delta_time;
            }
            if( registry.valid( m_box ) )
            {
                registry.patch<ne::scene::transform>( m_box, [ & ]( ne::scene::transform& t ) {
                    t.rotation = glm::angleAxis( m_angle, glm::vec3( 0.0f, 1.0f, 0.0f ) );
                } );
            }
            // 三人称のカメラ(third_person_camera を付けたカメラ)を動かす。物理のモジュールがあれば、壁で寄るように
            // 4 つ目の引数に m_rt.module<ne::app::physics_module>().camera_obstruction() を渡す
            ne::scene::update_third_person_cameras( registry, ne::app::third_person_camera_input_from( m_input->actions() ), frame.delta_time );
            m_hud->draw( frame, m_rt, m_spinning );
            if( registry.valid( m_camera ) )
            {
                frame.packet.look_through( registry, m_camera );
            }
            return !m_input->pressed( "quit" );   // UI を選んでいる間の Esc は UI が取る
        }

    private:
        cube_game( ne::app::runtime& rt, std::unique_ptr<hud> screen, std::unique_ptr<ne::app::game_input> input, entt::entity box, entt::entity camera )
            : m_rt( rt ), m_hud( std::move( screen ) ), m_input( std::move( input ) ), m_box( box ), m_camera( camera )
        {
        }

        ne::app::runtime& m_rt;
        std::unique_ptr<hud> m_hud;
        std::unique_ptr<ne::app::game_input> m_input;   // assets/input/game.ninput
        entt::entity m_box;
        entt::entity m_camera;
        float m_angle = 0.0f;   // 箱の向き(ラジアン)
        bool m_spinning = true;
    };
}

namespace game
{
    ne::app::runtime_desc runtime_desc()
    {
        ne::app::runtime_desc desc;
        desc.window = { .title = "{{name}}", .width = 1280, .height = 720 };
        auto pipeline = ne::app::load_runtime_pipeline();           // どう描くか(ランタイム設定 runtime.nrs のもの。無ければ標準のもの)
        desc.pipeline = pipeline ? std::move( pipeline ).value() : std::string( ne::app::standard_pipeline );
        desc.features = ne::app::register_builtin_features;          // 描き方が使える機能(組み込みを全部)
        desc.modules = ne::app::standard_modules();                  // 光を描画へ渡すモジュール
        {{module_list}}
        return desc;
    }

    ne::result<std::unique_ptr<ne::app::application>> start( ne::app::runtime& rt )
    {
        return cube_game::create( rt );
    }
}
