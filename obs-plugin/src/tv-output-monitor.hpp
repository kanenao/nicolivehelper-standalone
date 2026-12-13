#pragma once
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QtGlobal>
#include <algorithm>

namespace TvOutput {
enum class Ingest { Unknown, Offline, Receiving };
inline Ingest parseLocalIngest(const QByteArray &payload, qint64 now)
{
    QJsonParseError error;
    const auto doc=QJsonDocument::fromJson(payload,&error);
    const auto root=doc.object();
    const auto count=root.value("itemCount").toInteger(-1), pages=root.value("pageCount").toInteger(-1);
    if (error.error!=QJsonParseError::NoError || !doc.isObject() || count<0 || count>100 || pages<0 || pages>1 || !root.value("items").isArray()) return Ingest::Unknown;
    const auto rows=root.value("items").toArray();
    if (rows.size()!=count) return Ingest::Unknown;
    QJsonObject tv;
    for (const auto &v:rows) {
        if (!v.isObject()) return Ingest::Unknown;
        const auto row=v.toObject();
        if (row.value("name").toString()!=QStringLiteral("tv")) continue;
        if (!tv.isEmpty()) return Ingest::Unknown;
        tv=row;
    }
    if (tv.isEmpty()) return Ingest::Offline;
    if (!tv.value("online").isBool()) return Ingest::Unknown;
    if (!tv.value("online").toBool()) return Ingest::Offline;
    const auto started=QDateTime::fromString(tv.value("onlineTime").toString(),Qt::ISODateWithMs);
    if (!tv.value("available").isBool() || !tv.value("available").toBool()
        || tv.value("source").toObject().value("type").toString()!=QStringLiteral("rtmpConn")
        || !started.isValid() || started.toMSecsSinceEpoch()<=0 || started.toMSecsSinceEpoch()>now) return Ingest::Unknown;
    return Ingest::Receiving;
}
struct Layout { double scale=0,x=0,y=0; };
inline Layout fit(unsigned width,unsigned height)
{
    if (!width || !height) return {};
    const double scale=std::min(width/1920.0,height/1080.0);
    return {scale,(width-1920*scale)/2,(height-1080*scale)/2};
}
inline double bitrateKbps(quint64 before,quint64 after,qint64 elapsedMs)
{
    if (after<before || elapsedMs<500 || elapsedMs>10000) return -1;
    return (static_cast<double>(after-before)*8.0)/elapsedMs;
}
}
