#include "info-data-service.hpp"
#include "live-info-state.hpp"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QLocale>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSet>
#include <QHash>
#include <QUrl>
#include <QXmlStreamReader>

#include <algorithm>
#include <cmath>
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


QString jsonCount(const QJsonObject &object, const QString &key)
{
	const QJsonValue value = object.value(key);
	qlonglong number = -1;
	if (value.isDouble()) {
		const double raw = value.toDouble();
		if (std::isfinite(raw) && raw >= 0 && raw <= 9007199254740991.0
		    && std::floor(raw) == raw)
			number = static_cast<qlonglong>(raw);
	} else if (value.isString()) {
		const QString raw = value.toString();
		static const QRegularExpression digits(QStringLiteral("^[0-9]{1,15}$"));
		if (digits.match(raw).hasMatch())
			number = raw.toLongLong();
	}
	return number >= 0 ? QLocale(QLocale::Japanese).toString(number) : QStringLiteral("—");
}

QString jsonTimestamp(const QJsonObject &object, const QString &key)
{
	const QDateTime dateTime = QDateTime::fromString(
		object.value(key).toString(), Qt::ISODate);
	return dateTime.isValid()
		? dateTime.toOffsetFromUtc(9 * 60 * 60).toString(QStringLiteral("HH:mm:ss"))
		: QStringLiteral("時刻未取得");
}

QString jsonSafeText(const QJsonObject &object, const QString &key, int limit)
{
	return cleanText(object.value(key).toString(), limit);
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
	m_webCommentsTimer.setInterval(3000);
	m_sharedPollTimer.setInterval(3000);
	connect(&m_sharedPollTimer, &QTimer::timeout, this, &InfoDataService::refreshSharedPoll);
	connect(&m_webCommentsTimer, &QTimer::timeout, this, &InfoDataService::refreshWebComments);
    m_earthquakeTimer.setInterval(60 * 1000);
    connect(&m_earthquakeTimer, &QTimer::timeout, this, &InfoDataService::refreshEarthquakes);
    connect(&m_weatherTimer, &QTimer::timeout, this, &InfoDataService::refreshNationwideWeather);
	m_newsTimer.setInterval(5 * 60 * 1000);
	m_alertTimer.setInterval(60 * 1000);
	m_rankingTimer.setInterval(10 * 1000);
	m_reviewedAiTimer.setInterval(10 * 1000);
	m_officialGiftTimer.setInterval(60 * 1000);
	connect(&m_officialGiftTimer, &QTimer::timeout, this, &InfoDataService::refreshOfficialGifts);
	m_reviewedAiExpiryTimer.setSingleShot(true);
	connect(&m_reviewedAiExpiryTimer, &QTimer::timeout, this, &InfoDataService::clearReviewedAi);

	connect(&m_weatherTimer, &QTimer::timeout, this, &InfoDataService::refreshWeather);
	connect(&m_newsTimer, &QTimer::timeout, this, &InfoDataService::refreshNews);
	connect(&m_alertTimer, &QTimer::timeout, this, &InfoDataService::refreshAlerts);
	connect(&m_rankingTimer, &QTimer::timeout, this, &InfoDataService::refreshRankings);
	connect(&m_reviewedAiTimer, &QTimer::timeout, this, &InfoDataService::refreshReviewedAi);
}

void InfoDataService::start()
{
	if (m_running)
		return;

	m_running = true;
	m_weatherTimer.start();
    m_earthquakeTimer.start();
    refreshNationwideWeather();
    refreshEarthquakes();
	m_newsTimer.start();
	m_alertTimer.start();
	m_rankingTimer.start();
	m_reviewedAiTimer.start();
	m_officialGiftTimer.start();
	refreshOfficialGifts();
	setStatus(QStringLiteral("情報取得を開始しました"));
	refreshWeather();
	refreshNews();
	refreshAlerts();
	refreshRankings();
	refreshReviewedAi();
}

void InfoDataService::stop()
{
	if (!m_running)
		return;

	m_running = false;
	setWebCommentsEnabled(false);
	setSharedPollEnabled(false);
	m_weatherTimer.stop();
    m_earthquakeTimer.stop();
    ++m_disasterGeneration;
    liveInfoState().setEarthquake({}, false);
    liveInfoState().setNationwideWeather({});
	m_newsTimer.stop();
	m_alertTimer.stop();
	m_rankingTimer.stop();
	m_reviewedAiTimer.stop();
	m_officialGiftTimer.stop();
	liveInfoState().setOfficialGifts({});
	++m_reviewedAiGeneration;
	clearReviewedAi();
	setStatus(QStringLiteral("情報取得を停止中"));
}

