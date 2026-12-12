#include "nico-protocol.hpp"

#include <QDebug>

namespace {
void appendVarint(QByteArray &out, quint64 value)
{
	while (value >= 0x80) {
		out.append(static_cast<char>((value & 0x7f) | 0x80));
		value >>= 7;
	}
	out.append(static_cast<char>(value));
}
QByteArray varintField(quint32 number, quint64 value)
{
	QByteArray out;
	appendVarint(out, (static_cast<quint64>(number) << 3));
	appendVarint(out, value);
	return out;
}
QByteArray bytesField(quint32 number, const QByteArray &value)
{
	QByteArray out;
	appendVarint(out, (static_cast<quint64>(number) << 3) | 2);
	appendVarint(out, static_cast<quint64>(value.size()));
	out.append(value);
	return out;
}
bool require(bool value, const char *message)
{
	if (!value)
		qCritical() << "FAIL:" << message;
	return value;
}
}
int main()
{
	bool ok = true;
	const QByteArray a = QByteArray::fromHex("0801");
	const QByteArray b = QByteArray::fromHex("1002");
	QByteArray framed;
	appendVarint(framed, static_cast<quint64>(a.size())); framed.append(a);
	appendVarint(framed, static_cast<quint64>(b.size())); framed.append(b);
	QByteArray buffer = framed.left(3);
	auto frames = NicoProtocol::takeLengthDelimitedFrames(buffer);
	ok &= require(frames.size() == 1 && frames.first() == a, "complete frame extraction");
	ok &= require(buffer.isEmpty(), "buffer consumed");
	QByteArray partial;
	appendVarint(partial, static_cast<quint64>(b.size())); partial.append(b.left(1));
	frames = NicoProtocol::takeLengthDelimitedFrames(partial);
	ok &= require(frames.isEmpty() && !partial.isEmpty(), "partial frame retained");
	partial.append(b.mid(1));
	frames = NicoProtocol::takeLengthDelimitedFrames(partial);
	ok &= require(frames.size() == 1 && frames.first() == b, "partial frame completed");

	const QByteArray uri("https://mpn.live.nicovideo.jp/data/segment/v4/BBsample");
	ok &= require(NicoProtocol::extractSegmentUri(bytesField(1, bytesField(3, uri))) == QString::fromUtf8(uri),
		      "segment URI extraction");
	ok &= require(NicoProtocol::extractNextStreamAt(bytesField(4, varintField(1, 1723789941ULL))) == 1723789941LL,
		      "next stream timestamp extraction");
	QByteArray liveSample = QByteArray::fromBase64("CCIGCPXk+7UG");
	const auto liveSampleFrames = NicoProtocol::takeLengthDelimitedFrames(liveSample);
	ok &= require(liveSampleFrames.size() == 1
		      && NicoProtocol::extractNextStreamAt(liveSampleFrames.first()) == 1723789941LL,
		      "real Nico next-stream sample should decode as Unix seconds");

	QByteArray chat;
	chat.append(bytesField(1, QStringLiteral("こんにちは").toUtf8()));
	chat.append(bytesField(2, QStringLiteral("配信者").toUtf8()));
	chat.append(varintField(5, 123456));
	QByteArray meta = bytesField(1, QStringLiteral("comment-001").toUtf8());
	QByteArray chunked;
	chunked.append(bytesField(1, meta));
	chunked.append(bytesField(2, bytesField(1, chat)));
	NicoProtocol::Comment parsed;
	ok &= require(NicoProtocol::extractChat(chunked, &parsed), "Chat payload parsing");
	ok &= require(parsed.content == QStringLiteral("こんにちは")
		      && parsed.userName == QStringLiteral("配信者")
		      && parsed.userId == QStringLiteral("123456")
		      && parsed.messageId == QStringLiteral("comment-001"), "Chat field mapping");

	QByteArray oversized;
	appendVarint(oversized, 1024);
	frames = NicoProtocol::takeLengthDelimitedFrames(oversized, 64);
	ok &= require(frames.isEmpty() && oversized.isEmpty(), "oversized frame rejected");
	if (!ok)
		return 1;
	qInfo() << "PASS: Nico live framing, segment routing, timestamps and chat decoding";
	return 0;
}
