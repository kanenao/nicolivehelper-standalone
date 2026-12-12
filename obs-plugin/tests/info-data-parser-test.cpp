#include "info-data-service.hpp"

#include <QDebug>
#include <cstdio>

namespace {
bool require(bool condition, const char *message)
{
	if (!condition)
		qCritical() << "FAIL:" << message;
	return condition;
}
} // namespace

int main()
{
	std::fprintf(stderr, "Parser test started\\n"); std::fflush(stderr);
	bool ok = true;

	const QByteArray forecast = R"json(
[
  {
    "publishingOffice": "大阪管区気象台",
    "reportDatetime": "2026-12-12T17:00:00+09:00",
    "timeSeries": [
      {
        "timeDefines": ["2026-12-12T17:00:00+09:00"],
        "areas": [{
          "area": {"name": "大阪府", "code": "270000"},
          "weathers": ["晴れ　夜のはじめ頃　くもり"],
          "winds": ["北西の風"],
          "weatherCodes": ["101"]
        }]
      },
      {
        "timeDefines": ["2026-12-12T18:00:00+09:00"],
        "areas": [{
          "area": {"name": "大阪府", "code": "270000"},
          "pops": ["10"]
        }]
      }
    ]
  }
]
)json";
	std::fprintf(stderr, "Checking JMA forecast parser\\n"); std::fflush(stderr);
	const QString weather =
		InfoDataService::parseForecastPayload(forecast, QStringLiteral("270000"));
	ok &= require(weather.contains(QStringLiteral("大阪府")), "forecast area should match configured code");
	ok &= require(weather.contains(QStringLiteral("晴れ")), "forecast weather should be parsed");
	ok &= require(weather.contains(QStringLiteral("降水確率 10%")), "precipitation probability should be parsed");
	ok &= require(InfoDataService::parseForecastPayload(forecast, QStringLiteral("999999")).isEmpty(),
		      "unknown area must not fall back to a different forecast area");

	const QByteArray rss = R"xml(
<?xml version="1.0" encoding="UTF-8"?>
<rss version="2.0"><channel>
  <item><title>国内ニュースの見出し</title><link>https://www.nhk.or.jp/news/example.html</link><pubDate>Sat, 12 Dec 2026 10:00:00 +0900</pubDate></item>
  <item><title>経済ニュースの見出し</title><pubDate>Sat, 12 Dec 2026 09:00:00 +0900</pubDate></item>
</channel></rss>
)xml";
	std::fprintf(stderr, "Checking RSS parser\\n"); std::fflush(stderr);
	const QStringList headlines = InfoDataService::parseRssPayload(rss, 5);
	std::fprintf(stderr, "RSS headline count: %d\\n", headlines.size()); std::fflush(stderr);
	ok &= require(headlines.size() == 2, "RSS should return both valid headlines");
	if (!headlines.isEmpty()) {
		ok &= require(headlines.first().contains(QStringLiteral("国内ニュースの見出し")),
			      "RSS headline title should be preserved");
		ok &= require(headlines.first().contains(QStringLiteral("Sat, 12 Dec")),
			      "RSS publication time should be preserved");
	}

	const QByteArray atom = R"xml(
<?xml version="1.0" encoding="UTF-8"?>
<feed xmlns="http://www.w3.org/2005/Atom">
  <entry><id>eq-1</id><title>震度速報 北海道</title><updated>2026-12-12T09:59:00+09:00</updated></entry>
  <entry><id>ts-1</id><title>津波警報・注意報</title><updated>2026-12-12T09:58:00+09:00</updated></entry>
  <entry><id>other-1</id><title>定時の気象情報</title><updated>2026-12-12T09:57:00+09:00</updated></entry>
</feed>
)xml";
	std::fprintf(stderr, "Checking JMA Atom parser\\n"); std::fflush(stderr);
	const QStringList alerts = InfoDataService::parseJmaAtomPayload(atom, 10);
	std::fprintf(stderr, "JMA alert count: %d\\n", alerts.size()); std::fflush(stderr);
	ok &= require(alerts.size() == 2, "JMA parser should filter to relevant disaster bulletins");
	if (!alerts.isEmpty()) {
		ok &= require(alerts.first().contains(QStringLiteral("震度速報")), "earthquake bulletin should be retained");
		ok &= require(alerts.last().contains(QStringLiteral("津波")), "tsunami bulletin should be retained");
		ok &= require(alerts.first().contains(QStringLiteral("発表")), "bulletin publication time should be shown");
	}

	if (!ok)
		return 1;

	qInfo() << "PASS: JMA forecast, RSS and disaster Atom parsers";
	return 0;
}
