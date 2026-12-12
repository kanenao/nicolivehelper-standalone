#pragma once
#include <QString>
namespace CasterVoice {
enum Profile { News = 0, Disaster = 1, Sports = 2 };
constexpr int rate(Profile profile) { return profile == Disaster ? -2 : profile == Sports ? 1 : -1; }
inline QString intensityReading(const QString &value)
{
    if (value == QStringLiteral("5弱")) return QStringLiteral("5じゃく");
    if (value == QStringLiteral("5強")) return QStringLiteral("5きょう");
    if (value == QStringLiteral("6弱")) return QStringLiteral("6じゃく");
    if (value == QStringLiteral("6強")) return QStringLiteral("6きょう");
    return value;
}
inline QString sample(Profile profile)
{
    switch (profile) {
    case Disaster: return QStringLiteral("音声試験です。これは訓練用のアナウンスです。地震情報をお伝えします。最大震度、5じゃく。揺れを感じた地域では、身の安全を確保してください。以上、訓練でした。");
    case Sports: return QStringLiteral("音声試験です。公式ギフトイベントの実況です。テスト配信者が、3位から2位に上昇しました。ポイント差は、500ポイントです。以上、架空の実況でした。");
    default: return QStringLiteral("音声試験です。カナチン、ニュース・アンド・ウェザーです。ここからは、全国の天気をお伝えします。以上、音声試験でした。");
    }
}
}
