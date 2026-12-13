#include "nico-watch-socket.hpp"

#include <QAbstractSocket>
#include <QCryptographicHash>
#include <QRandomGenerator>
#include <QSslSocket>
#include <QTimer>
#include <QUuid>


namespace {
constexpr qsizetype kMaxHandshakeBytes = 16 * 1024;
constexpr quint64 kMaxWebSocketFrameBytes = 1024 * 1024;
const QByteArray kWebSocketGuid("258EAFA5-E914-47DA-95CA-C5AB0DC85B11");
}

NicoWatchSocket::NicoWatchSocket(QObject *parent) : QObject(parent)
{
	m_socket = new QSslSocket(this);
	m_connectionTimer = new QTimer(this);
	m_connectionTimer->setSingleShot(true);
	m_connectionTimer->setInterval(20000);

	connect(m_socket, &QSslSocket::encrypted, this, &NicoWatchSocket::sendHandshake);
	connect(m_socket, &QSslSocket::readyRead, this, &NicoWatchSocket::readAvailable);
	connect(m_socket, &QSslSocket::disconnected, this, &NicoWatchSocket::notifyDisconnected);
	connect(m_socket, &QSslSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) {
		if (!m_disconnectNotified) {
			emit errorOccurred(m_socket->errorString());
			notifyDisconnected();
		}
	});
	connect(m_connectionTimer, &QTimer::timeout, this, [this]() {
		fail(QStringLiteral("WebSocket接続がタイムアウトしました"));
	});
}

NicoWatchSocket::~NicoWatchSocket()
{
	m_connectionTimer->stop();
	if (m_socket->state() != QAbstractSocket::UnconnectedState)
		m_socket->abort();
}

void NicoWatchSocket::open(const QUrl &url)
{
	if (url.scheme() != QStringLiteral("wss") || url.host().isEmpty()) {
		emit errorOccurred(QStringLiteral("WSS URLが不正です"));
		return;
	}
	if (m_socket->state() != QAbstractSocket::UnconnectedState)
		m_socket->abort();

	m_url = url;
	m_buffer.clear();
	m_fragmentBuffer.clear();
	m_expectedAccept.clear();
	m_fragmentOpcode = 0;
	m_handshakeComplete = false;
	m_disconnectNotified = false;
	m_closeSent = false;
	m_connectionTimer->start();
	m_socket->connectToHostEncrypted(m_url.host(), static_cast<quint16>(m_url.port(443)));
}

void NicoWatchSocket::close()
{
	if (isConnected() && !m_closeSent) {
		m_closeSent = true;
		sendFrame(0x8, {});
		m_socket->disconnectFromHost();
	} else {
		abort();
	}
}

void NicoWatchSocket::abort()
{
	m_connectionTimer->stop();
	const bool active = m_socket->state() != QAbstractSocket::UnconnectedState;
	m_socket->abort();
	if (active)
		notifyDisconnected();
}

bool NicoWatchSocket::isConnected() const
{
	return m_handshakeComplete && m_socket->state() == QAbstractSocket::ConnectedState;
}

bool NicoWatchSocket::isUnconnected() const
{
	return m_socket->state() == QAbstractSocket::UnconnectedState;
}

void NicoWatchSocket::sendTextMessage(const QString &message)
{
	if (!isConnected())
		return;
	sendFrame(0x1, message.toUtf8());
}

void NicoWatchSocket::sendHandshake()
{
	if (m_disconnectNotified || m_handshakeComplete)
		return;

	const QByteArray key = QUuid::createUuid().toRfc4122().toBase64();
	m_expectedAccept = QCryptographicHash::hash(key + kWebSocketGuid,
						    QCryptographicHash::Sha1).toBase64();

	QByteArray target = m_url.path(QUrl::FullyEncoded).toUtf8();
	if (target.isEmpty())
		target = "/";
	const QByteArray query = m_url.query(QUrl::FullyEncoded).toUtf8();
	if (!query.isEmpty()) {
		target.append('?');
		target += query;
	}

	QByteArray host = m_url.host().toUtf8();
	const int port = m_url.port(443);
	if (port != 443) {
		host.append(':');
		host += QByteArray::number(port);
	}

	QByteArray request;
	request += "GET " + target + " HTTP/1.1\r\n";
	request += "Host: " + host + "\r\n";
	request += "Upgrade: websocket\r\n";
	request += "Connection: Upgrade\r\n";
	request += "Sec-WebSocket-Key: " + key + "\r\n";
	request += "Sec-WebSocket-Version: 13\r\n";
	request += "Origin: https://live.nicovideo.jp\r\n";
	request += "User-Agent: Mozilla/5.0 KANACHIN-LIVE-INFO-OBS\r\n\r\n";
	m_socket->write(request);
}

void NicoWatchSocket::readAvailable()
{
	m_buffer.append(m_socket->readAll());
	if (!m_handshakeComplete)
		processHandshake();
	if (m_handshakeComplete)
		processFrames();
}

