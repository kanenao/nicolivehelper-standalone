#include "live-info-state.hpp"

#include <QMutexLocker>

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

void LiveInfoState::setReviewedAi(const QStringList &value)
{
	QMutexLocker lock(&m_mutex);
	m_state.reviewedAi = value;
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
	return m_state;
}

LiveInfoState &liveInfoState()
{
	static LiveInfoState state;
	return state;
}
