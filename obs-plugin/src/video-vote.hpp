#pragma once
#include <QHash>
#include <QString>
#include <QtGlobal>
class VideoVote {
public:
    enum Result { Pending, Continue, Skip };
    void begin(const QString &code, qint64 now, int seconds = 20) { m_code=code; m_end=now+qBound(5, seconds, 60)*1000; m_votes.clear(); }
    void cancel() { m_code.clear(); m_end=0; m_votes.clear(); }
    bool active() const { return !m_code.isEmpty(); }
    QString code() const { return m_code; }
    int remaining(qint64 now) const { return static_cast<int>(qMax<qint64>(qint64(0),(m_end-now+999)/1000)); }
    bool vote(const QString &user, const QString &message, qint64 now) {
        if (!active() || now>=m_end || user.isEmpty() || user.size()>256 || m_votes.contains(user) || m_votes.size()>=10000) return false;
        const QString content=message.trimmed();
        if (content==QStringLiteral("1 ")+m_code) m_votes.insert(user,1);
        else if (content==QStringLiteral("2 ")+m_code) m_votes.insert(user,2);
        else return false;
        return true;
    }
    int yes() const { return static_cast<int>(m_votes.values().count(1)); }
    int no() const { return static_cast<int>(m_votes.values().count(2)); }
    Result result(qint64 now) const { return !active()||now<m_end ? Pending : no()>yes()?Skip:Continue; }
private:
    QString m_code;
    qint64 m_end=0;
    QHash<QString,int> m_votes;
};
