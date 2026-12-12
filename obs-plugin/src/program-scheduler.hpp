#pragma once

#include <QDateTime>
#include <QString>
#include <QVector>

struct ProgramSlot {
	QString sceneName;
	int durationSeconds = 1800;
};

struct ProgramScheduleState {
	QString sceneName;
	int slotIndex = -1;
	int remainingSeconds = 0;
	bool emergency = false;
	bool valid = false;
};

class ProgramScheduler final {
public:
	bool start(const QVector<ProgramSlot> &entries, const QDateTime &startTime,
		   QString *error = nullptr);
	void stop();
	bool isRunning() const { return m_running; }

	ProgramScheduleState stateAt(const QDateTime &now) const;
	bool setEmergencyOverride(const QString &sceneName, int durationSeconds,
			  const QDateTime &now, QString *error = nullptr);
	void clearEmergencyOverride();

	static bool validate(const QVector<ProgramSlot> &entries, QString *error = nullptr);

private:
	QVector<ProgramSlot> m_slots;
	QDateTime m_startedAt;
	QString m_emergencyScene;
	QDateTime m_emergencyUntil;
	bool m_running = false;
};
