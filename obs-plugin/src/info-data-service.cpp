#include "info-data-service.hpp"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QTimeZone>
#include <QSet>
#include <QUrl>
#include <QXmlStreamReader>

#include <memory>
#include <utility>

namespace {
constexpr qsizetype kMaxWeatherBytes = 1024 * 1024;
constexpr qsizetype kMaxFeedBytes = 2 * 1024 * 1024;
constexpr int kRequestTimeoutMs = 15000;

QString cleanText(QString value, int maxLength = 180)
{
	value.replace(QRegularExpression(QStringLiteral("\\s+")), QStringLiteral(" "));
	value = value.trimmed();
	if (value.size() > maxLength)
		value = value.left(maxLength - 1) + QChar(0x2026);
	return value;
}

QString formatJst(const QString &value)
{
	const QDateTime dateTime = QDateTime::fromString(value, Qt::ISODate);
	return dateTime.isValid()
		? dateTime.toOffsetFromUtc(9 * 60 * 60).toString(QStringLiteral("MM/dd HH:mm"))
		: QString();
}

bool isRelevantBulletin(const QString &title)
{
	static const QStringList keywords = {
		QStringLiteral("震度速報"), QStringLiteral("震源"), QStringLiteral("地震情報"),
		QStringLiteral("津波"), QStringLiteral("噴火"), QStringLiteral("火山"),
		QStringLiteral("気象警報"), QStringLiteral("気象注意報"),
		QStringLiteral("大雨"), QStringLiteral("暴風"), QStringLiteral("暴風雪"),
		QStringLiteral("洪水"), QStringLiteral("土砂災害"), QStringLiteral("竜巻"),
		QStringLiteral("高潮"), QStringLiteral("大雪"), QStringLiteral("波浪"),
		QStringLiteral("雷"), QStringLiteral("なだれ"), QStringLiteral("着氷"),
		QStringLiteral("着雪"), QStringLiteral("低温"), QStringLiteral("乾燥")
	};

	for (const QString &keyword : keywords) {
		if (title.contains(keyword, Qt::CaseInsensitive))
			return true;
	}
	return false;
}

QString firstNonEmpty(const QJsonArray &values)
{
	for (const QJsonValue &value : values) {
		const QString text = value.toString().trimmed();
		if (!text.isEmpty())
			return text;
	}
	return {};
}
} // namespace

InfoDataService::InfoDataService(QObject *parent)
	: QObject(parent), m_network()
{
	m_weatherTimer.setInterval(30 * 60 * 1000);
	m_newsTimer.setInterval(5 * 60 * 1000);
	m_alertTimer.setInterval(60 * 1000);

	connect(&m_weatherTimer, &QTimer::timeout, this, &InfoDataService::refreshWeather);
	connect(&m_newsTimer, &QTimer::timeout, this, &InfoDataService::refreshNews);
	connect(&m_alertTimer, &QTimer::timeout, this, &InfoDataService::refreshAlerts);
}

void InfoDataService::start()
{
	if (m_running)
		return;

	m_running = true;
	m_weatherTimer.start();
	m_newsTimer.start();
	m_alertTimer.start();
	setStatus(QStringLiteral("情報取得を開始しました"));
	refreshWeather();
	refreshNews();
	refreshAlerts();
}

void InfoDataService::stop()
{
	if (!m_running)
		return;

	m_running = false;
	m_weatherTimer.stop();
	m_newsTimer.stop();
	m_alertTimer.stop();
	setStatus(QStringLiteral("情報取得を停止中"));
}

void InfoDataService::configure(const QString &areaCode, const QString &newsFeedUrl)
{
	static const QRegularExpression areaPattern(QStringLiteral("^[0-9]{6}$"));
	const QString normalizedArea = areaCode.trimmed();
	if (areaPattern.match(normalizedArea).hasMatch())
		m_areaCode = normalizedArea;

	const QUrl feedUrl(newsFeedUrl.trimmed());
	if (feedUrl.isValid() && feedUrl.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) == 0
	    && !feedUrl.host().isEmpty()) {
		m_newsFeedUrl = feedUrl.toString();
	}

	if (m_running) {
		refreshWeather();
		refreshNews();
	}
}

void InfoDataService::setStatus(const QString &text)
{
	m_status = text;
	emit serviceStatusChanged(m_status);
}

