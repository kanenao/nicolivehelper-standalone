#include "nico-live-client.hpp"

#include "nico-protocol.hpp"
#include "nico-watch-socket.hpp"

#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSharedPointer>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

namespace {
constexpr qsizetype kMaxWatchPageBytes = 8 * 1024 * 1024;
constexpr int kMaxActiveSegments = 4;

QString decodeHtmlEntities(QString value)
{
	value.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
	value.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
	value.replace(QStringLiteral("&#39;"), QStringLiteral("'"));
	value.replace(QStringLiteral("&apos;"), QStringLiteral("'"));
	value.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
	value.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
	return value;
}

QString extractWebSocketUrl(const QByteArray &html)
{
	const QString source = QString::fromUtf8(html);
	QRegularExpression attribute(
		QStringLiteral("id=[\"']embedded-data[\"'][^>]*data-props=[\"'](.*?)[\"']"),
		QRegularExpression::DotMatchesEverythingOption);
	QRegularExpressionMatch match = attribute.match(source);
	QString jsonText;
	if (match.hasMatch()) {
		jsonText = decodeHtmlEntities(match.captured(1));
	} else {
		QRegularExpression script(
			QStringLiteral("<script[^>]*id=[\"']embedded-data[\"'][^>]*>(.*?)</script>"),
			QRegularExpression::DotMatchesEverythingOption);
		match = script.match(source);
		if (!match.hasMatch())
			return {};
		jsonText = match.captured(1).trimmed();
	}
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(jsonText.toUtf8(), &parseError);
	if (parseError.error != QJsonParseError::NoError || !document.isObject())
		return {};
	const QJsonObject site = document.object().value(QStringLiteral("site")).toObject();
	const QJsonObject relive = site.value(QStringLiteral("relive")).toObject();
	return relive.value(QStringLiteral("webSocketUrl")).toString().trimmed();
}

QString safeCommentText(QString value)
{
	value.remove(QChar(0));
	value.replace(QRegularExpression(QStringLiteral("[\\r\\n\\t]+")), QStringLiteral(" "));
	value = value.trimmed();
	if (value.size() > 240)
		value = value.left(239) + QChar(0x2026);
	return value;
}
} // namespace

NicoLiveClient::NicoLiveClient(QObject *parent) : QObject(parent)
{
	m_network = new QNetworkAccessManager(this);
	m_watchSocket = new NicoWatchSocket(this);
	m_keepSeatTimer = new QTimer(this);
	m_reconnectTimer = new QTimer(this);
	m_messageReconnectTimer = new QTimer(this);
	m_reconnectTimer->setSingleShot(true);
	m_messageReconnectTimer->setSingleShot(true);

	connect(m_keepSeatTimer, &QTimer::timeout, this, [this]() {
		if (m_watchSocket->isConnected())
			m_watchSocket->sendTextMessage(QStringLiteral("{\"type\":\"keepSeat\"}"));
	});
	connect(m_reconnectTimer, &QTimer::timeout, this, &NicoLiveClient::fetchWatchPage);
	connect(m_messageReconnectTimer, &QTimer::timeout, this, &NicoLiveClient::openMessageStream);
	connect(m_watchSocket, &NicoWatchSocket::connected, this, [this]() {
		const QJsonObject stream{
			{QStringLiteral("quality"), QStringLiteral("abr")},
			{QStringLiteral("protocol"), QStringLiteral("hls")},
			{QStringLiteral("latency"), QStringLiteral("high")},
			{QStringLiteral("chasePlay"), false}
		};
		const QJsonObject room{
			{QStringLiteral("protocol"), QStringLiteral("webSocket")},
			{QStringLiteral("commentable"), true}
		};
		const QJsonObject data{
			{QStringLiteral("stream"), stream},
			{QStringLiteral("room"), room},
			{QStringLiteral("reconnect"), false}
		};
		const QJsonObject start{
			{QStringLiteral("type"), QStringLiteral("startWatching")},
			{QStringLiteral("data"), data}
		};
		m_watchSocket->sendTextMessage(QString::fromUtf8(
			QJsonDocument(start).toJson(QJsonDocument::Compact)));
		setStatus(QStringLiteral("ニコニコ視聴セッションに接続しました。映像・コメントを待機中"));
	});
	connect(m_watchSocket, &NicoWatchSocket::errorOccurred, this,
		[this](const QString &error) { setStatus(QStringLiteral("WebSocket：%1").arg(error)); });
	connect(m_watchSocket, &NicoWatchSocket::textMessageReceived, this,
		[this](const QString &message) { handleWatchMessage(message); });
	connect(m_watchSocket, &NicoWatchSocket::disconnected, this, [this]() {
		m_keepSeatTimer->stop();
		if (m_ignoreNextDisconnect) {
			m_ignoreNextDisconnect = false;
			return;
		}
		if (!m_manualStop && !m_ended) {
			m_reconnectTimer->stop();
			m_messageReconnectTimer->stop();
			abortHttpStreams();
			m_messageServerUri.clear();
			m_messageBuffer.clear();
			scheduleReconnect();
		}
	});
}

