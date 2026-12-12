#pragma once

#include <QMutex>
#include <QString>
#include <QStringList>
#include <QList>

struct ReviewedAiItem {
	QString platform;
	QString title;
	QString summary;
	QString reason;
	QString scope;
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

struct LiveInfoSnapshot {
	QString weather;
	QString serviceStatus;
	QStringList alerts;
	QStringList news;
	QStringList nicoRanking;
	QStringList kickRanking;
	QStringList reviewedAi;
	QList<ReviewedAiItem> reviewedAiItems;
	qint64 reviewedAiExpiresAt = 0;
	QList<OfficialGiftStanding> officialGifts;
	qint64 officialGiftsExpiresAt = 0;
	QStringList comments;
	bool streaming = false;
};

class LiveInfoState final {
public:
	void setWeather(const QString &value);
	void setAlerts(const QStringList &value);
	void setNews(const QStringList &value);
	void setNicoRanking(const QStringList &value);
	void setKickRanking(const QStringList &value);
	void setReviewedAi(const QStringList &value, const QList<ReviewedAiItem> &items = {}, qint64 expiresAt = 0);
	void setOfficialGifts(const QList<OfficialGiftStanding> &items, qint64 expiresAt = 0);
	void setComments(const QStringList &value);
	void setServiceStatus(const QString &value);
	void setStreaming(bool value);
	LiveInfoSnapshot snapshot() const;

private:
	mutable QMutex m_mutex;
	LiveInfoSnapshot m_state;
};

LiveInfoState &liveInfoState();
