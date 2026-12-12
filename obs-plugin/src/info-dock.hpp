#pragma once

#include <QWidget>

class InfoDataService;
class QLabel;
class QLineEdit;
class QPushButton;

class KanachinInfoDock final : public QWidget {
public:
	explicit KanachinInfoDock(QWidget *parent = nullptr);

	void setStreamingState(bool streaming);

private:
	void applySettings();

	InfoDataService *m_dataService = nullptr;
	QLabel *m_clockLabel = nullptr;
	QLabel *m_streamingLabel = nullptr;
	QLabel *m_serviceStatusLabel = nullptr;
	QLabel *m_weatherLabel = nullptr;
	QLabel *m_alertsLabel = nullptr;
	QLabel *m_newsLabel = nullptr;
	QLineEdit *m_areaCodeEdit = nullptr;
	QLineEdit *m_newsFeedEdit = nullptr;
	QPushButton *m_startButton = nullptr;
	QPushButton *m_stopButton = nullptr;
};
