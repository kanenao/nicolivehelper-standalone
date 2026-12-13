#include "live-info-state.hpp"
#include "broadcast-program.hpp"

#include <obs-module.h>
#include <obs.h>
#include <graphics/graphics.h>

#include <QColor>
#include <QDateTime>
#include <QFont>
#include <QFontMetrics>
#include <QImage>
#include <QLinearGradient>
#include <QMutex>
#include <QMutexLocker>
#include <QPen>
#include <QPainter>
#include <QPainterPath>
#include <QRect>
#include <QStringList>
#include <QTimeZone>

#include <algorithm>
#include <cmath>
#include <utility>

namespace {
constexpr uint32_t kOverlayWidth = 1920;
constexpr uint32_t kOverlayHeight = 1080;

struct InfoOverlaySource {
	QMutex mutex;
	QString title = QStringLiteral("KANACHIN LIVE INFO");
	BroadcastProgram::Mode mode = BroadcastProgram::Overview;
	QImage image;
	gs_texture_t *texture = nullptr;
	qint64 lastPaintMs = 0;
	bool dirty = true;
};

void drawCard(QPainter &painter, const QRect &rect, const QString &title,
	      const QColor &accent, const QStringList &items, int maxLines)
{
	painter.setPen(QPen(QColor(QStringLiteral("#dce4ee")), 2));
	painter.setBrush(QColor(QStringLiteral("#ffffff")));
	painter.drawRoundedRect(rect, 18, 18);

	painter.setPen(Qt::NoPen);
	painter.setBrush(accent);
	painter.drawRoundedRect(QRect(rect.left(), rect.top(), 9, rect.height()), 4, 4);

	QFont heading(QStringLiteral("Meiryo"), 25, QFont::Bold);
	painter.setFont(heading);
	painter.setPen(QColor(QStringLiteral("#17263b")));
	painter.drawText(QRect(rect.left() + 28, rect.top() + 18, rect.width() - 48, 42),
			 Qt::AlignLeft | Qt::AlignVCenter, title);

	QFont body(QStringLiteral("Meiryo"), 18);
	painter.setFont(body);
	painter.setPen(QColor(QStringLiteral("#26364a")));

	const int top = rect.top() + 72;
	const int available = rect.bottom() - top - 14;
	const int lineHeight = std::max(34, available / std::max(1, maxLines));
	int y = top;
	int count = 0;
	for (const QString &item : items) {
		if (count >= maxLines)
			break;
		const QRect lineRect(rect.left() + 30, y, rect.width() - 54, lineHeight);
		painter.drawText(lineRect, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextWordWrap, item);
		y += lineHeight;
		++count;
	}
	if (count == 0) {
		painter.setPen(QColor(QStringLiteral("#8795a7")));
		painter.drawText(QRect(rect.left() + 30, top, rect.width() - 54, lineHeight),
				 Qt::AlignLeft | Qt::AlignVCenter,
				 QStringLiteral("情報取得を開始してください"));
	}
}

QStringList displayRows(const QStringList &source, int maximum)
{
	if (source.isEmpty())
		return {QStringLiteral("取得待ち")};

	QStringList result;
	for (int i = 1; i < source.size() && result.size() < maximum; ++i)
		result.append(source.at(i));
	if (result.isEmpty())
		result.append(source.first());
	return result;
}

QImage renderOverlay(const QString &title, const LiveInfoSnapshot &state)
{
	QImage image(kOverlayWidth, kOverlayHeight, QImage::Format_ARGB32);
	image.fill(QColor(QStringLiteral("#f1f5fa")));

	QPainter painter(&image);
	painter.setRenderHint(QPainter::Antialiasing, true);
	painter.setRenderHint(QPainter::TextAntialiasing, true);

	QLinearGradient header(0, 0, kOverlayWidth, 100);
	header.setColorAt(0, QColor(QStringLiteral("#153f70")));
	header.setColorAt(1, QColor(QStringLiteral("#176a9d")));
	painter.fillRect(QRect(0, 0, kOverlayWidth, 104), header);

	QFont titleFont(QStringLiteral("Meiryo"), 34, QFont::Bold);
	painter.setFont(titleFont);
	painter.setPen(Qt::white);
	painter.drawText(QRect(36, 16, 1050, 68), Qt::AlignLeft | Qt::AlignVCenter, title);

	const QDateTime now = QDateTime::currentDateTimeUtc().toOffsetFromUtc(9 * 60 * 60);
	QFont clockFont(QStringLiteral("Meiryo"), 25, QFont::DemiBold);
	painter.setFont(clockFont);
	painter.drawText(QRect(1430, 18, 450, 60), Qt::AlignRight | Qt::AlignVCenter,
			 now.toString(QStringLiteral("yyyy/MM/dd HH:mm:ss")));

	const QColor green(QStringLiteral("#16834a"));
	painter.setFont(QFont(QStringLiteral("Meiryo"), 17, QFont::Bold));
	painter.setPen(state.streaming ? QColor(QStringLiteral("#b8ffd2")) : QColor(QStringLiteral("#e5edf7")));
	painter.drawText(QRect(36, 76, 500, 24), Qt::AlignLeft | Qt::AlignVCenter,
			 state.streaming ? QStringLiteral("● OBS 配信中") : QStringLiteral("● OBS 待機中"));

	const int leftX = 32, rightX = 976, columnWidth = 912;
	drawCard(painter, QRect(leftX, 128, columnWidth, 136),
		 QStringLiteral("天気予報｜気象庁"), QColor(QStringLiteral("#e3a42d")),
		 state.weather.isEmpty() ? QStringList{QStringLiteral("取得待ち")} : QStringList{state.weather}, 2);
	drawCard(painter, QRect(leftX, 284, columnWidth, 240),
		 QStringLiteral("地震・気象速報｜気象庁"), QColor(QStringLiteral("#d94b43")),
		 state.alerts.isEmpty() ? QStringList{QStringLiteral("現在、表示対象の速報はありません")} : state.alerts, 4);
	drawCard(painter, QRect(leftX, 544, columnWidth, 210),
		 QStringLiteral("ニュース速報"), QColor(QStringLiteral("#3976bd")),
		 state.news.isEmpty() ? QStringList{QStringLiteral("ニュース取得待ち")} : state.news, 3);
	drawCard(painter, QRect(leftX, 774, columnWidth, 190),
		 QStringLiteral("ニコニコ生放送｜リアルタイムコメント"), QColor(QStringLiteral("#1684d6")),
		 state.comments.isEmpty() ? QStringList{QStringLiteral("番組IDを入力してミラーを開始してください")} : state.comments, 3);

	drawCard(painter, QRect(rightX, 128, columnWidth, 264),
		 QStringLiteral("ニコニコ生放送｜LIVEランキング"), QColor(QStringLiteral("#1684d6")),
		 displayRows(state.nicoRanking, 5), 5);
	drawCard(painter, QRect(rightX, 412, columnWidth, 264),
		 QStringLiteral("Kick｜LIVEランキング"), green,
		 displayRows(state.kickRanking, 5), 5);
	drawCard(painter, QRect(rightX, 696, columnWidth, 268),
		 QStringLiteral("AI番組レビュー｜人間確認済み"), QColor(QStringLiteral("#7b61b8")),
		 displayRows(state.reviewedAi, 4), 4);

	painter.setFont(QFont(QStringLiteral("Meiryo"), 13));
	painter.setPen(QColor(QStringLiteral("#718096")));
	painter.drawText(QRect(32, 982, 1856, 42), Qt::AlignLeft | Qt::AlignVCenter,
			 state.serviceStatus.isEmpty()
				 ? QStringLiteral("KANACHIN LIVE INFO｜情報取得・表示エンジン")
				 : QStringLiteral("KANACHIN LIVE INFO｜%1").arg(state.serviceStatus));
	painter.end();
	return image;
}


QString programLabel(BroadcastProgram::Mode mode)
{
    switch (mode) {
    case BroadcastProgram::Weather: return QStringLiteral("WEATHER｜天気");
    case BroadcastProgram::News: return QStringLiteral("NEWS｜ニュース");
    case BroadcastProgram::Ranking: return QStringLiteral("LIVE NEWS｜AI配信情報");
    case BroadcastProgram::GiftEvent: return QStringLiteral("LIVE EVENT｜公式ギフト実況");
    case BroadcastProgram::Bulletins: return QStringLiteral("防災｜気象庁発表");
    default: return QStringLiteral("総合情報");
    }
}

void broadcastText(QPainter &p, const QRect &rect, const QString &text, int pixels, const QColor &color, bool bold = false)
{
    QFont font(QStringLiteral("Meiryo"));
    font.setBold(bold);
    font.setPixelSize(pixels);
    const int flags = Qt::AlignLeft | Qt::AlignVCenter | Qt::TextWordWrap;
    while (font.pixelSize() > 19 && QFontMetrics(font).boundingRect(rect, flags, text).height() > rect.height())
        font.setPixelSize(font.pixelSize() - 2);
    p.save();
    p.setClipRect(rect);
    p.setFont(font);
    p.setPen(color);
    p.drawText(rect, flags, text);
    p.restore();
}

QImage renderBroadcast(const QString &title, const LiveInfoSnapshot &state, BroadcastProgram::Mode selected, qint64 nowMs)
{
    using namespace BroadcastProgram;
    const QDateTime now = QDateTime::fromMSecsSinceEpoch(nowMs, QTimeZone::utc()).toOffsetFromUtc(9 * 60 * 60);
    const qint64 seconds = nowMs / 1000;
    const bool automatic = selected == Auto || selected == Station;
    const Slot slot = selected == Station ? stationSlotAt(seconds) : slotAt(seconds);
    const Mode baseMode = automatic ? slot.mode : selected;
    const bool quakeSpecial = state.earthquake.severe();
    const Mode mode = quakeSpecial ? Bulletins : baseMode == Ranking && !state.officialGifts.isEmpty() && (seconds / 30) % 2 == 0
        ? GiftEvent : baseMode;
    const QColor navy(QStringLiteral("#102b49")), blue(QStringLiteral("#146aa3")), pale(QStringLiteral("#eaf1f7"));
    const QColor ink(QStringLiteral("#162d45")), white(Qt::white);
    QImage image(kOverlayWidth, kOverlayHeight, QImage::Format_ARGB32);
    image.fill(pale);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    p.fillRect(QRect(0, 0, 1920, 112), navy);
    broadcastText(p, QRect(38, 12, 1120, 86), title, 44, white, true);
    broadcastText(p, QRect(1180, 15, 470, 80), now.toString(QStringLiteral("MM/dd  HH:mm:ss JST")), 37, white, true);
    p.fillRect(QRect(1664, 28, 218, 56), state.streaming ? QColor("#b92d39") : QColor("#466079"));
    broadcastText(p, QRect(1690, 28, 182, 56), state.streaming ? QStringLiteral("● LIVE") : QStringLiteral("待機中"), 32, white, true);
    p.fillRect(QRect(32, 132, 1270, 82), blue);
    const QString sectionTitle = quakeSpecial ? QStringLiteral("地震情報｜緊急特別番組") : selected == Station
        ? QStringLiteral("%1  /  %2").arg(QString::fromLatin1(daypartAt(seconds).name), programLabel(mode))
        : programLabel(mode);
    broadcastText(p, QRect(60, 137, 1200, 70), sectionTitle, 43, white, true);
    p.fillRect(QRect(32, 214, 1270, 644), white);
    if (quakeSpecial) {
        const QColor red("#b52733");
        p.fillRect(QRect(32, 132, 1270, 82), red);
        broadcastText(p, QRect(60, 137, 1200, 70), QStringLiteral("地震情報｜緊急特別番組"), 43, white, true);
        const auto &quake = state.earthquake;
        const auto stamp = [](qint64 ms) {
            return QDateTime::fromMSecsSinceEpoch(ms, QTimeZone::utc()).toOffsetFromUtc(9 * 60 * 60).toString(QStringLiteral("MM/dd HH:mm:ss"));
        };
        broadcastText(p, QRect(76, 232, 1180, 48), QStringLiteral("気象庁発表｜観測された地震情報（予測ではありません）"), 29, ink, true);
        p.fillRect(QRect(72, 294, 418, 182), red);
        broadcastText(p, QRect(98, 302, 360, 50), QStringLiteral("最大震度"), 35, white, true);
        broadcastText(p, QRect(98, 358, 360, 106), quake.intensity, 88, white, true);
        broadcastText(p, QRect(520, 294, 720, 55), QStringLiteral("震源地"), 32, ink);
        broadcastText(p, QRect(520, 352, 720, 118), quake.region.isEmpty() ? QStringLiteral("未発表") : quake.region, 54, ink, true);
        broadcastText(p, QRect(78, 492, 1180, 52), QStringLiteral("発生：%1 JST").arg(stamp(quake.occurredAt)), 34, ink, true);
        broadcastText(p, QRect(78, 546, 1180, 52), QStringLiteral("発表：%1 JST｜M %2").arg(stamp(quake.reportedAt), quake.magnitude.isEmpty() ? QStringLiteral("未発表") : quake.magnitude), 34, ink);
        p.fillRect(QRect(72, 610, 1180, 65), state.earthquakeFeedHealthy ? QColor("#23567b") : QColor("#8a4b13"));
        broadcastText(p, QRect(92, 610, 1140, 65), state.earthquakeFeedHealthy ? QStringLiteral("公開地震情報｜60秒間隔で取得") : QStringLiteral("通信異常：最新情報を確認できません"), 30, white, true);
        broadcastText(p, QRect(78, 695, 1180, 136), QStringLiteral("揺れを感じた地域では身の安全を確保してください。\n最新の地震・津波情報は気象庁・自治体で確認してください。\n緊急地震速報ではありません。"), 32, ink);
    } else if (mode == Weather && !state.nationwideWeather.isEmpty()) {
        broadcastText(p, QRect(72, 230, 1180, 68), QStringLiteral("全国の天気｜主要10地域"), 42, blue, true);
        const int page = headlineIndex(seconds, 2);
        const QStringList regions = state.nationwideWeather.mid(page * 5, 5);
        drawCard(p, QRect(56, 308, 1222, 520), page == 0 ? QStringLiteral("北日本・東日本") : QStringLiteral("西日本・沖縄"), blue, regions, 5);
    } else if (mode == Weather) {
        const QStringList fields = state.weather.split(QStringLiteral("｜"), Qt::SkipEmptyParts);
        broadcastText(p, QRect(78, 240, 1178, 110), fields.isEmpty() ? QStringLiteral("予報データ取得待ち") : fields.first(), 52, blue, true);
        broadcastText(p, QRect(78, 360, 1178, 220), fields.size() > 1 ? fields.at(1) : QStringLiteral("気象庁の地域別予報を表示します"), 72, ink, true);
        broadcastText(p, QRect(78, 600, 1178, 200), fields.mid(2).join(QStringLiteral("\n")), 36, ink);
    } else if (mode == News) {
        const int index = headlineIndex(seconds, static_cast<int>(state.news.size()));
        broadcastText(p, QRect(78, 255, 1178, 90), index >= 0 ? QStringLiteral("HEADLINE %1 / %2").arg(index + 1).arg(state.news.size()) : QStringLiteral("NEWS HEADLINE"), 38, blue, true);
        broadcastText(p, QRect(78, 360, 1178, 395), index >= 0 ? state.news.at(index) : QStringLiteral("ニュース取得待ち"), 65, ink, true);
        broadcastText(p, QRect(78, 772, 1178, 55), QStringLiteral("設定済みニュースRSSの見出し・掲載時刻"), 25, blue);
    } else if (mode == GiftEvent) {
        const int count = static_cast<int>(state.officialGifts.size());
        if (count == 0) {
            broadcastText(p, QRect(72, 280, 1180, 350), QStringLiteral("開催中の確認済み公式ギフト順位データを取得できません"), 48, ink, true);
        } else {
            QStringList keys;
            for (const auto &row : state.officialGifts)
                if (!keys.contains(row.key)) keys.append(row.key);
            const QString key = keys.at(headlineIndex(seconds, static_cast<int>(keys.size())));
            QList<OfficialGiftStanding> group;
            for (const auto &row : state.officialGifts)
                if (row.key == key) group.append(row);
            const auto &first = group.first();
            broadcastText(p, QRect(72, 230, 1180, 83), first.event, 42, ink, true);
            const int shown = std::min(5, static_cast<int>(group.size()));
            for (int i = 0; i < shown; ++i) {
                const auto &row = group.at(i);
                const int y = 326 + i * 72;
                const QString movement = row.previousRank <= 0 ? QStringLiteral("比較なし")
                    : row.previousRank == row.rank ? QStringLiteral("KEEP")
                    : QStringLiteral("%1 %2").arg(row.previousRank > row.rank ? QStringLiteral("UP") : QStringLiteral("DOWN")).arg(std::abs(row.previousRank - row.rank));
                p.fillRect(QRect(72, y, 1158, 64), QColor("#e8f0f7"));
                broadcastText(p, QRect(84, y, 90, 64), QStringLiteral("%1位").arg(row.rank), 31, blue, true);
                broadcastText(p, QRect(184, y, 640, 64), row.name, 31, ink, true);
                broadcastText(p, QRect(830, y, 260, 64), QStringLiteral("%1 pt").arg(row.points), 28, ink, true);
                broadcastText(p, QRect(1090, y, 138, 64), movement, 25, blue, true);
            }
            const auto &focus = group.at(headlineIndex(seconds, shown));
            QString commentary = QStringLiteral("%1は現在%2位、%3ポイントです。").arg(focus.name).arg(focus.rank).arg(focus.points);
            if (focus.previousRank > 0 && focus.previousRank != focus.rank)
                commentary += QStringLiteral(" 前回観測%1位から%2位。").arg(focus.previousRank).arg(focus.rank);
            if (focus.previousPoints >= 0 && focus.points > focus.previousPoints)
                commentary += QStringLiteral(" 前回比＋%1 pt。").arg(focus.points - focus.previousPoints);
            if (first.rank == 1 && group.size() >= 2 && group.at(1).rank == 2
                && group.at(1).observedAt == first.observedAt && first.points >= group.at(1).points)
                commentary += QStringLiteral(" 1位と2位の差は%1 pt。").arg(first.points - group.at(1).points);
            broadcastText(p, QRect(72, 697, 1180, 112), commentary, 30, ink, true);
            broadcastText(p, QRect(72, 812, 1180, 33), QStringLiteral("自動実況（数値テンプレート）｜公式順位の観測値・取得 %1 JST").arg(QDateTime::fromMSecsSinceEpoch(focus.observedAt, QTimeZone::utc()).toOffsetFromUtc(9 * 60 * 60).toString(QStringLiteral("HH:mm:ss"))), 22, blue);
        }
    } else if (mode == Ranking && !state.reviewedArticles.isEmpty()) {
        // Build pages from approved articles; do not fabricate an article from a review.
        QList<QPair<int, QString>> pages;
        for (int i = 0; i < state.reviewedArticles.size(); ++i) {
            QString remaining = state.reviewedArticles.at(i).body;
            while (!remaining.isEmpty()) {
                qsizetype length = std::min<qsizetype>(300, remaining.size());
                if (length < remaining.size()) {
                    const auto boundary = remaining.lastIndexOf(QChar(0x3002), length - 1);
                    if (boundary >= 100) length = boundary + 1;
                    if (remaining.at(length - 1).isHighSurrogate()) --length;
                }
                pages.append({i, remaining.left(length).trimmed()});
                remaining = remaining.mid(length).trimmed();
            }
        }
        const auto &page = pages.at(headlineIndex(seconds, static_cast<int>(pages.size())));
        const auto &article = state.reviewedArticles.at(page.first);
        const QColor accent = article.kind == QStringLiteral("news") ? QColor("#b92d39") : QColor("#315b87");
        const QString label = article.kind == QStringLiteral("news") ? QStringLiteral("AI配信者ニュース") : QStringLiteral("AI配信者新聞");
        broadcastText(p, QRect(72, 230, 1180, 65), label + QStringLiteral("｜") + article.platform, 42, accent, true);
        broadcastText(p, QRect(72, 300, 1180, 48), QStringLiteral("%1｜人間確認済み｜承認 %2 JST").arg(article.category,
            QDateTime::fromMSecsSinceEpoch(article.approvedAt, QTimeZone::utc()).toOffsetFromUtc(9 * 60 * 60).toString(QStringLiteral("HH:mm:ss"))), 26, ink);
        broadcastText(p, QRect(72, 358, 1180, 125), article.headline, 46, ink, true);
        broadcastText(p, QRect(72, 492, 1180, 290), page.second, 36, ink);
        broadcastText(p, QRect(72, 795, 1180, 49), QStringLiteral("出典：KANACHIN LIVE AI RANKING｜根拠 %1").arg(article.evidence), 23, accent);
    } else if (mode == Ranking) {
        // Without approved journalism, present only the approved review fallback.
        const int count = static_cast<int>(state.reviewedAiItems.size());
        const int index = headlineIndex(seconds, count);
        const bool hasReview = index >= 0;
        const bool newspaperPage = (seconds / 12) % 2 != 0;
        const QColor accent("#315b87");
        broadcastText(p, QRect(72, 230, 1180, 72),
                      newspaperPage ? QStringLiteral("AI新聞｜公開済み記事待ち") : QStringLiteral("AIニュース｜公開済み速報待ち"),
                      40, accent, true);
        broadcastText(p, QRect(72, 306, 1180, 48),
                      QStringLiteral("以下は人間確認済みAI番組レビュー（記事・速報とは別）"), 25, ink);
        if (hasReview) {
            const auto &item = state.reviewedAiItems.at(index);
            broadcastText(p, QRect(72, 360, 1180, 128),
                          QStringLiteral("%1｜%2").arg(item.platform, item.title), 48, ink, true);
            broadcastText(p, QRect(72, 497, 1180, 208), item.summary, 38, ink);
            const QString scope = item.scope == QStringLiteral("content-excerpt")
                ? QStringLiteral("内容の抜粋を含む") : QStringLiteral("分析範囲：メタデータ等／内容未確認");
            broadcastText(p, QRect(72, 715, 1180, 55), scope, 24, accent);
            broadcastText(p, QRect(72, 770, 1180, 60),
                          item.reason.isEmpty() ? QStringLiteral("出典：KANACHIN LIVE AI RANKING") : QStringLiteral("AI評価理由：%1").arg(item.reason), 25, ink);
        } else {
            broadcastText(p, QRect(72, 360, 1180, 85), QStringLiteral("確認済みAI情報は現在取得できません"), 40, ink, true);
            drawCard(p, QRect(56, 455, 1222, 182), QStringLiteral("ニコニコ生放送"), blue, displayRows(state.nicoRanking, 2), 2);
            drawCard(p, QRect(56, 651, 1222, 182), QStringLiteral("Kick"), QColor("#16834a"), displayRows(state.kickRanking, 2), 2);
        }
    } else {
        drawCard(p, QRect(56, 235, 1222, 594), QStringLiteral("気象庁 公開フィード掲載情報"), blue,
                 state.alerts.isEmpty() ? QStringList{QStringLiteral("表示できる掲載情報はありません。最新の警報等は気象庁で確認してください。")} : state.alerts, 5);
    }

    drawCard(p, QRect(1324, 132, 564, 326), QStringLiteral("気象庁｜掲載情報"), blue,
             state.alerts.isEmpty() ? QStringList{QStringLiteral("情報なし／取得待ち")} : state.alerts, 3);
    drawCard(p, QRect(1324, 478, 564, 380), QStringLiteral("ニュース見出し"), blue,
             state.news.isEmpty() ? QStringList{QStringLiteral("取得待ち")} : state.news, 4);
    p.fillRect(QRect(32, 878, 1856, 74), navy);
    const QString next = quakeSpecial ? QStringLiteral("通常番組を中断中｜気象庁の最新発表をご確認ください") : automatic
        ? QStringLiteral("NEXT %1　｜　切替 %2　｜　残り %3:%4")
            .arg(programLabel(slot.next), now.addSecs(slot.remaining).toString(QStringLiteral("HH:mm:ss")))
            .arg(slot.remaining / 60, 2, 10, QChar('0')).arg(slot.remaining % 60, 2, 10, QChar('0'))
        : QStringLiteral("固定番組モード");
    broadcastText(p, QRect(56, 878, 1808, 74), next, 34, white, true);
    if (state.earthquake.level > 0) {
        p.fillRect(QRect(32, 878, 1856, 74), state.earthquake.level >= 4 ? QColor("#a72431") : navy);
        broadcastText(p, QRect(48, 878, 1822, 74),
            QStringLiteral("地震情報｜%1%2").arg(state.earthquake.text(), state.earthquakeFeedHealthy ? QString() : QStringLiteral("（更新確認できず）")), 31, white, true);
    }
    broadcastText(p, QRect(36, 966, 1848, 44), QStringLiteral("取得状況：%1").arg(state.serviceStatus.isEmpty() ? QStringLiteral("未取得") : state.serviceStatus), 24, ink);
    broadcastText(p, QRect(36, 1010, 1848, 46), QStringLiteral("気象庁公開フィード・設定済みRSS・独自ランキング｜掲載情報は緊急地震速報の代替ではありません。"), 23, ink);
    if (state.earthquake.level == 0 && !state.videoVote.isEmpty()) {
        p.fillRect(QRect(32, 878, 1856, 74), QColor("#234f79"));
        broadcastText(p, QRect(48, 878, 1822, 74), state.videoVote, 31, white, true);
    }
    p.end();
    return image;
}

const char *overlayName(void *)
{
	return "KANACHIN LIVE INFO｜24時間情報番組";
}

void *overlayCreate(obs_data_t *settings, obs_source_t *)
{
	auto *data = new InfoOverlaySource();
	const char *title = obs_data_get_string(settings, "title");
	if (title && *title)
		data->title = QString::fromUtf8(title);
	data->mode = BroadcastProgram::sanitize(static_cast<int>(obs_data_get_int(settings, "program_mode")));
	return data;
}

void overlayDestroy(void *opaque)
{
	auto *data = static_cast<InfoOverlaySource *>(opaque);
	if (!data)
		return;

	if (data->texture) {
		obs_enter_graphics();
		gs_texture_destroy(data->texture);
		obs_leave_graphics();
	}
	delete data;
}

void overlayUpdate(void *opaque, obs_data_t *settings)
{
	auto *data = static_cast<InfoOverlaySource *>(opaque);
	if (!data)
		return;
	const char *title = obs_data_get_string(settings, "title");
	QMutexLocker lock(&data->mutex);
	data->title = title && *title ? QString::fromUtf8(title)
				      : QStringLiteral("KANACHIN LIVE INFO");
	data->mode = BroadcastProgram::sanitize(static_cast<int>(obs_data_get_int(settings, "program_mode")));
	data->lastPaintMs = 0;
	data->dirty = true;
}

void overlayDefaults(obs_data_t *settings)
{
	obs_data_set_default_string(settings, "title", "KANACHIN LIVE INFO");
	obs_data_set_default_int(settings, "program_mode", BroadcastProgram::Overview);
}

obs_properties_t *overlayProperties(void *)
{
	obs_properties_t *properties = obs_properties_create();
	obs_properties_add_text(properties, "title", "番組タイトル", OBS_TEXT_DEFAULT);
	auto *mode = obs_properties_add_list(properties, "program_mode", "番組表示モード", OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(mode, "総合情報（従来表示）", BroadcastProgram::Overview);
	obs_property_list_add_int(mode, "自動情報放送（天気・ニュース・ランキング）", BroadcastProgram::Auto);
	obs_property_list_add_int(mode, "天気番組", BroadcastProgram::Weather);
	obs_property_list_add_int(mode, "ニュース番組", BroadcastProgram::News);
	obs_property_list_add_int(mode, "AI配信情報・ランキング番組", BroadcastProgram::Ranking);
	obs_property_list_add_int(mode, "防災・気象庁発表", BroadcastProgram::Bulletins);
	obs_property_list_add_int(mode, "24時間無人放送局（JST・15分編成）", BroadcastProgram::Station);
	obs_property_list_add_int(mode, "公式ギフトイベント実況（開催中）", BroadcastProgram::GiftEvent);
	return properties;
}

uint32_t overlayWidth(void *)
{
	return kOverlayWidth;
}

uint32_t overlayHeight(void *)
{
	return kOverlayHeight;
}

void overlayTick(void *opaque, float)
{
	auto *data = static_cast<InfoOverlaySource *>(opaque);
	if (!data)
		return;

	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	QString title;
	BroadcastProgram::Mode mode;
	{
		QMutexLocker lock(&data->mutex);
		if (data->lastPaintMs && now >= data->lastPaintMs && now - data->lastPaintMs < 1000)
			return;
		data->lastPaintMs = now;
		title = data->title;
		mode = data->mode;
	}

	const auto state = liveInfoState().snapshot();
	QImage image = mode == BroadcastProgram::Overview && !state.earthquake.severe() ? renderOverlay(title, state) : renderBroadcast(title, state, mode, now);
	{
		QMutexLocker lock(&data->mutex);
		data->image = std::move(image);
		data->dirty = true;
	}
}

void overlayRender(void *opaque, gs_effect_t *effect)
{
	auto *data = static_cast<InfoOverlaySource *>(opaque);
	if (!data || !effect)
		return;

	QImage image;
	{
		QMutexLocker lock(&data->mutex);
		if (data->image.isNull())
			return;
		if (data->dirty) {
			image = data->image;
			data->dirty = false;
		}
	}

	if (!image.isNull()) {
		const uint8_t *pixels = image.constBits();
		if (!data->texture) {
			data->texture = gs_texture_create(kOverlayWidth, kOverlayHeight, GS_BGRA,
							  1, &pixels, GS_DYNAMIC);
		} else {
			gs_texture_set_image(data->texture, pixels,
					     static_cast<uint32_t>(image.bytesPerLine()), false);
		}
	}
	if (!data->texture)
		return;

	gs_eparam_t *imageParam = gs_effect_get_param_by_name(effect, "image");
	if (!imageParam)
		return;
	gs_effect_set_texture(imageParam, data->texture);
	while (gs_effect_loop(effect, "Draw"))
		gs_draw_sprite(data->texture, 0, kOverlayWidth, kOverlayHeight);
}
const char *flowName(void *) { return "KANACHIN TV｜流れるコメント"; }
void *flowCreate(obs_data_t *, obs_source_t *) { return new InfoOverlaySource(); }
void flowTick(void *opaque, float)
{
    auto *data = static_cast<InfoOverlaySource *>(opaque);
    if (!data) return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    {
        QMutexLocker lock(&data->mutex);
        if (data->lastPaintMs && now >= data->lastPaintMs && now-data->lastPaintMs < 33) return;
        data->lastPaintMs = now;
    }
    const auto state = liveInfoState().snapshot();
    QMutexLocker lock(&data->mutex);
    // Paint once when clearing, not a full transparent texture on every idle frame.
    if (state.flowComments.isEmpty() && data->title.isEmpty() && !data->image.isNull()) return;
    data->title = state.flowComments.isEmpty() ? QString() : QStringLiteral("active");
    QImage image(kOverlayWidth, kOverlayHeight, QImage::Format_ARGB32);
    image.fill(Qt::transparent);
    if (!state.flowComments.isEmpty()) {
        QPainter p(&image);
        p.setRenderHint(QPainter::Antialiasing);
        QFont font(QStringLiteral("Meiryo"));
        font.setPixelSize(44);
        font.setBold(true);
        const QFontMetrics metrics(font);
        for (const auto &row : state.flowComments) {
            if (row.lane < 0 || row.lane >= FlowComments::LaneCount || now < row.at || now-row.at >= FlowComments::Lifetime) continue;
            const qreal x = 1920.0 - static_cast<qreal>(now-row.at)*FlowComments::Speed/1000.0;
            const qreal y = 155.0 + row.lane*72.0;
            QPainterPath path;
            path.addText(x, y, font, metrics.elidedText(row.text, Qt::ElideRight, FlowComments::MaxWidth));
            p.setPen(QPen(QColor("#15202b"), 5.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(Qt::white);
            p.drawPath(path);
        }
    }
    data->image = std::move(image);
    data->dirty = true;
}

} // namespace


namespace {
constexpr uint32_t kTickerWidth = 1920;
constexpr uint32_t kTickerHeight = 112;

struct InfoTickerSource {
	QMutex mutex;
	QString title = QStringLiteral("KANACHIN LIVE INFO");
	QString text = QStringLiteral("情報取得を開始すると、ニュース・気象速報を表示します");
	QImage image;
	gs_texture_t *texture = nullptr;
	double offset = static_cast<double>(kTickerWidth);
	float speed = 120.0f;
	bool includeComments = false;
	bool voteOnly = false;
	bool dirty = true;
};

QString tickerMessage(const LiveInfoSnapshot &state, bool includeComments)
{
	QStringList items;
	if (state.earthquake.level > 0)
		return QStringLiteral("【地震情報｜気象庁】%1%2").arg(state.earthquake.text(), state.earthquakeFeedHealthy ? QString() : QStringLiteral("（更新確認できず）"));
	if (!state.videoVote.isEmpty()) return state.videoVote;
	for (const QString &item : state.alerts) {
		if (!item.trimmed().isEmpty())
			items.append(QStringLiteral("【気象庁速報】%1").arg(item));
	}
	for (const auto &article : state.reviewedArticles.mid(0, 5)) {
        items.append(QStringLiteral("【%1｜%2】%3").arg(article.kind == QStringLiteral("news") ? QStringLiteral("AI配信者ニュース") : QStringLiteral("AI配信者新聞"), article.platform, article.headline));
    }
    for (const QString &item : state.news) {
		if (!item.trimmed().isEmpty())
			items.append(QStringLiteral("【ニュース】%1").arg(item));
	}
	for (const QString &item : (includeComments ? state.comments.mid(0, 3) : QStringList{})) {
		if (!item.trimmed().isEmpty())
			items.append(QStringLiteral("【ニコ生コメント】%1").arg(item));
	}
	if (items.isEmpty())
		return QStringLiteral("ニュース・気象情報の取得待ち／表示対象なし｜KANACHIN LIVE INFO");
	return items.join(QStringLiteral("　　　◆　　　"));
}

const char *tickerName(void *)
{
	return "KANACHIN LIVE INFO｜速報テロップ";
}

void *tickerCreate(obs_data_t *settings, obs_source_t *)
{
	auto *data = new InfoTickerSource();
	const char *title = obs_data_get_string(settings, "title");
	if (title && *title)
		data->title = QString::fromUtf8(title);
	const double speed = obs_data_get_double(settings, "speed");
	if (std::isfinite(speed))
		data->speed = static_cast<float>(std::clamp(speed, 40.0, 300.0));
	data->includeComments = obs_data_get_bool(settings, "include_comments");
	return data;
}

const char *voteName(void *) { return "KANACHIN TV｜視聴者アンケート"; }
void *voteCreate(obs_data_t *settings, obs_source_t *source)
{
    auto *data = static_cast<InfoTickerSource *>(tickerCreate(settings, source));
    data->voteOnly = true;
    return data;
}

void tickerDestroy(void *opaque)
{
	auto *data = static_cast<InfoTickerSource *>(opaque);
	if (!data)
		return;
	if (data->texture) {
		obs_enter_graphics();
		gs_texture_destroy(data->texture);
		obs_leave_graphics();
	}
	delete data;
}

void tickerUpdate(void *opaque, obs_data_t *settings)
{
	auto *data = static_cast<InfoTickerSource *>(opaque);
	if (!data)
		return;
	const char *title = obs_data_get_string(settings, "title");
	const double speed = obs_data_get_double(settings, "speed");
	QMutexLocker lock(&data->mutex);
	data->title = title && *title ? QString::fromUtf8(title)
				      : QStringLiteral("KANACHIN LIVE INFO");
	if (std::isfinite(speed))
		data->speed = static_cast<float>(std::clamp(speed, 40.0, 300.0));
	data->includeComments = obs_data_get_bool(settings, "include_comments");
	data->offset = 1620.0;
	data->dirty = true;
}

void tickerDefaults(obs_data_t *settings)
{
	obs_data_set_default_string(settings, "title", "KANACHIN LIVE INFO");
	obs_data_set_default_double(settings, "speed", 120.0);
	obs_data_set_default_bool(settings, "include_comments", false);
}

obs_properties_t *tickerProperties(void *)
{
	obs_properties_t *properties = obs_properties_create();
	obs_properties_add_text(properties, "title", "番組タイトル", OBS_TEXT_DEFAULT);
	obs_properties_add_float_slider(properties, "speed", "テロップ速度（px/秒）", 40.0, 300.0, 10.0);
	obs_properties_add_bool(properties, "include_comments", "ニコ生コメントも流す（任意）");
	return properties;
}

uint32_t tickerWidth(void *) { return kTickerWidth; }
uint32_t tickerHeight(void *) { return kTickerHeight; }

void tickerTick(void *opaque, float seconds)
{
	auto *data = static_cast<InfoTickerSource *>(opaque);
	if (!data)
		return;

	const auto state = liveInfoState().snapshot();
    QMutexLocker lock(&data->mutex);
    if (data->voteOnly) {
        const QString vote = state.streaming && state.earthquake.level == 0 ? state.videoVote : QString();
        if (vote == data->text && !data->image.isNull()) return;
        data->text = vote;
        QImage image(kTickerWidth, kTickerHeight, QImage::Format_ARGB32);
        image.fill(Qt::transparent);
        if (!vote.isEmpty()) {
            QPainter p(&image);
            p.setRenderHint(QPainter::Antialiasing);
            p.fillRect(QRect(0, 0, 1920, 112), QColor("#123351"));
            p.fillRect(QRect(0, 0, 12, 112), QColor("#42a5df"));
            broadcastText(p, QRect(32, 4, 360, 42), QStringLiteral("KANACHIN TV"), 32, QColor(Qt::white), true);
            broadcastText(p, QRect(32, 47, 360, 58), QStringLiteral("視聴者アンケート"), 32, QColor(Qt::white), true);
            p.fillRect(QRect(400, 12, 1496, 88), QColor("#f0f5fa"));
            broadcastText(p, QRect(422, 12, 1452, 88), vote, 34, QColor("#123351"), true);
        }
        data->image = std::move(image);
        data->dirty = true;
        return;
    }
	const bool fixedQuake = state.earthquake.level > 0;
	const bool fixedVote = !fixedQuake && !state.videoVote.isEmpty();
	const QString nextText = tickerMessage(state, data->includeComments);
	if (nextText != data->text) {
		data->text = nextText;
		data->offset = 1620.0;
	}
	data->offset -= static_cast<double>(data->speed) * std::clamp(static_cast<double>(seconds), 0.0, 0.1);

	QImage image(kTickerWidth, kTickerHeight, QImage::Format_ARGB32);
	image.fill(Qt::transparent);
	QPainter painter(&image);
	painter.setRenderHint(QPainter::Antialiasing, true);
	QLinearGradient background(0, 0, kTickerWidth, 0);
	background.setColorAt(0.0, QColor(QStringLiteral("#102c4d")));
	background.setColorAt(0.55, QColor(QStringLiteral("#174b78")));
	background.setColorAt(1.0, QColor(QStringLiteral("#102c4d")));
	painter.setPen(Qt::NoPen);
	painter.setBrush(background);
	painter.drawRoundedRect(QRect(0, 0, kTickerWidth, kTickerHeight), 12, 12);

	painter.setBrush(fixedQuake ? QColor(QStringLiteral("#b52733")) : QColor(QStringLiteral("#176a9d")));
	painter.drawRoundedRect(QRect(18, 18, 190, 76), 9, 9);
	painter.setPen(Qt::white);
	painter.setFont(QFont(QStringLiteral("Meiryo"), 25, QFont::Bold));
	painter.drawText(QRect(28, 18, 170, 76), Qt::AlignCenter, fixedQuake ? QStringLiteral("地震情報") : fixedVote ? QStringLiteral("視聴者投票") : QStringLiteral("情報更新"));

	painter.setFont(QFont(QStringLiteral("Meiryo"), 27, QFont::DemiBold));
	const QFontMetrics metrics(painter.font());
	const int textWidth = metrics.horizontalAdvance(data->text);
	if (data->offset + textWidth < 220)
		data->offset = 1620.0;
	painter.save();
	painter.setClipRect(QRect(220, 0, 1400, kTickerHeight));
	painter.setPen(QColor(QStringLiteral("#ffffff")));
	if (fixedVote || fixedQuake)
        broadcastText(painter, QRect(230, 8, 1380, 96), data->text, 34, QColor(Qt::white), true);
    else
        painter.drawText(QRect(static_cast<int>(data->offset), 12, textWidth + 20, 88),
                         Qt::AlignVCenter | Qt::AlignLeft, data->text);
	painter.restore();

	const QDateTime now = QDateTime::currentDateTimeUtc().toOffsetFromUtc(9 * 60 * 60);
	painter.setFont(QFont(QStringLiteral("Meiryo"), 17, QFont::Bold));
	painter.setPen(QColor(QStringLiteral("#dbeafe")));
	painter.drawText(QRect(1650, 14, 250, 30), Qt::AlignRight | Qt::AlignVCenter,
			 now.toString(QStringLiteral("HH:mm:ss")));
	painter.end();

	data->image = std::move(image);
	data->dirty = true;
}

void tickerRender(void *opaque, gs_effect_t *effect)
{
	auto *data = static_cast<InfoTickerSource *>(opaque);
	if (!data || !effect)
		return;

	QImage image;
	{
		QMutexLocker lock(&data->mutex);
		if (data->dirty) {
			image = data->image;
			data->dirty = false;
		}
	}
	if (!image.isNull()) {
		const uint8_t *pixels = image.constBits();
		if (!data->texture) {
			data->texture = gs_texture_create(kTickerWidth, kTickerHeight, GS_BGRA,
							 1, &pixels, GS_DYNAMIC);
		} else {
			gs_texture_set_image(data->texture, pixels,
					     static_cast<uint32_t>(image.bytesPerLine()), false);
		}
	}
	if (!data->texture)
		return;

	gs_eparam_t *imageParam = gs_effect_get_param_by_name(effect, "image");
	if (!imageParam)
		return;
	gs_effect_set_texture(imageParam, data->texture);
	while (gs_effect_loop(effect, "Draw"))
		gs_draw_sprite(data->texture, 0, kTickerWidth, kTickerHeight);
}
} // namespace

void register_info_overlay_source()
{
	obs_source_info info{};
	info.id = "kanachin_live_info_overlay";
	info.type = OBS_SOURCE_TYPE_INPUT;
	info.output_flags = OBS_SOURCE_VIDEO;
	info.get_name = overlayName;
	info.create = overlayCreate;
	info.destroy = overlayDestroy;
	info.get_defaults = overlayDefaults;
	info.get_properties = overlayProperties;
	info.update = overlayUpdate;
	info.get_width = overlayWidth;
	info.get_height = overlayHeight;
	info.video_tick = overlayTick;
	info.video_render = overlayRender;
	obs_register_source(&info);

	obs_source_info ticker{};
	ticker.id = "kanachin_live_info_ticker";
	ticker.type = OBS_SOURCE_TYPE_INPUT;
	ticker.output_flags = OBS_SOURCE_VIDEO;
	ticker.get_name = tickerName;
	ticker.create = tickerCreate;
	ticker.destroy = tickerDestroy;
	ticker.get_defaults = tickerDefaults;
	ticker.get_properties = tickerProperties;
	ticker.update = tickerUpdate;
	ticker.get_width = tickerWidth;
	ticker.get_height = tickerHeight;
	ticker.video_tick = tickerTick;
	ticker.video_render = tickerRender;
	obs_register_source(&ticker);

	obs_source_info vote = ticker;
	vote.id = "kanachin_tv_video_vote";
	vote.get_name = voteName;
	vote.create = voteCreate;
	vote.get_properties = nullptr;
	obs_register_source(&vote);

	obs_source_info flow = info;
	flow.id = "kanachin_tv_flow_comments";
	flow.get_name = flowName;
	flow.create = flowCreate;
	flow.get_defaults = nullptr;
	flow.get_properties = nullptr;
	flow.update = nullptr;
	flow.video_tick = flowTick;
	obs_register_source(&flow);
}
