#include "video-request-queue.hpp"
#include "video-vote.hpp"
#include "live-cruise.hpp"
#include "flow-comments.hpp"

#include <QDebug>
#include <QDir>
#include <QTemporaryFile>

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
	VideoRequestQueue queue;
	QString error;
	QTemporaryFile localFile(QDir::tempPath() + QStringLiteral("/kanachin-video-XXXXXX.mp4"));
	ok &= require(localFile.open(), "temporary local video should open");
	localFile.write("test-video");
	localFile.flush();
	const QString localPath = localFile.fileName();
	localFile.close();

	ok &= require(queue.enqueue(QStringLiteral("ローカル動画"), localPath, &error),
		      "supported local video should be accepted");
	ok &= require(queue.size() == 1 && queue.items().first().localFile,
		      "local video should be marked as local");
	ok &= require(!queue.enqueue(QStringLiteral("重複"), localPath, &error),
		      "duplicate video should be rejected");

	const QString remote = QStringLiteral("https://cdn.example.com/request/sample.mp4?token=abc123");
	ok &= require(queue.enqueue(QStringLiteral("リクエスト動画"), remote, &error),
		      "direct HTTPS video URL should be accepted");
	ok &= require(!queue.enqueue(QStringLiteral("HTTP"), QStringLiteral("http://cdn.example.com/sample.mp4"), &error),
		      "plain HTTP must be rejected");
	ok &= require(!queue.enqueue(QStringLiteral("動画ページ"), QStringLiteral("https://www.youtube.com/watch?v=abc"), &error),
		      "platform watch page must be rejected until a resolver is configured");
	ok &= require(!queue.enqueue(QStringLiteral("ローカルIP"), QStringLiteral("https://127.0.0.1/sample.mp4"), &error),
		      "literal IP address must be rejected");
	ok &= require(!queue.enqueue(QStringLiteral("ローカルホスト"), QStringLiteral("https://media.local/sample.mp4"), &error),
		      "local network hostname must be rejected");
	ok &= require(!queue.enqueue(QString(81, QChar('a')), QStringLiteral("https://cdn.example.com/long.mp4"), &error),
		      "titles longer than 80 characters must be rejected");

	ok &= require(queue.move(1, 0), "queue item should move");
	ok &= require(queue.items().first().title == QStringLiteral("リクエスト動画"),
		      "moved item should become first");
	VideoRequest current;
	ok &= require(queue.takeNext(&current) && current.title == QStringLiteral("リクエスト動画"),
		      "next request should be dequeued in order");
	ok &= require(queue.removeAt(0) && queue.isEmpty(),
		      "remove should leave an empty queue");
	ok &= require(!queue.removeAt(0) && !queue.move(0, 1),
		      "invalid queue indexes should be rejected");

	for (int index = 0; index < VideoRequestQueue::MaxRequests; ++index) {
		const QString url = QStringLiteral("https://cdn.example.com/clip-%1.mp4").arg(index);
		ok &= require(queue.enqueue(QStringLiteral("clip %1").arg(index), url, &error),
			      "queue should accept requests up to its configured limit");
	}
	ok &= require(!queue.enqueue(QStringLiteral("overflow"),
				      QStringLiteral("https://cdn.example.com/overflow.mp4"), &error),
		      "queue limit should reject the 101st request");
	queue.clear();
	ok &= require(queue.isEmpty(), "clear should empty the queue");

    ok &= require(VideoRequestQueue::normalizePlatformUrl(QStringLiteral("sm123456")) == QStringLiteral("https://www.nicovideo.jp/watch/sm123456"), "Nico ID normalization");
    ok &= require(VideoRequestQueue::normalizePlatformUrl(QStringLiteral("https://youtu.be/abcdefghijk?t=10")) == QStringLiteral("https://www.youtube.com/watch?v=abcdefghijk"), "YouTube short URL normalization");
    ok &= require(VideoRequestQueue::normalizePlatformUrl(QStringLiteral("https://www.youtube.com/watch?v=abcdefghijk&v=12345678901")).isEmpty(), "ambiguous video ID rejected");
    ok &= require(VideoRequestQueue::normalizePlatformUrl(QStringLiteral("https://www.youtube.com.evil.test/watch?v=abcdefghijk")).isEmpty(), "lookalike host rejected");
    ok &= require(queue.enqueue(QStringLiteral("Nico"), localPath, &error, QStringLiteral("sm123456")), "authorized source with Nico metadata");
    ok &= require(!queue.enqueue(QStringLiteral("duplicate"), remote, &error, QStringLiteral("https://www.nicovideo.jp/watch/sm123456")), "duplicate origin rejected");
    ok &= require(queue.enqueue(QStringLiteral("YouTube"), remote, &error, QStringLiteral("https://youtu.be/abcdefghijk")), "authorized source with YouTube metadata");
    ok &= require(queue.takeNext(&current) && current.platformUrl.contains(QStringLiteral("sm123456")), "platform metadata survives dequeue");
    ok &= require(queue.takeNext(&current) && current.platformUrl.contains(QStringLiteral("abcdefghijk")), "YouTube metadata survives dequeue");
    VideoVote vote;
    vote.begin(QStringLiteral("123456"), 1000);
    ok &= require(!vote.vote({}, QStringLiteral("2 123456"), 2000), "unidentified voter rejected");
    ok &= require(!vote.vote(QStringLiteral("a"), QStringLiteral("2 000000"), 2000), "old poll code rejected");
    ok &= require(vote.vote(QStringLiteral("a"), QStringLiteral("2 123456"), 2000), "identified vote accepted");
    ok &= require(!vote.vote(QStringLiteral("a"), QStringLiteral("1 123456"), 3000), "one vote per identity");
    ok &= require(vote.result(20000) == VideoVote::Pending, "vote must remain open until deadline");
    ok &= require(vote.result(21000) == VideoVote::Skip, "skip majority");
    ok &= require(!vote.vote(QStringLiteral("b"), QStringLiteral("1 123456"), 21000), "late vote rejected");
    vote.begin(QStringLiteral("654321"), 30000);
    ok &= require(vote.result(50000) == VideoVote::Continue, "no votes continue");
    vote.begin(QStringLiteral("222222"), 60000);
    vote.vote(QStringLiteral("a"), QStringLiteral("1 222222"), 61000);
    vote.vote(QStringLiteral("b"), QStringLiteral("2 222222"), 61000);
    ok &= require(vote.result(80000) == VideoVote::Continue, "tie continues");
    vote.cancel();
    ok &= require(!vote.active() && vote.result(90000) == VideoVote::Pending, "cancel removes votes");
    ok &= require(!CruisePolicy::pollDue(39999) && CruisePolicy::pollDue(40000), "poll opens after forty seconds of sixty second stay");
    ok &= require(CruisePolicy::decide(0,0,false) == CruisePolicy::Next, "cruise no votes advances");
    ok &= require(CruisePolicy::decide(4,3,false) == CruisePolicy::Extend, "cruise extends on majority");
    ok &= require(CruisePolicy::decide(3,4,false) == CruisePolicy::Next, "cruise skip majority");
    ok &= require(CruisePolicy::decide(2,2,false) == CruisePolicy::Retry, "cruise tie gets one runoff");
    ok &= require(CruisePolicy::decide(2,2,true) == CruisePolicy::Next, "second tie advances");
    ok &= require(CruisePolicy::nextIndex(-1,2)==0 && CruisePolicy::nextIndex(1,2)==0 && CruisePolicy::nextIndex(0,0)==-1, "rotation wrap and empty list");
    vote.begin(QStringLiteral("123456"), 1000, 10);
    ok &= require(vote.remaining(1000)==10 && vote.remaining(11000)==0, "ten second runoff deadline");
    FlowComments flow;
    ok &= require(!flow.append(QStringLiteral("1 123456"),1000), "poll commands excluded from flow");
    ok &= require(!flow.append(QStringLiteral("https://example.com"),1000), "links excluded from public flow");
    ok &= require(!flow.append(QStringLiteral("WWW.example.com"),1000), "case-insensitive link exclusion");
    for (int i=0;i<FlowComments::LaneCount;++i)
        ok &= require(flow.append(QStringLiteral("テストコメント"),1000), "available lanes accept comments");
    ok &= require(!flow.append(QStringLiteral("overflow"),1001), "comment flood is dropped");
    ok &= require(!flow.append(QStringLiteral("early"),3999), "same lane spacing");
    ok &= require(flow.append(QStringLiteral("next"),4000), "lane reuse after spacing");
    ok &= require(flow.visible(8000).size()==1, "expired comments not replayed");
    flow.clear();
    ok &= require(flow.visible(8001).isEmpty(), "stop removes comments");
    ok &= require(flow.append(QString(100,QChar('a')),9000) && flow.visible(9000).first().text.size()==81, "comment length bound");
    ok &= require(flow.append(QStringLiteral("clock reset"),1000) && flow.visible(1000).size()==1, "clock rollback clears stale comments");
	if (!ok)
		return 1;
	qInfo() << "PASS: video request validation, queue ordering, persistence-safe entries and limits";
	return 0;
}
