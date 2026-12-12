#include "info-dock.hpp"

#include <QDateTime>
#include <QFrame>
#include <QLabel>
#include <QTimer>
#include <QStringList>
#include <QVBoxLayout>

KanachinInfoDock::KanachinInfoDock(QWidget *parent) : QWidget(parent)
{
	setMinimumWidth(320);
	setWindowTitle(QStringLiteral("KANACHIN LIVE INFO"));

	auto *root = new QVBoxLayout(this);
	root->setContentsMargins(16, 16, 16, 16);
	root->setSpacing(12);

	auto *title = new QLabel(QStringLiteral("KANACHIN LIVE INFO"), this);
	title->setStyleSheet(
		"font-size: 20px; font-weight: 800; color: #1677c8; padding-bottom: 4px;");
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

	auto *nextTitle = new QLabel(QStringLiteral("開発ロードマップ"), this);
	nextTitle->setStyleSheet("font-size: 14px; font-weight: 700;");
	root->addWidget(nextTitle);

	const QStringList roadmap = {
		QStringLiteral("・ニコニコ生放送の映像ミラー"),
		QStringLiteral("・リアルタイムコメント表示"),
		QStringLiteral("・天気／ニュース／地震・気象速報"),
		QStringLiteral("・ニコニコ／Kick配信者情報とAIニュース"),
		QStringLiteral("・24時間自動番組進行と障害復旧"),
	};

	for (const QString &item : roadmap) {
		auto *label = new QLabel(item, this);
		label->setWordWrap(true);
		label->setStyleSheet("font-size: 12px; padding: 3px 0;");
		root->addWidget(label);
	}

	auto *notice = new QLabel(
		QStringLiteral("現在はネイティブプラグインの基盤段階です。"
			       "データ取得・映像・コメントソースは次の開発工程で実装します。"),
		this);
	notice->setWordWrap(true);
	notice->setStyleSheet(
		"color: #8a5a12; background: #fff4dc; border-radius: 6px; "
		"padding: 9px; font-size: 11px;");
	root->addWidget(notice);
	root->addStretch(1);

	auto *timer = new QTimer(this);
	connect(timer, &QTimer::timeout, this, [this]() {
		m_clockLabel->setText(
			QDateTime::currentDateTime().toString(QStringLiteral("yyyy/MM/dd HH:mm:ss")));
	});
	timer->start(1000);
	m_clockLabel->setText(
		QDateTime::currentDateTime().toString(QStringLiteral("yyyy/MM/dd HH:mm:ss")));
}

void KanachinInfoDock::setStreamingState(bool streaming)
{
	if (!m_streamingLabel)
		return;

	m_streamingLabel->setText(
		streaming ? QStringLiteral("OBS配信状態：配信中")
			  : QStringLiteral("OBS配信状態：停止中"));
	m_streamingLabel->setStyleSheet(
		streaming ? "font-weight: 700; color: #16834a; border: none;"
			  : "font-weight: 600; border: none;");
}
