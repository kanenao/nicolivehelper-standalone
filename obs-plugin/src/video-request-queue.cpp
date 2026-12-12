#include "video-request-queue.hpp"

#include <QFileInfo>
#include <QHostAddress>
#include <QSet>
#include <QUrl>

namespace {
const QSet<QString> &supportedExtensions()
{
	static const QSet<QString> extensions{
		QStringLiteral("mp4"), QStringLiteral("mkv"), QStringLiteral("mov"),
		QStringLiteral("webm"), QStringLiteral("avi"), QStringLiteral("m4v"),
		QStringLiteral("mpg"), QStringLiteral("mpeg"), QStringLiteral("ts"),
		QStringLiteral("flv"), QStringLiteral("wmv"), QStringLiteral("3gp")
	};
	return extensions;
}

bool fail(QString *error, const QString &message)
{
	if (error)
		*error = message;
	return false;
}
} // namespace

bool VideoRequestQueue::normalizeSource(const QString &input, QString *normalized,
					bool *localFile, QString *error)
{
	if (normalized)
		normalized->clear();
	if (localFile)
		*localFile = false;

	const QString raw = input.trimmed();
	if (raw.size() > 2048)
		return fail(error, QStringLiteral("動画URL・ファイルパスは2048文字以内にしてください"));
	if (raw.isEmpty())
		return fail(error, QStringLiteral("動画ファイルまたはHTTPS動画URLを入力してください"));

	const QFileInfo fileInfo(raw);
	if (fileInfo.exists()) {
		if (!fileInfo.isFile())
			return fail(error, QStringLiteral("指定したパスはファイルではありません"));
		if (!supportedExtensions().contains(fileInfo.suffix().toLower()))
			return fail(error, QStringLiteral("対応していない動画形式です"));
		const QString canonicalPath = fileInfo.canonicalFilePath();
		if (canonicalPath.isEmpty())
			return fail(error, QStringLiteral("動画ファイルの絶対パスを取得できません"));
		if (normalized)
			*normalized = canonicalPath;
		if (localFile)
			*localFile = true;
		return true;
	}

	const QUrl url(raw, QUrl::StrictMode);
	if (!url.isValid() || url.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) != 0
	    || url.host().isEmpty())
		return fail(error, QStringLiteral("外部動画URLはHTTPSのみ対応しています"));
	if (!url.userInfo().isEmpty())
		return fail(error, QStringLiteral("ユーザー名・パスワードを含むURLは使用できません"));
	if (url.port(-1) != -1 && url.port(-1) != 443)
		return fail(error, QStringLiteral("動画URLのポートは標準HTTPS（443）のみ対応しています"));

	const QString host = url.host().toLower();
	if (host == QStringLiteral("localhost") || host.endsWith(QStringLiteral(".localhost"))
	    || host.endsWith(QStringLiteral(".local")) || host.endsWith(QStringLiteral(".internal"))
	    || host.endsWith(QStringLiteral(".lan")))
		return fail(error, QStringLiteral("ローカルネットワーク向けURLは使用できません"));
	QHostAddress address;
	if (address.setAddress(host))
		return fail(error, QStringLiteral("IPアドレスを直接指定した動画URLは使用できません"));

	const QString extension = QFileInfo(url.path()).suffix().toLower();
	if (!supportedExtensions().contains(extension))
		return fail(error, QStringLiteral("動画ファイルへ直接アクセスするHTTPS URLを指定してください。配信ページURLは未対応です"));

	if (normalized)
		*normalized = url.toString(QUrl::FullyEncoded);
	return true;
}

bool VideoRequestQueue::enqueue(const QString &title, const QString &source, QString *error)
{
	if (m_items.size() >= MaxRequests)
		return fail(error, QStringLiteral("動画リクエストは最大100件まで登録できます"));

	QString normalized;
	bool localFile = false;
	if (!normalizeSource(source, &normalized, &localFile, error))
		return false;

	QString safeTitle = title.trimmed();
	if (safeTitle.isEmpty()) {
		safeTitle = localFile ? QFileInfo(normalized).completeBaseName()
				      : QFileInfo(QUrl(normalized).path()).completeBaseName();
	}
	if (safeTitle.isEmpty())
		safeTitle = QStringLiteral("動画リクエスト");
	safeTitle.remove(QChar(0));
	if (safeTitle.size() > 80)
		return fail(error, QStringLiteral("動画タイトルは80文字以内にしてください"));

	for (const VideoRequest &item : m_items) {
		if (item.source == normalized)
			return fail(error, QStringLiteral("同じ動画はすでにキューに登録されています"));
	}

	m_items.append({safeTitle, normalized, localFile});
	if (error)
		error->clear();
	return true;
}

bool VideoRequestQueue::removeAt(int index)
{
	if (index < 0 || index >= m_items.size())
		return false;
	m_items.removeAt(index);
	return true;
}

bool VideoRequestQueue::move(int from, int to)
{
	if (from < 0 || from >= m_items.size() || to < 0 || to >= m_items.size())
		return false;
	if (from == to)
		return true;
	const VideoRequest item = m_items.takeAt(from);
	m_items.insert(to, item);
	return true;
}

bool VideoRequestQueue::takeNext(VideoRequest *request)
{
	if (m_items.isEmpty() || !request)
		return false;
	*request = m_items.takeFirst();
	return true;
}

void VideoRequestQueue::clear()
{
	m_items.clear();
}