NicoLiveClient::~NicoLiveClient()
{
	m_manualStop = true;
	m_ended = true;
	m_keepSeatTimer->stop();
	m_reconnectTimer->stop();
	m_messageReconnectTimer->stop();
	abortHttpStreams();
	if (m_watchSocket) {
		disconnect(m_watchSocket, nullptr, this, nullptr);
		m_watchSocket->abort();
	}
}

void NicoLiveClient::setStatus(const QString &status)
{
	emit statusChanged(status);
}

void NicoLiveClient::connectToLive(const QString &liveId)
{
	static const QRegularExpression pattern(QStringLiteral("^lv[0-9]{5,15}$"));
	QString normalized = liveId.trimmed();
	if (!normalized.startsWith(QStringLiteral("lv")))
		normalized.prepend(QStringLiteral("lv"));
	if (!pattern.match(normalized).hasMatch()) {
		setStatus(QStringLiteral("番組IDは lv と数字5〜15桁で入力してください"));
		return;
	}
	disconnectFromLive();
	m_liveId = normalized;
	m_manualStop = false;
	m_ended = false;
	m_reconnectAttempts = 0;
	m_recentCommentIds.clear();
	m_recentCommentOrder.clear();
	setStatus(QStringLiteral("%1 の番組ページを取得中").arg(m_liveId));
	fetchWatchPage();
}

void NicoLiveClient::disconnectFromLive()
{
	m_manualStop = true;
	m_keepSeatTimer->stop();
	m_reconnectTimer->stop();
	m_messageReconnectTimer->stop();
	abortHttpStreams();
	if (m_watchSocket && !m_watchSocket->isUnconnected()) {
		m_ignoreNextDisconnect = true;
		m_watchSocket->abort();
	}
	m_messageServerUri.clear();
	m_messageBuffer.clear();
	m_nextStreamAt = QStringLiteral("now");
	m_liveId.clear();
	setStatus(QStringLiteral("ニコニコミラーを停止しました"));
}

void NicoLiveClient::abortHttpStreams()
{
	if (m_pageReply) {
		QNetworkReply *reply = m_pageReply;
		m_pageReply = nullptr;
		reply->abort();
		reply->deleteLater();
	}
	if (m_messageReply) {
		QNetworkReply *reply = m_messageReply;
		m_messageReply = nullptr;
		reply->abort();
		reply->deleteLater();
	}
	const auto replies = m_segmentBuffers.keys();
	for (QNetworkReply *reply : replies) {
		m_segmentBuffers.remove(reply);
		m_segmentUris.remove(reply);
		if (reply) {
			reply->abort();
			reply->deleteLater();
		}
	}
	m_activeSegmentUris.clear();
}

bool NicoLiveClient::isAllowedWatchSocket(const QString &value) const
{
	const QUrl url(value);
	return url.isValid() && url.scheme() == QStringLiteral("wss")
		&& (url.host() == QStringLiteral("live2.nicovideo.jp")
		    || url.host().endsWith(QStringLiteral(".live2.nicovideo.jp")))
		&& url.path().startsWith(QStringLiteral("/wsapi/v2/watch/"));
}

