#pragma once

#include <QObject>
#include <QByteArray>
#include <QUrl>

class QSslSocket;
class QTimer;

class NicoWatchSocket final : public QObject {
	Q_OBJECT
public:
	explicit NicoWatchSocket(QObject *parent = nullptr);
	~NicoWatchSocket() override;

	void open(const QUrl &url);
	void close();
	void abort();
	bool isConnected() const;
	bool isUnconnected() const;
	void sendTextMessage(const QString &message);

signals:
	void connected();
	void disconnected();
	void textMessageReceived(const QString &message);
	void errorOccurred(const QString &message);

private:
	void sendHandshake();
	void readAvailable();
	void processHandshake();
	void processFrames();
	void sendFrame(quint8 opcode, const QByteArray &payload);
	void fail(const QString &message);
	void notifyDisconnected();

	QSslSocket *m_socket = nullptr;
	QTimer *m_connectionTimer = nullptr;
	QUrl m_url;
	QByteArray m_buffer;
	QByteArray m_fragmentBuffer;
	QByteArray m_expectedAccept;
	quint8 m_fragmentOpcode = 0;
	bool m_handshakeComplete = false;
	bool m_disconnectNotified = true;
	bool m_closeSent = false;
};
