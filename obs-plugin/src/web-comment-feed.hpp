#pragma once
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <QHash>
#include <QList>

struct ApprovedWebComment { QString id; QString text; qint64 approvedAt = 0; };

class WebCommentFeed {
public:
    static bool parse(const QByteArray &payload, qint64 now, QList<ApprovedWebComment> &out)
    {
        out.clear();
        QJsonParseError error;
        const auto doc = QJsonDocument::fromJson(payload, &error);
        const auto root = doc.object();
        const auto observed = root.value("observedAt").toInteger(-1);
        if (error.error != QJsonParseError::NoError || !doc.isObject()
            || root.value("schema").toInteger(-1) != 1 || root.value("status").toString() != QStringLiteral("ok")
            || observed <= 0 || observed > now + 2000 || now - observed >= 10000 || !root.value("items").isArray()) return false;
        const auto items = root.value("items").toArray();
        if (items.size() > 50) return false;
        static const QRegularExpression uuid(QStringLiteral("^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$"));
        static const QRegularExpression forbidden(QStringLiteral("[\\x00-\\x1f\\x7f-\\x9f\\x{202a}-\\x{202e}\\x{2066}-\\x{2069}<>]|https?://|www\\."), QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression vote(QStringLiteral("^[12] [0-9]{6}$"));
        QSet<QString> ids;
        for (const auto &item : items) {
            const auto row = item.toObject();
            const auto id = row.value("id").toString(), text = row.value("text").toString();
            const auto at = row.value("approvedAt").toInteger(-1);
            if (!uuid.match(id).hasMatch() || ids.contains(id) || text.isEmpty() || text.size()>80
                || text != text.simplified() || forbidden.match(text).hasMatch() || vote.match(text).hasMatch()
                || at <= 0 || at > observed || observed-at > 20000) return false;
            ids.insert(id);
            if (at <= now+2000 && now-at <= 10000) out.append({id,text,at});
        }
        return true;
    }
    QStringList accept(const QList<ApprovedWebComment> &items, qint64 now)
    {
        for (auto it = m_seen.begin(); it != m_seen.end();) {
            if (now-it.value()>60000) it=m_seen.erase(it); else ++it;
        }
        QStringList result;
        for (const auto &row : items) {
            if (m_seen.contains(row.id)) continue;
            if (m_seen.size() >= 3000) continue;
            m_seen.insert(row.id,now);
            if (m_baseline && result.size()<3) result.append(row.text);
        }
        m_baseline=true;
        return result;
    }
    void reset() { m_seen.clear(); m_baseline=false; }
private:
    QHash<QString,qint64> m_seen;
    bool m_baseline=false;
};