void InfoDataService::configure(const QString &areaCode, const QString &newsFeedUrl, const QString &rankingApiBaseUrl)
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

	QUrl rankingUrl(rankingApiBaseUrl.trimmed());
	if (rankingUrl.isValid()
	    && rankingUrl.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) == 0
	    && !rankingUrl.host().isEmpty() && rankingUrl.userName().isEmpty()
	    && rankingUrl.password().isEmpty() && rankingUrl.query().isEmpty()
	    && rankingUrl.fragment().isEmpty()) {
		rankingUrl.setPath(QString());
		const QString nextBase = rankingUrl.toString(QUrl::FullyEncoded);
		if (nextBase != m_rankingApiBaseUrl) {
			++m_reviewedAiGeneration;
			++m_webCommentsGeneration;
			m_webCommentFeed.reset();
			++m_sharedPollGeneration;
			m_sharedPoll={};
			m_sharedPollHealthy=false;
			clearReviewedAi();
			liveInfoState().setOfficialGifts({});
			m_rankingApiBaseUrl = nextBase;
		}
	}

	if (m_running) {
		refreshWeather();
		refreshNews();
		refreshRankings();
		refreshReviewedAi();
	}
}

void InfoDataService::setStatus(const QString &text)
{
	m_status = text;
	liveInfoState().setServiceStatus(m_status);
	emit serviceStatusChanged(m_status);
}

void InfoDataService::request(const QUrl &url, qsizetype maxBytes,
			      SuccessHandler success, FailureHandler failure, bool sameOriginOnly)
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
				    sameOriginOnly ? QNetworkRequest::SameOriginRedirectPolicy : QNetworkRequest::NoLessSafeRedirectPolicy);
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

void InfoDataService::setWebCommentsEnabled(bool enabled)
{
    enabled = enabled && m_running;
    if (enabled == m_webCommentsEnabled) return;
    m_webCommentsEnabled = enabled;
    ++m_webCommentsGeneration;
    m_webCommentFeed.reset();
    if (enabled) {
        m_webCommentsTimer.start();
        refreshWebComments();
    } else {
        m_webCommentsTimer.stop();
    }
}

void InfoDataService::refreshWebComments()
{
    if (!m_running || !m_webCommentsEnabled || m_webCommentsPending) return;
    m_webCommentsPending = true;
    const auto generation = m_webCommentsGeneration;
    const auto fail = [this,generation](const QString &) {
        m_webCommentsPending = false;
        if (!m_webCommentsEnabled || generation != m_webCommentsGeneration) return;
        m_webCommentFeed.reset();
        liveInfoState().setFlowCommentsEnabled(false);
        emit webCommentsStatusChanged(QStringLiteral("Web承認コメント未取得／表示停止"));
    };
    request(QUrl(m_rankingApiBaseUrl + QStringLiteral("/api/independent-tv?mode=comments")), 32768,
        [this,generation,fail](const QByteArray &payload) {
            m_webCommentsPending=false;
            if (!m_running || !m_webCommentsEnabled || generation != m_webCommentsGeneration) return;
            const auto now=QDateTime::currentMSecsSinceEpoch();
            QList<ApprovedWebComment> items;
            if (!WebCommentFeed::parse(payload,now,items)) { fail({}); return; }
            const auto state=liveInfoState().snapshot();
            if (!state.streaming || !state.earthquakeFeedHealthy || state.earthquake.level>0) { m_webCommentFeed.reset(); return; }
            for (const auto &text : m_webCommentFeed.accept(items,now)) emit webCommentReceived(text);
            emit webCommentsStatusChanged(QStringLiteral("Web承認コメント｜受信正常"));
        }, fail, true);
}

void InfoDataService::setSharedPollEnabled(bool enabled)
{
    enabled=enabled && m_running;
    if (enabled==m_sharedPollEnabled) return;
    m_sharedPollEnabled=enabled;
    ++m_sharedPollGeneration;
    m_sharedPoll={};
    m_sharedPollHealthy=false;
    if (enabled) { m_sharedPollTimer.start(); refreshSharedPoll(); }
    else m_sharedPollTimer.stop();
}

QString InfoDataService::sharedPollText() const
{
    if (!m_sharedPollEnabled) return QStringLiteral("共通アンケート｜監視停止");
    const auto state=liveInfoState().snapshot();
    if (!state.streaming || !state.earthquakeFeedHealthy || state.earthquake.level>0)
        return QStringLiteral("共通アンケート｜防災優先・表示停止");
    if (!m_sharedPollHealthy) return QStringLiteral("共通アンケート｜未取得／停止中");
    return m_sharedPoll.display(QDateTime::currentMSecsSinceEpoch());
}

void InfoDataService::refreshSharedPoll()
{
    if (!m_running || !m_sharedPollEnabled || m_sharedPollPending) return;
    const auto state=liveInfoState().snapshot();
    if (!state.streaming || !state.earthquakeFeedHealthy || state.earthquake.level>0) {
        m_sharedPoll={}; m_sharedPollHealthy=false; return;
    }
    m_sharedPollPending=true;
    const auto generation=m_sharedPollGeneration;
    const auto failed=[this,generation](const QString &) {
        m_sharedPollPending=false;
        if (generation!=m_sharedPollGeneration) return;
        m_sharedPoll={}; m_sharedPollHealthy=false;
    };
    request(QUrl(m_rankingApiBaseUrl+QStringLiteral("/api/independent-tv?mode=poll")),4096,
        [this,generation,failed](const QByteArray &payload) {
            m_sharedPollPending=false;
            if (!m_running || !m_sharedPollEnabled || generation!=m_sharedPollGeneration) return;
            const auto current=liveInfoState().snapshot();
            if (!current.streaming || !current.earthquakeFeedHealthy || current.earthquake.level>0) { failed({}); return; }
            SharedTvPoll poll;
            if (!SharedTvPoll::parse(payload,QDateTime::currentMSecsSinceEpoch(),poll)) { failed({}); return; }
            m_sharedPoll=poll; m_sharedPollHealthy=true;
        },failed,true);
}

