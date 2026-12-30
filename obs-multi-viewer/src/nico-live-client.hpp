#pragma once

#include <QObject>
#include <QByteArray>
#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;
class NicoWatchSocket;

class NicoLiveClient final : public QObject {
	Q_OBJECT
public:
	explicit NicoLiveClient(QObject *parent = nullptr);
	~NicoLiveClient() override;
	void connectToLive(const QString &liveId);
	void disconnectFromLive();
	QString liveId() const { return m_liveId; }

signals:
	void statusChanged(const QString &status);
	void commentReceived(const QString &displayText);
	void commentBodyReceived(const QString &content);
	void identifiedCommentReceived(const QString &userId, const QString &content);
	void videoStreamUrlChanged(const QString &url);
	void broadcastEnded();
	void accessBlocked(int status);

private:
	void fetchWatchPage();
	void openWatchSocket(const QString &url);
	void handleWatchMessage(const QString &message);
	void startMessageStream(const QString &uri);
	void openMessageStream();
	void processMessageReply(QNetworkReply *reply);
	void openSegmentStream(const QString &uri);
	void processSegmentReply(QNetworkReply *reply);
	void scheduleReconnect();
	void setStatus(const QString &status);
	void abortHttpStreams();
	bool isAllowedWatchSocket(const QString &url) const;
	bool isAllowedMessageUri(const QString &url) const;
	bool isAllowedSegmentUri(const QString &url) const;
	bool isAllowedStreamUri(const QString &url) const;

	QNetworkAccessManager *m_network = nullptr;
	NicoWatchSocket *m_watchSocket = nullptr;
	QNetworkReply *m_pageReply = nullptr;
	QNetworkReply *m_messageReply = nullptr;
	QTimer *m_keepSeatTimer = nullptr;
	QTimer *m_reconnectTimer = nullptr;
	QTimer *m_messageReconnectTimer = nullptr;
	QString m_liveId;
	QString m_messageServerUri;
	QString m_nextStreamAt = QStringLiteral("now");
	QByteArray m_messageBuffer;
	QHash<QNetworkReply *, QByteArray> m_segmentBuffers;
	QHash<QNetworkReply *, QString> m_segmentUris;
	QSet<QString> m_activeSegmentUris;
	QSet<QString> m_recentCommentIds;
	QStringList m_recentCommentOrder;
	int m_keepSeatSeconds = 30;
	int m_reconnectAttempts = 0;
	bool m_messageAtAdvanced = false;
	bool m_ignoreNextDisconnect = false;
	bool m_manualStop = true;
	bool m_ended = false;
};
