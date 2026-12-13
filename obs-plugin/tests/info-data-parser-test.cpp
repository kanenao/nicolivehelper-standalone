#include "info-data-service.hpp"
#include "earthquake-speech.hpp"
#include "tv-output-monitor.hpp"

#include <QDebug>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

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
	const QString weather =
		InfoDataService::parseForecastPayload(forecast, QStringLiteral("270000"));
	ok &= require(weather.contains(QStringLiteral("大阪府")), "forecast area should match configured code");
	ok &= require(weather.contains(QStringLiteral("晴れ")), "forecast weather should be parsed");
	ok &= require(weather.contains(QStringLiteral("降水確率 10%")), "precipitation probability should be parsed");
	ok &= require(InfoDataService::parseForecastPayload(forecast, QStringLiteral("999999")).isEmpty(),
		      "unknown area must not fall back to a different forecast area");

	const QByteArray rss = R"xml(
<rss version="2.0"><channel>
  <item><title>国内ニュースの見出し</title><link>https://www.nhk.or.jp/news/example.html</link><pubDate>Sat, 12 Dec 2026 10:00:00 +0900</pubDate></item>
  <item><title>経済ニュースの見出し</title><pubDate>Sat, 12 Dec 2026 09:00:00 +0900</pubDate></item>
</channel></rss>
)xml";
	const QStringList headlines = InfoDataService::parseRssPayload(rss, 5);
	ok &= require(headlines.size() == 2, "RSS should return both valid headlines");
	if (!headlines.isEmpty()) {
		ok &= require(headlines.first().contains(QStringLiteral("国内ニュースの見出し")),
			      "RSS headline title should be preserved");
		ok &= require(headlines.first().contains(QStringLiteral("Sat, 12 Dec")),
			      "RSS publication time should be preserved");
	}

	const QByteArray atom = R"xml(
<feed xmlns="http://www.w3.org/2005/Atom">
  <entry><id>eq-1</id><title>震度速報 北海道</title><updated>2026-12-12T09:59:00+09:00</updated></entry>
  <entry><id>ts-1</id><title>津波警報・注意報</title><updated>2026-12-12T09:58:00+09:00</updated></entry>
  <entry><id>other-1</id><title>定時の気象情報</title><updated>2026-12-12T09:57:00+09:00</updated></entry>