QString InfoDataService::parseRegionalForecast(const QByteArray &payload, const QString &areaCode)
{
    const auto reports = QJsonDocument::fromJson(payload).array();
    if (reports.isEmpty()) return {};
    const auto report = reports.first().toObject();
    const QString issued = formatJst(report.value(QStringLiteral("reportDatetime")).toString());
    if (issued.isEmpty()) return {};
    for (const auto &v : report.value(QStringLiteral("timeSeries")).toArray()) {
        const auto series = v.toObject();
        const auto times = series.value(QStringLiteral("timeDefines")).toArray();
        if (times.isEmpty()) continue;
        const auto target = QDateTime::fromString(times.first().toString(), Qt::ISODate);
        if (!target.isValid()) continue;
        for (const auto &a : series.value(QStringLiteral("areas")).toArray()) {
            const auto area = a.toObject();
            if (area.value(QStringLiteral("area")).toObject().value(QStringLiteral("code")).toString() != areaCode) continue;
            const auto weather = area.value(QStringLiteral("weathers")).toArray();
            if (weather.isEmpty() || weather.first().toString().trimmed().isEmpty()) continue;
            return QStringLiteral("%1｜%2対象｜発表 %3").arg(cleanText(weather.first().toString(), 90),
                target.toOffsetFromUtc(9 * 60 * 60).toString(QStringLiteral("MM/dd HH:mm")), issued);
        }
    }
    return {};
}

void InfoDataService::refreshNationwideWeather()
{
    if (!m_running || m_nationwidePending) return;
    m_nationwidePending = true;
    struct Region { const char *office; const char *area; const char *label; };
    static const Region regions[] = {
        {"016000","016010","札幌周辺"}, {"040000","040010","仙台周辺"},
        {"130000","130010","東京地方"}, {"150000","150010","新潟周辺"},
        {"230000","230010","名古屋周辺"}, {"270000","270000","大阪府"},
        {"340000","340010","広島周辺"}, {"370000","370000","香川県"},
        {"400000","400010","福岡周辺"}, {"471000","471010","沖縄本島中南部"}
    };
    const int count = static_cast<int>(sizeof(regions) / sizeof(regions[0]));
    auto rows = std::make_shared<QStringList>();
    for (int i = 0; i < count; ++i) rows->append(QString::fromUtf8(regions[i].label) + QStringLiteral("｜取得できません"));
    auto remaining = std::make_shared<int>(count);
    const auto generation = m_disasterGeneration;
    for (int i = 0; i < count; ++i) {
        const QString label = QString::fromUtf8(regions[i].label);
        const QString area = QString::fromLatin1(regions[i].area);
        const auto finish = [this, rows, remaining, generation]() {
            if (--(*remaining) != 0) return;
            m_nationwidePending = false;
            if (m_running && generation == m_disasterGeneration)
                liveInfoState().setNationwideWeather(*rows);
        };
        request(QUrl(QStringLiteral("https://www.jma.go.jp/bosai/forecast/data/forecast/%1.json").arg(QString::fromLatin1(regions[i].office))), kMaxWeatherBytes,
            [rows, i, label, area, finish](const QByteArray &payload) {
                const QString value = parseRegionalForecast(payload, area);
                if (!value.isEmpty()) (*rows)[i] = label + QStringLiteral("｜") + value;
                finish();
            }, [finish](const QString &) { finish(); });
    }
}

