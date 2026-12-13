#include "info-dock.hpp"

#include "info-data-service.hpp"
#include "live-info-state.hpp"
#include "broadcast-program.hpp"
#include "nico-live-client.hpp"
#include "comment-speech-service.hpp"
#include "video-request-queue.hpp"

#include <obs-frontend-api.h>
#include <obs.h>

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QRandomGenerator>
#include <graphics/vec2.h>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QPushButton>
#include <QRegularExpression>
#include <QSpinBox>
#include <QSettings>
#include <QApplication>
#include <QClipboard>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QNetworkProxy>
#include "tv-output-monitor.hpp"
#include <QSaveFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QScrollArea>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>

#include <algorithm>

namespace {
bool collectObsScenes(void *opaque, obs_source_t *source)
{
	auto *names = static_cast<QStringList *>(opaque);
	if (names && source && obs_source_is_scene(source)) {
		const char *name = obs_source_get_name(source);
		if (name && *name)
			names->append(QString::fromUtf8(name));
	}
	return true;
}

QLabel *makeSectionLabel(const QString &text, QWidget *parent)
{
	auto *label = new QLabel(text, parent);
	label->setTextFormat(Qt::PlainText);
	label->setWordWrap(true);
	label->setTextInteractionFlags(Qt::TextSelectableByMouse);
	return label;
}

QGroupBox *makeSection(const QString &title, QWidget *parent, QVBoxLayout **layoutOut)
{
	auto *group = new QGroupBox(title, parent);
	auto *layout = new QVBoxLayout(group);
	layout->setContentsMargins(10, 12, 10, 10);
	layout->setSpacing(6);
	*layoutOut = layout;
	return group;
}
} // namespace

