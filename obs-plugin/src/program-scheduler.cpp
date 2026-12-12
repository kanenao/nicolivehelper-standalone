#include "program-scheduler.hpp"

#include <algorithm>

bool ProgramScheduler::validate(const QVector<ProgramSlot> &entries, QString *error)
{
	auto fail = [error](const QString &message) {
		if (error)
			*error = message;
		return false;
	};

	if (entries.isEmpty())
		return fail(QStringLiteral("番組リストにOBSシーンを1件以上追加してください"));
	if (entries.size() > 64)
		return fail(QStringLiteral("番組リストは64件以内にしてください"));

	for (int index = 0; index < entries.size(); ++index) {
		const ProgramSlot &slot = entries.at(index);
		if (slot.sceneName.trimmed().isEmpty())
			return fail(QStringLiteral("%1番目のシーン名が空です").arg(index + 1));
		if (slot.durationSeconds < 60 || slot.durationSeconds > 86400)
			return fail(QStringLiteral("%1番目の表示時間は1分〜24時間で指定してください").arg(index + 1));
	}

	return true;
}

bool ProgramScheduler::start(const QVector<ProgramSlot> &entries, const QDateTime &startTime,
			     QString *error)
{
	if (!startTime.isValid()) {
		if (error)
			*error = QStringLiteral("番組開始時刻が不正です");
		return false;
	}
	if (!validate(entries, error))
		return false;

	m_slots = entries;
	m_startedAt = startTime;
	m_emergencyScene.clear();
	m_emergencyUntil = QDateTime();
	m_running = true;
	return true;
}

void ProgramScheduler::stop()
{
	m_running = false;
	m_slots.clear();
	m_startedAt = QDateTime();
	clearEmergencyOverride();
}

ProgramScheduleState ProgramScheduler::stateAt(const QDateTime &now) const
{
	if (!m_running || !now.isValid() || !m_startedAt.isValid())
		return {};

	if (!m_emergencyScene.isEmpty() && m_emergencyUntil.isValid()
	    && now < m_emergencyUntil) {
		const qint64 remaining = now.secsTo(m_emergencyUntil);
		return {m_emergencyScene, -1,
			static_cast<int>(std::max<qint64>(0, remaining)), true, true};
	}

	const qint64 elapsed = m_startedAt.secsTo(now);
	if (elapsed < 0)
		return {};

	qint64 cycleLength = 0;
	for (const ProgramSlot &slot : m_slots)
		cycleLength += slot.durationSeconds;
	if (cycleLength <= 0)
		return {};

	const qint64 cyclePosition = elapsed % cycleLength;
	qint64 slotStart = 0;
	for (int index = 0; index < m_slots.size(); ++index) {
		const ProgramSlot &slot = m_slots.at(index);
		const qint64 slotEnd = slotStart + slot.durationSeconds;
		if (cyclePosition < slotEnd) {
			const int remaining = static_cast<int>(slotEnd - cyclePosition);
			return {slot.sceneName, index, remaining, false, true};
		}
		slotStart = slotEnd;
	}
	return {};
}

bool ProgramScheduler::setEmergencyOverride(const QString &sceneName, int durationSeconds,
					    const QDateTime &now, QString *error)
{
	if (!m_running) {
		if (error)
			*error = QStringLiteral("自動番組が開始されていません");
		return false;
	}
	if (sceneName.trimmed().isEmpty()) {
		if (error)
			*error = QStringLiteral("速報用シーンを選択してください");
		return false;
	}
	if (!now.isValid() || durationSeconds < 1 || durationSeconds > 3600) {
		if (error)
			*error = QStringLiteral("速報割り込み時間は1秒〜60分で指定してください");
		return false;
	}

	m_emergencyScene = sceneName.trimmed();
	m_emergencyUntil = now.addSecs(durationSeconds);
	return true;
}

void ProgramScheduler::clearEmergencyOverride()
{
	m_emergencyScene.clear();
	m_emergencyUntil = QDateTime();
}
