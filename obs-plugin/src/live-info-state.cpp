#include "live-info-state.hpp"

#include <QMutexLocker>
#include <QDateTime>

QString EarthquakeReport::text() const
{
    const QString time = QDateTime::fromMSecsSinceEpoch(occurredAt).toOffsetFromUtc(9 * 60 * 60).toString(QStringLiteral("MM/dd HH:mm"));
    return QStringLiteral("%1頃｜%2｜最大震度 %3%4").arg(time, region.isEmpty() ? QStringLiteral("震源未発表") : region, intensity,
        magnitude.isEmpty() ? QString() : QStringLiteral("｜M %1").arg(magnitude));
}

void LiveInfoState::setNationwideWeather(const QStringList &value)
{
    QMutexLocker lock(&m_mutex);
    m_state.nationwideWeather = value;
}
void LiveInfoState::setEarthquake(const EarthquakeReport &value, bool healthy)
{
    QMutexLocker lock(&m_mutex);
    m_state.earthquake = value;
    m_state.earthquakeFeedHealthy = healthy;
	if (value.level > 0 || !healthy) m_flowComments.clear();
}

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

void LiveInfoState::setReviewedAi(const QStringList &value, const QList<ReviewedAiItem> &items, qint64 expiresAt, const QList<ReviewedArticle> &articles)
{
	QMutexLocker lock(&m_mutex);
	m_state.reviewedAi = value;
	m_state.reviewedAiItems = items;
	m_state.reviewedArticles = articles;
	m_state.reviewedAiExpiresAt = expiresAt;
}

void LiveInfoState::setOfficialGifts(const QList<OfficialGiftStanding> &items, qint64 expiresAt)
{
    QMutexLocker lock(&m_mutex);
    m_state.officialGifts = items;
    m_state.officialGiftsExpiresAt = expiresAt;
}

void LiveInfoState::setVideoVote(const QString &value, qint64 expiresAt)
{
    QMutexLocker lock(&m_mutex);
    m_state.videoVote = value;
	m_state.videoVoteExpiresAt = expiresAt;
}

void LiveInfoState::setFlowCommentsEnabled(bool enabled)
{
    QMutexLocker lock(&m_mutex);
    m_flowCommentsEnabled = enabled;
    if (!enabled) m_flowComments.clear();
}

void LiveInfoState::appendFlowComment(const QString &text)
{
    QMutexLocker lock(&m_mutex);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const auto &quake = m_state.earthquake;
    const qint64 ttl = quake.severe() ? 900000 : 300000;
    if (!m_flowCommentsEnabled || !m_state.streaming || !m_state.earthquakeFeedHealthy || (quake.level > 0 && quake.reportedAt > 0 && now-quake.reportedAt < ttl)) return;
    m_flowComments.append(text, now);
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
	if (!value) { m_flowCommentsEnabled = false; m_flowComments.clear(); }
}

LiveInfoSnapshot LiveInfoState::snapshot() const
{
	QMutexLocker lock(&m_mutex);
	auto result = m_state;
	if (result.reviewedAiExpiresAt <= QDateTime::currentMSecsSinceEpoch()) {
		result.reviewedAi.clear();
		result.reviewedAiItems.clear();
		result.reviewedArticles.clear();
	}
	if (result.officialGiftsExpiresAt <= QDateTime::currentMSecsSinceEpoch())
		result.officialGifts.clear();
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	if (!result.streaming || (result.videoVoteExpiresAt > 0 && result.videoVoteExpiresAt <= now)) result.videoVote.clear();
    const qint64 duration = result.earthquake.severe() ? 15 * 60 * 1000 : 5 * 60 * 1000;
    if (result.earthquake.reportedAt <= 0 || now < result.earthquake.reportedAt ||
        now - result.earthquake.reportedAt >= duration)
        result.earthquake = {};
    if (result.streaming && m_flowCommentsEnabled && result.earthquakeFeedHealthy && result.earthquake.level == 0)
        result.flowComments = m_flowComments.visible(now);
    return result;
}

LiveInfoState &liveInfoState()
{
	static LiveInfoState state;
	return state;
}