KanachinInfoDock::KanachinInfoDock(QWidget *parent) : QWidget(parent)
{
	setMinimumWidth(360);
	setWindowTitle(QStringLiteral("KANACHIN LIVE INFO"));

	auto *outer = new QVBoxLayout(this);
	outer->setContentsMargins(0, 0, 0, 0);
	auto *scroll = new QScrollArea(this);
	scroll->setWidgetResizable(true);
	auto *content = new QWidget(scroll);
	scroll->setWidget(content);
	outer->addWidget(scroll);
	auto *root = new QVBoxLayout(content);
	root->setContentsMargins(12, 12, 12, 12);
	root->setSpacing(9);

	auto *title = new QLabel(QStringLiteral("KANACHIN LIVE INFO"), this);
	title->setStyleSheet(
		"font-size: 20px; font-weight: 800; color: #1677c8; padding-bottom: 2px;");
	root->addWidget(title);

	auto *subtitle = new QLabel(
		QStringLiteral("OBS専用 24時間情報放送プラグイン"), this);
	subtitle->setStyleSheet("font-size: 12px; color: #738397;");
	root->addWidget(subtitle);

	auto *statusFrame = new QFrame(this);
	statusFrame->setFrameShape(QFrame::StyledPanel);
	statusFrame->setStyleSheet(
		"QFrame { background: palette(base); border: 1px solid palette(mid); "
		"border-radius: 8px; }");
	auto *statusLayout = new QVBoxLayout(statusFrame);

	auto *pluginStatus = new QLabel(
		QStringLiteral("● OBSネイティブプラグイン 読み込み済み"), statusFrame);
	pluginStatus->setStyleSheet("font-weight: 700; color: #16834a; border: none;");
	statusLayout->addWidget(pluginStatus);

	m_streamingLabel = new QLabel(
		QStringLiteral("OBS配信状態：停止中"), statusFrame);
	m_streamingLabel->setStyleSheet("font-weight: 600; border: none;");
	statusLayout->addWidget(m_streamingLabel);

	m_clockLabel = new QLabel(statusFrame);
	m_clockLabel->setStyleSheet(
		"font-size: 18px; font-weight: 700; border: none;");
	statusLayout->addWidget(m_clockLabel);
	root->addWidget(statusFrame);
	auto *stationBox = new QGroupBox(QStringLiteral("無人放送局｜編成モニター（予定）"), this);
	auto *stationLayout = new QVBoxLayout(stationBox);
	m_stationScheduleLabel = makeSectionLabel(QStringLiteral("編成を計算中"), stationBox);
	stationLayout->addWidget(m_stationScheduleLabel);
	stationLayout->addWidget(makeSectionLabel(QStringLiteral("OBSの24時間情報番組ソースで「24時間無人放送局」を選ぶと、この編成で表示します。配信開始はOBS側で操作してください。"), stationBox));
	    m_stationExportPath = new QLineEdit(stationBox);
    m_stationExportPath->setPlaceholderText(QStringLiteral("番組表JSONの保存先（任意）"));
    m_stationExportPath->setReadOnly(true);
    stationLayout->addWidget(m_stationExportPath);
    auto *exportChoose = new QPushButton(QStringLiteral("番組表JSONの保存先を選択"), stationBox);
    stationLayout->addWidget(exportChoose);
    m_stationExportEnabled = new QCheckBox(QStringLiteral("ランキング連携用の予定番組表を30秒ごとに出力"), stationBox);
    stationLayout->addWidget(m_stationExportEnabled);
    m_stationExportStatus = makeSectionLabel(QStringLiteral("出力停止中｜映像の送出状態とは別の予定表です"), stationBox);
    stationLayout->addWidget(m_stationExportStatus);
    connect(exportChoose, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("予定番組表の保存先"), QStringLiteral("kanachin-tv-schedule.json"), QStringLiteral("JSON (*.json)"));
        if (path.isEmpty() || !path.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive)) return;
        m_stationExportPath->setText(path);
        m_stationLastExport = 0;
        if (m_stationExportEnabled->isChecked()) exportStationSchedule();
    });
    connect(m_stationExportEnabled, &QCheckBox::toggled, this, [this](bool enabled) {
        m_stationLastExport = 0;
        if (enabled) exportStationSchedule();
        else m_stationExportStatus->setText(QStringLiteral("予定表の更新を停止しました"));
    });
        m_sharedPollMonitor=new QCheckBox(QStringLiteral("Web共通アンケートの結果を監視（読取専用）"),stationBox);
    stationLayout->addWidget(m_sharedPollMonitor);
    m_sharedPollStatus=makeSectionLabel(QStringLiteral("共通アンケート｜監視停止"),stationBox);
    stationLayout->addWidget(m_sharedPollStatus);
    root->addWidget(stationBox);
    auto *outputBox=new QGroupBox(QStringLiteral("KANACHIN TV｜放送画面・映像送出"),this);
    auto *outputLayout=new QVBoxLayout(outputBox);
    outputLayout->addWidget(makeSectionLabel(QStringLiteral("空のOBSシーンを選択してから放送画面を配置します。既存の映像・配信設定は変更しません。"),outputBox));
    auto *pictureButton=new QPushButton(QStringLiteral("現在の空シーンに24時間放送画面を配置"),outputBox);
    outputLayout->addWidget(pictureButton);
    m_pictureStatus=makeSectionLabel(QStringLiteral("放送画面：未配置"),outputBox);
    outputLayout->addWidget(m_pictureStatus);
    auto *copyRtmp=new QPushButton(QStringLiteral("ローカルRTMP送出先をコピー"),outputBox);
    outputLayout->addWidget(copyRtmp);
    outputLayout->addWidget(makeSectionLabel(QStringLiteral("OBS設定 → 配信 → カスタム：rtmp://127.0.0.1:1935/tv ／ キー空欄。専用プロファイル推奨。配信開始は手動。"),outputBox));
    m_outputStatus=makeSectionLabel(QStringLiteral("OBS送出：停止中"),outputBox);
    outputLayout->addWidget(m_outputStatus);
    m_ingestMonitor=new QCheckBox(QStringLiteral("ローカルMediaMTX受信監視（5秒間隔）"),outputBox);
    outputLayout->addWidget(m_ingestMonitor);
    m_ingestStatus=makeSectionLabel(QStringLiteral("MediaMTX：監視停止"),outputBox);
    outputLayout->addWidget(m_ingestStatus);
    outputLayout->addWidget(makeSectionLabel(QStringLiteral("OBS送信とMediaMTX受信は別々の状態です。ランキングサイトでの視聴成功は別途確認してください。"),outputBox));
    root->addWidget(outputBox);
    m_ingestNetwork=new QNetworkAccessManager(this);
    m_ingestNetwork->setProxy(QNetworkProxy(QNetworkProxy::NoProxy));
    m_outputClock.start();
    connect(pictureButton,&QPushButton::clicked,this,[this](){installStationPicture();});
    connect(copyRtmp,&QPushButton::clicked,this,[this](){
        QApplication::clipboard()->setText(QStringLiteral("rtmp://127.0.0.1:1935/tv"));
    });
    connect(m_ingestMonitor,&QCheckBox::toggled,this,[this](bool on){
        m_ingestLastCheck=-5000;
        if (!on) {
            if (m_ingestReply) m_ingestReply->abort();
            m_ingestStatus->setText(QStringLiteral("MediaMTX：監視停止"));
        } else checkLocalIngest();
    });

	auto *settingsBox = new QGroupBox(QStringLiteral("情報取得設定"), this);
	auto *settingsLayout = new QVBoxLayout(settingsBox);
	auto *areaCaption = new QLabel(QStringLiteral("気象庁 地域コード（6桁）"), settingsBox);
	m_areaCodeEdit = new QLineEdit(QStringLiteral("270000"), settingsBox);
	m_areaCodeEdit->setMaxLength(6);
	m_areaCodeEdit->setPlaceholderText(QStringLiteral("例：270000"));
	auto *feedCaption = new QLabel(QStringLiteral("ニュースRSS（HTTPS）"), settingsBox);
	m_newsFeedEdit = new QLineEdit(
		QStringLiteral("https://www.nhk.or.jp/rss/news/cat0.xml"), settingsBox);
	m_newsFeedEdit->setPlaceholderText(QStringLiteral("https://..."));
	auto *rankingCaption = new QLabel(QStringLiteral("KANACHIN LIVE AI RANKING API（HTTPS）"), settingsBox);
	m_rankingApiEdit = new QLineEdit(
		QStringLiteral("https://kanachin-app-collection.kanenao0224.workers.dev"), settingsBox);
	m_rankingApiEdit->setPlaceholderText(QStringLiteral("https://ランキングサーバー"));
	auto *applyButton = new QPushButton(QStringLiteral("設定を保存"), settingsBox);
	settingsLayout->addWidget(areaCaption);
	settingsLayout->addWidget(m_areaCodeEdit);
	settingsLayout->addWidget(feedCaption);
	settingsLayout->addWidget(m_newsFeedEdit);
	settingsLayout->addWidget(rankingCaption);
	settingsLayout->addWidget(m_rankingApiEdit);
	settingsLayout->addWidget(applyButton);
	root->addWidget(settingsBox);

	auto *nicoBox = new QGroupBox(QStringLiteral("ニコニコ生放送｜映像・音声ミラー／コメント"), this);
	auto *nicoLayout = new QVBoxLayout(nicoBox);
	auto *liveIdCaption = new QLabel(QStringLiteral("番組ID（例：lv123456789）"), nicoBox);
	m_nicoLiveIdEdit = new QLineEdit(nicoBox);
	m_nicoLiveIdEdit->setPlaceholderText(QStringLiteral("lv123456789"));
	auto *nicoControlRow = new QHBoxLayout();
	auto *nicoConnectButton = new QPushButton(QStringLiteral("接続・ミラー開始"), nicoBox);
	auto *nicoDisconnectButton = new QPushButton(QStringLiteral("切断"), nicoBox);
	nicoControlRow->addWidget(nicoConnectButton);
	nicoControlRow->addWidget(nicoDisconnectButton);
	m_nicoStatusLabel = makeSectionLabel(QStringLiteral("未接続"), nicoBox);
	m_nicoCommentsLabel = makeSectionLabel(QStringLiteral("コメント受信待ち"), nicoBox);
	m_nicoCommentsLabel->setMinimumHeight(72);
	auto *nicoSecurityNotice = new QLabel(
		QStringLiteral("視聴用HLS URLは配信中のみOBSソース設定に保持され、切断・番組終了時に消去します。配信中のシーンコレクション共有は避けてください。"),
		nicoBox);
	nicoSecurityNotice->setWordWrap(true);
	nicoSecurityNotice->setStyleSheet(QStringLiteral("color: #8a5a12; font-size: 10px;"));
	nicoLayout->addWidget(liveIdCaption);
	nicoLayout->addWidget(m_nicoLiveIdEdit);
	nicoLayout->addLayout(nicoControlRow);
	nicoLayout->addWidget(m_nicoStatusLabel);
	nicoLayout->addWidget(nicoSecurityNotice);
	nicoLayout->addWidget(new QLabel(QStringLiteral("最新コメント"), nicoBox));
	nicoLayout->addWidget(m_nicoCommentsLabel);
	auto *speechBox = new QGroupBox(QStringLiteral("コメント読み上げ｜日本語音声優先"), nicoBox);
	auto *speechLayout = new QVBoxLayout(speechBox);
	m_commentSpeechEnabled = new QCheckBox(QStringLiteral("ニコ生コメントを自動で読み上げる"), speechBox);
	m_commentSpeechEnabled->setChecked(false);
	speechLayout->addWidget(m_commentSpeechEnabled);
	m_earthquakeSpeechEnabled = new QCheckBox(QStringLiteral("AIキャスター：配信中の地震情報を優先読み上げ"), speechBox);
	m_earthquakeSpeechEnabled->setChecked(true);
	speechLayout->addWidget(m_earthquakeSpeechEnabled);
	m_earthquakeSpeechStatus = makeSectionLabel(QStringLiteral("地震アナウンス待機中（Windows既定音声出力）"), speechBox);
	speechLayout->addWidget(m_earthquakeSpeechStatus);
    speechLayout->addWidget(new QLabel(QStringLiteral("AIキャスター｜日本語音声"), speechBox));
    m_casterVoice = new QComboBox(speechBox);
    speechLayout->addWidget(m_casterVoice);
    m_casterProfile = new QComboBox(speechBox);
    m_casterProfile->addItem(QStringLiteral("ニュース：落ち着いた話速"), CasterVoice::News);
    m_casterProfile->addItem(QStringLiteral("防災：ゆっくり明瞭"), CasterVoice::Disaster);
    m_casterProfile->addItem(QStringLiteral("実況：テンポ重視"), CasterVoice::Sports);
    speechLayout->addWidget(m_casterProfile);
    m_casterPreview = new QPushButton(QStringLiteral("選択した音声を試聴（配信停止中のみ）"), speechBox);
    speechLayout->addWidget(m_casterPreview);
    auto *stopCasterPreview = new QPushButton(QStringLiteral("試聴停止"), speechBox);
    speechLayout->addWidget(stopCasterPreview);
	auto *speechRateRow = new QHBoxLayout();
	m_commentSpeechRate = new QSpinBox(speechBox);
	m_commentSpeechRate->setRange(-10, 10);
	m_commentSpeechRate->setValue(0);
	m_commentSpeechVolume = new QSpinBox(speechBox);
	m_commentSpeechVolume->setRange(0, 100);
	m_commentSpeechVolume->setValue(80);
	speechRateRow->addWidget(new QLabel(QStringLiteral("速度"), speechBox));
	speechRateRow->addWidget(m_commentSpeechRate);
	speechRateRow->addWidget(new QLabel(QStringLiteral("音量"), speechBox));
	speechRateRow->addWidget(m_commentSpeechVolume);
	speechLayout->addLayout(speechRateRow);
	m_commentSpeechNgWords = new QLineEdit(speechBox);
	m_commentSpeechNgWords->setPlaceholderText(QStringLiteral("読み上げない単語（カンマ区切り・任意）"));
	speechLayout->addWidget(m_commentSpeechNgWords);
	m_commentSpeechStatus = makeSectionLabel(QStringLiteral("Windows日本語音声を確認中"), speechBox);
	speechLayout->addWidget(m_commentSpeechStatus);
	nicoLayout->addWidget(speechBox);
	root->addWidget(nicoBox);

    auto *cruiseBox = new QGroupBox(QStringLiteral("KANACHIN TV｜LIVEクルーズ"), this);
    auto *cruiseLayout = new QVBoxLayout(cruiseBox);
    m_cruiseRoomEdit = new QLineEdit(cruiseBox);
    m_cruiseRoomEdit->setPlaceholderText(QStringLiteral("投票を受ける自分のニコ生番組ID（lv...）"));
    cruiseLayout->addWidget(m_cruiseRoomEdit);
    m_cruisePlatform = new QComboBox(cruiseBox);
    m_cruisePlatform->addItems({QStringLiteral("ニコニコ"), QStringLiteral("Kick")});
    cruiseLayout->addWidget(m_cruisePlatform);
    m_cruiseSceneSelector = new QComboBox(cruiseBox);
    cruiseLayout->addWidget(m_cruiseSceneSelector);
    m_cruiseRights = new QCheckBox(QStringLiteral("このシーンの配信者の許可・再放送条件を確認済み"), cruiseBox);
    cruiseLayout->addWidget(m_cruiseRights);
    auto *cruiseAdd = new QPushButton(QStringLiteral("許諾済みシーンを追加"), cruiseBox);
    cruiseLayout->addWidget(cruiseAdd);
    m_cruiseScenes = new QListWidget(cruiseBox);
    m_cruiseScenes->setMaximumHeight(140);
    cruiseLayout->addWidget(m_cruiseScenes);
    auto *cruiseRemove = new QPushButton(QStringLiteral("選択シーンを削除"), cruiseBox);
    cruiseLayout->addWidget(cruiseRemove);
    m_cruiseStatus = makeSectionLabel(QStringLiteral("待機中｜60秒巡回・20秒投票。シーンと自分の番組IDを登録"), cruiseBox);
    cruiseLayout->addWidget(m_cruiseStatus);
    auto *cruiseControls = new QHBoxLayout();
    m_cruiseStart = new QPushButton(QStringLiteral("クルーズ開始"), cruiseBox);
    m_cruiseStop = new QPushButton(QStringLiteral("停止・通常番組に戻る"), cruiseBox);
    m_cruiseStop->setEnabled(false);
    cruiseControls->addWidget(m_cruiseStart);
    cruiseControls->addWidget(m_cruiseStop);
    cruiseLayout->addLayout(cruiseControls);
    root->addWidget(cruiseBox);
    auto *tvCommentBox = new QGroupBox(QStringLiteral("KANACHIN TV｜流れるコメント"), this);
    auto *tvCommentLayout = new QVBoxLayout(tvCommentBox);
    m_tvCommentSource = new QComboBox(tvCommentBox);
    m_tvCommentSource->addItems({QStringLiteral("自分のニコ生コメント"), QStringLiteral("KANACHIN TV Web承認済みコメント")});
    tvCommentLayout->addWidget(m_tvCommentSource);
    m_tvCommentRoom = new QLineEdit(tvCommentBox);
    m_tvCommentRoom->setPlaceholderText(QStringLiteral("自分のニコ生番組ID（lv...）"));
    tvCommentLayout->addWidget(m_tvCommentRoom);
    m_tvCommentEnabled = new QCheckBox(QStringLiteral("選択したコメントを放送画面に流す（公開表示）"), tvCommentBox);
    tvCommentLayout->addWidget(m_tvCommentEnabled);
    auto *tvCommentStart = new QPushButton(QStringLiteral("コメント受信開始"), tvCommentBox);
    auto *tvCommentStop = new QPushButton(QStringLiteral("受信停止・画面消去"), tvCommentBox);
    tvCommentLayout->addWidget(tvCommentStart);
    tvCommentLayout->addWidget(tvCommentStop);
    m_tvCommentStatus = makeSectionLabel(QStringLiteral("待機中｜配信中に有効化して受信開始"), tvCommentBox);
    tvCommentLayout->addWidget(m_tvCommentStatus);
    root->addWidget(tvCommentBox);
    connect(m_tvCommentSource, &QComboBox::currentIndexChanged, this, [this](int index) {
        stopTvComments();
        m_tvCommentRoom->setEnabled(index == 0);
    });
    connect(tvCommentStart, &QPushButton::clicked, this, [this]() { startTvComments(); });
    connect(tvCommentStop, &QPushButton::clicked, this, [this]() { stopTvComments(); });
    connect(m_tvCommentEnabled, &QCheckBox::toggled, this, [this](bool enabled) {
        if (!enabled) stopTvComments();
    });
    connect(cruiseAdd, &QPushButton::clicked, this, [this]() { addCruiseScene(); });
    connect(cruiseRemove, &QPushButton::clicked, this, [this]() {
        if (!m_cruiseRunning && m_cruiseScenes->currentRow() >= 0) delete m_cruiseScenes->takeItem(m_cruiseScenes->currentRow());
    });
    connect(m_cruiseStart, &QPushButton::clicked, this, [this]() { startCruise(); });
    connect(m_cruiseStop, &QPushButton::clicked, this, [this]() { stopCruise(); });

	auto *videoBox = new QGroupBox(QStringLiteral("動画リクエスト｜自動再生キュー"), this);
	auto *videoLayout = new QVBoxLayout(videoBox);
	videoLayout->addWidget(new QLabel(QStringLiteral("動画タイトル（空欄ならファイル名を使用）"), videoBox));
	m_videoTitleEdit = new QLineEdit(videoBox);
	m_videoTitleEdit->setMaxLength(80);
	videoLayout->addWidget(m_videoTitleEdit);
	videoLayout->addWidget(new QLabel(QStringLiteral("動画ファイル または HTTPSの直接動画URL"), videoBox));
	auto *videoSourceRow = new QHBoxLayout();
	m_videoSourceEdit = new QLineEdit(videoBox);
	m_videoSourceEdit->setPlaceholderText(QStringLiteral("C:/Videos/movie.mp4 または https://cdn.example/video.mp4"));
	auto *videoBrowseButton = new QPushButton(QStringLiteral("ファイル選択"), videoBox);
	videoSourceRow->addWidget(m_videoSourceEdit, 1);
	videoSourceRow->addWidget(videoBrowseButton);
	videoLayout->addLayout(videoSourceRow);
    videoLayout->addWidget(new QLabel(QStringLiteral("ニコニコ動画・YouTubeの元動画URL／ID（任意）"), videoBox));
    auto *platformRow = new QHBoxLayout();
    m_videoPlatformEdit = new QLineEdit(videoBox);
    m_videoPlatformEdit->setPlaceholderText(QStringLiteral("sm123456 または https://youtu.be/VIDEO_ID"));
    auto *platformPreview = new QPushButton(QStringLiteral("公式ページを開く"), videoBox);
    platformRow->addWidget(m_videoPlatformEdit, 1);
    platformRow->addWidget(platformPreview);
    videoLayout->addLayout(platformRow);
    m_videoRightsCheck = new QCheckBox(QStringLiteral("再放送に必要な権利・利用条件を確認した動画素材です"), videoBox);
    videoLayout->addWidget(m_videoRightsCheck);
    connect(platformPreview, &QPushButton::clicked, this, [this]() {
        const QString url = VideoRequestQueue::normalizePlatformUrl(m_videoPlatformEdit->text());
        if (url.isEmpty()) {
            m_videoStatusLabel->setText(QStringLiteral("正式な動画URLまたはIDを入力してください"));
            return;
        }
        QDesktopServices::openUrl(QUrl(url));
    });
	auto *videoAddRow = new QHBoxLayout();
	auto *videoAddButton = new QPushButton(QStringLiteral("リクエスト追加"), videoBox);
	m_videoAutoNextCheck = new QCheckBox(QStringLiteral("再生終了後に次の動画を自動再生"), videoBox);
	m_videoAutoNextCheck->setChecked(true);
	videoAddRow->addWidget(videoAddButton);
	videoAddRow->addWidget(m_videoAutoNextCheck, 1);
	videoLayout->addLayout(videoAddRow);
    m_videoVoteEnabled = new QCheckBox(QStringLiteral("自分の放送で視聴継続アンケートを自動実施（コメント投票）"), videoBox);
    videoLayout->addWidget(m_videoVoteEnabled);
    m_videoVoteLabel = makeSectionLabel(QStringLiteral("アンケート待機中｜再生30秒後、20秒間投票"), videoBox);
    videoLayout->addWidget(m_videoVoteLabel);
    connect(m_videoVoteEnabled, &QCheckBox::toggled, this, [this](bool enabled) {
        if (!enabled) cancelVideoVote();
    });
	m_videoQueueList = new QListWidget(videoBox);
	m_videoQueueList->setMaximumHeight(132);
	videoLayout->addWidget(m_videoQueueList);
	m_videoStatusLabel = makeSectionLabel(QStringLiteral("動画キュー：待機中"), videoBox);
	videoLayout->addWidget(m_videoStatusLabel);
	auto *videoControlRow = new QHBoxLayout();
	auto *videoPlayButton = new QPushButton(QStringLiteral("選択を再生"), videoBox);
	auto *videoNextButton = new QPushButton(QStringLiteral("次の動画"), videoBox);
	auto *videoStopButton = new QPushButton(QStringLiteral("停止"), videoBox);
	videoControlRow->addWidget(videoPlayButton);
	videoControlRow->addWidget(videoNextButton);
	videoControlRow->addWidget(videoStopButton);
	videoLayout->addLayout(videoControlRow);
	auto *videoEditRow = new QHBoxLayout();
	auto *videoRemoveButton = new QPushButton(QStringLiteral("選択削除"), videoBox);
	auto *videoClearButton = new QPushButton(QStringLiteral("キュー全消去"), videoBox);
	videoEditRow->addWidget(videoRemoveButton);
	videoEditRow->addWidget(videoClearButton);
	videoLayout->addLayout(videoEditRow);
	auto *videoNotice = new QLabel(
		QStringLiteral("ニコニコ・YouTubeの元動画URLと再放送許諾済みファイル／直接HTTPS動画URLを紐付けて自動再生します。公式ページは外部ブラウザーで確認できます。視聴ページからの直接再生・ダウンロードは行いません。"),
		videoBox);
	videoNotice->setWordWrap(true);
	videoNotice->setStyleSheet(QStringLiteral("color: #8a5a12; font-size: 10px;"));
	videoLayout->addWidget(videoNotice);
	root->addWidget(videoBox);

	auto *programBox = new QGroupBox(QStringLiteral("24時間自動番組制御"), this);
	auto *programLayout = new QVBoxLayout(programBox);
	auto *sceneRow = new QHBoxLayout();
	m_programSceneSelector = new QComboBox(programBox);
	auto *refreshScenesButton = new QPushButton(QStringLiteral("シーン再取得"), programBox);
	m_programDurationSpin = new QSpinBox(programBox);
	m_programDurationSpin->setRange(1, 1440);
	m_programDurationSpin->setValue(30);
	m_programDurationSpin->setSuffix(QStringLiteral(" 分"));
	auto *addSceneButton = new QPushButton(QStringLiteral("番組に追加"), programBox);
	sceneRow->addWidget(m_programSceneSelector, 1);
	sceneRow->addWidget(refreshScenesButton);
	programLayout->addLayout(sceneRow);

	auto *durationRow = new QHBoxLayout();
	durationRow->addWidget(new QLabel(QStringLiteral("表示時間"), programBox));
	durationRow->addWidget(m_programDurationSpin);
	durationRow->addWidget(addSceneButton);
	programLayout->addLayout(durationRow);

	m_programPlaylist = new QListWidget(programBox);
	m_programPlaylist->setMaximumHeight(120);
	programLayout->addWidget(m_programPlaylist);
	auto *playlistRow = new QHBoxLayout();
	auto *removeSceneButton = new QPushButton(QStringLiteral("選択項目を削除"), programBox);
	playlistRow->addWidget(removeSceneButton);
	playlistRow->addStretch(1);
	programLayout->addLayout(playlistRow);

	auto *emergencyRow = new QHBoxLayout();
	m_emergencySceneSelector = new QComboBox(programBox);
	m_emergencySceneSelector->addItem(QStringLiteral("速報シーン未設定"), QString());
	m_emergencyDurationSpin = new QSpinBox(programBox);
	m_emergencyDurationSpin->setRange(1, 60);
	m_emergencyDurationSpin->setValue(3);
	m_emergencyDurationSpin->setSuffix(QStringLiteral(" 分"));
	emergencyRow->addWidget(new QLabel(QStringLiteral("震度5弱以上の割り込みシーン"), programBox));
	emergencyRow->addWidget(m_emergencySceneSelector, 1);
	emergencyRow->addWidget(m_emergencyDurationSpin);
	programLayout->addLayout(emergencyRow);

	m_autoStartOnStreaming = new QCheckBox(
		QStringLiteral("OBS配信開始時に情報取得・番組ローテーションを自動開始"), programBox);
	m_autoStartOnStreaming->setChecked(true);
	programLayout->addWidget(m_autoStartOnStreaming);

	auto *programControlRow = new QHBoxLayout();
	m_programStartButton = new QPushButton(QStringLiteral("自動番組を開始"), programBox);
	m_programStopButton = new QPushButton(QStringLiteral("停止"), programBox);
	m_programStopButton->setEnabled(false);
	programControlRow->addWidget(m_programStartButton);
	programControlRow->addWidget(m_programStopButton);
	programLayout->addLayout(programControlRow);

	m_programStatusLabel = makeSectionLabel(
		QStringLiteral("番組ローテーション：停止中"), programBox);
	m_programStatusLabel->setStyleSheet(QStringLiteral("font-size: 11px; color: #738397;"));
	programLayout->addWidget(m_programStatusLabel);
	root->addWidget(programBox);

	auto *controlRow = new QHBoxLayout();
	m_startButton = new QPushButton(QStringLiteral("情報取得を開始"), this);
	m_stopButton = new QPushButton(QStringLiteral("停止"), this);
	m_stopButton->setEnabled(false);
	controlRow->addWidget(m_startButton);
	controlRow->addWidget(m_stopButton);
	root->addLayout(controlRow);

	m_serviceStatusLabel = makeSectionLabel(QStringLiteral("状態：停止中"), this);
	m_serviceStatusLabel->setStyleSheet("font-size: 11px; color: #738397;");
	root->addWidget(m_serviceStatusLabel);

	QVBoxLayout *weatherLayout = nullptr;
	auto *weatherBox = makeSection(QStringLiteral("天気予報｜気象庁"), this, &weatherLayout);
	m_weatherLabel = makeSectionLabel(QStringLiteral("未取得"), weatherBox);
	weatherLayout->addWidget(m_weatherLabel);
	root->addWidget(weatherBox);

	QVBoxLayout *alertsLayout = nullptr;
	auto *alertsBox = makeSection(QStringLiteral("地震・気象速報｜気象庁"), this, &alertsLayout);
	m_alertsLabel = makeSectionLabel(QStringLiteral("未取得"), alertsBox);
	alertsLayout->addWidget(m_alertsLabel);
	root->addWidget(alertsBox);

	QVBoxLayout *newsLayout = nullptr;
	auto *newsBox = makeSection(QStringLiteral("ニュース速報｜RSS"), this, &newsLayout);
	m_newsLabel = makeSectionLabel(QStringLiteral("未取得"), newsBox);
	newsLayout->addWidget(m_newsLabel);
	root->addWidget(newsBox);

	QVBoxLayout *nicoRankingLayout = nullptr;
	auto *nicoRankingBox = makeSection(QStringLiteral("ニコニコ生放送｜LIVEランキング"), this, &nicoRankingLayout);
	m_nicoRankingLabel = makeSectionLabel(QStringLiteral("ランキング取得待ち"), nicoRankingBox);
	nicoRankingLayout->addWidget(m_nicoRankingLabel);
	root->addWidget(nicoRankingBox);

	QVBoxLayout *kickRankingLayout = nullptr;
	auto *kickRankingBox = makeSection(QStringLiteral("Kick｜LIVEランキング"), this, &kickRankingLayout);
	m_kickRankingLabel = makeSectionLabel(QStringLiteral("ランキング取得待ち"), kickRankingBox);
	kickRankingLayout->addWidget(m_kickRankingLabel);
	root->addWidget(kickRankingBox);

	QVBoxLayout *aiReviewLayout = nullptr;
	auto *aiReviewBox = makeSection(QStringLiteral("AI配信情報｜人間確認済みレビュー"), this, &aiReviewLayout);
	m_reviewedAiLabel = makeSectionLabel(QStringLiteral("現在、有効な確認済みAIレビューはありません"), aiReviewBox);
	aiReviewLayout->addWidget(m_reviewedAiLabel);
	root->addWidget(aiReviewBox);

	auto *notice = new QLabel(
		QStringLiteral("天気・気象庁速報・ニュース・ニコニコ/Kickランキング・確認済みAIレビューを取得して表示します。"
			       "公開配信の映像・音声ミラーとリアルタイムコメントを試験中です。PC内動画・HTTPS直接動画URLのキュー再生を実装済みです。視聴ページURL解決とコメント読み上げは次の工程です。"),
		this);
	notice->setWordWrap(true);
	notice->setStyleSheet(
		"color: #8a5a12; background: #fff4dc; border-radius: 6px; "
		"padding: 9px; font-size: 11px;");
	root->addWidget(notice);
	root->addStretch(1);

	QSettings settings(QStringLiteral("KANACHIN"), QStringLiteral("LiveInfoOBS"));
	m_areaCodeEdit->setText(settings.value(QStringLiteral("weather/areaCode"),
					       QStringLiteral("270000")).toString());
	m_newsFeedEdit->setText(settings.value(
		QStringLiteral("news/rssUrl"),
		QStringLiteral("https://www.nhk.or.jp/rss/news/cat0.xml")).toString());
	m_rankingApiEdit->setText(settings.value(
		QStringLiteral("ranking/apiBaseUrl"),
		QStringLiteral("https://kanachin-app-collection.kanenao0224.workers.dev")).toString());

	m_dataService = new InfoDataService(this);
	m_nicoClient = new NicoLiveClient(this);
    m_cruiseVoteClient = new NicoLiveClient(this);
    m_tvCommentClient = new NicoLiveClient(this);
    connect(m_dataService, &InfoDataService::webCommentsStatusChanged, this, [this](const QString &status) {
        if (m_webCommentActive) m_tvCommentStatus->setText(status);
    });
    connect(m_dataService, &InfoDataService::webCommentReceived, this, [this](const QString &body) {
        if (!m_webCommentActive || !m_tvCommentEnabled->isChecked() || m_tvCommentScene.isEmpty() || currentSceneName()!=m_tvCommentScene) return;
        const auto ngWords = m_commentSpeechNgWords->text().split(QRegularExpression(QStringLiteral("[,，、]")), Qt::SkipEmptyParts);
        for (const auto &word : ngWords) if (!word.trimmed().isEmpty() && body.contains(word.trimmed(), Qt::CaseInsensitive)) return;
        liveInfoState().appendFlowComment(body);
    });
    connect(m_tvCommentClient, &NicoLiveClient::statusChanged, this, [this](const QString &status) {
        m_tvCommentStatus->setText(status);
    });
    connect(m_tvCommentClient, &NicoLiveClient::broadcastEnded, this, [this]() { stopTvComments(); });
    // Dedicated own-room receiver. Do not connect its HLS URL to an OBS source.
    connect(m_tvCommentClient, &NicoLiveClient::commentBodyReceived, this, [this](const QString &content) {
        if (!m_tvCommentEnabled->isChecked() || m_tvCommentScene.isEmpty() || currentSceneName() != m_tvCommentScene) return;
        const QString body = content.trimmed();
        const auto ngWords = m_commentSpeechNgWords->text().split(QRegularExpression(QStringLiteral("[,，、]")), Qt::SkipEmptyParts);
        for (const auto &word : ngWords) {
            const QString ng = word.trimmed();
            if (!ng.isEmpty() && body.contains(ng, Qt::CaseInsensitive)) return;
        }
        liveInfoState().appendFlowComment(body);
    });
    // Own-room comment receiver only: never connect its video URL signal.
    connect(m_cruiseVoteClient, &NicoLiveClient::identifiedCommentReceived, this, [this](const QString &id, const QString &content) {
        if (m_cruiseRunning && m_cruiseVote.active())
            m_cruiseVote.vote(id, content, m_cruiseClock.elapsed());
    });
    connect(m_cruiseVoteClient, &NicoLiveClient::broadcastEnded, this, [this]() {
        if (m_cruiseRunning) stopCruise();
    });
	m_nicoLiveIdEdit->setText(settings.value(QStringLiteral("niconico/lastLiveId")).toString());
	m_commentSpeechEnabled->setChecked(settings.value(QStringLiteral("niconico/tts/enabled"), false).toBool());
	m_earthquakeSpeechEnabled->setChecked(settings.value(QStringLiteral("station/earthquakeSpeech"), true).toBool());
	m_commentSpeechRate->setValue(settings.value(QStringLiteral("niconico/tts/rate"), 0).toInt());
	m_commentSpeechVolume->setValue(settings.value(QStringLiteral("niconico/tts/volume"), 80).toInt());
	m_commentSpeechNgWords->setText(settings.value(QStringLiteral("niconico/tts/ngWords")).toString());
	m_commentSpeech = new CommentSpeechService(this);
	m_commentSpeech->setRate(m_commentSpeechRate->value());
	m_commentSpeech->setVolume(m_commentSpeechVolume->value());
	loadVideoQueue();
	m_dataService->configure(m_areaCodeEdit->text(), m_newsFeedEdit->text(),
				 m_rankingApiEdit->text());

	refreshSceneChoices();
	loadProgramSettings();

	connect(refreshScenesButton, &QPushButton::clicked, this, [this]() {
		refreshSceneChoices();
	});
	connect(addSceneButton, &QPushButton::clicked, this, [this]() {
		addProgramScene();
	});
	connect(removeSceneButton, &QPushButton::clicked, this, [this]() {
		removeProgramScene();
	});
	connect(m_programStartButton, &QPushButton::clicked, this, [this]() {
		startProgram();
	});
	connect(m_programStopButton, &QPushButton::clicked, this, [this]() {
		stopProgram();
	});
	connect(m_autoStartOnStreaming, &QCheckBox::toggled, this, [this](bool) {
		saveProgramSettings();
	});
	connect(m_emergencySceneSelector, &QComboBox::currentTextChanged, this,
		[this](const QString &) { saveProgramSettings(); });
	connect(m_emergencyDurationSpin, &QSpinBox::valueChanged, this,
		[this](int) { saveProgramSettings(); });
	m_programTimer = new QTimer(this);
	m_programTimer->setInterval(1000);
	connect(m_programTimer, &QTimer::timeout, this, &KanachinInfoDock::updateProgramState);

	connect(videoBrowseButton, &QPushButton::clicked, this, [this]() { chooseVideoFile(); });
	connect(videoAddButton, &QPushButton::clicked, this, [this]() { addVideoRequest(); });
	connect(videoPlayButton, &QPushButton::clicked, this, [this]() { playSelectedVideoRequest(); });
	connect(videoNextButton, &QPushButton::clicked, this, [this]() { playNextVideoRequest(); });
	connect(videoStopButton, &QPushButton::clicked, this, [this]() { stopVideoRequest(); });
	connect(videoRemoveButton, &QPushButton::clicked, this, [this]() {
		const int row = m_videoQueueList->currentRow();
		if (m_videoQueue.removeAt(row)) {
			saveVideoQueue();
			refreshVideoQueue();
			m_videoStatusLabel->setText(QStringLiteral("選択した動画リクエストを削除しました"));
		}
	});
	connect(videoClearButton, &QPushButton::clicked, this, [this]() {
		m_videoQueue.clear();
		saveVideoQueue();
		refreshVideoQueue();
		m_videoStatusLabel->setText(QStringLiteral("待機中の動画キューを全消去しました"));
	});
	connect(m_videoAutoNextCheck, &QCheckBox::toggled, this, [this](bool enabled) {
		QSettings settings(QStringLiteral("KANACHIN"), QStringLiteral("LiveInfoOBS"));
		settings.setValue(QStringLiteral("videoRequests/autoNext"), enabled);
		settings.sync();
	});
	m_videoPlaybackTimer = new QTimer(this);
	m_videoPlaybackTimer->setInterval(750);
	connect(m_videoPlaybackTimer, &QTimer::timeout, this, &KanachinInfoDock::updateVideoPlayback);

	connect(nicoConnectButton, &QPushButton::clicked, this, [this]() {
		if (m_cruiseRunning) return;
		const QString liveId = m_nicoLiveIdEdit->text().trimmed();
		QSettings settings(QStringLiteral("KANACHIN"), QStringLiteral("LiveInfoOBS"));
		settings.setValue(QStringLiteral("niconico/lastLiveId"), liveId);
		settings.sync();
		cancelVideoVote();
		m_videoVoteEnabled->setChecked(false);
		m_nicoClient->connectToLive(liveId);
	});
	connect(nicoDisconnectButton, &QPushButton::clicked, this, [this]() {
		cancelVideoVote();
		m_videoVoteEnabled->setChecked(false);
		m_nicoClient->disconnectFromLive();
		stopNicoMediaSource();
	});
	connect(m_nicoClient, &NicoLiveClient::statusChanged, this,
		[this](const QString &status) { m_nicoStatusLabel->setText(status); });
	connect(m_commentSpeech, &CommentSpeechService::statusChanged, this,
		[this](const QString &status) { m_commentSpeechStatus->setText(status); });
	m_commentSpeech->initialize();
    const auto japaneseVoices = m_commentSpeech->japaneseVoices();
    for (auto it = japaneseVoices.cbegin(); it != japaneseVoices.cend(); ++it)
        m_casterVoice->addItem(it.value(), it.key());
    if (japaneseVoices.isEmpty()) {
        m_casterVoice->addItem(QStringLiteral("日本語SAPI音声がありません"));
        m_casterVoice->setEnabled(false);
        m_casterPreview->setEnabled(false);
    } else {
        const int saved = m_casterVoice->findData(settings.value(QStringLiteral("station/casterVoice")));
        if (saved >= 0) m_casterVoice->setCurrentIndex(saved);
        m_commentSpeech->selectJapaneseVoice(m_casterVoice->currentData().toString());
    }
    connect(m_casterVoice, &QComboBox::currentIndexChanged, this, [this](int) {
        if (liveInfoState().snapshot().streaming) return;
        const QString id = m_casterVoice->currentData().toString();
        m_commentSpeech->stop();
        if (m_commentSpeech->selectJapaneseVoice(id)) {
            QSettings voiceSettings(QStringLiteral("KANACHIN"), QStringLiteral("LiveInfoOBS"));
            voiceSettings.setValue(QStringLiteral("station/casterVoice"), id);
            m_commentSpeechStatus->setText(QStringLiteral("キャスター音声を変更しました"));
        } else {
            m_commentSpeechStatus->setText(QStringLiteral("音声変更に失敗しました"));
        }
    });
    connect(m_casterPreview, &QPushButton::clicked, this, [this]() {
        if (liveInfoState().snapshot().streaming) return;
        const auto profile = static_cast<CasterVoice::Profile>(m_casterProfile->currentData().toInt());
        if (!m_commentSpeech->speakPriority(CasterVoice::sample(profile), CasterVoice::rate(profile)))
            m_commentSpeechStatus->setText(QStringLiteral("日本語音声を試聴できません"));
    });
    connect(stopCasterPreview, &QPushButton::clicked, this, [this]() {
        if (!liveInfoState().snapshot().streaming) m_commentSpeech->stop();
    });
	connect(m_commentSpeechEnabled, &QCheckBox::toggled, this, [this](bool enabled) {
		QSettings settings(QStringLiteral("KANACHIN"), QStringLiteral("LiveInfoOBS"));
		settings.setValue(QStringLiteral("niconico/tts/enabled"), enabled);
		settings.sync();
		if (!enabled && m_commentSpeech && !m_earthquakeSpeechActive)
			m_commentSpeech->stop();
	});
	connect(m_earthquakeSpeechEnabled, &QCheckBox::toggled, this, [this](bool enabled) {
        QSettings settings(QStringLiteral("KANACHIN"), QStringLiteral("LiveInfoOBS"));
        settings.setValue(QStringLiteral("station/earthquakeSpeech"), enabled);
        settings.sync();
        updateEarthquakeSpeech();
    });
    connect(m_commentSpeechRate, &QSpinBox::valueChanged, this, [this](int rate) {
		m_commentSpeech->setRate(rate);
		QSettings settings(QStringLiteral("KANACHIN"), QStringLiteral("LiveInfoOBS"));
		settings.setValue(QStringLiteral("niconico/tts/rate"), rate);
		settings.sync();
	});
	connect(m_commentSpeechVolume, &QSpinBox::valueChanged, this, [this](int volume) {
		m_commentSpeech->setVolume(volume);
		QSettings settings(QStringLiteral("KANACHIN"), QStringLiteral("LiveInfoOBS"));
		settings.setValue(QStringLiteral("niconico/tts/volume"), volume);
		settings.sync();
	});
	connect(m_commentSpeechNgWords, &QLineEdit::editingFinished, this, [this]() {
		QSettings settings(QStringLiteral("KANACHIN"), QStringLiteral("LiveInfoOBS"));
		settings.setValue(QStringLiteral("niconico/tts/ngWords"), m_commentSpeechNgWords->text());
		settings.sync();
	});

	connect(m_nicoClient, &NicoLiveClient::identifiedCommentReceived, this,
        [this](const QString &id, const QString &content) {
            if (m_videoVote.active() && m_nicoClient->liveId() == m_voteRoom && m_videoVote.vote(id, content, m_voteClock.elapsed()))
                updateVideoVote();
        });
    connect(m_nicoClient, &NicoLiveClient::commentReceived, this,
		[this](const QString &comment) {
			m_recentNicoComments.prepend(comment);
			while (m_recentNicoComments.size() > 8)
				m_recentNicoComments.removeLast();
			m_nicoCommentsLabel->setText(m_recentNicoComments.join(QStringLiteral("\n")));
			liveInfoState().setComments(m_recentNicoComments);
			if (m_commentSpeechEnabled->isChecked() && m_commentSpeech && !m_earthquakeSpeechActive) {
				const qsizetype separator = comment.indexOf(QChar(0xff1a));
				const QString speechText = separator >= 0 ? comment.mid(separator + 1).trimmed() : comment;
				const QStringList ngWords = m_commentSpeechNgWords->text().split(
					QRegularExpression(QStringLiteral("[,，、]")), Qt::SkipEmptyParts);
				bool blocked = false;
				for (const QString &word : ngWords) {
					const QString trimmedWord = word.trimmed();
					if (!trimmedWord.isEmpty() && speechText.contains(trimmedWord, Qt::CaseInsensitive)) {
						blocked = true;
						break;
					}
				}
				if (!blocked)
					m_commentSpeech->enqueue(speechText);
			}
		});
	connect(m_nicoClient, &NicoLiveClient::videoStreamUrlChanged, this,
		[this](const QString &url) { attachNicoMediaSource(url); });
	connect(m_nicoClient, &NicoLiveClient::broadcastEnded, this,
		[this]() { cancelVideoVote(); m_videoVoteEnabled->setChecked(false); stopNicoMediaSource(); });

	connect(applyButton, &QPushButton::clicked, this, [this]() {
		applySettings();
	});
	connect(m_startButton, &QPushButton::clicked, this, [this]() {
		applySettings();
		m_dataService->start();
		m_startButton->setEnabled(false);
		m_stopButton->setEnabled(true);
	});
	connect(m_stopButton, &QPushButton::clicked, this, [this]() {
		m_dataService->stop();
		m_startButton->setEnabled(true);
		m_stopButton->setEnabled(false);
	});

	connect(m_dataService, &InfoDataService::weatherChanged, this,
		[this](const QString &text) { m_weatherLabel->setText(text); });
	connect(m_dataService, &InfoDataService::newsChanged, this,
		[this](const QStringList &items) {
			m_newsLabel->setText(items.isEmpty()
				? QStringLiteral("現在表示できるニュースはありません")
				: items.join(QStringLiteral("\n")));
		});
	connect(m_dataService, &InfoDataService::alertsChanged, this,
		[this](const QStringList &items) {
			m_alertsLabel->setText(items.isEmpty()
				? QStringLiteral("現在、対象となる速報はありません（取得済み）")
				: items.join(QStringLiteral("\n")));
// Generic bulletin titles alone cannot determine earthquake severity.
		});
	connect(m_dataService, &InfoDataService::earthquakeChanged, this,
        [this](const QString &text, bool severe) {
            if (severe && !text.isEmpty()) {
                if (m_cruiseRunning) {
                    const QString emergency = m_cruiseEmergencyScene;
                    stopCruise();
                    applyScene(emergency);
                }
                if (m_videoIsPlaying) stopVideoRequest();
                handleAlerts(QStringList{text});
            }
            updateEarthquakeSpeech();
        });
    connect(m_dataService, &InfoDataService::serviceStatusChanged, this,
		[this](const QString &text) {
			m_serviceStatusLabel->setText(QStringLiteral("状態：%1").arg(text));
		});

	connect(m_dataService, &InfoDataService::nicoRankingChanged, this,
		[this](const QStringList &items) {
			m_nicoRankingLabel->setText(items.isEmpty()
				? QStringLiteral("ランキングデータはありません")
				: items.join(QStringLiteral("\n")));
		});
	connect(m_dataService, &InfoDataService::kickRankingChanged, this,
		[this](const QStringList &items) {
			m_kickRankingLabel->setText(items.isEmpty()
				? QStringLiteral("ランキングデータはありません")
				: items.join(QStringLiteral("\n")));
		});
	connect(m_dataService, &InfoDataService::reviewedAiChanged, this,
		[this](const QStringList &items) {
			m_reviewedAiLabel->setText(items.isEmpty()
				? QStringLiteral("現在、有効な人間確認済みAIレビューはありません")
				: items.join(QStringLiteral("\n")));
		});

	auto *clockTimer = new QTimer(this);
	auto updateStationClock = [this]() {
		updateOutputMonitor();
		exportStationSchedule();
		updateCruise();
		updateTvComments();
		const auto pollState=liveInfoState().snapshot();
		m_dataService->setSharedPollEnabled(m_sharedPollMonitor->isChecked() && pollState.streaming && pollState.earthquakeFeedHealthy && pollState.earthquake.level==0);
		m_sharedPollStatus->setText(m_sharedPollMonitor->isChecked() && (!pollState.earthquakeFeedHealthy || pollState.earthquake.level>0) ? QStringLiteral("共通アンケート｜防災優先・表示停止") : m_dataService->sharedPollText());
		updateEarthquakeSpeech();
		m_clockLabel->setText(
			QDateTime::currentDateTimeUtc().toOffsetFromUtc(9 * 60 * 60).toString(QStringLiteral("yyyy/MM/dd HH:mm:ss")));
		const auto now = QDateTime::currentDateTimeUtc();
		const auto seconds = now.toSecsSinceEpoch();
		const auto slot = BroadcastProgram::stationSlotAt(seconds);
		const auto label = [](BroadcastProgram::Mode mode) {
			switch (mode) {
			case BroadcastProgram::News: return QStringLiteral("ニュース");
			case BroadcastProgram::Weather: return QStringLiteral("天気予報");
			case BroadcastProgram::Ranking: return QStringLiteral("AI配信情報・ランキング");
			default: return QStringLiteral("気象庁発表・防災情報");
			}
		};
		m_stationScheduleLabel->setText(QStringLiteral("%1\nNOW %2\nNEXT %3｜%4 JST")
			.arg(QString::fromLatin1(BroadcastProgram::daypartAt(seconds).name), label(slot.mode),
			     label(slot.next), now.addSecs(slot.remaining).toOffsetFromUtc(9 * 60 * 60).toString(QStringLiteral("HH:mm:ss"))));
	};
	connect(clockTimer, &QTimer::timeout, this, updateStationClock);
	clockTimer->start(1000);
	updateStationClock();
}