void InfoDataService::request(const QUrl &url, qsizetype maxBytes,
			      SuccessHandler success, FailureHandler failure)
{
	if (!url.isValid() || url.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) != 0
	    || url.host().isEmpty()) {
		failure(QStringLiteral("HTTPS以外のURLは取得できません"));
		return;
	}

	QNetworkRequest networkRequest(url);
	networkRequest.setHeader(QNetworkRequest::UserAgentHeader,
				 QStringLiteral("KANACHIN-LIVE-INFO-OBS/0.1"));
	networkRequest.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
				    QNetworkRequest::NoLessSafeRedirectPolicy);
	networkRequest.setTransferTimeout(kRequestTimeoutMs);

	QNetworkReply *reply = m_network.get(networkRequest);
	auto body = std::make_shared<QByteArray>();

	connect(reply, &QNetworkReply::readyRead, this, [reply, body, maxBytes]() {
		body->append(reply->readAll());
		if (body->size() > maxBytes)
			reply->abort();
	});

	connect(reply, &QNetworkReply::finished, this,
		[this, reply, body, maxBytes, success = std::move(success),
		 failure = std::move(failure)]() mutable {
			body->append(reply->readAll());
			const int httpStatus =
				reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
			const auto networkError = reply->error();
			const QString errorText = reply->errorString();
			reply->deleteLater();

			if (body->size() > maxBytes) {
				failure(QStringLiteral("取得データが上限サイズを超えました"));
				return;
			}
			if (networkError != QNetworkReply::NoError || httpStatus >= 400) {
				failure(QStringLiteral("通信エラー: %1 (HTTP %2)")
						.arg(errorText).arg(httpStatus));
				return;
			}
			success(*body);
		});
}

void InfoDataService::refreshWeather()
{
	if (!m_running || m_weatherPending)
		return;

	m_weatherPending = true;
	const QUrl url(QStringLiteral(
		"https://www.jma.go.jp/bosai/forecast/data/forecast/%1.json").arg(m_areaCode));

	request(url, kMaxWeatherBytes,
		[this](const QByteArray &payload) {
			m_weatherPending = false;
			const QString result = parseForecastPayload(payload, m_areaCode);
			if (result.isEmpty()) {
				setStatus(QStringLiteral("天気予報の形式を確認できません。前回データを保持しています"));
				return;
			}
			m_lastWeather = result + QStringLiteral("｜取得 ") +
				QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
			emit weatherChanged(m_lastWeather);
			setStatus(QStringLiteral("天気予報を更新しました"));
		},
		[this](const QString &error) {
			m_weatherPending = false;
			setStatus(QStringLiteral("天気予報の更新失敗。前回データを保持しています: %1").arg(error));
		});
}

void InfoDataService::refreshNews()
{
	if (!m_running || m_newsPending)
		return;

	m_newsPending = true;
	request(QUrl(m_newsFeedUrl), kMaxFeedBytes,
		[this](const QByteArray &payload) {
			m_newsPending = false;
			const QStringList headlines = parseRssPayload(payload, 5);
			if (headlines.isEmpty()) {
				setStatus(QStringLiteral("ニュースRSSを解析できません。前回データを保持しています"));
				return;
			}
			m_lastNews = headlines;
			emit newsChanged(m_lastNews);
			setStatus(QStringLiteral("ニュースを更新しました"));
		},
		[this](const QString &error) {
			m_newsPending = false;
			setStatus(QStringLiteral("ニュース更新失敗。前回データを保持しています: %1").arg(error));
		});
}

void InfoDataService::refreshAlerts()
{
	if (!m_running || m_alertsPending)
		return;

	m_alertsPending = true;
	const QStringList feeds = {
		QStringLiteral("https://www.data.jma.go.jp/developer/xml/feed/eqvol.xml"),
		QStringLiteral("https://www.data.jma.go.jp/developer/xml/feed/extra.xml"),
		QStringLiteral("https://www.data.jma.go.jp/developer/xml/feed/other.xml")
	};
	auto combined = std::make_shared<QStringList>();
	auto remaining = std::make_shared<int>(feeds.size());
	auto successes = std::make_shared<int>(0);

	for (const QString &feed : feeds) {
		request(QUrl(feed), kMaxFeedBytes,
			[this, combined, remaining, successes](const QByteArray &payload) {
				++(*successes);
				const QStringList parsed = parseJmaAtomPayload(payload, 10);
				for (const QString &item : parsed) {
					if (!combined->contains(item))
						combined->append(item);
				}
				--(*remaining);
				if (*remaining != 0)
					return;

				m_alertsPending = false;
				if (*successes == 0) {
					setStatus(QStringLiteral("気象庁速報を取得できません。前回データを保持しています"));
					return;
				}
				while (combined->size() > 8)
					combined->removeLast();
				m_lastAlerts = *combined;
				emit alertsChanged(m_lastAlerts);
				setStatus(QStringLiteral("気象庁の発表情報を更新しました"));
			},
			[this, combined, remaining, successes](const QString &) {
				--(*remaining);
				if (*remaining != 0)
					return;

				m_alertsPending = false;
				if (*successes == 0) {
					setStatus(QStringLiteral("気象庁速報の取得に失敗。前回データを保持しています"));
					return;
				}
				while (combined->size() > 8)
					combined->removeLast();
				m_lastAlerts = *combined;
				emit alertsChanged(m_lastAlerts);
				setStatus(QStringLiteral("気象庁の発表情報を一部更新しました"));
			});
	}
}