</feed>
)xml";
	const QStringList alerts = InfoDataService::parseJmaAtomPayload(atom, 10);
	ok &= require(alerts.size() == 2, "JMA parser should filter to relevant disaster bulletins");
	if (!alerts.isEmpty()) {
		ok &= require(alerts.first().contains(QStringLiteral("震度速報")), "earthquake bulletin should be retained");
		ok &= require(alerts.last().contains(QStringLiteral("津波")), "tsunami bulletin should be retained");
		ok &= require(alerts.first().contains(QStringLiteral("発表")), "bulletin publication time should be shown");
	}


	const QByteArray nicoRanking = R"json(
{"status":"ok","fetchedAt":"2026-12-12T14:30:00Z","entries":[
  {"id":"lv1234567","name":"テスト配信者","title":"テスト配信","visitors":1234,"comments":56,"advertising":7,"gift":8}
]}
)json";
	const QStringList nicoRows =
		InfoDataService::parseRankingPayload(nicoRanking, QStringLiteral("nico"), 10);
	ok &= require(nicoRows.size() == 2, "Nico ranking should include header and live row");
	if (nicoRows.size() > 1) {
		ok &= require(nicoRows.at(1).contains(QStringLiteral("テスト配信者")),
			      "Nico ranking should preserve Japanese broadcaster name");
		ok &= require(nicoRows.at(1).contains(QStringLiteral("来場 1,234")),
			      "Nico ranking should format visitor counts");
		ok &= require(nicoRows.at(1).contains(QStringLiteral("広告 7")),
			      "Nico ranking should include advertising points");
	}

	const QByteArray kickRanking = R"json(
{"status":"ok","fetchedAt":"2026-12-12T14:30:00Z","entries":[
  {"id":"test_streamer","name":"Kick配信者","title":"Kickテスト","viewers":432,"receivedComments":12,"activeUsers":34,"kicksGift":2,"giftedSubscriptions":3}
]}
)json";
	const QStringList kickRows =
		InfoDataService::parseRankingPayload(kickRanking, QStringLiteral("kick"), 10);
	ok &= require(kickRows.size() == 2, "Kick ranking should include header and live row");
	if (kickRows.size() > 1) {
		ok &= require(kickRows.at(1).contains(QStringLiteral("同接 432")),
			      "Kick ranking should include concurrent viewers");
		ok &= require(kickRows.at(1).contains(QStringLiteral("アクティブ 34")),
			      "Kick ranking should include active users");
		ok &= require(kickRows.at(1).contains(QStringLiteral("KICKs 2")),
			      "Kick ranking should include gift count");
	}
	ok &= require(InfoDataService::parseRankingPayload(kickRanking, QStringLiteral("unknown")).isEmpty(),
		      "unknown ranking platform must be rejected");

	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	const QJsonObject aiRow{
		{QStringLiteral("platform"), QStringLiteral("nico")},
		{QStringLiteral("id"), QStringLiteral("lv1234567")},
		{QStringLiteral("title"), QStringLiteral("確認済み番組")},
		{QStringLiteral("summary"), QStringLiteral("視聴者参加型の雑談番組です")},
		{QStringLiteral("points"), 82},
		{QStringLiteral("maxPoints"), 100},
		{QStringLiteral("expiresAt"), static_cast<double>(now + 240000)}
	};
	const QJsonObject aiDocument{
		{QStringLiteral("schema"), 1},
		{QStringLiteral("status"), QStringLiteral("ok")},
		{QStringLiteral("publication"), QStringLiteral("human-reviewed")},
		{QStringLiteral("generatedAt"), static_cast<double>(now - 1000)},
		{QStringLiteral("expiresAt"), static_cast<double>(now + 80000)},
		{QStringLiteral("rows"), QJsonArray{aiRow}}
	};
	QList<ReviewedAiItem> aiItems;
	qint64 aiExpiry = 0;
	const QStringList aiRows = InfoDataService::parseReviewedAiPayload(
		QJsonDocument(aiDocument).toJson(QJsonDocument::Compact), &aiItems, &aiExpiry);
	ok &= require(aiItems.size() == 1 && aiItems.first().platform == QStringLiteral("ニコニコ"),
		      "approved item should be available for structured broadcast");
	ok &= require(aiExpiry == now + 80000, "public document expiry must bound the broadcast lifetime");
	LiveInfoState testState;
	testState.setReviewedAi(aiRows, aiItems, now - 1);
	ok &= require(testState.snapshot().reviewedAiItems.isEmpty() && testState.snapshot().reviewedAi.isEmpty(),
		      "expired content must be hidden even if the feed stops updating");
	testState.setReviewedAi(aiRows, aiItems, aiExpiry);
	ok &= require(!testState.snapshot().reviewedAiItems.isEmpty(), "unexpired approved items must remain available");
	ok &= require(aiRows.size() == 2, "reviewed AI feed should include header and approved row");
	if (aiRows.size() > 1) {
		ok &= require(aiRows.at(1).contains(QStringLiteral("確認済み番組")),
			      "reviewed AI feed should preserve approved title");
		ok &= require(aiRows.at(1).contains(QStringLiteral("AI評価 82/100")),
			      "reviewed AI feed should include score");
	}
	QJsonObject unreviewedDocument = aiDocument;
	unreviewedDocument.insert(QStringLiteral("publication"), QStringLiteral("model-generated"));
	ok &= require(InfoDataService::parseReviewedAiPayload(
			      QJsonDocument(unreviewedDocument).toJson(QJsonDocument::Compact)).isEmpty(),
		      "unreviewed AI output must never be displayed");
    QJsonObject pressRow = aiRow;
    pressRow.insert("startedAt", static_cast<double>(now - 120000));
    pressRow.insert("observedAt", static_cast<double>(now - 60000));
    pressRow.insert("generatedAt", static_cast<double>(now - 2000));
    pressRow.insert("approvedAt", static_cast<double>(now - 1500));
    pressRow.insert("key", QStringLiteral("nico|lv1234567|") + QString::number(now - 120000));
    QJsonObject interval{{"from", static_cast<double>(now - 100000)}, {"to", static_cast<double>(now - 60000)}};
    QJsonObject press{{"coverage", QJsonArray{"comments","audio","video"}},
        {"intervals", QJsonObject{{"comments",interval},{"audio",interval},{"video",interval}}},
        {"news", QJsonObject{{"category","視聴者の反応"},{"headline","速報見出し"},{"body","確認済み速報本文"},{"references",QJsonArray{"comments"}}}},
        {"newspaper", QJsonObject{{"headline","新聞見出し"},{"body",QStringLiteral("本文第一段落。\n本文第二段落。")}}}};
    pressRow.insert("journalism", press);
    QJsonObject pressDoc = aiDocument;
    pressDoc.insert("rows", QJsonArray{pressRow});
    const auto parsePress = [&] { return InfoDataService::parseReviewedArticles(QJsonDocument(pressDoc).toJson(), now); };
    const auto publishedArticles = parsePress();
    ok &= require(publishedArticles.size() == 2, "approved news and newspaper delivered separately");
    testState.setReviewedAi(aiRows, aiItems, now - 1, publishedArticles);
    ok &= require(testState.snapshot().reviewedArticles.isEmpty(), "expired journalism must be removed");
    pressDoc.insert("publication", "review-required");
    ok &= require(parsePress().isEmpty(), "private journalism cannot be broadcast");
    pressDoc.insert("publication", "human-reviewed");
    press.insert("coverage", QJsonArray{"comments"});
    pressRow.insert("journalism", press);
    pressDoc.insert("rows", QJsonArray{pressRow});
    ok &= require(parsePress().size() == 1 && parsePress().first().kind == QStringLiteral("news"), "newspaper needs overlapping three-source evidence");
    pressDoc.insert("rows", QJsonArray{pressRow,pressRow});
    ok &= require(parsePress().isEmpty(), "duplicate live session is rejected");
    const QJsonObject giftRow{
        {"key", "fixture-giftevent"}, {"title", "公式ギフトイベント（テスト）"},
        {"userId", "123"}, {"name", "テスト配信者"}, {"rank", 1}, {"points", 1200},
        {"metric", "gift"}, {"scope", "event"}, {"period", "active"}, {"stale", false},
        {"at", static_cast<double>(now - 1000)}, {"priorRank", 3}, {"priorPoints", 800},
        {"priorAt", static_cast<double>(now - 31000)}
    };
    const auto giftPayload = [&](const QJsonObject &row, const QString &status = QStringLiteral("ok")) {
        return QJsonDocument(QJsonObject{{"status", status}, {"checkedAt", static_cast<double>(now - 1000)},
            {"eventNews", QJsonObject{{"latestStandings", QJsonArray{row}}}}}).toJson();
    };
    qint64 giftExpiry = 0;
    const auto gifts = InfoDataService::parseOfficialGiftPayload(giftPayload(giftRow), now, &giftExpiry);
    ok &= require(gifts.size() == 1 && gifts.first().previousRank == 3 && gifts.first().points == 1200,
        "active official gift event standing and observed comparison");
    QJsonObject endedGift = giftRow;
    endedGift.insert("period", "ended");
    ok &= require(InfoDataService::parseOfficialGiftPayload(giftPayload(endedGift), now).isEmpty(),
        "ended events must not trigger commentary");
    QJsonObject unknownGift = giftRow;
    unknownGift.insert("period", "unknown");
    ok &= require(InfoDataService::parseOfficialGiftPayload(giftPayload(unknownGift), now).isEmpty(),
        "unknown event period must not trigger commentary");
    ok &= require(InfoDataService::parseOfficialGiftPayload(giftPayload(giftRow, QStringLiteral("stale")), now).isEmpty(),
        "stale feed must not trigger commentary");
    testState.setOfficialGifts(gifts, now - 1);
    ok &= require(testState.snapshot().officialGifts.isEmpty(), "expired gift commentary must be cleared");
    const auto quakeTime = QDateTime::fromMSecsSinceEpoch(now - 60000).toOffsetFromUtc(9 * 60 * 60).toString(Qt::ISODate);
    const auto originTime = QDateTime::fromMSecsSinceEpoch(now - 120000).toOffsetFromUtc(9 * 60 * 60).toString(Qt::ISODate);
    QJsonObject quake{{"eid","20261212010101"},{"ttl","震源・震度情報"},{"rdt",quakeTime},{"at",originTime},{"anm","テスト地域"},{"maxi","5-"},{"mag","5.0"}};
    const auto quakePayload = [&] { return QJsonDocument(QJsonArray{quake}).toJson(); };
    ok &= require(InfoDataService::parseEarthquakePayload(quakePayload(), now).severe(), "5 weak must trigger special program");
    quake.insert("maxi", "4");
    ok &= require(!InfoDataService::parseEarthquakePayload(quakePayload(), now).severe(), "4 must not trigger special program");
    quake.insert("maxi", "5+");
    quake.insert("ift", "取消");
    ok &= require(InfoDataService::parseEarthquakePayload(quakePayload(), now).level == 0, "cancelled report must not trigger");
    quake.remove("ift");
    ok &= require(InfoDataService::parseEarthquakePayload(quakePayload(), now + 3600000).level == 0, "old report must not trigger");
    ok &= require(InfoDataService::parseRegionalForecast(forecast, QStringLiteral("270000")).contains(QStringLiteral("晴れ")), "regional forecast should preserve area weather");
    quake.insert("maxi", "5-");
    const auto severe = InfoDataService::parseEarthquakePayload(quakePayload(), now);
    EarthquakeSpeechGate gate;
    ok &= require(earthquakeSpeechScript(severe).contains(QStringLiteral("最大震度、5じゃく")), "speech preserves official intensity");
    ok &= require(gate.shouldAnnounce(severe, true, now), "first earthquake is announced");
    ok &= require(!gate.shouldAnnounce(severe, true, now + 60000), "identical severe report suppressed within two minutes");
    ok &= require(!gate.shouldAnnounce(severe, false, now + 120000), "unhealthy feed cannot repeat");
    ok &= require(gate.shouldAnnounce(severe, true, now + 120000), "severe report repeat after two minutes");
    auto corrected = severe;
    corrected.intensity = QStringLiteral("6弱");
    corrected.level = 7;
    ok &= require(gate.shouldAnnounce(corrected, true, now + 121000), "corrected intensity announced immediately");
    ok &= require(!gate.shouldAnnounce(corrected, true, now + 16 * 60000), "expired report cannot repeat");
    ok &= require(CasterVoice::rate(CasterVoice::Disaster) < CasterVoice::rate(CasterVoice::News)
        && CasterVoice::rate(CasterVoice::News) < CasterVoice::rate(CasterVoice::Sports), "caster profile speech rate ordering");
    ok &= require(CasterVoice::intensityReading(QStringLiteral("6強")) == QStringLiteral("6きょう"), "explicit intensity reading");
    ok &= require(CasterVoice::sample(CasterVoice::Disaster).contains(QStringLiteral("訓練")), "disaster preview explicitly marked as training");
    QList<ApprovedWebComment> webRows;
    QJsonObject webItem{{"id","12345678-1234-4321-8765-123456789abc"},{"text",QStringLiteral("確認済み")},{"approvedAt",now-1000}};
    QJsonObject webRoot{{"schema",1},{"status","ok"},{"observedAt",now},{"items",QJsonArray{webItem}}};
    auto webPayload=[&](){return QJsonDocument(webRoot).toJson(QJsonDocument::Compact);};
    ok &= require(WebCommentFeed::parse(webPayload(),now,webRows) && webRows.size()==1, "approved web comment feed");
    WebCommentFeed feed;
    ok &= require(feed.accept(webRows,now).isEmpty(), "initial backlog is not displayed");
    ok &= require(feed.accept(webRows,now+1000).isEmpty(), "duplicate comment not displayed");
    webItem.insert("id","22345678-1234-4321-8765-123456789abc");
    webRoot.insert("items",QJsonArray{webItem});
    ok &= require(WebCommentFeed::parse(webPayload(),now,webRows) && feed.accept(webRows,now).size()==1, "new approved comment displayed once");
    ok &= require(!WebCommentFeed::parse(webPayload(),now+10000,webRows), "expired feed rejected");
    webRoot.insert("items",QJsonArray{webItem,webItem});
    ok &= require(!WebCommentFeed::parse(webPayload(),now,webRows), "duplicate IDs rejected");
    webItem.insert("text","https://example.com");
    webRoot.insert("items",QJsonArray{webItem});
    ok &= require(!WebCommentFeed::parse(webPayload(),now,webRows), "unsafe comment rejected");
    SharedTvPoll shared;
    QJsonObject sharedRow{{"id","12345678-1234-4321-8765-123456789abc"},{"openedAt",now-1000},{"closesAt",now+19000},{"phase","open"},{"yes",3},{"no",2},{"outcome",QJsonValue(QJsonValue::Null)}};
    QJsonObject sharedRoot{{"schema",1},{"status","ok"},{"observedAt",now},{"poll",sharedRow}};
    auto sharedPayload=[&](){return QJsonDocument(sharedRoot).toJson(QJsonDocument::Compact);};
    ok &= require(SharedTvPoll::parse(sharedPayload(),now,shared) && shared.yes==3 && shared.display(now).contains(QStringLiteral("19秒")), "shared poll counts and countdown");
    ok &= require(!SharedTvPoll::parse(sharedPayload(),now+7000,shared), "stale shared poll rejected");
    sharedRow.insert("phase","closed");
    sharedRow.insert("outcome","continue");
    sharedRoot.insert("observedAt",now+19000);
    sharedRoot.insert("poll",sharedRow);
    ok &= require(SharedTvPoll::parse(sharedPayload(),now+19000,shared) && shared.display(now+19000).contains(QStringLiteral("継続多数")), "server result verified");
    sharedRow.insert("outcome","next");sharedRoot.insert("poll",sharedRow);
    ok &= require(!SharedTvPoll::parse(sharedPayload(),now+19000,shared), "inconsistent result rejected");
    QJsonObject tvPath{{"name","tv"},{"online",true},{"available",true},{"source",QJsonObject{{"type","rtmpConn"}}},
        {"onlineTime",QDateTime::fromMSecsSinceEpoch(now-1000,Qt::UTC).toString(Qt::ISODateWithMs)}};
    QJsonObject ingest{{"itemCount",1},{"pageCount",1},{"items",QJsonArray{tvPath}}};
    auto ingestPayload=[&](){return QJsonDocument(ingest).toJson(QJsonDocument::Compact);};
    ok &= require(TvOutput::parseLocalIngest(ingestPayload(),now)==TvOutput::Ingest::Receiving,"local RTMP received");
    tvPath.insert("online",false);ingest.insert("items",QJsonArray{tvPath});
    ok &= require(TvOutput::parseLocalIngest(ingestPayload(),now)==TvOutput::Ingest::Offline,"explicit offline");
    ingest.insert("pageCount",2);
    ok &= require(TvOutput::parseLocalIngest(ingestPayload(),now)==TvOutput::Ingest::Unknown,"incomplete page not offline");
    ok &= require(TvOutput::fit(1280,720).scale>0.66 && TvOutput::fit(1280,720).y==0,"16:9 fit");
    ok &= require(TvOutput::fit(1080,1920).y>0 && TvOutput::fit(0,720).scale==0,"portrait fit preserves aspect ratio");
    ok &= require(TvOutput::bitrateKbps(0,250000,1000)==2000 && TvOutput::bitrateKbps(200,100,1000)<0,"bitrate and reset");
    if (!ok)
        return 1;

	qInfo() << "PASS: JMA, RSS, ranking and reviewed AI parsers";
	return 0;
}