KanachinInfoDock::~KanachinInfoDock()
{
	stopTvComments();
	stopCruise(false);
	if (m_nicoClient)
		m_nicoClient->disconnectFromLive();
	stopVideoRequest();
	clearVideoRequestSource();
	stopNicoMediaSource();
	if (m_nicoMediaSource) {
		obs_source_release(m_nicoMediaSource);
		m_nicoMediaSource = nullptr;
	}
}

void KanachinInfoDock::attachNicoMediaSource(const QString &url)
{
	const QUrl parsed(url);
	if (!parsed.isValid() || parsed.scheme() != QStringLiteral("https")
	    || !(parsed.host().endsWith(QStringLiteral(".dmc.nico"))
		 || parsed.host().endsWith(QStringLiteral(".nicovideo.jp")))
	    || !parsed.path().contains(QStringLiteral("/hlslive/"))) {
		m_nicoStatusLabel->setText(QStringLiteral("映像URLの安全性を確認できないため、OBSへ追加しません"));
		return;
	}

	obs_data_t *settings = obs_data_create();
	const QByteArray encodedUrl = url.toUtf8();
	obs_data_set_string(settings, "input", encodedUrl.constData());
	obs_data_set_bool(settings, "is_local_file", false);
	obs_data_set_bool(settings, "loop", false);
	obs_data_set_bool(settings, "clear_on_media_end", true);
	obs_data_set_bool(settings, "close_when_inactive", false);
	obs_data_set_bool(settings, "restart_on_activate", false);
	obs_data_set_bool(settings, "hw_decode", true);
	obs_data_set_int(settings, "buffering_mb", 2);

	if (m_nicoMediaSource) {
		obs_source_update(m_nicoMediaSource, settings);
		obs_data_release(settings);
		obs_source_media_restart(m_nicoMediaSource);
		m_nicoStatusLabel->setText(QStringLiteral("ニコニコ映像・音声をOBSメディアソースへ更新しました"));
		return;
	}

	m_nicoMediaSource = obs_source_create(
		"ffmpeg_source", "KANACHIN NICO LIVE MIRROR", settings, nullptr);
	obs_data_release(settings);
	if (!m_nicoMediaSource) {
		m_nicoStatusLabel->setText(
			QStringLiteral("OBSのメディアソースを作成できません。OBS標準のメディアソース機能を確認してください"));
		return;
	}

	obs_source_t *currentSceneSource = obs_frontend_get_current_scene();
	obs_scene_t *scene = currentSceneSource ? obs_scene_from_source(currentSceneSource) : nullptr;
	if (!scene || !obs_scene_add(scene, m_nicoMediaSource)) {
		if (currentSceneSource)
			obs_source_release(currentSceneSource);
		obs_source_release(m_nicoMediaSource);
		m_nicoMediaSource = nullptr;
		m_nicoStatusLabel->setText(QStringLiteral("現在のOBSシーンにミラーソースを追加できません"));
		return;
	}
	obs_source_release(currentSceneSource);
	obs_source_media_restart(m_nicoMediaSource);
	m_nicoStatusLabel->setText(
		QStringLiteral("ニコニコ映像・音声を現在のOBSシーンへ追加しました（音声も含む）"));
}