QString InfoDataService::parseForecastPayload(const QByteArray &payload, const QString &areaCode)
{
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(payload, &parseError);
	if (parseError.error != QJsonParseError::NoError || !document.isArray())
		return {};

	const QJsonArray reports = document.array();
	if (reports.isEmpty())
		return {};

	const QJsonObject report = reports.first().toObject();
	QString areaName;
	QString weather;
	QString wind;
	QString precipitation;

	const QJsonArray seriesList = report.value(QStringLiteral("timeSeries")).toArray();
	for (const QJsonValue &seriesValue : seriesList) {
		const QJsonObject series = seriesValue.toObject();
		const QJsonArray areas = series.value(QStringLiteral("areas")).toArray();
		for (const QJsonValue &areaValue : areas) {
			const QJsonObject area = areaValue.toObject();
			const QJsonObject areaInfo = area.value(QStringLiteral("area")).toObject();
			if (areaInfo.value(QStringLiteral("code")).toString() != areaCode)
				continue;

			if (areaName.isEmpty())
				areaName = areaInfo.value(QStringLiteral("name")).toString();
			if (weather.isEmpty())
				weather = firstNonEmpty(area.value(QStringLiteral("weathers")).toArray());
			if (wind.isEmpty())
				wind = firstNonEmpty(area.value(QStringLiteral("winds")).toArray());
			if (precipitation.isEmpty())
				precipitation = firstNonEmpty(area.value(QStringLiteral("pops")).toArray());
		}
	}

	if (areaName.isEmpty() || (weather.isEmpty() && wind.isEmpty() && precipitation.isEmpty()))
		return {};

	QStringList parts;
	parts << areaName;
	if (!weather.isEmpty())
		parts << weather;
	if (!precipitation.isEmpty())
		parts << QStringLiteral("降水確率 %1%").arg(precipitation);
	if (!wind.isEmpty())
		parts << QStringLiteral("風 %1").arg(wind);
	const QString issued = formatJst(report.value(QStringLiteral("reportDatetime")).toString());
	if (!issued.isEmpty())
		parts << QStringLiteral("発表 %1").arg(issued);

	return parts.join(QStringLiteral("｜"));
}

QStringList InfoDataService::parseRssPayload(const QByteArray &payload, int limit)
{
	QXmlStreamReader xml(payload);
	QStringList results;
	bool insideItem = false;
	QString title;
	QString published;

	while (!xml.atEnd() && results.size() < limit) {
		xml.readNext();

		if (xml.isStartElement()) {
			const QString name = xml.name().toString();
			if (!insideItem && (name == QStringLiteral("item") || name == QStringLiteral("entry"))) {
				insideItem = true;
				title.clear();
				published.clear();
			} else if (insideItem && name == QStringLiteral("title")) {
				title = cleanText(xml.readElementText(), 180);
			} else if (insideItem && (name == QStringLiteral("pubDate")
						  || name == QStringLiteral("published")
						  || name == QStringLiteral("updated"))) {
				published = cleanText(xml.readElementText(), 60);
			}
		} else if (xml.isEndElement() && insideItem
			   && (xml.name() == QStringLiteral("item") || xml.name() == QStringLiteral("entry"))) {
			if (!title.isEmpty()) {
				if (!published.isEmpty())
					title += QStringLiteral("　（%1）").arg(published);
				results.append(title);
			}
			insideItem = false;
		}
	}

	return xml.hasError() ? QStringList{} : results;
}

QStringList InfoDataService::parseJmaAtomPayload(const QByteArray &payload, int limit)
{
	QXmlStreamReader xml(payload);
	QStringList results;
	bool insideEntry = false;
	QString title;
	QString updated;

	while (!xml.atEnd() && results.size() < limit) {
		xml.readNext();

		if (xml.isStartElement()) {
			const QString name = xml.name().toString();
			if (!insideEntry && name == QStringLiteral("entry")) {
				insideEntry = true;
				title.clear();
				updated.clear();
			} else if (insideEntry && name == QStringLiteral("title")) {
				title = cleanText(xml.readElementText(), 180);
			} else if (insideEntry && name == QStringLiteral("updated")) {
				updated = cleanText(xml.readElementText(), 60);
			}
		} else if (xml.isEndElement() && insideEntry
			   && xml.name() == QStringLiteral("entry")) {
			if (!title.isEmpty() && isRelevantBulletin(title)) {
				const QString time = formatJst(updated);
				QString line = QStringLiteral("気象庁｜%1").arg(title);
				if (!time.isEmpty())
					line += QStringLiteral("（%1発表）").arg(time);
				results.append(line);
			}
			insideEntry = false;
		}
	}

	return xml.hasError() ? QStringList{} : results;
}