EarthquakeReport InfoDataService::parseEarthquakePayload(const QByteArray &payload, qint64 now)
{
    const auto rows = QJsonDocument::fromJson(payload).array();
    if (rows.size() > 3000) return {};
    const QStringList intensities = {QStringLiteral("1"), QStringLiteral("2"), QStringLiteral("3"),
        QStringLiteral("4"), QStringLiteral("5-"), QStringLiteral("5+"), QStringLiteral("6-"),
        QStringLiteral("6+"), QStringLiteral("7")};
    QHash<QString, QJsonObject> latest;
    QHash<QString, qint64> dates;
    for (const auto &v : rows) {
        const auto row = v.toObject();
        const QString id = row.value(QStringLiteral("eid")).toString();
        const auto date = QDateTime::fromString(row.value(QStringLiteral("rdt")).toString(), Qt::ISODate);
        if (!QRegularExpression(QStringLiteral("^[0-9]{14}$")).match(id).hasMatch() || !date.isValid()) continue;
        const qint64 at = date.toMSecsSinceEpoch();
        if (at > now || now - at >= 15 * 60 * 1000) continue;
        const QString title = row.value(QStringLiteral("ttl")).toString();
        if (title != QStringLiteral("震度速報") && title != QStringLiteral("震源・震度情報")
            && title != QStringLiteral("各地の震度に関する情報") && title != QStringLiteral("震源・震度に関する情報")
            && row.value(QStringLiteral("ift")).toString() != QStringLiteral("取消")) continue;
        if (!dates.contains(id) || at > dates.value(id) ||
            (at == dates.value(id) && row.value(QStringLiteral("ift")).toString() == QStringLiteral("取消"))) {
            dates.insert(id, at);
            latest.insert(id, row);
        }
    }
    EarthquakeReport best;
    for (auto it = latest.cbegin(); it != latest.cend(); ++it) {
        const auto &row = it.value();
        if (row.value(QStringLiteral("ift")).toString() == QStringLiteral("取消")) continue;
        const QString raw = row.value(QStringLiteral("maxi")).toString();
        const int level = static_cast<int>(intensities.indexOf(raw)) + 1;
        const qint64 report = dates.value(it.key());
        auto occurred = QDateTime::fromString(row.value(QStringLiteral("at")).toString(), Qt::ISODate);
        if (!occurred.isValid()) continue;
        const qint64 origin = occurred.toMSecsSinceEpoch();
        if (level <= 0 || origin > report || now - origin >= 30 * 60 * 1000 ||
            now - report >= (level >= 5 ? 15 : 5) * 60 * 1000) continue;
        if (best.level && ((best.severe() && level < 5) ||
            (best.severe() == (level >= 5) && report <= best.reportedAt))) continue;
        QString intensity = raw;
        intensity.replace(QStringLiteral("-"), QStringLiteral("弱"));
        intensity.replace(QStringLiteral("+"), QStringLiteral("強"));
        QString mag = row.value(QStringLiteral("mag")).toString();
        if (!QRegularExpression(QStringLiteral("^[0-9]{1,2}(\\.[0-9])?$")).match(mag).hasMatch()) mag.clear();
        best = {it.key(), cleanText(row.value(QStringLiteral("anm")).toString(), 80), intensity, mag, origin, report, level};
    }
    return best;
}

void InfoDataService::refreshEarthquakes()
{
    if (!m_running || m_earthquakePending) return;
    m_earthquakePending = true;
    const auto generation = m_disasterGeneration;
    request(QUrl(QStringLiteral("https://www.jma.go.jp/bosai/quake/data/list.json")), kMaxFeedBytes,
        [this, generation](const QByteArray &payload) {
            m_earthquakePending = false;
            if (!m_running || generation != m_disasterGeneration) return;
            QJsonParseError error;
            const auto document = QJsonDocument::fromJson(payload, &error);
            if (error.error != QJsonParseError::NoError || !document.isArray()) {
                liveInfoState().setEarthquake(liveInfoState().snapshot().earthquake, false);
                return;
            }
            const auto report = parseEarthquakePayload(payload, QDateTime::currentMSecsSinceEpoch());
            liveInfoState().setEarthquake(report, true);
            emit earthquakeChanged(report.level > 0 ? report.eventId + QStringLiteral("｜") + report.text() : QString(), report.severe());
        }, [this, generation](const QString &) {
            m_earthquakePending = false;
            if (m_running && generation == m_disasterGeneration)
                liveInfoState().setEarthquake(liveInfoState().snapshot().earthquake, false);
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
				QDateTime::currentDateTimeUtc().toOffsetFromUtc(9 * 60 * 60)
					.toString(QStringLiteral("HH:mm:ss"));
			liveInfoState().setWeather(m_lastWeather);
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
			liveInfoState().setNews(m_lastNews);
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
				liveInfoState().setAlerts(m_lastAlerts);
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
				liveInfoState().setAlerts(m_lastAlerts);
				emit alertsChanged(m_lastAlerts);
				setStatus(QStringLiteral("気象庁の発表情報を一部更新しました"));
			});
	}
}