void KanachinInfoDock::stopNicoMediaSource()
{
	if (!m_nicoMediaSource)
		return;
	obs_source_media_stop(m_nicoMediaSource);
	obs_data_t *settings = obs_data_create();
	obs_data_set_string(settings, "input", "");
	obs_source_update(m_nicoMediaSource, settings);
	obs_data_release(settings);
	obs_source_media_stop(m_nicoMediaSource);
}


void KanachinInfoDock::chooseVideoFile()
{
	const QString filter = QStringLiteral(
		"動画ファイル (*.mp4 *.mkv *.mov *.webm *.avi *.m4v *.mpg *.mpeg *.ts *.flv *.wmv *.3gp)");
	const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("動画リクエストを選択"),
							 QDir::homePath(), filter);
	if (path.isEmpty())
		return;
	m_videoSourceEdit->setText(path);
	if (m_videoTitleEdit->text().trimmed().isEmpty())
		m_videoTitleEdit->setText(QFileInfo(path).completeBaseName());
}

void KanachinInfoDock::addVideoRequest()
{
	QString error;
	if (!m_videoRightsCheck->isChecked()) {
        m_videoStatusLabel->setText(QStringLiteral("再放送の権利確認にチェックしてください"));
        return;
    }
    if (!m_videoQueue.enqueue(m_videoTitleEdit->text(), m_videoSourceEdit->text(), &error, m_videoPlatformEdit->text())) {
		m_videoStatusLabel->setText(QStringLiteral("追加できません：%1").arg(error));
		return;
	}
	m_videoTitleEdit->clear();
	m_videoSourceEdit->clear();
	m_videoPlatformEdit->clear();
	m_videoRightsCheck->setChecked(false);
	saveVideoQueue();
	refreshVideoQueue();
	m_videoStatusLabel->setText(
		QStringLiteral("動画リクエストを追加しました（待機 %1 件）").arg(m_videoQueue.size()));
}