void NicoWatchSocket::processHandshake()
{
	const qsizetype end = m_buffer.indexOf("\r\n\r\n");
	if (end < 0) {
		if (m_buffer.size() > kMaxHandshakeBytes)
			fail(QStringLiteral("WebSocket応答ヘッダーが大きすぎます"));
		return;
	}

	const QByteArray headers = m_buffer.left(end);
	m_buffer.remove(0, end + 4);
	const QList<QByteArray> lines = headers.split('\n');
	if (lines.isEmpty() || !lines.first().trimmed().startsWith("HTTP/1.1 101")) {
		fail(QStringLiteral("WebSocket Upgradeが拒否されました"));
		return;
	}

	QByteArray accept;
	for (int index = 1; index < lines.size(); ++index) {
		const QByteArray line = lines.at(index).trimmed();
		const qsizetype separator = line.indexOf(':');
		if (separator <= 0)
			continue;
		const QByteArray name = line.left(separator).trimmed().toLower();
		if (name == "sec-websocket-accept")
			accept = line.mid(separator + 1).trimmed();
	}
	if (accept.isEmpty() || accept != m_expectedAccept) {
		fail(QStringLiteral("WebSocketのSec-WebSocket-Accept検証に失敗しました"));
		return;
	}

	m_handshakeComplete = true;
	m_connectionTimer->stop();
	emit connected();
}

void NicoWatchSocket::processFrames()
{
	while (m_handshakeComplete && m_buffer.size() >= 2) {
		const quint8 first = static_cast<quint8>(m_buffer.at(0));
		const quint8 second = static_cast<quint8>(m_buffer.at(1));
		const bool finalFrame = (first & 0x80) != 0;
		const quint8 opcode = first & 0x0f;
		const bool masked = (second & 0x80) != 0;
		if ((first & 0x70) != 0) {
			fail(QStringLiteral("WebSocket RSVビットが不正です"));
			return;
		}

		quint64 length = second & 0x7f;
		qsizetype offset = 2;
		if (length == 126) {
			if (m_buffer.size() < offset + 2)
				return;
			length = (static_cast<quint64>(static_cast<quint8>(m_buffer.at(offset))) << 8)
				| static_cast<quint8>(m_buffer.at(offset + 1));
			offset += 2;
		} else if (length == 127) {
			if (m_buffer.size() < offset + 8)
				return;
			length = 0;
			for (int i = 0; i < 8; ++i)
				length = (length << 8) | static_cast<quint8>(m_buffer.at(offset + i));
			offset += 8;
		}
		if (length > kMaxWebSocketFrameBytes) {
			fail(QStringLiteral("WebSocketフレームがサイズ上限を超えました"));
			return;
		}

		QByteArray mask;
		if (masked) {
			if (m_buffer.size() < offset + 4)
				return;
			mask = m_buffer.mid(offset, 4);
			offset += 4;
		}
		if (length > static_cast<quint64>(m_buffer.size() - offset))
			return;

		QByteArray payload = m_buffer.mid(offset, static_cast<qsizetype>(length));
		m_buffer.remove(0, offset + static_cast<qsizetype>(length));
		if (masked) {
			for (qsizetype i = 0; i < payload.size(); ++i)
				payload[i] = static_cast<char>(payload.at(i) ^ mask.at(i % 4));
		}

		switch (opcode) {
		case 0x0:
			if (m_fragmentOpcode == 0x1) {
				m_fragmentBuffer.append(payload);
				if (finalFrame) {
					emit textMessageReceived(QString::fromUtf8(m_fragmentBuffer));
					m_fragmentBuffer.clear();
					m_fragmentOpcode = 0;
				}
			}
			break;
		case 0x1:
			if (finalFrame) {
				emit textMessageReceived(QString::fromUtf8(payload));
			} else {
				m_fragmentOpcode = 0x1;
				m_fragmentBuffer = payload;
			}
			break;
		case 0x8:
			if (!m_closeSent) {
				m_closeSent = true;
				sendFrame(0x8, payload);
			}
			m_socket->disconnectFromHost();
			return;
		case 0x9:
			sendFrame(0xA, payload);
			break;
		case 0xA:
			break;
		default:
			break;
		}
	}
}

void NicoWatchSocket::sendFrame(quint8 opcode, const QByteArray &payload)
{
	if (m_socket->state() != QAbstractSocket::ConnectedState)
		return;
	QByteArray frame;
	frame.append(static_cast<char>(0x80 | (opcode & 0x0f)));
	const quint64 length = static_cast<quint64>(payload.size());
	if (length <= 125) {
		frame.append(static_cast<char>(0x80 | length));
	} else if (length <= 0xffff) {
		frame.append(static_cast<char>(0x80 | 126));
		frame.append(static_cast<char>((length >> 8) & 0xff));
		frame.append(static_cast<char>(length & 0xff));
	} else {
		frame.append(static_cast<char>(0x80 | 127));
		for (int shift = 56; shift >= 0; shift -= 8)
			frame.append(static_cast<char>((length >> shift) & 0xff));
	}

	const quint32 randomMask = QRandomGenerator::system()->generate();
	char mask[4] = {
		static_cast<char>((randomMask >> 24) & 0xff),
		static_cast<char>((randomMask >> 16) & 0xff),
		static_cast<char>((randomMask >> 8) & 0xff),
		static_cast<char>(randomMask & 0xff)
	};
	frame.append(mask, 4);
	for (qsizetype i = 0; i < payload.size(); ++i)
		frame.append(static_cast<char>(payload.at(i) ^ mask[i % 4]));
	m_socket->write(frame);
}

void NicoWatchSocket::fail(const QString &message)
{
	emit errorOccurred(message);
	abort();
}

void NicoWatchSocket::notifyDisconnected()
{
	if (m_disconnectNotified)
		return;
	m_connectionTimer->stop();
	m_handshakeComplete = false;
	m_disconnectNotified = true;
	emit disconnected();
}