bool NicoLiveClient::isAllowedMessageUri(const QString &value) const
{
	const QUrl url(value);
	return url.isValid() && url.scheme() == QStringLiteral("https")
		&& url.host() == QStringLiteral("mpn.live.nicovideo.jp")
		&& url.path().startsWith(QStringLiteral("/api/view/v4/"));
}

bool NicoLiveClient::isAllowedSegmentUri(const QString &value) const
{
	const QUrl url(value);
	return url.isValid() && url.scheme() == QStringLiteral("https")
		&& url.host() == QStringLiteral("mpn.live.nicovideo.jp")
		&& url.path().startsWith(QStringLiteral("/data/segment/v4/"));
}

bool NicoLiveClient::isAllowedStreamUri(const QString &value) const
{
	const QUrl url(value);
	return url.isValid() && url.scheme() == QStringLiteral("https")
		&& (url.host().endsWith(QStringLiteral(".dmc.nico"))
		    || url.host().endsWith(QStringLiteral(".nicovideo.jp")))
		&& url.path().contains(QStringLiteral("/hlslive/"));
}

void NicoLiveClient::fetchWatchPage()
{
	if (m_manualStop || m_liveId.isEmpty())
		return;
	if (m_pageReply) {
		QNetworkReply *oldReply = m_pageReply;
		m_pageReply = nullptr;
		oldReply->abort();
		oldReply->deleteLater();
	}
	QNetworkRequest request(QUrl(QStringLiteral("https://live.nicovideo.jp/watch/%1").arg(m_liveId)));
	request.setHeader(QNetworkRequest::UserAgentHeader,
			  QStringLiteral("Mozilla/5.0 KANACHIN-LIVE-INFO-OBS"));
	request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
			     QNetworkRequest::SameOriginRedirectPolicy);
	request.setTransferTimeout(20000);
	m_pageReply = m_network->get(request);
	QNetworkReply *reply = m_pageReply;
	auto body = QSharedPointer<QByteArray>::create();
	connect(reply, &QNetworkReply::readyRead, this, [reply, body]() {
		body->append(reply->readAll());
		if (body->size() > kMaxWatchPageBytes)
			reply->abort();
	});
	connect(reply, &QNetworkReply::finished, this, [this, reply, body]() {
		body->append(reply->readAll());
		const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
		const auto networkError = reply->error();
		
		const bool current = m_pageReply == reply;
		if (current)
			m_pageReply = nullptr;
		reply->deleteLater();
		if (!current || m_manualStop)
			return;
		if (status == 401 || status == 403 || status == 429) {
			disconnectFromLive();
			emit accessBlocked(status);
			return;
		}
		if (body->size() > kMaxWatchPageBytes || networkError != QNetworkReply::NoError || status >= 400) {
			setStatus(QStringLiteral("番組ページの取得に失敗しました（HTTP %1）").arg(status));
			scheduleReconnect();
			return;
		}
		const QString socketUrl = extractWebSocketUrl(*body);
		if (!isAllowedWatchSocket(socketUrl)) {
			setStatus(QStringLiteral("視聴用WebSocket URLを取得できません。番組終了・非公開・ログイン制限の可能性があります"));
			scheduleReconnect();
			return;
		}
		openWatchSocket(socketUrl);
	});
}

void NicoLiveClient::openWatchSocket(const QString &url)
{
	if (m_manualStop || !isAllowedWatchSocket(url))
		return;
	if (!m_watchSocket->isUnconnected()) {
		m_ignoreNextDisconnect = true;
		m_watchSocket->abort();
	}
	m_watchSocket->open(QUrl(url));
	setStatus(QStringLiteral("%1 の視聴セッションに接続中").arg(m_liveId));
}