void KanachinInfoDock::refreshVideoQueue()
{
	m_videoQueueList->clear();
	const auto &items = m_videoQueue.items();
	for (int index = 0; index < items.size(); ++index) {
		const VideoRequest &request = items.at(index);
		const QString sourceType = !request.platformUrl.isEmpty() ? (request.platformUrl.contains(QStringLiteral("nicovideo.jp/")) ? QStringLiteral("ニコニコ動画｜許諾素材") : QStringLiteral("YouTube｜許諾素材")) : request.localFile ? QStringLiteral("PC内")
									 : QStringLiteral("HTTPS");
		auto *item = new QListWidgetItem(
			QStringLiteral("%1. %2｜%3").arg(index + 1).arg(request.title, sourceType),
			m_videoQueueList);
		item->setData(Qt::UserRole, index);
	}
}

void KanachinInfoDock::saveVideoQueue()
{
	QVariantList saved;
	for (const VideoRequest &request : m_videoQueue.items()) {
		QVariantMap row;
		row.insert(QStringLiteral("title"), request.title);
		row.insert(QStringLiteral("source"), request.source);
		row.insert(QStringLiteral("platformUrl"), request.platformUrl);
		row.insert(QStringLiteral("rightsConfirmed"), true);
		saved.append(row);
	}
	QSettings settings(QStringLiteral("KANACHIN"), QStringLiteral("LiveInfoOBS"));
	settings.setValue(QStringLiteral("videoRequests/queue"), saved);
	settings.setValue(QStringLiteral("videoRequests/autoNext"), m_videoAutoNextCheck->isChecked());
	settings.sync();
}

void KanachinInfoDock::loadVideoQueue()
{
	QSettings settings(QStringLiteral("KANACHIN"), QStringLiteral("LiveInfoOBS"));
	m_videoAutoNextCheck->setChecked(settings.value(QStringLiteral("videoRequests/autoNext"), true).toBool());
	const QVariantList saved = settings.value(QStringLiteral("videoRequests/queue")).toList();
	for (const QVariant &entry : saved) {
		const QVariantMap row = entry.toMap();
		if (!row.value(QStringLiteral("rightsConfirmed"), false).toBool()) continue;
		QString error;
		m_videoQueue.enqueue(row.value(QStringLiteral("title")).toString(),
				     row.value(QStringLiteral("source")).toString(), &error, row.value(QStringLiteral("platformUrl")).toString());
	}
	refreshVideoQueue();
}

void KanachinInfoDock::playSelectedVideoRequest()
{
	const int row = m_videoQueueList->currentRow();
	if (row < 0 || !m_videoQueue.move(row, 0)) {
		m_videoStatusLabel->setText(QStringLiteral("再生する動画をキューから選択してください"));
		return;
	}
	saveVideoQueue();
	refreshVideoQueue();
	m_videoQueueList->setCurrentRow(0);
	playNextVideoRequest();
}

bool KanachinInfoDock::attachVideoRequestSource(const VideoRequest &request)
{
	obs_source_t *currentSceneSource = obs_frontend_get_current_scene();
	if (!currentSceneSource) {
		m_videoStatusLabel->setText(QStringLiteral("OBSの現在シーンを取得できません"));
		return false;
	}
	const char *rawSceneName = obs_source_get_name(currentSceneSource);
	const QString sceneName = rawSceneName ? QString::fromUtf8(rawSceneName) : QString();
	obs_scene_t *scene = obs_scene_from_source(currentSceneSource);
	if (!scene || sceneName.isEmpty()) {
		obs_source_release(currentSceneSource);
		m_videoStatusLabel->setText(QStringLiteral("OBSの現在シーンが無効です"));
		return false;
	}

	obs_data_t *settings = obs_data_create();
	const QByteArray input = request.source.toUtf8();
	obs_data_set_string(settings, "input", request.localFile ? "" : input.constData());
	obs_data_set_string(settings, "local_file", request.localFile ? input.constData() : "");
	obs_data_set_bool(settings, "is_local_file", request.localFile);
	obs_data_set_bool(settings, "loop", false);
	obs_data_set_bool(settings, "clear_on_media_end", true);
	obs_data_set_bool(settings, "close_when_inactive", false);
	obs_data_set_bool(settings, "restart_on_activate", false);
	obs_data_set_bool(settings, "hw_decode", true);
	obs_data_set_int(settings, "buffering_mb", 2);

	if (!m_videoRequestSource) {
		m_videoRequestSource = obs_source_create(
			"ffmpeg_source", "KANACHIN VIDEO REQUEST PLAYER", settings, nullptr);
	} else {
		obs_source_update(m_videoRequestSource, settings);
	}
	obs_data_release(settings);
	if (!m_videoRequestSource) {
		obs_source_release(currentSceneSource);
		m_videoStatusLabel->setText(QStringLiteral("OBSメディアソースを作成できません"));
		return false;
	}

	if (!obs_scene_find_source(scene, obs_source_get_name(m_videoRequestSource))) {
		if (!obs_scene_add(scene, m_videoRequestSource)) {
			obs_source_release(currentSceneSource);
			m_videoStatusLabel->setText(QStringLiteral("現在のシーンに動画ソースを追加できません"));
			return false;
		}
		m_videoAttachedSceneNames.append(sceneName);
	}
	obs_source_release(currentSceneSource);
	obs_source_media_restart(m_videoRequestSource);
	m_currentVideoTitle = request.title;
	m_videoVoteOffered = false;
	m_voteClock.start();
	m_videoIsPlaying = true;
	m_videoPlaybackTimer->start();
	m_videoStatusLabel->setText(QStringLiteral("再生中：%1").arg(m_currentVideoTitle));
	return true;
}

void KanachinInfoDock::playNextVideoRequest()
{
	if (m_cruiseRunning) { m_videoStatusLabel->setText(QStringLiteral("クルーズ中は動画キューを開始できません")); return; }
	cancelVideoVote();
	if (liveInfoState().snapshot().earthquake.severe()) {
		stopVideoRequest();
		m_videoStatusLabel->setText(QStringLiteral("緊急特番中のため動画再生を保留しています"));
		return;
	}
	if (m_videoIsPlaying && m_videoRequestSource)
		obs_source_media_stop(m_videoRequestSource);
	m_videoPlaybackTimer->stop();
	m_videoIsPlaying = false;

	VideoRequest request;
	if (!m_videoQueue.takeNext(&request)) {
		m_videoStatusLabel->setText(QStringLiteral("動画キューは空です"));
		saveVideoQueue();
		refreshVideoQueue();
		return;
	}
	saveVideoQueue();
	refreshVideoQueue();
	if (!attachVideoRequestSource(request)) {
		QString error;
		m_videoQueue.enqueue(request.title, request.source, &error, request.platformUrl);
		saveVideoQueue();
		refreshVideoQueue();
		return;
	}
}

void KanachinInfoDock::stopVideoRequest()
{
	cancelVideoVote();
	if (m_videoPlaybackTimer)
		m_videoPlaybackTimer->stop();
	m_videoIsPlaying = false;
	if (m_videoRequestSource) {
		obs_source_media_stop(m_videoRequestSource);
		obs_data_t *settings = obs_data_create();
		obs_data_set_string(settings, "input", "");
		obs_data_set_string(settings, "local_file", "");
		obs_source_update(m_videoRequestSource, settings);
		obs_data_release(settings);
		obs_source_media_stop(m_videoRequestSource);
	}
	m_currentVideoTitle.clear();
	if (m_videoStatusLabel)
		m_videoStatusLabel->setText(QStringLiteral("動画再生を停止しました。再生URLを消去しました"));
}

void KanachinInfoDock::updateVideoPlayback()
{
	if (!m_videoIsPlaying || !m_videoRequestSource)
		return;
	const obs_media_state state = obs_source_media_get_state(m_videoRequestSource);
	if (state != OBS_MEDIA_STATE_ENDED && state != OBS_MEDIA_STATE_ERROR) {
		if (state == OBS_MEDIA_STATE_PLAYING) updateVideoVote();
		else if (m_videoVote.active()) cancelVideoVote();
		return;
	}
	cancelVideoVote();

	m_videoPlaybackTimer->stop();
	m_videoIsPlaying = false;
	m_videoStatusLabel->setText(state == OBS_MEDIA_STATE_ENDED
		? QStringLiteral("再生終了：%1").arg(m_currentVideoTitle)
		: QStringLiteral("再生エラー：%1").arg(m_currentVideoTitle));
	if (m_videoAutoNextCheck->isChecked() && !m_videoQueue.isEmpty())
		playNextVideoRequest();
}

