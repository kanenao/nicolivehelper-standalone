#pragma once
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QString>
#include <QtGlobal>

struct SharedTvPoll {
    QString id, phase, outcome;
    qint64 observedAt = 0, openedAt = 0, closesAt = 0;
    int yes = 0, no = 0;
    static bool parse(const QByteArray &payload, qint64 now, SharedTvPoll &out)
    {
        out = {};
        QJsonParseError error;
        const auto doc = QJsonDocument::fromJson(payload, &error);
        const auto root = doc.object();
        const auto observed = root.value("observedAt").toInteger(-1);
        if (error.error != QJsonParseError::NoError || !doc.isObject() || root.value("schema").toInteger(-1)!=1
            || root.value("status").toString()!=QStringLiteral("ok") || observed<=0
            || observed>now+2000 || now-observed>=7000) return false;
        if (root.value("poll").isNull()) return true;
        if (!root.value("poll").isObject()) return false;
        const auto row=root.value("poll").toObject();
        const QString id=row.value("id").toString(), phase=row.value("phase").toString();
        static const QRegularExpression uuid(QStringLiteral("^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$"));
        const auto opened=row.value("openedAt").toInteger(-1), closes=row.value("closesAt").toInteger(-1);
        const auto yes=row.value("yes").toInteger(-1), no=row.value("no").toInteger(-1);
        if (!uuid.match(id).hasMatch() || opened<=0 || opened>observed || closes-opened!=20000
            || observed>=closes+15000 || now>=closes+15000 || yes<0 || yes>10000 || no<0 || no>10000 || yes+no>10000) return false;
        QString outcome;
        if (phase==QStringLiteral("closed")) {
            if (observed<closes) return false;
            outcome=yes+no==0?QStringLiteral("no-votes"):yes==no?QStringLiteral("tie"):yes>no?QStringLiteral("continue"):QStringLiteral("next");
            if (row.value("outcome").toString()!=outcome) return false;
        } else if (phase==QStringLiteral("open") || phase==QStringLiteral("cancelled")) {
            if (!row.value("outcome").isNull() || (phase==QStringLiteral("open") && observed>=closes)) return false;
        } else return false;
        out={id,phase,outcome,observed,opened,closes,static_cast<int>(yes),static_cast<int>(no)};
        return true;
    }
    QString display(qint64 now) const
    {
        if (id.isEmpty()) return QStringLiteral("共通アンケート｜待機中");
        if (now<observedAt-2000 || now-observedAt>=7000 || now>=closesAt+15000) return QStringLiteral("共通アンケート｜更新待ち");
        QString status;
        if (phase==QStringLiteral("cancelled")) status=QStringLiteral("中止");
        else if (phase==QStringLiteral("open")) status=now<closesAt
            ?QStringLiteral("残り %1秒").arg((closesAt-now+999)/1000):QStringLiteral("締切・結果確認中");
        else if (outcome==QStringLiteral("continue")) status=QStringLiteral("継続多数");
        else if (outcome==QStringLiteral("next")) status=QStringLiteral("次へ多数");
        else if (outcome==QStringLiteral("tie")) status=QStringLiteral("同票");
        else status=QStringLiteral("無投票");
        return QStringLiteral("共通アンケート｜%1\nこのまま見る %2票／次へ %3票").arg(status).arg(yes).arg(no);
    }
};