void NicoLiveClient::handleWatchMessage(const QString &message)
{
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(message.toUtf8(), &parseError);
	if (parseError.error != QJsonParseError::NoError || !document.isObject())
		return;
	const QJsonObject root = document.object();
	const QString type = root.value(QStringLiteral("type")).toString();
	const QJsonObject data = root.value(QStringLiteral("data")).toObject();

	if (type == QStringLiteral("ping")) {
		m_watchSocket->sendTextMessage(QStringLiteral("{\"type\":\"pong\"}"));
	} else if (type == QStringLiteral("seat")) {
		m_keepSeatSeconds = qBound(5, data.value(QStringLiteral("keepIntervalSec")).toInt(30), 120);
		m_keepSeatTimer->start(m_keepSeatSeconds * 1000);
	} else if (type == QStringLiteral("messageServer")) {
		const QString uri = data.value(QStringLiteral("viewUri")).toString();
		if (isAllowedMessageUri(uri))
			startMessageStream(uri);
		else
			setStatus(QStringLiteral("コメントメッセージサーバーのURLが不正です"));
	} else if (type == QStringLiteral("stream")) {
		const QString uri = data.value(QStringLiteral("uri")).toString();
		if (isAllowedStreamUri(uri)) {
			m_reconnectAttempts = 0;
			emit videoStreamUrlChanged(uri);
		}
		else
			setStatus(QStringLiteral("配信映像URLを検証できませんでした"));
	} else if (type == QStringLiteral("disconnect")) {
		const QString reason = data.value(QStringLiteral("reason")).toString();
		if (reason == QStringLiteral("END_PROGRAM")) {
			m_ended = true;
			m_manualStop = true;
			m_keepSeatTimer->stop();
			abortHttpStreams();
			m_watchSocket->close();
			setStatus(QStringLiteral("ニコニコ生放送が終了しました"));
			emit broadcastEnded();
		} else {
			setStatus(QStringLiteral("視聴セッションが切断されました。再接続します"));
			m_watchSocket->abort();
		}
	} else if (type == QStringLiteral("error")) {
		const QJsonObject body = root.value(QStringLiteral("body")).toObject();
		const QString code = body.value(QStringLiteral("code")).toString();
		setStatus(QStringLiteral("ニコニコ視聴APIエラー：%1").arg(code.isEmpty() ? QStringLiteral("不明") : code));
		if (code == QStringLiteral("CONNECT_ERROR"))
			m_watchSocket->abort();
	}
}

void NicoLiveClient::startMessageStream(const QString &uri)
{
	if (uri == m_messageServerUri && (m_messageReply || m_messageReconnectTimer->isActive()))
		return;
	if (m_messageReply) {
		QNetworkReply *oldReply = m_messageReply;
		m_messageReply = nullptr;
		oldReply->abort();
		oldReply->deleteLater();
	}
	m_messageReconnectTimer->stop();
	m_messageServerUri = uri;
	m_nextStreamAt = QStringLiteral("now");
	m_messageBuffer.clear();
	m_messageAtAdvanced = false;
	openMessageStream();
}

void NicoLiveClient::openMessageStream()
{
	if (m_manualStop || m_messageServerUri.isEmpty()
	    || !m_watchSocket->isConnected() || m_messageReply)
		return;
	QUrl url(m_messageServerUri);
	QUrlQuery query(url);
	query.removeAllQueryItems(QStringLiteral("at"));
	query.addQueryItem(QStringLiteral("at"), m_nextStreamAt);
	url.setQuery(query);
	QNetworkRequest request(url);
	request.setRawHeader("header", "u=1, i");
	request.setRawHeader("Accept", "application/octet-stream");
	request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
			     QNetworkRequest::SameOriginRedirectPolicy);
	m_messageBuffer.clear();
	m_messageAtAdvanced = false;
	m_messageReply = m_network->get(request);
	QNetworkReply *reply = m_messageReply;
	connect(reply, &QNetworkReply::readyRead, this, [this, reply]() {
		if (m_messageReply != reply)
			return;
		m_messageBuffer.append(reply->readAll());
		processMessageReply(reply);
	});
	connect(reply, &QNetworkReply::finished, this, [this, reply]() {
		const bool current = m_messageReply == reply;
		if (current) {
			m_messageBuffer.append(reply->readAll());
			processMessageReply(reply);
			m_messageReply = nullptr;
		}
		const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
		const auto networkError = reply->error();
		reply->deleteLater();
		if (!current || m_manualStop || m_ended || m_messageServerUri.isEmpty())
			return;
		if (status == 401 || status == 403 || status == 429) {
			disconnectFromLive();
			emit accessBlocked(status);
			return;
		}
		if (status >= 400 || (networkError != QNetworkReply::NoError
				      && networkError != QNetworkReply::RemoteHostClosedError))
			setStatus(QStringLiteral("コメントストリームを再接続します（HTTP %1）").arg(status));
		const int delay = m_messageAtAdvanced ? 250 : 1500;
		m_messageAtAdvanced = false;
		m_messageReconnectTimer->start(delay);
	});
}