void KanachinInfoDock::cancelVideoVote()
{
    m_videoVote.cancel();
    m_voteRoom.clear();
    liveInfoState().setVideoVote({});
    if (m_videoVoteLabel) m_videoVoteLabel->setText(QStringLiteral("アンケート待機中"));
}

bool KanachinInfoDock::ensureVideoVoteOverlay(bool cruise)
{
    obs_source_t *sceneSource = obs_frontend_get_current_scene();
    if (!sceneSource) return false;
    obs_scene_t *scene = obs_scene_from_source(sceneSource);
    obs_video_info video{};
    if (!scene || !obs_get_video_info(&video) || !video.base_width || !video.base_height
        || (!cruise && (!m_videoRequestSource || !obs_scene_find_source(scene, obs_source_get_name(m_videoRequestSource))))) {
        obs_source_release(sceneSource);
        return false;
    }
    const char *name = "KANACHIN TV - Viewer Vote";
    obs_sceneitem_t *item = obs_scene_find_source(scene, name);
    if (item) {
        obs_source_t *source = obs_sceneitem_get_source(item);
        const bool usable = source && QString::fromUtf8(obs_source_get_id(source)) == QStringLiteral("kanachin_tv_video_vote") && obs_sceneitem_visible(item);
        obs_source_release(sceneSource);
        return usable;
    }
    obs_source_t *source = obs_get_source_by_name(name);
    if (!source) source = obs_source_create("kanachin_tv_video_vote", name, nullptr, nullptr);
    if (!source || QString::fromUtf8(obs_source_get_id(source)) != QStringLiteral("kanachin_tv_video_vote")) {
        if (source) obs_source_release(source);
        obs_source_release(sceneSource);
        return false;
    }
    item = obs_scene_add(scene, source);
    if (item) {
        const float scale = static_cast<float>(video.base_width) / 1920.0f;
        vec2 position, size;
        vec2_set(&position, 0.0f, qMax(0.0f, static_cast<float>(video.base_height) - 112.0f * scale));
        vec2_set(&size, scale, scale);
        obs_sceneitem_set_alignment(item, OBS_ALIGN_LEFT | OBS_ALIGN_TOP);
        obs_sceneitem_set_scale(item, &size);
        obs_sceneitem_set_pos(item, &position);
        obs_sceneitem_set_order(item, OBS_ORDER_MOVE_TOP);
    }
    const bool attached = item != nullptr;
    obs_source_release(source);
    obs_source_release(sceneSource);
    return attached;
}

void KanachinInfoDock::updateVideoVote()
{
	if (m_cruiseRunning) return;
    const auto snapshot = liveInfoState().snapshot();
    if (!m_videoVoteEnabled || !m_videoVoteEnabled->isChecked() || !snapshot.streaming
        || snapshot.earthquake.severe() || !m_videoIsPlaying || !m_videoRequestSource
        || !m_nicoClient || m_nicoClient->liveId().isEmpty() || !obs_source_active(m_videoRequestSource)) {
        if (m_videoVote.active()) cancelVideoVote();
        return;
    }
    if (m_videoVote.active() && m_nicoClient->liveId() != m_voteRoom) {
        cancelVideoVote();
        return;
    }
    const qint64 now = m_voteClock.elapsed();
    if (!m_videoVoteOffered && obs_source_media_get_time(m_videoRequestSource) >= 30000) {
        const qint64 duration = obs_source_media_get_duration(m_videoRequestSource);
        if (duration > 0 && duration - obs_source_media_get_time(m_videoRequestSource) < 22000) {
            m_videoVoteOffered = true;
            return;
        }
        m_videoVoteOffered = true;
        if (!ensureVideoVoteOverlay()) {
            m_videoVoteLabel->setText(QStringLiteral("アンケート表示ソースを設置できないため投票を中止しました"));
            return;
        }
        m_voteRoom = m_nicoClient->liveId();
        m_videoVote.begin(QString::number(QRandomGenerator::global()->bounded(100000, 1000000)), now);
    }
    if (!m_videoVote.active()) return;
    if (!ensureVideoVoteOverlay()) { cancelVideoVote(); return; }
    const auto result = m_videoVote.result(now);
    if (result != VideoVote::Pending) {
        const int yes = m_videoVote.yes(), no = m_videoVote.no();
        cancelVideoVote();
        if (result == VideoVote::Skip) {
            if (m_videoQueue.isEmpty()) stopVideoRequest();
            else playNextVideoRequest();
            m_videoVoteLabel->setText(QStringLiteral("投票終了：次の動画へ（継続 %1／次へ %2）").arg(yes).arg(no));
        } else {
            m_videoVoteLabel->setText(QStringLiteral("投票終了：視聴継続（継続 %1／次へ %2）").arg(yes).arg(no));
        }
        const int total = yes + no;
        const int percent = total > 0 ? static_cast<int>(100.0 * yes / total + 0.5) : 0;
        const QString outcome = result == VideoVote::Skip ? QStringLiteral("次の動画へ") : QStringLiteral("視聴継続");
        const QString counts = total > 0 ? QStringLiteral("継続 %1%（%2票）｜次へ %3%（%4票）").arg(percent).arg(yes).arg(100-percent).arg(no)
            : QStringLiteral("投票なし");
        liveInfoState().setVideoVote(QStringLiteral("投票結果｜%1｜%2").arg(outcome, counts), QDateTime::currentMSecsSinceEpoch() + 5000);
        return;
    }
    const QString label = QStringLiteral("このまま見る？｜1 %1 継続 %2票｜2 %1 次へ %3票｜残り %4秒")
        .arg(m_videoVote.code()).arg(m_videoVote.yes()).arg(m_videoVote.no()).arg(m_videoVote.remaining(now));
    liveInfoState().setVideoVote(label);
    m_videoVoteLabel->setText(label);
}

void KanachinInfoDock::clearVideoRequestSource()
{
	if (!m_videoRequestSource)
		return;
	obs_source_media_stop(m_videoRequestSource);
	obs_data_t *settings = obs_data_create();
	obs_data_set_string(settings, "input", "");
	obs_data_set_string(settings, "local_file", "");
	obs_source_update(m_videoRequestSource, settings);
	obs_data_release(settings);
	obs_source_media_stop(m_videoRequestSource);
	obs_source_release(m_videoRequestSource);
	m_videoRequestSource = nullptr;
	m_videoAttachedSceneNames.clear();
}

void KanachinInfoDock::applySettings()
{
	const QString areaCode = m_areaCodeEdit->text().trimmed();
	const QString feedUrl = m_newsFeedEdit->text().trimmed();
	const QString rankingApiUrl = m_rankingApiEdit->text().trimmed();
	m_dataService->configure(areaCode, feedUrl, rankingApiUrl);

	m_areaCodeEdit->setText(m_dataService->areaCode());
	m_newsFeedEdit->setText(m_dataService->newsFeedUrl());
	m_rankingApiEdit->setText(m_dataService->rankingApiBaseUrl());

	QSettings settings(QStringLiteral("KANACHIN"), QStringLiteral("LiveInfoOBS"));
	settings.setValue(QStringLiteral("weather/areaCode"), m_dataService->areaCode());
	settings.setValue(QStringLiteral("news/rssUrl"), m_dataService->newsFeedUrl());
	settings.setValue(QStringLiteral("ranking/apiBaseUrl"), m_dataService->rankingApiBaseUrl());
	settings.sync();

	m_serviceStatusLabel->setText(QStringLiteral("状態：設定を保存しました"));
}


void KanachinInfoDock::refreshSceneChoices()
{
	const QString selectedProgramScene = m_programSceneSelector->currentData().toString();
	const QString selectedEmergencyScene = m_emergencySceneSelector->currentData().toString();
	const QString selectedCruiseScene = m_cruiseSceneSelector->currentData().toString();
	QStringList scenes;
	obs_enum_sources(collectObsScenes, &scenes);
	scenes.removeDuplicates();
	std::sort(scenes.begin(), scenes.end(), [](const QString &left, const QString &right) {
		return left.compare(right, Qt::CaseInsensitive) < 0;
	});

	m_programSceneSelector->clear();
	m_emergencySceneSelector->clear();
	m_cruiseSceneSelector->clear();
	m_emergencySceneSelector->addItem(QStringLiteral("速報シーン未設定"), QString());
	for (const QString &scene : scenes) {
		m_programSceneSelector->addItem(scene, scene);
		m_cruiseSceneSelector->addItem(scene, scene);
		m_emergencySceneSelector->addItem(scene, scene);
	}

	const int cruiseIndex = m_cruiseSceneSelector->findData(selectedCruiseScene);
	if (cruiseIndex >= 0) m_cruiseSceneSelector->setCurrentIndex(cruiseIndex);
	const int programIndex = m_programSceneSelector->findData(selectedProgramScene);
	if (programIndex >= 0)
		m_programSceneSelector->setCurrentIndex(programIndex);
	const int emergencyIndex = m_emergencySceneSelector->findData(selectedEmergencyScene);
	if (emergencyIndex >= 0)
		m_emergencySceneSelector->setCurrentIndex(emergencyIndex);
}

void KanachinInfoDock::addProgramScene()
{
	const QString sceneName = m_programSceneSelector->currentData().toString();
	if (sceneName.isEmpty()) {
		m_programStatusLabel->setText(QStringLiteral("番組に追加するOBSシーンを選択してください"));
		return;
	}

	const int minutes = m_programDurationSpin->value();
	auto *item = new QListWidgetItem(
		QStringLiteral("%1｜%2分").arg(sceneName).arg(minutes), m_programPlaylist);
	item->setData(Qt::UserRole, sceneName);
	item->setData(Qt::UserRole + 1, minutes * 60);
	saveProgramSettings();
}

void KanachinInfoDock::removeProgramScene()
{
	const int row = m_programPlaylist->currentRow();
	if (row < 0)
		return;
	delete m_programPlaylist->takeItem(row);
	saveProgramSettings();
}

void KanachinInfoDock::saveProgramSettings()
{
	QVariantList playlist;
	for (int index = 0; index < m_programPlaylist->count(); ++index) {
		const QListWidgetItem *item = m_programPlaylist->item(index);
		QVariantMap row;
		row.insert(QStringLiteral("scene"), item->data(Qt::UserRole).toString());
		row.insert(QStringLiteral("durationSeconds"), item->data(Qt::UserRole + 1).toInt());
		playlist.append(row);
	}

	QSettings settings(QStringLiteral("KANACHIN"), QStringLiteral("LiveInfoOBS"));
	settings.setValue(QStringLiteral("program/playlist"), playlist);
	settings.setValue(QStringLiteral("program/emergencyScene"),
			  m_emergencySceneSelector->currentData().toString());
	settings.setValue(QStringLiteral("program/emergencyDurationMinutes"),
			  m_emergencyDurationSpin->value());
	settings.setValue(QStringLiteral("program/autoStartOnStreaming"),
			  m_autoStartOnStreaming->isChecked());
	settings.sync();
}

void KanachinInfoDock::loadProgramSettings()
{
	QSettings settings(QStringLiteral("KANACHIN"), QStringLiteral("LiveInfoOBS"));
	const QVariantList savedPlaylist = settings.value(QStringLiteral("program/playlist")).toList();
	for (const QVariant &entry : savedPlaylist) {
		const QVariantMap row = entry.toMap();
		const QString sceneName = row.value(QStringLiteral("scene")).toString().trimmed();
		const int durationSeconds = row.value(QStringLiteral("durationSeconds")).toInt();
		if (sceneName.isEmpty() || durationSeconds < 60 || durationSeconds > 86400)
			continue;
		auto *item = new QListWidgetItem(
			QStringLiteral("%1｜%2分").arg(sceneName).arg(durationSeconds / 60),
			m_programPlaylist);
		item->setData(Qt::UserRole, sceneName);
		item->setData(Qt::UserRole + 1, durationSeconds);
	}

	const QString emergencyScene = settings.value(
		QStringLiteral("program/emergencyScene")).toString();
	const int emergencyIndex = m_emergencySceneSelector->findData(emergencyScene);
	if (emergencyIndex >= 0)
		m_emergencySceneSelector->setCurrentIndex(emergencyIndex);
	m_emergencyDurationSpin->setValue(settings.value(
		QStringLiteral("program/emergencyDurationMinutes"), 3).toInt());
	m_autoStartOnStreaming->setChecked(settings.value(
		QStringLiteral("program/autoStartOnStreaming"), true).toBool());
}