QStringList InfoDataService::parseRankingPayload(const QByteArray &payload,
						    const QString &platform, int limit)
{
	if (platform != QStringLiteral("nico") && platform != QStringLiteral("kick"))
		return {};

	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(payload, &parseError);
	if (parseError.error != QJsonParseError::NoError || !document.isObject())
		return {};

	const QJsonObject root = document.object();
	const QString status = root.value(QStringLiteral("status")).toString();
	if (!status.isEmpty() && status != QStringLiteral("ok"))
		return {};

	const QJsonArray entries = root.value(QStringLiteral("entries")).toArray();
	if (entries.isEmpty() || entries.size() > 50)
		return {};

	const int rowLimit = qBound(1, limit, 10);
	QStringList result;
	QString header = platform == QStringLiteral("nico")
		? QStringLiteral("ニコニコ生放送")
		: QStringLiteral("Kick");
	if (root.value(QStringLiteral("stale")).toBool())
		header += QStringLiteral("｜前回保存データ");
	if (root.value(QStringLiteral("fallback")).toBool())
		header += QStringLiteral("｜一部取得");
	header += QStringLiteral("｜取得 ") +
		jsonTimestamp(root, QStringLiteral("fetchedAt"));
	result.append(header);

	const QRegularExpression nicoId(QStringLiteral("^lv[0-9]{5,15}$"));
	const QRegularExpression kickId(QStringLiteral("^[a-z0-9_-]{1,40}$"));
	int rank = 0;
	for (const QJsonValue &value : entries) {
		if (result.size() > rowLimit)
			break;
		if (!value.isObject())
			continue;
		const QJsonObject row = value.toObject();
		const QString id = row.value(QStringLiteral("id")).toString();
		if ((platform == QStringLiteral("nico") && !nicoId.match(id).hasMatch())
		    || (platform == QStringLiteral("kick") && !kickId.match(id).hasMatch()))
			continue;

		const QString name = jsonSafeText(row, QStringLiteral("name"), 60);
		const QString title = jsonSafeText(row, QStringLiteral("title"), 72);
		const QString displayName = name.isEmpty() ? id : name;
		QStringList metrics;
		if (!title.isEmpty())
			metrics.append(title);

		if (platform == QStringLiteral("nico")) {
			metrics.append(QStringLiteral("来場 %1").arg(jsonCount(row, QStringLiteral("visitors"))));
			metrics.append(QStringLiteral("コメ %1").arg(jsonCount(row, QStringLiteral("comments"))));
			metrics.append(QStringLiteral("広告 %1").arg(jsonCount(row, QStringLiteral("advertising"))));
			metrics.append(QStringLiteral("ギフト %1").arg(jsonCount(row, QStringLiteral("gift"))));
		} else {
			metrics.append(QStringLiteral("同接 %1").arg(jsonCount(row, QStringLiteral("viewers"))));
			metrics.append(QStringLiteral("コメ %1").arg(jsonCount(row, QStringLiteral("receivedComments"))));
			metrics.append(QStringLiteral("アクティブ %1").arg(jsonCount(row, QStringLiteral("activeUsers"))));
			metrics.append(QStringLiteral("KICKs %1").arg(jsonCount(row, QStringLiteral("kicksGift"))));
			metrics.append(QStringLiteral("サブ %1").arg(jsonCount(row, QStringLiteral("giftedSubscriptions"))));
		}

		++rank;
		result.append(QStringLiteral("%1位 %2｜%3")
				      .arg(rank).arg(displayName, metrics.join(QStringLiteral("｜"))));
		if (rank >= rowLimit)
			break;
	}

	return result.size() > 1 ? result : QStringList{};
}

QList<ReviewedArticle> InfoDataService::parseReviewedArticles(const QByteArray &payload, qint64 now)
{
    const auto root = QJsonDocument::fromJson(payload).object();
    const auto integer = [](const QJsonValue &v) -> qint64 {
        const double n = v.toDouble(-1);
        return std::isfinite(n) && n >= 0 && n <= 9007199254740991.0 && std::floor(n) == n
            ? static_cast<qint64>(n) : -1;
    };
    const auto clean = [](const QJsonValue &v, qsizetype max, bool multiline = false) -> QString {
        if (!v.isString()) return {};
        QString str = v.toString().trimmed();
        if (str.isEmpty() || str.size() > max) return {};
        for (const QChar ch : str) {
            const ushort u = ch.unicode();
            if ((u < 32 && !(multiline && u == 10)) || u == 127 || u == 60 || u == 62
                || (u >= 0x202a && u <= 0x202e) || (u >= 0x2066 && u <= 0x2069))
                return {};
        }
        return str;
    };
    const qint64 published = integer(root.value(QStringLiteral("generatedAt")));
    const qint64 expires = integer(root.value(QStringLiteral("expiresAt")));
    const auto rows = root.value(QStringLiteral("rows")).toArray();
    if (integer(root.value(QStringLiteral("schema"))) != 1
        || root.value(QStringLiteral("status")).toString() != QStringLiteral("ok")
        || root.value(QStringLiteral("publication")).toString() != QStringLiteral("human-reviewed")
        || published <= 0 || published > now || now - published > 90000
        || expires <= now || expires > published + 90000 || rows.size() > 150) return {};
    QList<ReviewedArticle> articles;
    QSet<QString> seen;
    const QStringList media{QStringLiteral("comments"), QStringLiteral("audio"), QStringLiteral("video")};
    const QStringList categories{QStringLiteral("配信の展開"), QStringLiteral("視聴者の反応"), QStringLiteral("順位・勢い"),
        QStringLiteral("ギフト・広告"), QStringLiteral("公式イベント")};
    for (const auto &v : rows) {
        const auto row = v.toObject();
        const QString platform = row.value(QStringLiteral("platform")).toString();
        const QString id = row.value(QStringLiteral("id")).toString();
        const bool idOk = platform == QStringLiteral("nico") ? QRegularExpression(QStringLiteral("^lv[0-9]{5,15}$")).match(id).hasMatch()
            : platform == QStringLiteral("kick") && QRegularExpression(QStringLiteral("^[a-z0-9_-]{1,40}$")).match(id).hasMatch();
        const qint64 start = integer(row.value(QStringLiteral("startedAt")));
        const qint64 observed = integer(row.value(QStringLiteral("observedAt")));
        const qint64 generated = integer(row.value(QStringLiteral("generatedAt")));
        const qint64 approved = integer(row.value(QStringLiteral("approvedAt")));
        const qint64 rowExpiry = integer(row.value(QStringLiteral("expiresAt")));
        const QString identity = platform + QLatin1Char('|') + id;
        const QString key = identity + QLatin1Char('|') + QString::number(start);
        if (!idOk || start < 0 || observed < start || observed > now || now - observed >= 300000
            || generated < observed || approved < generated || approved > published
            || rowExpiry != observed + 300000 || expires > rowExpiry
            || row.value(QStringLiteral("key")).toString() != key) continue;
        // Ambiguous duplicate sessions invalidate the entire publication.
        if (seen.contains(identity)) return {};
        seen.insert(identity);
        const auto press = row.value(QStringLiteral("journalism")).toObject();
        if (press.isEmpty() || !press.value(QStringLiteral("coverage")).isArray()) continue;
        const auto intervals = press.value(QStringLiteral("intervals")).toObject();
        QStringList coverage;
        qint64 overlapStart = 0, overlapEnd = observed;
        bool valid = true;
        for (const auto &cv : press.value(QStringLiteral("coverage")).toArray()) {
            const QString kind = cv.toString();
            const auto interval = intervals.value(kind).toObject();
            const qint64 from = integer(interval.value(QStringLiteral("from")));
            const qint64 to = integer(interval.value(QStringLiteral("to")));
            if (!media.contains(kind) || coverage.contains(kind) || from < start || to <= from
                || to > observed || observed - to > 300000 || to - from > 180000) {
                valid = false; break;
            }
            coverage.append(kind);
            overlapStart = std::max(overlapStart, from);
            overlapEnd = std::min(overlapEnd, to);
        }
        if (!valid) continue;
        const QString name = platform == QStringLiteral("nico") ? QStringLiteral("ニコニコ") : QStringLiteral("Kick");
        const auto news = press.value(QStringLiteral("news")).toObject();
        const QString headline = clean(news.value(QStringLiteral("headline")), 120);
        const QString body = clean(news.value(QStringLiteral("body")), 300);
        const QString category = clean(news.value(QStringLiteral("category")), 32);
        QStringList refs;
        bool refsOk = news.value(QStringLiteral("references")).isArray();
        for (const auto &ref : news.value(QStringLiteral("references")).toArray()) {
            const QString source = ref.toString();
            if (refs.contains(source) || (source != QStringLiteral("metrics") && !coverage.contains(source))) refsOk = false;
            refs.append(source);
        }
        if (refsOk && !refs.isEmpty() && categories.contains(category) && !headline.isEmpty() && !body.isEmpty())
            articles.append({name, key, QStringLiteral("news"), category, headline, body, refs.join(QStringLiteral(" / ")), approved, expires});
        const auto paper = press.value(QStringLiteral("newspaper")).toObject();
        const QString paperHead = clean(paper.value(QStringLiteral("headline")), 120);
        const QString paperBody = clean(paper.value(QStringLiteral("body")), 1500, true);
        if (coverage.size() == 3 && overlapEnd > overlapStart && !paperHead.isEmpty() && !paperBody.isEmpty())
            articles.append({name, key, QStringLiteral("newspaper"), QStringLiteral("配信記事"), paperHead, paperBody,
                QStringLiteral("comments / audio / video"), approved, expires});
    }
    std::stable_sort(articles.begin(), articles.end(), [](const auto &a, const auto &b) { return a.approvedAt > b.approvedAt; });
    return articles;
}

