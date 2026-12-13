#pragma once

#include <QMutex>
#include <QString>
#include <QStringList>
#include <QList>
#include "flow-comments.hpp"

struct ReviewedAiItem {
	QString platform;
	QString title;
	QString summary;
	QString reason;
	QString scope;
};

struct ReviewedArticle {
    QString platform;
    QString sessionKey;
    QString kind;
    QString category;
    QString headline;
    QString body;
    QString evidence;
    qint64 approvedAt = 0;
    qint64 expiresAt = 0;
};

struct OfficialGiftStanding {
    QString key;
    QString event;
    QString userId;
    QString name;
    int rank = 0;
    qint64 points = 0;
    int previousRank = 0;
    qint64 previousPoints = -1;
    qint64 observedAt = 0;
    qint64 priorAt = 0;
};

struct EarthquakeReport {
    QString eventId;
    QString region;
    QString intensity;
    QString magnitude;
    qint64 occurredAt = 0;
    qint64 reportedAt = 0;
    int level = 0;
    bool severe() const { return level >= 5; }
    QString text() const;
};

struct LiveInfoSnapshot {
	QString weather;
	QStringList nationwideWeather;
	EarthquakeReport earthquake;
	bool earthquakeFeedHealthy = false;
	QString serviceStatus;
	QStringList alerts;
	QStringList news;
	QStringList nicoRanking;
	QStringList kickRanking;
	QStringList reviewedAi;
	QList<ReviewedAiItem> reviewedAiItems;
	QList<ReviewedArticle> reviewedArticles;
	qint64 reviewedAiExpiresAt = 0;
	QList<OfficialGiftStanding> officialGifts;
	qint64 officialGiftsExpiresAt = 0;
	QStringList comments;
	QList<FlowComment> flowComments;
	QString videoVote;
	qint64 videoVoteExpiresAt = 0;
	bool streaming = false;
};

class LiveInfoState final {
public:
	void setWeather(const QString &value);
	void setNationwideWeather(const QStringList &value);
	void setEarthquake(const EarthquakeReport &value, bool healthy);
	void setAlerts(const QStringList &value);
	void setNews(const QStringList &value);
	void setNicoRanking(const QStringList &value);
	void setKickRanking(const QStringList &value);
	void setReviewedAi(const QStringList &value, const QList<ReviewedAiItem> &items = {}, qint64 expiresAt = 0, const QList<ReviewedArticle> &articles = {});
	void setOfficialGifts(const QList<OfficialGiftStanding> &items, qint64 expiresAt = 0);
	void setVideoVote(const QString &value, qint64 expiresAt = 0);
	void setFlowCommentsEnabled(bool enabled);
	void appendFlowComment(const QString &text);
	void setComments(const QStringList &value);
	void setServiceStatus(const QString &value);
	void setStreaming(bool value);
	LiveInfoSnapshot snapshot() const;

private:
	mutable QMutex m_mutex;
	LiveInfoSnapshot m_state;
	FlowComments m_flowComments;
	bool m_flowCommentsEnabled = false;
};

LiveInfoState &liveInfoState();