void KanachinInfoDock::installStationPicture()
{
    if (obs_frontend_streaming_active() || obs_frontend_recording_active() || obs_frontend_virtualcam_active()
        || obs_frontend_replay_buffer_active() || obs_frontend_preview_program_mode_active()) {
        m_pictureStatus->setText(QStringLiteral("配信・録画・仮想カメラ・リプレイ・スタジオモードを停止してから配置してください"));
        return;
    }
    obs_source_t *sceneSource=obs_frontend_get_current_scene();
    obs_scene_t *scene=sceneSource?obs_scene_from_source(sceneSource):nullptr;
    obs_video_info video{};
    if (!scene || !obs_get_video_info(&video) || !video.base_width || !video.base_height) {
        if (sceneSource) obs_source_release(sceneSource);
        m_pictureStatus->setText(QStringLiteral("OBSシーンまたは映像設定を確認できません"));
        return;
    }
    bool occupied=false;
    obs_scene_enum_items(scene,[](obs_scene_t *,obs_sceneitem_t *,void *param){
        *static_cast<bool *>(param)=true;return false;
    },&occupied);
    if (occupied) {
        obs_source_release(sceneSource);
        m_pictureStatus->setText(QStringLiteral("既存ソースを保護しました。新しい空のシーンを作成してください"));
        return;
    }
    const QByteArray name=(QStringLiteral("KANACHIN TV - Station - ")+QString::fromUtf8(obs_source_get_name(sceneSource))).toUtf8();
    if (obs_source_t *existing=obs_get_source_by_name(name.constData())) {
        obs_source_release(existing);
        obs_source_release(sceneSource);
        m_pictureStatus->setText(QStringLiteral("同名ソースが存在します。別の名前の空シーンを作成してください"));
        return;
    }
    obs_data_t *settings=obs_data_create();
    obs_data_set_string(settings,"title","KANACHIN TV");
    obs_data_set_int(settings,"program_mode",BroadcastProgram::Station);
    obs_source_t *source=obs_source_create("kanachin_live_info_overlay",name.constData(),settings,nullptr);
    obs_data_release(settings);
    obs_sceneitem_t *item=source?obs_scene_add(scene,source):nullptr;
    if (item) {
        const auto fit=TvOutput::fit(video.base_width,video.base_height);
        vec2 pos,scale;
        vec2_set(&pos,static_cast<float>(fit.x),static_cast<float>(fit.y));
        vec2_set(&scale,static_cast<float>(fit.scale),static_cast<float>(fit.scale));
        obs_sceneitem_set_alignment(item,OBS_ALIGN_LEFT|OBS_ALIGN_TOP);
        obs_sceneitem_set_pos(item,&pos);
        obs_sceneitem_set_scale(item,&scale);
        obs_sceneitem_set_locked(item,true);
    }
    const bool installed=item!=nullptr;
    if (source) obs_source_release(source);
    obs_source_release(sceneSource);
    m_pictureStatus->setText(installed?QStringLiteral("24時間放送画面を配置しました。情報取得を開始し、OBSプレビューを確認してください")
        :QStringLiteral("放送画面の配置に失敗しました"));
    if (installed) obs_frontend_save();
}

void KanachinInfoDock::updateOutputMonitor()
{
    const auto now=m_outputClock.elapsed();
    const bool active=obs_frontend_streaming_active();
    obs_output_t *output=active?obs_frontend_get_streaming_output():nullptr;
    if (!output || !obs_output_active(output)) {
        m_outputWasActive=false;
        m_outputLastSample=-1;
        m_outputStatus->setText(active?QStringLiteral("OBS送出：出力状態未確認"):QStringLiteral("OBS送出：停止中"));
    } else {
        const quint64 bytes=obs_output_get_total_bytes(output);
        const int dropped=obs_output_get_frames_dropped(output);
        const double kbps=m_outputWasActive?TvOutput::bitrateKbps(m_outputLastBytes,bytes,now-m_outputLastSample):-1;
        const QString rate=kbps>=0?QString::number(kbps,'f',0)+QStringLiteral(" kbps"):QStringLiteral("計測中");
        m_outputStatus->setText(QStringLiteral("OBS送出：%1｜ネットワーク落ちフレーム %2｜%3")
            .arg(rate).arg(dropped).arg(obs_output_reconnecting(output)?QStringLiteral("再接続中"):QStringLiteral("送出動作中")));
        m_outputWasActive=true;m_outputLastBytes=bytes;m_outputLastSample=now;
    }
    if (output) obs_output_release(output);
    if (m_ingestMonitor->isChecked() && now-m_ingestLastCheck>=5000) checkLocalIngest();
}

void KanachinInfoDock::checkLocalIngest()
{
    if (!m_ingestMonitor->isChecked() || m_ingestReply) return;
    m_ingestLastCheck=m_outputClock.elapsed();
    m_ingestBody.clear();
    m_ingestStatus->setText(QStringLiteral("MediaMTX：ローカル受信確認中"));
    QNetworkRequest req{QUrl(QStringLiteral("http://127.0.0.1:9997/v3/paths/list"))};
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    req.setTransferTimeout(3000);
    auto *reply=m_ingestNetwork->get(req);
    m_ingestReply=reply;
    connect(reply,&QNetworkReply::readyRead,this,[this,reply](){
        m_ingestBody.append(reply->read(32769-m_ingestBody.size()));
        if (m_ingestBody.size()>32768 || reply->bytesAvailable()>0) reply->abort();
    });
    connect(reply,&QNetworkReply::finished,this,[this,reply](){
        m_ingestReply=nullptr;
        if (m_ingestBody.size()<=32768) m_ingestBody.append(reply->read(32769-m_ingestBody.size()));
        const bool valid=reply->error()==QNetworkReply::NoError && reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()==200
            && m_ingestBody.size()<=32768 && reply->bytesAvailable()==0;
        const auto state=valid?TvOutput::parseLocalIngest(m_ingestBody,QDateTime::currentMSecsSinceEpoch()):TvOutput::Ingest::Unknown;
        reply->deleteLater();m_ingestBody.clear();
        if (!m_ingestMonitor->isChecked()) return;
        const auto label=state==TvOutput::Ingest::Receiving?QStringLiteral("MediaMTX：tv RTMP受信中（ローカル）"):
            state==TvOutput::Ingest::Offline?QStringLiteral("MediaMTX：tvへの送信なし"):QStringLiteral("MediaMTX：状態未取得（起動・設定を確認）");
        m_ingestStatus->setText(label);
    });
}

void KanachinInfoDock::exportStationSchedule()
{
    if (!m_stationExportEnabled || !m_stationExportEnabled->isChecked() || !m_stationExportPath) return;
    const QString path = m_stationExportPath->text();
    if (path.isEmpty()) { m_stationExportStatus->setText(QStringLiteral("保存先を指定してください")); return; }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (m_stationLastExport > 0 && now >= m_stationLastExport && now-m_stationLastExport < 30000) return;
    m_stationLastExport = now;
    QJsonArray schedule;
    qint64 cursor = now / 1000;
    for (int i=0; i<48; ++i) {
        const auto slot = BroadcastProgram::scheduledSlotAt(cursor);
        QString title;
        switch (slot.mode) {
        case BroadcastProgram::News: title=QStringLiteral("ニュース"); break;
        case BroadcastProgram::Weather: title=QStringLiteral("全国天気予報"); break;
        case BroadcastProgram::Ranking: title=QStringLiteral("AI配信情報・ランキング"); break;
        default: title=QStringLiteral("防災情報"); break;
        }
        schedule.append(QJsonObject{{QStringLiteral("title"),title},{QStringLiteral("from"),static_cast<qint64>(slot.from*1000)},
            {QStringLiteral("to"),static_cast<qint64>(slot.to*1000)},{QStringLiteral("kind"),QStringLiteral("normal")}});
        cursor=slot.to;
    }
    const QJsonObject payload{{QStringLiteral("title"),QStringLiteral("KANACHIN TV")},
        {QStringLiteral("schedule"),schedule},{QStringLiteral("generatedAt"),now},
        {QStringLiteral("scheduleSource"),QStringLiteral("obs-planned-clock")}};
    QSaveFile file(path);
    const QByteArray bytes=QJsonDocument(payload).toJson(QJsonDocument::Compact);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes)!=bytes.size() || !file.commit()) {
        m_stationExportStatus->setText(QStringLiteral("予定番組表の保存に失敗しました"));
        return;
    }
    m_stationExportStatus->setText(QStringLiteral("予定番組表を保存しました｜%1 JST").arg(QDateTime::fromMSecsSinceEpoch(now).toOffsetFromUtc(32400).toString(QStringLiteral("HH:mm:ss"))));
}

void KanachinInfoDock::startTvComments()
{
    const QString room = m_tvCommentRoom->text().trimmed();
    if (m_tvCommentSource->currentIndex()==1) {
        stopTvComments();
        if (!m_tvCommentEnabled->isChecked() || !liveInfoState().snapshot().streaming || !m_dataService->isRunning()) {
            m_tvCommentStatus->setText(QStringLiteral("配信中・情報取得中に公開表示を有効にしてください"));
            return;
        }
        m_webCommentActive=true;
        updateTvComments();
        return;
    }
    stopTvComments();
    if (!m_tvCommentEnabled->isChecked() || !liveInfoState().snapshot().streaming
        || !QRegularExpression(QStringLiteral("^lv[0-9]{5,15}$")).match(room).hasMatch()) {
        m_tvCommentStatus->setText(QStringLiteral("配信中に自分の番組IDを指定し、公開表示を有効化してください"));
        return;
    }
    m_tvCommentClient->disconnectFromLive();
    liveInfoState().setFlowCommentsEnabled(false);
    m_tvCommentScene.clear();
    m_tvCommentClient->connectToLive(room);
    updateTvComments();
}

void KanachinInfoDock::stopTvComments()
{
    m_webCommentActive=false;
    if (m_dataService) m_dataService->setWebCommentsEnabled(false);
    liveInfoState().setFlowCommentsEnabled(false);
    m_tvCommentScene.clear();
    if (m_tvCommentClient) m_tvCommentClient->disconnectFromLive();
    if (m_tvCommentStatus) m_tvCommentStatus->setText(QStringLiteral("コメント表示停止"));
}

bool KanachinInfoDock::ensureTvCommentOverlay()
{
    obs_source_t *sceneSource = obs_frontend_get_current_scene();
    if (!sceneSource) return false;
    obs_scene_t *scene = obs_scene_from_source(sceneSource);
    obs_video_info video{};
    if (!scene || !obs_get_video_info(&video) || !video.base_width || !video.base_height) {
        obs_source_release(sceneSource);
        return false;
    }
    const char *name = "KANACHIN TV - Flow Comments";
    obs_sceneitem_t *item = obs_scene_find_source(scene, name);
    if (item) {
        obs_source_t *source = obs_sceneitem_get_source(item);
        const bool usable = source && QString::fromUtf8(obs_source_get_id(source)) == QStringLiteral("kanachin_tv_flow_comments") && obs_sceneitem_visible(item);
        obs_source_release(sceneSource);
        return usable;
    }
    obs_source_t *source = obs_get_source_by_name(name);
    if (!source) source = obs_source_create("kanachin_tv_flow_comments", name, nullptr, nullptr);
    if (!source || QString::fromUtf8(obs_source_get_id(source)) != QStringLiteral("kanachin_tv_flow_comments")) {
        if (source) obs_source_release(source);
        obs_source_release(sceneSource);
        return false;
    }
    item = obs_scene_add(scene, source);
    if (item) {
        vec2 position, scale;
        vec2_set(&position, 0.0f, 0.0f);
        vec2_set(&scale, static_cast<float>(video.base_width)/1920.0f, static_cast<float>(video.base_height)/1080.0f);
        obs_sceneitem_set_alignment(item, OBS_ALIGN_LEFT | OBS_ALIGN_TOP);
        obs_sceneitem_set_pos(item, &position);
        obs_sceneitem_set_scale(item, &scale);
        obs_sceneitem_set_order(item, OBS_ORDER_MOVE_TOP);
    }
    const bool attached = item != nullptr;
    obs_source_release(source);
    obs_source_release(sceneSource);
    return attached;
}

void KanachinInfoDock::updateTvComments()
{
    if (!m_webCommentActive && (!m_tvCommentClient || m_tvCommentClient->liveId().isEmpty())) return;
    const auto state = liveInfoState().snapshot();
    const QString scene = currentSceneName();
    if (!m_tvCommentEnabled->isChecked() || !state.streaming || state.earthquake.level > 0
        || !state.earthquakeFeedHealthy || scene.isEmpty() || scene == m_emergencySceneSelector->currentData().toString()) {
        if (m_webCommentActive) m_dataService->setWebCommentsEnabled(false);
        liveInfoState().setFlowCommentsEnabled(false);
        m_tvCommentScene.clear();
        return;
    }
    if (scene != m_tvCommentScene) {
        if (m_webCommentActive) m_dataService->setWebCommentsEnabled(false);
        liveInfoState().setFlowCommentsEnabled(false);
        m_tvCommentScene.clear();
    }
    if (!ensureTvCommentOverlay()) {
        if (m_webCommentActive) m_dataService->setWebCommentsEnabled(false);
        liveInfoState().setFlowCommentsEnabled(false);
        m_tvCommentScene.clear();
        m_tvCommentStatus->setText(QStringLiteral("コメント表示ソースを配置できません"));
        return;
    }
    m_tvCommentScene = scene;
    liveInfoState().setFlowCommentsEnabled(true);
    if (m_webCommentActive) m_dataService->setWebCommentsEnabled(true);
}

QString KanachinInfoDock::currentSceneName() const
{
    obs_source_t *source = obs_frontend_get_current_scene();
    if (!source) return {};
    const QString name = QString::fromUtf8(obs_source_get_name(source));
    obs_source_release(source);
    return name;
}

