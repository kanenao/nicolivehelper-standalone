#pragma once

#include <QMutex>
#include <QString>
#include <QStringList>

struct LiveInfoSnapshot {
	QString weather;
	QString serviceStatus;
	QStringList alerts;
	QStringList news;
	QStringList nicoRanking;
	QStringList kickRanking;
	QStringList reviewedAi;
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
	void setReviewedAi(const QStringList &value);
	void setComments(const QStringList &value);
	void setServiceStatus(const QString &value);
	void setStreaming(bool value);
	LiveInfoSnapshot snapshot() const;

private:
	mutable QMutex m_mutex;
	LiveInfoSnapshot m_state;
};

LiveInfoState &liveInfoState();