QStringList InfoDataService::parseReviewedAiPayload(const QByteArray &payload, QList<ReviewedAiItem> *items, qint64 *expiry)
{
	if (items)
		items->clear();
	if (expiry)
		*expiry = 0;
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(payload, &parseError);
	if (parseError.error != QJsonParseError::NoError || !document.isObject())
		return {};

	const QJsonObject root = document.object();
	if (root.value(QStringLiteral("schema")).toInt() != 1
	    || root.value(QStringLiteral("status")).toString() != QStringLiteral("ok")
	    || root.value(QStringLiteral("publication")).toString() != QStringLiteral("human-reviewed"))
		return {};

	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	const double generatedAt = root.value(QStringLiteral("generatedAt")).toDouble(-1);
	const double expiresAt = root.value(QStringLiteral("expiresAt")).toDouble(-1);
	if (generatedAt < 0 || expiresAt <= now || generatedAt > now
	    || now - generatedAt > 90000 || expiresAt > generatedAt + 90000)
		return {};

	const QJsonArray rows = root.value(QStringLiteral("rows")).toArray();
	if (rows.isEmpty() || rows.size() > 150)
		return {};

	qint64 effectiveExpiry = static_cast<qint64>(expiresAt);
	QStringList result;
	result.append(QStringLiteral("人間確認済みAIレビュー｜取得 %1")
			      .arg(QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(generatedAt))
					   .toOffsetFromUtc(9 * 60 * 60)
					   .toString(QStringLiteral("HH:mm:ss"))));
	for (const QJsonValue &value : rows) {
		if (!value.isObject())
			continue;
		const QJsonObject row = value.toObject();
		const QString platform = row.value(QStringLiteral("platform")).toString();
		const QString id = row.value(QStringLiteral("id")).toString();
		const bool validId = platform == QStringLiteral("nico")
			? QRegularExpression(QStringLiteral("^lv[0-9]{5,15}$")).match(id).hasMatch()
			: platform == QStringLiteral("kick")
				&& QRegularExpression(QStringLiteral("^[a-z0-9_-]{1,40}$")).match(id).hasMatch();
		const QString title = jsonSafeText(row, QStringLiteral("title"), 100);
		const QString summary = jsonSafeText(row, QStringLiteral("summary"), 200);
		const double rowExpiry = row.value(QStringLiteral("expiresAt")).toDouble(-1);
		if (!validId || title.isEmpty() || summary.isEmpty() || rowExpiry <= now)
			continue;

		const QString platformName = platform == QStringLiteral("nico")
			? QStringLiteral("ニコニコ") : QStringLiteral("Kick");
		const int points = row.value(QStringLiteral("points")).toInt(-1);
		const int maxPoints = row.value(QStringLiteral("maxPoints")).toInt(-1);
		QString line = QStringLiteral("%1｜%2｜%3")
				       .arg(platformName, title, summary);
		if (points >= 0 && maxPoints > 0 && points <= maxPoints && maxPoints <= 100)
			line += QStringLiteral("｜AI評価 %1/%2").arg(points).arg(maxPoints);
		result.append(line);
		effectiveExpiry = std::min(effectiveExpiry, static_cast<qint64>(std::min(rowExpiry, expiresAt)));
		if (items) {
			items->append({platformName, title, summary,
				jsonSafeText(row, QStringLiteral("reason"), 180),
				row.value(QStringLiteral("scope")).toString()});
		}
		if (result.size() >= 11)
			break;
	}

	if (expiry && result.size() > 1)
		*expiry = effectiveExpiry;
	return result.size() > 1 ? result : QStringList{};
}

