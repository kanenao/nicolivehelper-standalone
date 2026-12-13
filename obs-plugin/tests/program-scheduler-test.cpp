#include "program-scheduler.hpp"

#include <QDebug>

namespace {
bool require(bool condition, const char *message)
{
	if (!condition)
		qCritical() << "FAIL:" << message;
	return condition;
}
} // namespace

int main()
{
	bool ok = true;
	const QDateTime start = QDateTime::fromString(
		QStringLiteral("2026-12-13T00:00:00+09:00"), Qt::ISODate);
	const QVector<ProgramSlot> playlist{
		{QStringLiteral("情報番組"), 60},
		{QStringLiteral("配信ランキング"), 120}
	};

	ProgramScheduler scheduler;
	QString error;
	ok &= require(!scheduler.start({}, start, &error),
		      "empty playlist must be rejected");
	ok &= require(!scheduler.start({{QStringLiteral("空時間"), 0}}, start, &error),
		      "zero duration must be rejected");
	ok &= require(!scheduler.start({{QString(), 60}}, start, &error),
		      "empty scene name must be rejected");
	ok &= require(scheduler.start(playlist, start, &error),
		      "valid playlist should start");

	ProgramScheduleState state = scheduler.stateAt(start);
	ok &= require(state.valid && state.sceneName == QStringLiteral("情報番組")
		      && state.remainingSeconds == 60 && state.slotIndex == 0,
		      "first scene should be active at start");
	state = scheduler.stateAt(start.addSecs(60));
	ok &= require(state.valid && state.sceneName == QStringLiteral("配信ランキング")
		      && state.remainingSeconds == 120 && state.slotIndex == 1,
		      "second scene should start after first duration");
	state = scheduler.stateAt(start.addSecs(179));
	ok &= require(state.valid && state.sceneName == QStringLiteral("配信ランキング")
		      && state.remainingSeconds == 1,
		      "remaining time should be calculated accurately");
	state = scheduler.stateAt(start.addSecs(180));
	ok &= require(state.valid && state.sceneName == QStringLiteral("情報番組")
		      && state.slotIndex == 0,
		      "playlist should loop continuously");
	state = scheduler.stateAt(start.addSecs(24 * 60 * 60));
	ok &= require(state.valid && state.sceneName == QStringLiteral("情報番組"),
		      "playlist should continue correctly after 24 hours");

	ok &= require(scheduler.setEmergencyOverride(
			      QStringLiteral("地震速報"), 90, start.addSecs(30), &error),
		      "emergency override should be accepted");
	state = scheduler.stateAt(start.addSecs(45));
	ok &= require(state.valid && state.emergency
		      && state.sceneName == QStringLiteral("地震速報")
		      && state.remainingSeconds == 75,
		      "emergency scene should preempt the scheduled scene");
	state = scheduler.stateAt(start.addSecs(120));
	ok &= require(state.valid && !state.emergency
		      && state.sceneName == QStringLiteral("配信ランキング"),
		      "scheduled playlist should resume at the correct position");
	ok &= require(!scheduler.setEmergencyOverride(QString(), 60, start, &error),
		      "empty emergency scene must be rejected");

	scheduler.stop();
	ok &= require(!scheduler.isRunning() && !scheduler.stateAt(start).valid,
		      "stopping should clear the running schedule");

	if (!ok)
		return 1;
	qInfo() << "PASS: 24-hour playlist looping and emergency scene preemption";
	return 0;
}