void NicoLiveClient::processMessageReply(QNetworkReply *reply)
{
	Q_UNUSED(reply);
	const auto frames = NicoProtocol::takeLengthDelimitedFrames(m_messageBuffer);
	for (const QByteArray &frame : frames) {
		const qint64 nextAt = NicoProtocol::extractNextStreamAt(frame);
		if (nextAt > 0) {
			m_nextStreamAt = QString::number(nextAt);
			m_messageAtAdvanced = true;
		}
		const QString segment = NicoProtocol::extractSegmentUri(frame);
		if (!segment.isEmpty())
			openSegmentStream(segment);
	}
}

void NicoLiveClient::openSegmentStream(const QString &uri)
{
	if (m_manualStop || !isAllowedSegmentUri(uri) || m_activeSegmentUris.contains(uri))
		return;
	if (m_segmentBuffers.size() >= kMaxActiveSegments) {
		setStatus(QStringLiteral("コメント受信：セグメント接続数の上限に達しました"));
		return;
	}
	QNetworkRequest request{QUrl(uri)};
	request.setRawHeader("Accept", "application/octet-stream");
	request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
			     QNetworkRequest::SameOriginRedirectPolicy);
	QNetworkReply *reply = m_network->get(request);
	m_segmentBuffers.insert(reply, QByteArray());
	m_segmentUris.insert(reply, uri);
	m_activeSegmentUris.insert(uri);
	connect(reply, &QNetworkReply::readyRead, this,
		[this, reply]() { processSegmentReply(reply); });
	connect(reply, &QNetworkReply::finished, this, [this, reply]() {
		processSegmentReply(reply);
		const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
		const bool current = m_segmentUris.contains(reply);
		const QString finishedUri = m_segmentUris.take(reply);
		m_activeSegmentUris.remove(finishedUri);
		m_segmentBuffers.remove(reply);
		reply->deleteLater();
		if (current && !m_manualStop && (status == 401 || status == 403 || status == 429)) {
			disconnectFromLive();
			emit accessBlocked(status);
		}
	});
}

void NicoLiveClient::processSegmentReply(QNetworkReply *reply)
{
	auto it = m_segmentBuffers.find(reply);
	if (it == m_segmentBuffers.end())
		return;
	it.value().append(reply->readAll());
	const auto frames = NicoProtocol::takeLengthDelimitedFrames(it.value());
	for (const QByteArray &frame : frames) {
		NicoProtocol::Comment comment;
		if (!NicoProtocol::extractChat(frame, &comment))
			continue;
		if (!comment.messageId.isEmpty()) {
			if (m_recentCommentIds.contains(comment.messageId))
				continue;
			m_recentCommentIds.insert(comment.messageId);
			m_recentCommentOrder.append(comment.messageId);
			while (m_recentCommentOrder.size() > 500)
				m_recentCommentIds.remove(m_recentCommentOrder.takeFirst());
		}
		const QString name = comment.userName.trimmed().isEmpty()
			? QStringLiteral("匿名") : safeCommentText(comment.userName);
		const QString content = safeCommentText(comment.content);
		if (!content.isEmpty()) {
            emit commentReceived(QStringLiteral("%1：%2").arg(name, content));
            emit commentBodyReceived(content);
            if (!comment.userId.isEmpty() && !comment.messageId.isEmpty())
                emit identifiedCommentReceived(comment.userId, comment.content);
        }
	}
}

void NicoLiveClient::scheduleReconnect()
{
	if (m_manualStop || m_ended || m_liveId.isEmpty())
		return;
	++m_reconnectAttempts;
	const int exponent = qMin(m_reconnectAttempts - 1, 5);
	const int delay = qMin(30000, 1000 * (1 << exponent));
	m_reconnectTimer->start(delay);
	setStatus(QStringLiteral("ニコニコへ再接続します（%1秒後）").arg(delay / 1000));
}
