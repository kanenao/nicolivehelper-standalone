#include "nico-protocol.hpp"

#include <limits>
#include <utility>

namespace NicoProtocol {
namespace {
struct Field {
	quint32 number = 0;
	quint8 wireType = 0;
	quint64 integer = 0;
	QByteArray bytes;
};
enum class VarintResult { Complete, Incomplete, Invalid };

VarintResult readVarint(const QByteArray &data, qsizetype *offset, quint64 *value)
{
	if (!offset || !value)
		return VarintResult::Invalid;
	const qsizetype start = *offset;
	quint64 result = 0;
	for (int index = 0; index < 10; ++index) {
		if (*offset >= data.size()) {
			*offset = start;
			return VarintResult::Incomplete;
		}
		const quint8 byte = static_cast<quint8>(data.at(*offset));
		++(*offset);
		if (index == 9 && byte > 1)
			return VarintResult::Invalid;
		result |= static_cast<quint64>(byte & 0x7f) << (index * 7);
		if ((byte & 0x80) == 0) {
			*value = result;
			return VarintResult::Complete;
		}
	}
	return VarintResult::Invalid;
}

bool readFields(const QByteArray &data, QVector<Field> *fields)
{
	if (!fields)
		return false;
	fields->clear();
	qsizetype offset = 0;
	while (offset < data.size()) {
		quint64 key = 0;
		if (readVarint(data, &offset, &key) != VarintResult::Complete)
			return false;
		const quint32 number = static_cast<quint32>(key >> 3);
		const quint8 wire = static_cast<quint8>(key & 7);
		if (number == 0 || fields->size() >= 4096)
			return false;
		Field field;
		field.number = number;
		field.wireType = wire;
		switch (wire) {
		case 0:
			if (readVarint(data, &offset, &field.integer) != VarintResult::Complete)
				return false;
			break;
		case 1:
			if (data.size() - offset < 8)
				return false;
			offset += 8;
			break;
		case 2: {
			quint64 length = 0;
			if (readVarint(data, &offset, &length) != VarintResult::Complete
			    || length > static_cast<quint64>(data.size() - offset))
				return false;
			field.bytes = data.mid(offset, static_cast<qsizetype>(length));
			offset += static_cast<qsizetype>(length);
			break;
		}
		case 5:
			if (data.size() - offset < 4)
				return false;
			offset += 4;
			break;
		default:
			return false;
		}
		fields->append(std::move(field));
	}
	return true;
}
} // namespace

QVector<QByteArray> takeLengthDelimitedFrames(QByteArray &buffer, qsizetype maxFrameBytes)
{
	QVector<QByteArray> frames;
	if (maxFrameBytes < 1 || buffer.isEmpty())
		return frames;
	qsizetype offset = 0;
	while (offset < buffer.size()) {
		const qsizetype frameStart = offset;
		quint64 length = 0;
		const VarintResult result = readVarint(buffer, &offset, &length);
		if (result == VarintResult::Incomplete) {
			offset = frameStart;
			break;
		}
		if (result == VarintResult::Invalid || length > static_cast<quint64>(maxFrameBytes)) {
			buffer.clear();
			return {};
		}
		if (length > static_cast<quint64>(buffer.size() - offset)) {
			offset = frameStart;
			break;
		}
		frames.append(buffer.mid(offset, static_cast<qsizetype>(length)));
		offset += static_cast<qsizetype>(length);
	}
	if (offset > 0)
		buffer.remove(0, offset);
	if (buffer.size() > maxFrameBytes + 10)
		buffer.clear();
	return frames;
}

QString extractSegmentUri(const QByteArray &chunkedEntry)
{
	QVector<Field> entries;
	if (!readFields(chunkedEntry, &entries))
		return {};
	for (const Field &entry : entries) {
		if (entry.number != 1 || entry.wireType != 2)
			continue;
		QVector<Field> segment;
		if (!readFields(entry.bytes, &segment))
			continue;
		for (const Field &field : segment) {
			if (field.number == 3 && field.wireType == 2)
				return QString::fromUtf8(field.bytes).trimmed();
		}
	}
	return {};
}

qint64 extractNextStreamAt(const QByteArray &chunkedEntry)
{
	QVector<Field> entries;
	if (!readFields(chunkedEntry, &entries))
		return 0;
	for (const Field &entry : entries) {
		if (entry.number != 4 || entry.wireType != 2)
			continue;
		QVector<Field> next;
		if (!readFields(entry.bytes, &next))
			continue;
		for (const Field &field : next) {
			if (field.number == 1 && field.wireType == 0
			    && field.integer <= static_cast<quint64>(std::numeric_limits<qint64>::max()))
				return static_cast<qint64>(field.integer);
		}
	}
	return 0;
}

bool extractChat(const QByteArray &chunkedMessage, Comment *comment)
{
	if (!comment)
		return false;
	*comment = {};
	QVector<Field> outer;
	if (!readFields(chunkedMessage, &outer))
		return false;
	for (const Field &field : outer) {
		if (field.number == 1 && field.wireType == 2) {
			QVector<Field> meta;
			if (readFields(field.bytes, &meta)) {
				for (const Field &item : meta) {
					if (item.number == 1 && item.wireType == 2)
						comment->messageId = QString::fromUtf8(item.bytes);
				}
			}
		}
		if (field.number != 2 || field.wireType != 2)
			continue;
		QVector<Field> message;
		if (!readFields(field.bytes, &message))
			continue;
		for (const Field &payload : message) {
			if (payload.number != 1 || payload.wireType != 2)
				continue;
			QVector<Field> chat;
			if (!readFields(payload.bytes, &chat))
				continue;
			for (const Field &item : chat) {
				if (item.number == 1 && item.wireType == 2)
					comment->content = QString::fromUtf8(item.bytes);
				else if (item.number == 2 && item.wireType == 2)
					comment->userName = QString::fromUtf8(item.bytes);
				else if (item.number == 5 && item.wireType == 0)
					comment->userId = QString::number(item.integer);
				else if (item.number == 6 && item.wireType == 2 && comment->userId.isEmpty())
					comment->userId = QString::fromUtf8(item.bytes);
			}
			return !comment->content.trimmed().isEmpty();
		}
	}
	return false;
}
} // namespace NicoProtocol