void InfoDataService::refreshRankings()
{
	if (!m_running)
		return;

	const QString base = m_rankingApiBaseUrl;
	if (!m_nicoRankingPending) {
		m_nicoRankingPending = true;
		request(QUrl(base + QStringLiteral("/api/rankings/nico")), kMaxFeedBytes,
			[this](const QByteArray &payload) {
				m_nicoRankingPending = false;
				const QStringList rows = parseRankingPayload(payload, QStringLiteral("nico"), 10);
				if (!rows.isEmpty()) {
					m_lastNicoRanking = rows;
					liveInfoState().setNicoRanking(m_lastNicoRanking);
					emit nicoRankingChanged(m_lastNicoRanking);
				} else {
					setStatus(QStringLiteral("ニコニコランキングを解析できません。前回表示を保持しています"));
				}
			},
			[this](const QString &error) {
				m_nicoRankingPending = false;
				setStatus(QStringLiteral("ニコニコランキング更新失敗。前回表示を保持しています: %1").arg(error));
			});
	}

	if (!m_kickRankingPending) {
		m_kickRankingPending = true;
		request(QUrl(base + QStringLiteral("/api/rankings/kick")), kMaxFeedBytes,
			[this](const QByteArray &payload) {
				m_kickRankingPending = false;
				const QStringList rows = parseRankingPayload(payload, QStringLiteral("kick"), 10);
				if (!rows.isEmpty()) {
					m_lastKickRanking = rows;
					liveInfoState().setKickRanking(m_lastKickRanking);
					emit kickRankingChanged(m_lastKickRanking);
				} else {
					setStatus(QStringLiteral("Kickランキングを解析できません。前回表示を保持しています"));
				}
			},
			[this](const QString &error) {
				m_kickRankingPending = false;
				setStatus(QStringLiteral("Kickランキング更新失敗。前回表示を保持しています: %1").arg(error));
			});
	}
}

