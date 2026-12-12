#pragma once

#include <QObject>
#include <QNetworkAccessManager>
#include <QTimer>
#include <QStringList>

#include <functional>

class QUrl;

class InfoDataService final : public QObject {
	Q_OBJECT

public:
	explicit InfoDataService(QObject *parent = nullptr);

	void start();
	void stop();
	bool isRunning() const { return m_running; }
	void configure(const QString &areaCode, const QString &newsFeedUrl);

	QString areaCode() const { return m_areaCode; }
	QString newsFeedUrl() const { return m_newsFeedUrl; }

	static QString parseForecastPayload(const QByteArray &payload, const QString &areaCode);
	static QStringList parseRssPayload(const QByteArray &payload, int limit = 5);
	static QStringList parseJmaAtomPayload(const QByteArray &payload, int limit = 10);

signals:
	void weatherChanged(const QString &text);
	void newsChanged(const QStringList &headlines);
	void alertsChanged(const QStringList &alerts);
	void serviceStatusChanged(const QString &text);

private:
	using SuccessHandler = std::function<void(const QByteArray &)>;
	using FailureHandler = std::function<void(const QString &)>;

	void request(const QUrl &url, qsizetype maxBytes, SuccessHandler success, FailureHandler failure);
	void refreshWeather();
	void refreshNews();
	void refreshAlerts();
	void setStatus(const QString &text);

	QNetworkAccessManager m_network;
	QTimer m_weatherTimer;
	QTimer m_newsTimer;
	QTimer m_alertTimer;
	QString m_areaCode = QStringLiteral("270000");
	QString m_newsFeedUrl = QStringLiteral("https://www.nhk.or.jp/rss/news/cat0.xml");
	QStringList m_lastNews;
	QStringList m_lastAlerts;
	QString m_lastWeather;
	QString m_status = QStringLiteral("停止中");
	bool m_running = false;
	bool m_weatherPending = false;
	bool m_newsPending = false;
	bool m_alertsPending = false;
};
