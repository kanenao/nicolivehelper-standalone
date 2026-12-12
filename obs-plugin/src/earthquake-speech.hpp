#pragma once
#include "live-info-state.hpp"
#include "caster-voice.hpp"
#include <QDateTime>

inline QString earthquakeSpeechScript(const EarthquakeReport &report)
{
    if (report.level < 1 || report.level > 9 || report.intensity.isEmpty() || report.occurredAt <= 0)
        return {};
    const QString time = QDateTime::fromMSecsSinceEpoch(report.occurredAt)
        .toOffsetFromUtc(9 * 60 * 60).toString(QStringLiteral("M月d日 H時mm分"));
    QString text = QStringLiteral("地震情報です。気象庁の発表によりますと、%1ごろ、地震がありました。最大震度、%2。")
        .arg(time, CasterVoice::intensityReading(report.intensity));
    if (!report.region.isEmpty())
        text += QStringLiteral("震源は%1です。").arg(report.region);
    if (!report.magnitude.isEmpty())
        text += QStringLiteral("マグニチュードは%1です。").arg(report.magnitude);
    if (report.level >= 4)
        text += QStringLiteral("揺れを感じた地域では身の安全を確保してください。");
    text += QStringLiteral("気象庁や自治体の最新情報をご確認ください。");
    return text;
}

// An identical report is announced once; severe reports repeat at most once
// every two minutes while the feed is healthy and the report remains current.
class EarthquakeSpeechGate {
public:
    bool shouldAnnounce(const EarthquakeReport &report, bool healthy, qint64 now)
    {
        if (!healthy || report.level <= 0 || report.eventId.isEmpty() ||
            report.reportedAt <= 0 || report.reportedAt > now ||
            now - report.reportedAt >= (report.severe() ? 15 : 5) * 60000)
            return false;
        const QString key = report.eventId + QLatin1Char('|') + report.intensity
            + QLatin1Char('|') + report.region + QLatin1Char('|') + report.magnitude;
        if (key == m_key && (!report.severe() || now - m_last < 120000))
            return false;
        m_key = key;
        m_last = now;
        return true;
    }
    void reset() { m_key.clear(); m_last = 0; }
private:
    QString m_key;
    qint64 m_last = 0;
};