QList<OfficialGiftStanding> InfoDataService::parseOfficialGiftPayload(const QByteArray &payload, qint64 now, qint64 *expiry)
{
    if (expiry) *expiry = 0;
    const QJsonDocument document = QJsonDocument::fromJson(payload);
    const QJsonObject root = document.object();
    const auto integer = [](const QJsonValue &v) -> qint64 {
        const double n = v.toDouble(-1);
        return std::isfinite(n) && n >= 0 && n <= 9007199254740991.0 && std::floor(n) == n
            ? static_cast<qint64>(n) : -1;
    };
    const qint64 checked = integer(root.value(QStringLiteral("checkedAt")));
    if (root.value(QStringLiteral("status")).toString() != QStringLiteral("ok")
        || checked <= 0 || checked > now || now - checked > 60000)
        return {};
    const QJsonObject eventNews = root.value(QStringLiteral("eventNews")).toObject();
    QSet<QString> active, ended;
    for (const auto &v : eventNews.value(QStringLiteral("endedKeys")).toArray())
        ended.insert(v.toString());
    for (const auto &v : eventNews.value(QStringLiteral("events")).toArray()) {
        const auto e = v.toObject();
        const QString key = e.value(QStringLiteral("key")).toString();
        if (e.value(QStringLiteral("period")).toString() == QStringLiteral("active"))
            active.insert(key);
        else if (e.value(QStringLiteral("period")).toString() == QStringLiteral("ended"))
            ended.insert(key);
    }
    const auto latest = eventNews.value(QStringLiteral("latestStandings"));
    const auto rows = latest.isArray() ? latest.toArray() : eventNews.value(QStringLiteral("standings")).toArray();
    if (rows.size() > 12000) return {};
    QList<OfficialGiftStanding> result;
    QSet<QString> seen;
    const QRegularExpression validKey(QStringLiteral("^[a-zA-Z0-9_-]{1,100}$"));
    const QRegularExpression validUser(QStringLiteral("^[1-9][0-9]{0,14}$"));
    for (const auto &v : rows) {
        const QJsonObject row = v.toObject();
        const QString key = row.value(QStringLiteral("key")).toString();
        const QString uid = row.value(QStringLiteral("userId")).toString();
        const QString identity = key + QStringLiteral("|") + uid;
        const auto period = row.value(QStringLiteral("period")).toString();
        const qint64 at = integer(row.value(QStringLiteral("at")));
        const qint64 rank = integer(row.value(QStringLiteral("rank")));
        const qint64 points = integer(row.value(QStringLiteral("points")));
        if (!validKey.match(key).hasMatch() || !validUser.match(uid).hasMatch()
            || seen.contains(identity) || ended.contains(key) || period == QStringLiteral("ended")
            || (period != QStringLiteral("active") && !active.contains(key))
            || row.value(QStringLiteral("metric")).toString() != QStringLiteral("gift")
            || row.value(QStringLiteral("scope")).toString() != QStringLiteral("event")
            || row.value(QStringLiteral("stale")).toBool(true) || rank < 1 || rank > 10
            || points < 0 || at <= 0 || at > now || now - at >= 180000)
            continue;
        const QString name = jsonSafeText(row, QStringLiteral("name"), 100);
        const QString title = jsonSafeText(row, QStringLiteral("title"), 100);
        if (name.isEmpty() || title.isEmpty()) continue;
        OfficialGiftStanding item{key, title, uid, name, static_cast<int>(rank), points, 0, -1, at, 0};
        const qint64 priorAt = integer(row.value(QStringLiteral("priorAt")));
        const qint64 priorRank = integer(row.value(QStringLiteral("priorRank")));
        const qint64 priorPoints = integer(row.value(QStringLiteral("priorPoints")));
        if (priorAt > 0 && priorAt < at && at - priorAt <= 600000 && priorRank > 0
            && priorRank <= 100000 && priorPoints >= 0) {
            item.previousRank = static_cast<int>(priorRank);
            item.previousPoints = priorPoints;
            item.priorAt = priorAt;
        }
        seen.insert(identity);
        result.append(item);
    }
    std::sort(result.begin(), result.end(), [](const auto &a, const auto &b) {
        return a.rank != b.rank ? a.rank < b.rank : a.key < b.key;
    });
    while (result.size() > 40) result.removeLast();
    qint64 validUntil = checked + 90000;
    for (const auto &row : result) validUntil = std::min(validUntil, row.observedAt + 180000);
    if (expiry && !result.isEmpty()) *expiry = validUntil;
    return result;
}

void InfoDataService::refreshOfficialGifts()
{
    if (!m_running || m_officialGiftPending) return;
    m_officialGiftPending = true;
    const auto generation = m_reviewedAiGeneration;
    request(QUrl(m_rankingApiBaseUrl + QStringLiteral("/api/nico-gift-news")), 12 * 1024 * 1024,
        [this, generation](const QByteArray &payload) {
            m_officialGiftPending = false;
            if (!m_running || generation != m_reviewedAiGeneration) return;
            qint64 expiry = 0;
            const auto items = parseOfficialGiftPayload(payload, QDateTime::currentMSecsSinceEpoch(), &expiry);
            liveInfoState().setOfficialGifts(items, expiry);
        },
        [this, generation](const QString &) {
            m_officialGiftPending = false;
            if (m_running && generation == m_reviewedAiGeneration) liveInfoState().setOfficialGifts({});
        });
}

void InfoDataService::clearReviewedAi()
{
	m_reviewedAiExpiryTimer.stop();
	m_lastReviewedAi.clear();
	liveInfoState().setReviewedAi({});
	emit reviewedAiChanged(m_lastReviewedAi);
}

void InfoDataService::refreshReviewedAi()
{
	if (!m_running || m_reviewedAiPending)
		return;

	m_reviewedAiPending = true;
	const auto generation = m_reviewedAiGeneration;
	request(QUrl(m_rankingApiBaseUrl + QStringLiteral("/api/live-ai-reviewed")), kMaxFeedBytes,
		[this, generation](const QByteArray &payload) {
			m_reviewedAiPending = false;
			if (!m_running || generation != m_reviewedAiGeneration)
				return;
			QList<ReviewedAiItem> items;
			qint64 expiresAt = 0;
			const QStringList rows = parseReviewedAiPayload(payload, &items, &expiresAt);
			const auto articles = parseReviewedArticles(payload, QDateTime::currentMSecsSinceEpoch());
			const qint64 remaining = expiresAt - QDateTime::currentMSecsSinceEpoch();
			if (rows.isEmpty() || remaining <= 0) {
				clearReviewedAi();
				return;
			}
			m_lastReviewedAi = rows;
			liveInfoState().setReviewedAi(rows, items, expiresAt, articles);
			m_reviewedAiExpiryTimer.start(static_cast<int>(std::clamp<qint64>(remaining, 1, 90000)));
			emit reviewedAiChanged(rows);
		},
		[this, generation](const QString &) {
			m_reviewedAiPending = false;
			if (!m_running || generation != m_reviewedAiGeneration)
				return;
			clearReviewedAi();
			setStatus(QStringLiteral("AI配信情報の取得失敗。確認済み記事の表示を停止しました"));
		});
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
