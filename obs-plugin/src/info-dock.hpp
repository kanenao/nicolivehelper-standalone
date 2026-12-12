#pragma once

#include "program-scheduler.hpp"

#include <QStringList>
#include <QWidget>

class InfoDataService;
class QLabel;
class QLineEdit;
class QPushButton;
class QCheckBox;
class QComboBox;
class QListWidget;
class QSpinBox;
class QTimer;

class KanachinInfoDock final : public QWidget {
public:
	explicit KanachinInfoDock(QWidget *parent = nullptr);

	void setStreamingState(bool streaming);

private:
	void applySettings();
	void refreshSceneChoices();
	void addProgramScene();
	void removeProgramScene();
	void saveProgramSettings();
	void loadProgramSettings();
	void startProgram();
	void stopProgram();
	void updateProgramState();
	void handleAlerts(const QStringList &items);
	bool applyScene(const QString &sceneName);

	InfoDataService *m_dataService = nullptr;
	QLabel *m_clockLabel = nullptr;
	QLabel *m_streamingLabel = nullptr;
	QLabel *m_serviceStatusLabel = nullptr;
	QLabel *m_weatherLabel = nullptr;
	QLabel *m_alertsLabel = nullptr;
	QLabel *m_newsLabel = nullptr;
	QLabel *m_nicoRankingLabel = nullptr;
	QLabel *m_kickRankingLabel = nullptr;
	QLabel *m_reviewedAiLabel = nullptr;
	QLineEdit *m_areaCodeEdit = nullptr;
	QLineEdit *m_newsFeedEdit = nullptr;
	QLineEdit *m_rankingApiEdit = nullptr;
	QPushButton *m_startButton = nullptr;
	QPushButton *m_stopButton = nullptr;

	ProgramScheduler m_programScheduler;
	QComboBox *m_programSceneSelector = nullptr;
	QSpinBox *m_programDurationSpin = nullptr;
	QListWidget *m_programPlaylist = nullptr;
	QComboBox *m_emergencySceneSelector = nullptr;
	QSpinBox *m_emergencyDurationSpin = nullptr;
	QCheckBox *m_autoStartOnStreaming = nullptr;
	QLabel *m_programStatusLabel = nullptr;
	QPushButton *m_programStartButton = nullptr;
	QPushButton *m_programStopButton = nullptr;
	QTimer *m_programTimer = nullptr;
	QString m_lastAppliedScene;
	QString m_lastAlertSignature;
};
