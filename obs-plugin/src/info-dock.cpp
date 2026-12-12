#include "info-dock.hpp"

#include "info-data-service.hpp"
#include "live-info-state.hpp"

#include <QDateTime>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QStringList>
#include <QTimer>
#include <QVBoxLayout>

namespace {
QLabel *makeSectionLabel(const QString &text, QWidget *parent)
{
	auto *label = new QLabel(text, parent);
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

	auto *root = new QVBoxLayout(this);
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
	auto *aiReviewBox = makeSection(QStringLiteral("AI番組レビュー｜人間確認済み"), this, &aiReviewLayout);
	m_reviewedAiLabel = makeSectionLabel(QStringLiteral("現在、有効な確認済みAIレビューはありません"), aiReviewBox);
	aiReviewLayout->addWidget(m_reviewedAiLabel);
	root->addWidget(aiReviewBox);

	auto *notice = new QLabel(
		QStringLiteral("天気・気象庁速報・ニュース・ニコニコ/Kickランキング・確認済みAIレビューを取得して表示します。"
			       "映像番組ソース化、24時間ローテーション、映像ミラー、コメント表示は次の工程です。"),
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
	m_dataService->configure(m_areaCodeEdit->text(), m_newsFeedEdit->text(),
				 m_rankingApiEdit->text());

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
	connect(clockTimer, &QTimer::timeout, this, [this]() {
		m_clockLabel->setText(
			QDateTime::currentDateTimeUtc().toOffsetFromUtc(9 * 60 * 60).toString(QStringLiteral("yyyy/MM/dd HH:mm:ss")));
	});
	clockTimer->start(1000);
	m_clockLabel->setText(
		QDateTime::currentDateTimeUtc().toOffsetFromUtc(9 * 60 * 60)
			.toString(QStringLiteral("yyyy/MM/dd HH:mm:ss")));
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

void KanachinInfoDock::setStreamingState(bool streaming)
{
	liveInfoState().setStreaming(streaming);
	if (!m_streamingLabel)
		return;

	m_streamingLabel->setText(
		streaming ? QStringLiteral("OBS配信状態：配信中")
			  : QStringLiteral("OBS配信状態：停止中"));
	m_streamingLabel->setStyleSheet(
		streaming ? "font-weight: 700; color: #16834a; border: none;"
			  : "font-weight: 600; border: none;");
}
