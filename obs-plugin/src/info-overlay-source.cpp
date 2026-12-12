#include "live-info-state.hpp"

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
#include <QRect>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <utility>

namespace {
constexpr uint32_t kOverlayWidth = 1920;
constexpr uint32_t kOverlayHeight = 1080;

struct InfoOverlaySource {
	QMutex mutex;
	QString title = QStringLiteral("KANACHIN LIVE INFO");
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
	data->dirty = true;
}

void overlayDefaults(obs_data_t *settings)
{
	obs_data_set_default_string(settings, "title", "KANACHIN LIVE INFO");
}

obs_properties_t *overlayProperties(void *)
{
	obs_properties_t *properties = obs_properties_create();
	obs_properties_add_text(properties, "title", "番組タイトル", OBS_TEXT_DEFAULT);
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
	{
		QMutexLocker lock(&data->mutex);
		if (data->lastPaintMs && now - data->lastPaintMs < 1000)
			return;
		data->lastPaintMs = now;
		title = data->title;
	}

	QImage image = renderOverlay(title, liveInfoState().snapshot());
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
	bool dirty = true;
};

QString tickerMessage(const LiveInfoSnapshot &state)
{
	QStringList items;
	for (const QString &item : state.alerts) {
		if (!item.trimmed().isEmpty())
			items.append(QStringLiteral("【気象庁速報】%1").arg(item));
	}
	for (const QString &item : state.news) {
		if (!item.trimmed().isEmpty())
			items.append(QStringLiteral("【ニュース】%1").arg(item));
	}
	for (const QString &item : state.comments.mid(0, 3)) {
		if (!item.trimmed().isEmpty())
			items.append(QStringLiteral("【ニコ生コメント】%1").arg(item));
	}
	if (items.isEmpty())
		return QStringLiteral("現在、表示対象の速報はありません｜KANACHIN LIVE INFO");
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
	data->offset = static_cast<double>(kTickerWidth);
	data->dirty = true;
}

void tickerDefaults(obs_data_t *settings)
{
	obs_data_set_default_string(settings, "title", "KANACHIN LIVE INFO");
	obs_data_set_default_double(settings, "speed", 120.0);
}

obs_properties_t *tickerProperties(void *)
{
	obs_properties_t *properties = obs_properties_create();
	obs_properties_add_text(properties, "title", "番組タイトル", OBS_TEXT_DEFAULT);
	obs_properties_add_float_slider(properties, "speed", "テロップ速度（px/秒）", 40.0, 300.0, 10.0);
	return properties;
}

uint32_t tickerWidth(void *) { return kTickerWidth; }
uint32_t tickerHeight(void *) { return kTickerHeight; }

void tickerTick(void *opaque, float seconds)
{
	auto *data = static_cast<InfoTickerSource *>(opaque);
	if (!data)
		return;

	const QString nextText = tickerMessage(liveInfoState().snapshot());
	QMutexLocker lock(&data->mutex);
	if (nextText != data->text) {
		data->text = nextText;
		data->offset = static_cast<double>(kTickerWidth);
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

	painter.setBrush(QColor(QStringLiteral("#d83c36")));
	painter.drawRoundedRect(QRect(18, 18, 190, 76), 9, 9);
	painter.setPen(Qt::white);
	painter.setFont(QFont(QStringLiteral("Meiryo"), 25, QFont::Bold));
	painter.drawText(QRect(28, 18, 170, 76), Qt::AlignCenter, QStringLiteral("LIVE速報"));

	painter.setFont(QFont(QStringLiteral("Meiryo"), 27, QFont::DemiBold));
	const QFontMetrics metrics(painter.font());
	const int textWidth = metrics.horizontalAdvance(data->text);
	if (data->offset + textWidth < 220)
		data->offset = static_cast<double>(kTickerWidth);
	painter.save();
	painter.setClipRect(QRect(220, 0, 1400, kTickerHeight));
	painter.setPen(QColor(QStringLiteral("#ffffff")));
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
}
