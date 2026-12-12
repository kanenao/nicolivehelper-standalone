#pragma once

#include <QObject>
#include <QQueue>
#include <QString>

class QTimer;

#ifdef _WIN32
#include <sapi.h>
#endif

class CommentSpeechService final : public QObject {
	Q_OBJECT
public:
	explicit CommentSpeechService(QObject *parent = nullptr);
	~CommentSpeechService() override;

	bool initialize();
	void setRate(int rate);
	void setVolume(int volume);
	void enqueue(const QString &text);
	bool speakPriority(const QString &text);
	void stop();

signals:
	void statusChanged(const QString &status);

private:
	void pump();

	QTimer *m_pumpTimer = nullptr;
	QQueue<QString> m_pending;
	int m_rate = 0;
	int m_volume = 80;
#ifdef _WIN32
	ISpVoice *m_voice = nullptr;
	bool m_comInitialized = false;
#endif
};
