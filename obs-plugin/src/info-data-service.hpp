#pragma once

#include <QObject>
#include <QNetworkAccessManager>
#include <QTimer>
#include <QStringList>

#include <functional>
#include "live-info-state.hpp"
#include "web-comment-feed.hpp"
#include "shared-tv-poll.hpp"

class QUrl;

class InfoDataService final : public QObject {
	Q_OBJECT

public:
	explicit InfoDataService(QObject *parent = nullptr);

	void start();
	void stop();
	bool isRunning() const { return m_running; }
	void setWebCommentsEnabled(bool enabled);
	void setSharedPollEnabled(bool enabled);
	QString sharedPollText() const;
	void configure(const QString &areaCode, const QString &newsFeedUrl, const QString &rankingApiBaseUrl);

	QString areaCode() const { return m_areaCode; }
	QString newsFeedUrl() const { return m_newsFeedUrl; }
	QString rankingApiBaseUrl() const { return m_rankingApiBaseUrl; }

	static QString parseForecastPayload(const QByteArray &payload, const QString &areaCode);
	static QStringList parseRssPayload(const QByteArray &payload, int limit = 5);
	static QStringList parseJmaAtomPayload(const QByteArray &payload, int limit = 10);
	static QStringList parseRankingPayload(const QByteArray &payload, const QString &platform, int limit = 10);
	static QList<ReviewedArticle> parseReviewedArticles(const QByteArray &payload, qint64 now);
	static QStringList parseReviewedAiPayload(const QByteArray &payload, QList<ReviewedAiItem> *items = nullptr, qint64 *expiresAt = nullptr);

static QList<OfficialGiftStanding> parseOfficialGiftPayload(const QByteArray &payload, qint64 now, qint64 *expiry = nullptr);

    static EarthquakeReport parseEarthquakePayload(const QByteArray &payload, qint64 now);
    static QString parseRegionalForecast(const QByteArray &payload, const QString &areaCode);

signals:
    void earthquakeChanged(const QString &text, bool severe);
	void weatherChanged(const QString &text);
	void newsChanged(const QStringList &headlines);
	void alertsChanged(const QStringList &alerts);
	void nicoRankingChanged(const QStringList &entries);
	void kickRankingChanged(const QStringList &entries);
	void reviewedAiChanged(const QStringList &entries);
	void serviceStatusChanged(const QString &text);
	void webCommentsStatusChanged(const QString &text);
	void webCommentReceived(const QString &text);

private:
	using SuccessHandler = std::function<void(const QByteArray &)>;
	using FailureHandler = std::function<void(const QString &)>;

	void request(const QUrl &url, qsizetype maxBytes, SuccessHandler success, FailureHandler failure, bool sameOriginOnly = false);
	void refreshWeather();
	void refreshWebComments();
	void refreshSharedPoll();
	QTimer m_sharedPollTimer;
	SharedTvPoll m_sharedPoll;
	bool m_sharedPollEnabled = false;
	bool m_sharedPollPending = false;
	bool m_sharedPollHealthy = false;
	quint64 m_sharedPollGeneration = 0;
	WebCommentFeed m_webCommentFeed;
	QTimer m_webCommentsTimer;
	bool m_webCommentsEnabled = false;
	bool m_webCommentsPending = false;
	quint64 m_webCommentsGeneration = 0;
	void refreshNews();
	void refreshAlerts();
	void refreshRankings();
	void refreshReviewedAi();
	void clearReviewedAi();
	void refreshOfficialGifts();
    void refreshNationwideWeather();
    void refreshEarthquakes();
	void setStatus(const QString &text);

	QNetworkAccessManager m_network;
	QTimer m_weatherTimer;
	QTimer m_newsTimer;
	QTimer m_alertTimer;
	QTimer m_rankingTimer;
	QTimer m_reviewedAiTimer;
	QTimer m_officialGiftTimer;
    QTimer m_earthquakeTimer;
    bool m_earthquakePending = false;
    bool m_nationwidePending = false;
    quint64 m_disasterGeneration = 0;
	bool m_officialGiftPending = false;
	QTimer m_reviewedAiExpiryTimer;
	quint64 m_reviewedAiGeneration = 0;
	QString m_areaCode = QStringLiteral("270000");
	QString m_newsFeedUrl = QStringLiteral("https://www.nhk.or.jp/rss/news/cat0.xml");
	QString m_rankingApiBaseUrl = QStringLiteral("https://kanachin-app-collection.kanenao0224.workers.dev");
	QStringList m_lastNews;
	QStringList m_lastAlerts;
	QString m_lastWeather;
	QString m_status = QStringLiteral("停止中");
	QStringList m_lastNicoRanking;
	QStringList m_lastKickRanking;
	QStringList m_lastReviewedAi;
	bool m_running = false;
	bool m_weatherPending = false;
	bool m_newsPending = false;
	bool m_alertsPending = false;
	bool m_nicoRankingPending = false;
	bool m_kickRankingPending = false;
	bool m_reviewedAiPending = false;
};
