#pragma once

#include <QVector>
#include <QString>

struct VideoRequest {
	QString title;
	QString source;
	bool localFile = false;
	QString platformUrl;
};

class VideoRequestQueue final {
public:
	static constexpr int MaxRequests = 100;

	bool enqueue(const QString &title, const QString &source, QString *error = nullptr, const QString &platformUrl = {});
	bool removeAt(int index);
	bool move(int from, int to);
	bool takeNext(VideoRequest *request);
	void clear();

	const QVector<VideoRequest> &items() const { return m_items; }
	bool isEmpty() const { return m_items.isEmpty(); }
	int size() const { return m_items.size(); }

	static QString normalizePlatformUrl(const QString &input);
	static bool normalizeSource(const QString &input, QString *normalized,
				    bool *localFile, QString *error = nullptr);

private:
	QVector<VideoRequest> m_items;
};
