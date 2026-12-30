#include <obs-module.h>
#include <obs-frontend-api.h>
#include <graphics/vec2.h>
#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QTabWidget>
#include <QDockWidget>
#include <QAction>
#include <QShowEvent>
#include <QSizePolicy>
#include <algorithm>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QCheckBox>
#include <QComboBox>
#include <QSlider>
#include <QTimer>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QFont>
#include <util/platform.h>
#include "nico-live-client.hpp"
#include <QPointer>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QStandardPaths>
#include <array>
#include <vector>
#include "core.hpp"

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("kanachin-nicolive", "en-US")
MODULE_EXPORT const char *obs_module_description(void) {
    return "KANACHIN NicoLive Multi Viewer v0.1.2";
}

namespace {
constexpr const char *dock_id="kanachin.nicolive.multi.v2";
constexpr const char *browser_id="browser_source";
constexpr const char *media_id="ffmpeg_source";

struct Slot {
    QLineEdit *url{};
    QComboBox *mode{};
    QCheckBox *mute{}, *comments{};
    QSlider *volume{};
    QLabel *status{};
    NicoLiveClient *client{};
    obs_source_t *source{}, *overlay{};
    QString canonical;
    QString stream;
    bool running{}, direct{};
    QElapsedTimer grace;
    unsigned failures{};
    struct Comment {QString text; qint64 start; int lane;};
    std::vector<Comment> flying;
    QElapsedTimer clock;
    std::array<qint64,4> laneLast{{-5000,-5000,-5000,-5000}};

};

class Dock : public QWidget {
    std::array<Slot,4> slots_;
    obs_scene_t *scene_{};
    QTimer *monitor_{};
    QLabel *notice_{};
public:
    Dock() {
        auto *outer=new QVBoxLayout(this);
        setObjectName("kanachin_nicolive_controls_v2");
        setMinimumWidth(240);
        outer->setContentsMargins(8,8,8,8);
        auto *layout=outer;
        auto *header=new QLabel(QStringLiteral("ニコニコ生放送｜4画面マルチビュー"));
        header->setStyleSheet("font-weight:bold; font-size:15px;");
        layout->addWidget(header);
        auto *help=new QLabel(QStringLiteral("番組1〜4を選択し、URLを入力して開始。再配信は許可済み番組のみ。"));
        help->setWordWrap(true); layout->addWidget(help);
        notice_=new QLabel(QStringLiteral("v0.1.2｜操作準備完了")); notice_->setWordWrap(true);layout->addWidget(notice_);
        auto *show=new QPushButton(QStringLiteral("4画面シーンを表示"));
        auto *all=new QPushButton(QStringLiteral("入力済みを開始して表示"));
        auto *stopAll=new QPushButton(QStringLiteral("全停止"));
        layout->addWidget(show);layout->addWidget(all);layout->addWidget(stopAll);
        connect(show,&QPushButton::clicked,this,[this]{showScene();});
        connect(all,&QPushButton::clicked,this,[this]{
            unsigned entered=0, started=0;
            for(unsigned i=0;i<4;++i)if(!slots_[i].url->text().trimmed().isEmpty()){
                ++entered; if(start(i,false))++started;
            }
            if(started)showScene();
            else notice_->setText(entered?QStringLiteral("開始失敗：各番組タブの状態を確認"):QStringLiteral("番組タブでURLを入力してください"));
        });
        connect(stopAll,&QPushButton::clicked,this,[this]{for(unsigned i=0;i<4;++i)stop(i);notice_->setText(QStringLiteral("全番組を停止しました"));});
        auto *tabs=new QTabWidget(this);
        layout->addWidget(tabs,1);
        for(unsigned i=0;i<4;++i){
            auto &s=slots_[i]; auto *page=new QWidget(tabs); auto *g=new QVBoxLayout(page);
            auto *label=new QLabel(QStringLiteral("番組 %1 の視聴URL / lv番号").arg(i+1)); label->setWordWrap(true);
            s.url=new QLineEdit(page); s.url->setPlaceholderText("lv123456789");
            s.url->setMinimumWidth(120);
            s.mode=new QComboBox; s.mode->addItem(QStringLiteral("直接映像・コメント"));s.mode->addItem(QStringLiteral("公式ページ（予備）"));
            auto *startBtn=new QPushButton(QStringLiteral("開始・表示 / 再読込"));
            auto *stopBtn=new QPushButton(QStringLiteral("停止"));
            s.mute=new QCheckBox(QStringLiteral("ミュート"));s.mute->setChecked(true);
            s.comments=new QCheckBox(QStringLiteral("流れるコメントを表示"));s.comments->setChecked(false);
            s.volume=new QSlider(Qt::Horizontal);s.volume->setRange(0,100);s.volume->setValue(75);
            s.status=new QLabel(QStringLiteral("停止"));s.status->setTextFormat(Qt::PlainText);s.status->setWordWrap(true);
            g->addWidget(label);g->addWidget(s.url);g->addWidget(s.mode);
            g->addWidget(startBtn);g->addWidget(stopBtn);
            g->addWidget(s.mute);g->addWidget(new QLabel(QStringLiteral("音量")));g->addWidget(s.volume);
            g->addWidget(s.comments);g->addWidget(s.status);g->addStretch();
            tabs->addTab(page,QString::number(i+1));
            s.client=new NicoLiveClient(this);
            s.clock.start();
            connect(startBtn,&QPushButton::clicked,this,[this,i]{start(i);});
            connect(s.url,&QLineEdit::returnPressed,this,[this,i]{start(i);});
            connect(stopBtn,&QPushButton::clicked,this,[this,i]{stop(i);});
            connect(s.mute,&QCheckBox::toggled,this,[this,i]{audio(i);});
            connect(s.volume,&QSlider::valueChanged,this,[this,i]{audio(i);});
            connect(s.comments,&QCheckBox::toggled,this,[this,i](bool checked){if(!checked)slots_[i].flying.clear();});
            connect(s.client,&NicoLiveClient::statusChanged,this,[this,i](const QString &status){
                if(slots_[i].running)slots_[i].status->setText(status.contains("://")?QStringLiteral("接続エラー・再試行待ち"):status);
            });
            connect(s.client,&NicoLiveClient::videoStreamUrlChanged,this,[this,i](const QString &uri){
                auto &r=slots_[i];if(!r.running||!r.source||!r.direct)return;
                if(r.stream!=uri){
                    r.stream=uri; auto *d=obs_data_create();
                    obs_data_set_string(d,"input",uri.toUtf8().constData());
                    obs_source_update(r.source,d);obs_data_release(d);
                    if(obs_source_showing(r.source))obs_source_media_restart(r.source);
                }
                r.grace.restart();r.status->setText(QStringLiteral("映像URL受信・再生確認待ち"));
            });
            connect(s.client,&NicoLiveClient::commentBodyReceived,this,[this,i](const QString &text){addComment(i,text);});
            connect(s.client,&NicoLiveClient::broadcastEnded,this,[this,i]{stop(i);slots_[i].status->setText(QStringLiteral("放送終了"));});
            connect(s.client,&NicoLiveClient::accessBlocked,this,[this,i](int status){stop(i);slots_[i].status->setText(QStringLiteral("アクセス制限 HTTP %1：自動再試行停止").arg(status));});

        }
        monitor_=new QTimer(this); monitor_->setInterval(2000);
        connect(monitor_,&QTimer::timeout,this,[this]{check();});monitor_->start();
        auto *paint=new QTimer(this);paint->setInterval(50);
        connect(paint,&QTimer::timeout,this,[this]{for(unsigned i=0;i<4;++i)render(i);});paint->start();
    }
    ~Dock() override {reset();}
    void reset(){
        for(unsigned i=0;i<4;++i)stop(i);
        if(scene_){obs_scene_release(scene_);scene_=nullptr;}
    }
protected:
    void showEvent(QShowEvent *event) override {
        QWidget::showEvent(event);
        blog(LOG_INFO,"[KNV] dock v0.1.2 shown: %dx%d",width(),height());
    }
private:
    void showScene(){
        if(!ensureScene())return;
        notice_->setText(QStringLiteral("4画面シーンに切替中…"));
        // OBS frontend may register a newly created scene on a queued UI event.
        QTimer::singleShot(100,this,[this]{
            if(!scene_||obs_source_removed(obs_scene_get_source(scene_)))return;
            auto *source=obs_scene_get_source(scene_);
            const bool studio=obs_frontend_preview_program_mode_active();
            if(studio)obs_frontend_set_current_preview_scene(source);
            else obs_frontend_set_current_scene(source);
            QTimer::singleShot(300,this,[this,studio]{
                if(!scene_)return;
                auto *selected=studio?obs_frontend_get_current_preview_scene():obs_frontend_get_current_scene();
                const bool ok=selected==obs_scene_get_source(scene_);
                if(selected)obs_source_release(selected);
                notice_->setText(!ok?QStringLiteral("シーン切替未確認：OBSのシーン一覧からKANACHIN NicoLive 4画面を選択"):
                    studio?QStringLiteral("プレビュー表示済み（配信への切替はOBSで操作）"):QStringLiteral("4画面シーン表示済み"));
                blog(LOG_INFO,"[KNV] scene selection confirmed=%d studio=%d",int(ok),int(studio));
            });
        });
    }
    bool ensureScene(){
        if(scene_ && !obs_source_removed(obs_scene_get_source(scene_))) return true;
        if(scene_) reset();
        const QString base=QStringLiteral("KANACHIN NicoLive 4画面");
        QString name=base;
        for(int suffix=2;;++suffix){
            auto p=obs_get_source_by_name(name.toUtf8().constData());
            if(!p)break;
            obs_source_release(p);name=base+QStringLiteral(" (%1)").arg(suffix);
        }
        scene_=obs_scene_create(name.toUtf8().constData());
        if(!scene_)notice_->setText(QStringLiteral("シーン作成失敗"));
        return scene_!=nullptr;
    }
    void audio(unsigned i){
        auto &s=slots_[i];if(!s.source)return;
        obs_source_set_muted(s.source,s.mute->isChecked());
        obs_source_set_volume(s.source,knv::volume(s.volume->value()));
    }
    bool makeSource(unsigned i){
        auto &s=slots_[i];
        obs_data_t *d=obs_data_create();
        if(s.direct){
            obs_data_set_bool(d,"is_local_file",false);
            obs_data_set_bool(d,"restart_on_activate",false);
            obs_data_set_bool(d,"close_when_inactive",false);
            obs_data_set_int(d,"reconnect_delay_sec",2);
            // URI set only after the validated viewing session is ready.
        }else{
            obs_data_set_string(d,"url",s.canonical.toUtf8().constData());
            obs_data_set_int(d,"width",1280);obs_data_set_int(d,"height",720);
            obs_data_set_bool(d,"reroute_audio",true);
            obs_data_set_bool(d,"shutdown",true);
            obs_data_set_bool(d,"restart_when_active",false);
            obs_data_set_string(d,"css","body { margin: 0; background: #000; }");
        }
        QString base=QStringLiteral("KANACHIN NicoLive %1").arg(i+1),name=base;
        for(int n=2;;++n){auto p=obs_get_source_by_name(name.toUtf8().constData());if(!p)break;obs_source_release(p);name=base+QStringLiteral(" (%1)").arg(n);}
        s.source=obs_source_create(s.direct?media_id:browser_id,name.toUtf8().constData(),d,nullptr);
        obs_data_release(d);
        if(!s.source)return false;
        audio(i);
        auto *item=obs_scene_add(scene_,s.source);
        if(!item){obs_source_release(s.source);s.source=nullptr;return false;}
        place(i,item);
        if(s.direct){
            QString oname=name+QStringLiteral(" コメント");
            auto *od=obs_data_create();
            s.overlay=obs_source_create_private("knv_comment_overlay",oname.toUtf8().constData(),od);
            obs_data_release(od);
            if(s.overlay){
                if(auto *oi=obs_scene_add(scene_,s.overlay))place(i,oi);
                else {obs_source_release(s.overlay);s.overlay=nullptr;}
            }
        }
        return true;
    }
    void place(unsigned i, obs_sceneitem_t *item){
        obs_video_info v{};
        const bool ok=obs_get_video_info(&v);
        auto cell=knv::grid_cell(i,ok?v.base_width:1920,ok?v.base_height:1080);
        vec2 pos{},bounds{};vec2_set(&pos,cell.x,cell.y);vec2_set(&bounds,cell.w,cell.h);
        obs_sceneitem_set_alignment(item,OBS_ALIGN_TOP|OBS_ALIGN_LEFT);
        obs_sceneitem_set_bounds_alignment(item,OBS_ALIGN_CENTER);
        obs_sceneitem_set_bounds_type(item,OBS_BOUNDS_SCALE_INNER);
        obs_sceneitem_set_bounds(item,&bounds);obs_sceneitem_set_pos(item,&pos);
    }
    void clearMedia(Slot &s){
        if(!s.source||!s.direct)return;
        obs_source_media_stop(s.source);
        auto *d=obs_data_create();obs_data_set_string(d,"input","");
        obs_source_update(s.source,d);obs_data_release(d);s.stream.clear();
    }
    void removeSource(obs_source_t *&source){
        if(!source)return;
        if(scene_)if(auto *item=obs_scene_find_source(scene_,obs_source_get_name(source)))obs_sceneitem_remove(item);
        obs_source_release(source);source=nullptr;
    }
    void stop(unsigned i){
        auto &s=slots_[i];s.running=false;s.client->disconnectFromLive();
        if(s.source)obs_source_set_muted(s.source,true);
        clearMedia(s);removeSource(s.overlay);removeSource(s.source);
        s.flying.clear();s.laneLast.fill(-5000);s.status->setText(QStringLiteral("停止"));
    }
    bool start(unsigned i,bool display=true){
        auto &s=slots_[i];const auto url=knv::program_url(s.url->text().toStdString());
        blog(LOG_INFO,"[KNV] start slot %u",i+1);
        if(url.empty()){s.status->setText(QStringLiteral("番組ID / URLを確認してください"));notice_->setText(QStringLiteral("番組 %1：URL未入力または無効").arg(i+1));return false;}
        const bool direct=s.mode->currentIndex()==0;
        stop(i);
        if(!ensureScene())return false;
        s.canonical=QString::fromStdString(url);s.direct=direct;s.failures=0;
        if(!makeSource(i)){s.status->setText(QStringLiteral("OBSソース作成失敗：Browser / Media Sourceを確認"));notice_->setText(QStringLiteral("番組 %1：ソース作成失敗").arg(i+1));return false;}
        s.running=true;s.grace.restart();
        if(direct){
            s.status->setText(QStringLiteral("ニコニコ生放送に接続中…"));
            s.client->connectToLive(s.canonical.section('/',-1));
            if(!s.overlay)s.status->setText(QStringLiteral("映像接続中（コメントソース作成失敗）"));
        }else s.status->setText(QStringLiteral("公式ページを追加済み（再生・コメントは対話で確認）"));
        if(display)showScene();
        return true;
    }
    void addComment(unsigned i,const QString &text){
        auto &s=slots_[i];if(!s.running||!s.comments->isChecked()||!s.overlay)return;
        qint64 now=s.clock.elapsed();
        for(int lane=0;lane<4;++lane){
            if(now-s.laneLast[lane]<2500)continue;
            s.laneLast[lane]=now;
            if(s.flying.size()<16)s.flying.push_back({text.left(50),now,lane});
            break;
        }
    }
    void render(unsigned i){
        auto &s=slots_[i];if(!s.overlay||!s.running)return;
        qint64 now=s.clock.elapsed();
        s.flying.erase(std::remove_if(s.flying.begin(),s.flying.end(),[now](const Slot::Comment &c){return now-c.start>=7000;}),s.flying.end());
        QImage image(640,360,QImage::Format_ARGB32);image.fill(Qt::transparent);
        if(s.comments->isChecked()){
            QPainter p(&image);p.setRenderHint(QPainter::Antialiasing);
            QFont font(QStringLiteral("Yu Gothic UI"));font.setPixelSize(21);font.setBold(true);
            for(const auto &c:s.flying){
                QPainterPath path;path.addText(0,0,font,c.text);
                auto w=path.boundingRect().width();
                qreal x=640-(640+w)*((now-c.start)/7000.0);
                path.translate(x,32+c.lane*40);
                p.strokePath(path,QPen(Qt::black,3));p.fillPath(path,Qt::white);
            }
        }
        obs_source_frame frame{};frame.data[0]=image.bits();frame.linesize[0]=uint32_t(image.bytesPerLine());
        frame.width=640;frame.height=360;frame.format=VIDEO_FORMAT_BGRA;
        frame.timestamp=os_gettime_ns();frame.full_range=true;
        obs_source_output_video(s.overlay,&frame);
    }
    void check(){
        for(unsigned i=0;i<4;++i){
            auto &s=slots_[i];
            if(!s.running||!s.direct||!s.source||s.stream.isEmpty())continue;
            if(!obs_source_showing(s.source)){s.grace.restart();continue;}
            auto state=obs_source_media_get_state(s.source);
            if(state==OBS_MEDIA_STATE_PLAYING){s.failures=0;s.grace.restart();s.status->setText(QStringLiteral("映像再生中（コメントは受信時のみ表示）"));}
            else if(s.grace.elapsed()>qint64(25000+1000*knv::retry_delay(s.failures)) &&
                    (state==OBS_MEDIA_STATE_ERROR||state==OBS_MEDIA_STATE_ENDED||state==OBS_MEDIA_STATE_STOPPED||state==OBS_MEDIA_STATE_NONE||state==OBS_MEDIA_STATE_OPENING||state==OBS_MEDIA_STATE_BUFFERING)){
                ++s.failures;clearMedia(s);s.grace.restart();
                s.status->setText(QStringLiteral("映像停止・視聴セッション再接続"));
                s.client->connectToLive(s.canonical.section('/',-1));
            }
        }
    }
};
QPointer<Dock> dock;
QPointer<QAction> reopen_action;
void frontend_event(enum obs_frontend_event event,void*){
    if(dock && (event==OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGING || event==OBS_FRONTEND_EVENT_EXIT))dock->reset();
}
void create_dock(){
    if(dock)return;
    auto *d=new Dock;
    if(obs_frontend_add_dock_by_id(dock_id,"KANACHIN NicoLive Multi Viewer v0.1.2",d)){
        dock=d;
        blog(LOG_INFO,"[KNV] v0.1.2 dock registered");
        reopen_action=static_cast<QAction*>(obs_frontend_add_tools_menu_qaction("KANACHIN NicoLive - Open controls"));
        if(reopen_action)QObject::connect(reopen_action,&QAction::triggered,d,[d]{
            QWidget *parent=d->parentWidget();
            while(parent&&!qobject_cast<QDockWidget*>(parent))parent=parent->parentWidget();
            if(parent){parent->show();parent->raise();}
            d->show();d->raise();d->setFocus();
            blog(LOG_INFO,"[KNV] open controls requested");
        });
    }else {blog(LOG_ERROR,"[KNV] dock registration failed");delete d;}
}
const char *overlay_name(void*){return "KANACHIN NicoLive Comments";}
void *overlay_create(obs_data_t*,obs_source_t *source){return source;}
void overlay_destroy(void*){}
}
bool obs_module_load(void){
    obs_source_info info{};
    info.id="knv_comment_overlay";info.type=OBS_SOURCE_TYPE_INPUT;
    info.output_flags=OBS_SOURCE_ASYNC_VIDEO;
    info.get_name=overlay_name;info.create=overlay_create;info.destroy=overlay_destroy;
    obs_register_source(&info);
    obs_frontend_add_event_callback(frontend_event,nullptr);
    return true;
}
void obs_module_post_load(void){create_dock();}
void obs_module_unload(void){
    obs_frontend_remove_event_callback(frontend_event,nullptr);
    if(reopen_action)delete reopen_action.data();
    if(dock){dock->reset();obs_frontend_remove_dock(dock_id);if(dock)delete dock.data();}
}
