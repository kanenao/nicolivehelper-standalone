#include "live-info-state.hpp"

#include <QMutexLocker>
#include <QDateTime>

void LiveInfoState::setWeather(const QString &value)
{
	QMutexLocker lock(&m_mutex);
	m_state.weather = value;
}

void LiveInfoState::setAlerts(const QStringList &value)
{
	QMutexLocker lock(&m_mutex);
	m_state.alerts = value;
}

void LiveInfoState::setNews(const QStringList &value)
{
	QMutexLocker lock(&m_mutex);
	m_state.news = value;
}

void LiveInfoState::setNicoRanking(const QStringList &value)
{
	QMutexLocker lock(&m_mutex);
	m_state.nicoRanking = value;
}

void LiveInfoState::setKickRanking(const QStringList &value)
{
	QMutexLocker lock(&m_mutex);
	m_state.kickRanking = value;
}

void LiveInfoState::setReviewedAi(const QStringList &value, const QList<ReviewedAiItem> &items, qint64 expiresAt)
{
	QMutexLocker lock(&m_mutex);
	m_state.reviewedAi = value;
	m_state.reviewedAiItems = items;
	m_state.reviewedAiExpiresAt = expiresAt;
}

void LiveInfoState::setOfficialGifts(const QList<OfficialGiftStanding> &items, qint64 expiresAt)
{
    QMutexLocker lock(&m_mutex);
    m_state.officialGifts = items;
    m_state.officialGiftsExpiresAt = expiresAt;
}

void LiveInfoState::setComments(const QStringList &value)
{
	QMutexLocker lock(&m_mutex);
	m_state.comments = value;
}

void LiveInfoState::setServiceStatus(const QString &value)
{
	QMutexLocker lock(&m_mutex);
	m_state.serviceStatus = value;
}

void LiveInfoState::setStreaming(bool value)
{
	QMutexLocker lock(&m_mutex);
	m_state.streaming = value;
}

LiveInfoSnapshot LiveInfoState::snapshot() const
{
	QMutexLocker lock(&m_mutex);
	auto result = m_state;
	if (result.reviewedAiExpiresAt <= QDateTime::currentMSecsSinceEpoch()) {
		result.reviewedAi.clear();
		result.reviewedAiItems.clear();
	}
	if (result.officialGiftsExpiresAt <= QDateTime::currentMSecsSinceEpoch())
		result.officialGifts.clear();
	return result;
}

LiveInfoState &liveInfoState()
{
	static LiveInfoState state;
	return state;
}
