#pragma once
#include <QString>
#include <QList>
#include <QRegularExpression>
#include <array>
#include <QtGlobal>

struct FlowComment {
    QString text;
    int lane = 0;
    qint64 at = 0;
};

class FlowComments {
public:
    static constexpr int LaneCount = 8;
    static constexpr qint64 Lifetime = 7000;
    static constexpr qint64 Spacing = 3000;
    static constexpr int Speed = 480;
    static constexpr int MaxWidth = 1280;
    static_assert(Spacing * Speed / 1000 > MaxWidth + 32, "comment lanes must not overlap");
    void clear() { m_rows.clear(); m_free.fill(0); m_last = 0; }
    bool append(QString text, qint64 now) {
        if (now <= 0) return false;
        if (now < m_last) clear();
        m_last = now;
        text.replace(QRegularExpression(QStringLiteral("[\\x00-\\x1f\\x7f-\\x9f\\x{202a}-\\x{202e}\\x{2066}-\\x{2069}]")), QStringLiteral(" "));
        text = text.simplified();
        if (text.contains(QRegularExpression(QStringLiteral("(?:https?://|www\\.)"), QRegularExpression::CaseInsensitiveOption))) return false;
        if (text.isEmpty() || QRegularExpression(QStringLiteral("^[12] [0-9]{6}$")).match(text).hasMatch()) return false;
        if (text.size() > 80) {
            text = text.left(80);
            if (text.back().isHighSurrogate()) text.chop(1);
            text += QChar(0x2026);
        }
        while (!m_rows.isEmpty() && now - m_rows.first().at >= Lifetime) m_rows.removeFirst();
        for (int i=0; i<LaneCount; ++i) {
            if (m_free[static_cast<size_t>(i)] > now) continue;
            m_free[static_cast<size_t>(i)] = now + Spacing;
            m_rows.append({text,i,now});
            return true;
        }
        return false; // bounded display, never queue a flood for delayed replay
    }
    QList<FlowComment> visible(qint64 now) const {
        QList<FlowComment> result;
        for (const auto &row : m_rows)
            if (now >= row.at && now-row.at < Lifetime) result.append(row);
        return result;
    }
private:
    QList<FlowComment> m_rows;
    std::array<qint64,LaneCount> m_free{};
    qint64 m_last = 0;
};
