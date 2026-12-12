#pragma once

#include <QWidget>

class QLabel;

class KanachinInfoDock final : public QWidget {
public:
	explicit KanachinInfoDock(QWidget *parent = nullptr);

	void setStreamingState(bool streaming);

private:
	QLabel *m_clockLabel = nullptr;
	QLabel *m_streamingLabel = nullptr;
};
