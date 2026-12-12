#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>

namespace NicoProtocol {
struct Comment {
	QString messageId;
	QString content;
	QString userName;
	QString userId;
};
QVector<QByteArray> takeLengthDelimitedFrames(QByteArray &buffer,
					       qsizetype maxFrameBytes = 4 * 1024 * 1024);
QString extractSegmentUri(const QByteArray &chunkedEntry);
qint64 extractNextStreamAt(const QByteArray &chunkedEntry);
bool extractChat(const QByteArray &chunkedMessage, Comment *comment);
} // namespace NicoProtocol