void KanachinInfoDock::addCruiseScene()
{
    if (m_cruiseRunning || !m_cruiseRights->isChecked() || m_cruiseScenes->count() >= 30) {
        m_cruiseStatus->setText(QStringLiteral("停止中に許諾確認して追加してください（最大30件）"));
        return;
    }
    const QString scene = m_cruiseSceneSelector->currentData().toString();
    if (scene.isEmpty()) return;
    for (int i=0; i<m_cruiseScenes->count(); ++i)
        if (m_cruiseScenes->item(i)->data(Qt::UserRole).toString() == scene) return;
    auto *item = new QListWidgetItem(m_cruisePlatform->currentText() + QStringLiteral("｜") + scene, m_cruiseScenes);
    item->setData(Qt::UserRole, scene);
    m_cruiseRights->setChecked(false);
}

void KanachinInfoDock::startCruise()
{
    if (m_cruiseRunning) return;
    const auto state = liveInfoState().snapshot();
    const QString room = m_cruiseRoomEdit->text().trimmed();
    const QString emergency = m_emergencySceneSelector->currentData().toString();
    const QString previous = currentSceneName();
    if (!state.streaming || !m_dataService->isRunning() || !state.earthquakeFeedHealthy || state.earthquake.severe()
        || emergency.isEmpty() || previous.isEmpty()
        || !QRegularExpression(QStringLiteral("^lv[0-9]{5,15}$")).match(room).hasMatch()
        || m_cruiseScenes->count() < 2 || !m_nicoClient->liveId().isEmpty()) {
        m_cruiseStatus->setText(QStringLiteral("開始条件：OBS配信中・地震情報正常・防災シーン設定・許諾済み2件以上・自分の番組ID・通常ミラー停止"));
        return;
    }
    QStringList scenes;
    for (int i=0; i<m_cruiseScenes->count(); ++i) {
        const QString name = m_cruiseScenes->item(i)->data(Qt::UserRole).toString();
        if (name == previous || name == emergency) {
            m_cruiseStatus->setText(QStringLiteral("通常番組・防災シーンは巡回対象と分けてください"));
            return;
        }
        scenes.append(name);
    }
    stopVideoRequest();
    if (m_programScheduler.isRunning()) stopProgram();
    m_cruiseReturnScene = previous;
    m_cruiseEmergencyScene = emergency;
    m_cruisePlaylist = scenes;
    m_cruiseIndex = -1;
    m_cruiseClock.start();
    m_cruiseRunning = true;
    m_cruiseStart->setEnabled(false);
    m_cruiseStop->setEnabled(true);
    m_cruiseVoteClient->connectToLive(room);
    advanceCruise();
}

void KanachinInfoDock::stopCruise(bool restore)
{
    if (!m_cruiseRunning) return;
    m_cruiseRunning = false;
    m_cruiseVote.cancel();
    liveInfoState().setVideoVote({});
    m_cruiseVoteClient->disconnectFromLive();
    if (restore && !m_cruiseReturnScene.isEmpty()) applyScene(m_cruiseReturnScene);
    m_cruiseStart->setEnabled(true);
    m_cruiseStop->setEnabled(false);
    m_cruiseStatus->setText(QStringLiteral("クルーズ停止｜通常番組へ"));
    m_cruisePlaylist.clear();
    m_cruiseIndex = -1;
}

bool KanachinInfoDock::advanceCruise()
{
    m_cruiseVote.cancel();
    liveInfoState().setVideoVote({});
    m_cruiseRetried = false;
    m_cruiseIndex = CruisePolicy::nextIndex(m_cruiseIndex, static_cast<int>(m_cruisePlaylist.size()));
    if (m_cruiseIndex < 0 || !applyScene(m_cruisePlaylist.at(m_cruiseIndex))) {
        stopCruise();
        return false;
    }
    m_cruiseStayStart = m_cruiseClock.elapsed();
    return true;
}

void KanachinInfoDock::updateCruise()
{
    if (!m_cruiseRunning) return;
    const auto state = liveInfoState().snapshot();
    if (state.earthquake.severe()) {
        const QString emergency = m_cruiseEmergencyScene;
        stopCruise();
        applyScene(emergency);
        return;
    }
    if (!state.streaming || !state.earthquakeFeedHealthy || !m_dataService->isRunning()) {
        stopCruise();
        return;
    }
    if (m_cruiseIndex < 0 || currentSceneName() != m_cruisePlaylist.at(m_cruiseIndex)) {
        stopCruise(false); // Do not fight a manual scene change.
        return;
    }
    const qint64 now = m_cruiseClock.elapsed();
    const QString current = m_cruisePlaylist.at(m_cruiseIndex).left(80);
    if (!ensureVideoVoteOverlay(true)) {
        stopCruise();
        m_cruiseStatus->setText(QStringLiteral("クルーズ停止：投票画面を配置できません"));
        return;
    }
    if (!m_cruiseVote.active() && CruisePolicy::pollDue(now-m_cruiseStayStart)) {
        m_cruiseVote.begin(QString::number(QRandomGenerator::global()->bounded(100000, 1000000)), now);
    }
    if (m_cruiseVote.active() && m_cruiseVote.remaining(now) == 0) {
        const auto result = CruisePolicy::decide(m_cruiseVote.yes(), m_cruiseVote.no(), m_cruiseRetried);
        m_cruiseVote.cancel();
        if (result == CruisePolicy::Next) { advanceCruise(); return; }
        if (result == CruisePolicy::Retry) {
            m_cruiseRetried = true;
            m_cruiseVote.begin(QString::number(QRandomGenerator::global()->bounded(100000, 1000000)), now, 10);
        } else {
            m_cruiseRetried = false;
            m_cruiseStayStart = now;
        }
    }
    QString label;
    if (m_cruiseVote.active()) {
        label = QStringLiteral("LIVEクルーズ｜%1｜1 %2 継続 %3票／2 %2 次へ %4票｜残り%5秒")
            .arg(current, m_cruiseVote.code()).arg(m_cruiseVote.yes()).arg(m_cruiseVote.no()).arg(m_cruiseVote.remaining(now));
    } else {
        const int left = static_cast<int>(qMax<qint64>(0, (CruisePolicy::stayMs-(now-m_cruiseStayStart)+999)/1000));
        label = QStringLiteral("LIVEクルーズ｜%1｜滞在残り%2秒").arg(current).arg(left);
    }
    liveInfoState().setVideoVote(label);
    m_cruiseStatus->setText(label);
}

void KanachinInfoDock::startProgram()
{
	if (m_cruiseRunning) stopCruise();
	QVector<ProgramSlot> playlistEntries;
	for (int index = 0; index < m_programPlaylist->count(); ++index) {
		const QListWidgetItem *item = m_programPlaylist->item(index);
		playlistEntries.append({item->data(Qt::UserRole).toString(),
			      item->data(Qt::UserRole + 1).toInt()});
	}

	QString error;
	if (!m_programScheduler.start(playlistEntries, QDateTime::currentDateTime(), &error)) {
		m_programStatusLabel->setText(QStringLiteral("開始できません：%1").arg(error));
		return;
	}

	m_lastAppliedScene.clear();
	m_programTimer->start();
	m_programStartButton->setEnabled(false);
	m_programStopButton->setEnabled(true);
	// Existing bulletin history must not trigger a new scene interruption on start.
	updateProgramState();
	saveProgramSettings();
}

void KanachinInfoDock::stopProgram()
{
	m_programTimer->stop();
	m_programScheduler.stop();
	m_lastAppliedScene.clear();
	m_programStartButton->setEnabled(true);
	m_programStopButton->setEnabled(false);
	m_programStatusLabel->setText(QStringLiteral("番組ローテーション：停止中"));
}

bool KanachinInfoDock::applyScene(const QString &sceneName)
{
	const QByteArray encodedName = sceneName.toUtf8();
	obs_source_t *scene = obs_get_source_by_name(encodedName.constData());
	if (!scene)
		return false;
	if (!obs_source_is_scene(scene)) {
		obs_source_release(scene);
		return false;
	}
	obs_frontend_set_current_scene(scene);
	obs_source_release(scene);
	return true;
}

void KanachinInfoDock::updateProgramState()
{
	const ProgramScheduleState state =
		m_programScheduler.stateAt(QDateTime::currentDateTime());
	if (!state.valid)
		return;

	if (state.sceneName != m_lastAppliedScene) {
		if (!applyScene(state.sceneName)) {
			m_programStatusLabel->setText(
				QStringLiteral("OBSシーンが見つかりません：%1").arg(state.sceneName));
			return;
		}
		m_lastAppliedScene = state.sceneName;
	}

	const QString mode = state.emergency
		? QStringLiteral("速報割り込み中")
		: QStringLiteral("自動番組運転中");
	m_programStatusLabel->setText(
		QStringLiteral("%1｜%2｜次の切替まで %3 秒")
			.arg(mode, state.sceneName).arg(state.remainingSeconds));
}

void KanachinInfoDock::handleAlerts(const QStringList &items)
{
	bool newItem = false;
	for (const QString &item : items) {
		if (!m_seenAlertItems.contains(item)) {
			newItem = true;
			m_seenAlertItems.append(item);
		}
	}
	while (m_seenAlertItems.size() > 128)
		m_seenAlertItems.removeFirst();
	if (!m_alertBaselineEstablished) {
		m_alertBaselineEstablished = true;
	}
	if (!newItem)
		return;

	if (!m_programScheduler.isRunning())
		return;

	const QString emergencyScene = m_emergencySceneSelector->currentData().toString();
	if (emergencyScene.isEmpty()) {
		m_programStatusLabel->setText(
			QStringLiteral("気象庁速報を受信：速報テロップに表示中（割り込みシーン未設定）"));
		return;
	}

	QString error;
	const int durationSeconds = m_emergencyDurationSpin->value() * 60;
	if (!m_programScheduler.setEmergencyOverride(
		    emergencyScene, durationSeconds, QDateTime::currentDateTime(), &error)) {
		m_programStatusLabel->setText(QStringLiteral("速報割り込みを設定できません：%1").arg(error));
		return;
	}
	updateProgramState();
}

void KanachinInfoDock::updateEarthquakeSpeech()
{
    if (!m_earthquakeSpeechEnabled || !m_commentSpeech || !m_earthquakeSpeechStatus)
        return;
    const auto state = liveInfoState().snapshot();
    const auto &report = state.earthquake;
    const bool active = state.streaming && m_earthquakeSpeechEnabled->isChecked()
        && m_dataService && m_dataService->isRunning() && report.level > 0;
    if (!active) {
        if (m_earthquakeSpeechActive)
            m_commentSpeech->stop();
        m_earthquakeSpeechActive = false;
        m_earthquakeSpeechGate.reset();
        m_earthquakeSpeechStatus->setText(QStringLiteral("地震アナウンス待機中"));
        return;
    }
    if (!m_earthquakeSpeechActive)
        m_commentSpeech->stop();
    m_earthquakeSpeechActive = true;
    if (!state.earthquakeFeedHealthy) {
        m_earthquakeSpeechStatus->setText(QStringLiteral("地震情報の更新未確認：新規読み上げを保留"));
        return;
    }
    if (m_earthquakeSpeechGate.shouldAnnounce(report, true, QDateTime::currentMSecsSinceEpoch())) {
        const bool spoken = m_commentSpeech->speakPriority(earthquakeSpeechScript(report), CasterVoice::rate(CasterVoice::Disaster));
        m_earthquakeSpeechStatus->setText(spoken
            ? QStringLiteral("地震情報を優先読み上げ中（コメント音声を停止）")
            : QStringLiteral("地震音声を再生できません。音声設定を確認してください"));
    }
}

void KanachinInfoDock::setStreamingState(bool streaming)
{
	liveInfoState().setStreaming(streaming);
	if (!streaming) { m_dataService->setSharedPollEnabled(false); stopTvComments(); stopCruise(); cancelVideoVote(); }
    if (m_casterVoice) m_casterVoice->setEnabled(!streaming && !m_casterVoice->currentData().toString().isEmpty());
    if (m_casterPreview) m_casterPreview->setEnabled(!streaming && m_commentSpeech->hasJapaneseVoice());
    if (streaming && m_commentSpeech) m_commentSpeech->stop();
	updateEarthquakeSpeech();
	if (streaming && m_autoStartOnStreaming && m_autoStartOnStreaming->isChecked()) {
		if (m_dataService && !m_dataService->isRunning()) {
			applySettings();
			m_dataService->start();
			if (m_startButton)
				m_startButton->setEnabled(false);
			if (m_stopButton)
				m_stopButton->setEnabled(true);
			if (m_serviceStatusLabel)
				m_serviceStatusLabel->setText(QStringLiteral("状態：配信開始に合わせて自動取得中"));
		}
		if (!m_programScheduler.isRunning())
			startProgram();
	}
	if (!m_streamingLabel)
		return;

	m_streamingLabel->setText(
		streaming ? QStringLiteral("OBS配信状態：配信中")
			  : QStringLiteral("OBS配信状態：停止中"));
	m_streamingLabel->setStyleSheet(
		streaming ? "font-weight: 700; color: #16834a; border: none;"
			  : "font-weight: 600; border: none;");
}
