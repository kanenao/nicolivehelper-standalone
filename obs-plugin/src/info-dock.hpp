#pragma once

#include "program-scheduler.hpp"
#include "comment-speech-service.hpp"
#include "earthquake-speech.hpp"
#include "caster-voice.hpp"
#include "video-request-queue.hpp"
#include "video-vote.hpp"
#include "live-cruise.hpp"
#include <QElapsedTimer>
#include <QByteArray>

#include <obs.h>

#include <QStringList>
#include <QWidget>

class InfoDataService;
class NicoLiveClient;
class QLabel;
class QLineEdit;
class QPushButton;
class QCheckBox;
class QComboBox;
class QListWidget;
class QSpinBox;
class QTimer;
class QNetworkAccessManager;
class QNetworkReply;

class KanachinInfoDock final : public QWidget {
public:
	explicit KanachinInfoDock(QWidget *parent = nullptr);
	~KanachinInfoDock() override;

	void setStreamingState(bool streaming);

private:
	void applySettings();
	void attachNicoMediaSource(const QString &url);
	void stopNicoMediaSource();
	void addVideoRequest();
	void chooseVideoFile();
	void refreshVideoQueue();
	void saveVideoQueue();
	void loadVideoQueue();
	void playSelectedVideoRequest();
	void playNextVideoRequest();
	void stopVideoRequest();
	void updateVideoPlayback();
	void updateVideoVote();
	void cancelVideoVote();
	bool ensureVideoVoteOverlay(bool cruise = false);
	void addCruiseScene();
	void startCruise();
	void stopCruise(bool restore = true);
	void updateCruise();
	void exportStationSchedule();
    void installStationPicture();
    void updateOutputMonitor();
    void checkLocalIngest();
    QLabel *m_outputStatus = nullptr;
    QLabel *m_ingestStatus = nullptr;
    QLabel *m_pictureStatus = nullptr;
    QCheckBox *m_ingestMonitor = nullptr;
    QNetworkAccessManager *m_ingestNetwork = nullptr;
    QNetworkReply *m_ingestReply = nullptr;
    QElapsedTimer m_outputClock;
    qint64 m_ingestLastCheck = -5000;
    qint64 m_outputLastSample = -1;
    quint64 m_outputLastBytes = 0;
    bool m_outputWasActive = false;
    QByteArray m_ingestBody;
	QLineEdit *m_stationExportPath = nullptr;
	QLabel *m_stationExportStatus = nullptr;
	QCheckBox *m_sharedPollMonitor = nullptr;
	QLabel *m_sharedPollStatus = nullptr;
	QCheckBox *m_stationExportEnabled = nullptr;
	qint64 m_stationLastExport = 0;
	void startTvComments();
	void stopTvComments();
	void updateTvComments();
	bool ensureTvCommentOverlay();
	bool advanceCruise();
	QString currentSceneName() const;
	bool attachVideoRequestSource(const VideoRequest &request);
	void clearVideoRequestSource();
	void refreshSceneChoices();
	void addProgramScene();
	void removeProgramScene();
	void saveProgramSettings();
	void loadProgramSettings();
	void startProgram();
	void stopProgram();
	void updateProgramState();
	void handleAlerts(const QStringList &items);
	void updateEarthquakeSpeech();
	bool applyScene(const QString &sceneName);

	InfoDataService *m_dataService = nullptr;
	NicoLiveClient *m_nicoClient = nullptr;
	NicoLiveClient *m_cruiseVoteClient = nullptr;
	NicoLiveClient *m_tvCommentClient = nullptr;
	QLineEdit *m_tvCommentRoom = nullptr;
	QLabel *m_tvCommentStatus = nullptr;
	QCheckBox *m_tvCommentEnabled = nullptr;
	QComboBox *m_tvCommentSource = nullptr;
	bool m_webCommentActive = false;
	QString m_tvCommentScene;
	QLineEdit *m_cruiseRoomEdit = nullptr;
	QComboBox *m_cruiseSceneSelector = nullptr;
	QComboBox *m_cruisePlatform = nullptr;
	QCheckBox *m_cruiseRights = nullptr;
	QListWidget *m_cruiseScenes = nullptr;
	QLabel *m_cruiseStatus = nullptr;
	QPushButton *m_cruiseStart = nullptr;
	QPushButton *m_cruiseStop = nullptr;
	QElapsedTimer m_cruiseClock;
	VideoVote m_cruiseVote;
	QStringList m_cruisePlaylist;
	QString m_cruiseReturnScene;
	QString m_cruiseEmergencyScene;
	int m_cruiseIndex = -1;
	qint64 m_cruiseStayStart = 0;
	bool m_cruiseRunning = false;
	bool m_cruiseRetried = false;
	obs_source_t *m_nicoMediaSource = nullptr;
	obs_source_t *m_videoRequestSource = nullptr;
	VideoRequestQueue m_videoQueue;
	CommentSpeechService *m_commentSpeech = nullptr;
	QCheckBox *m_commentSpeechEnabled = nullptr;
	QCheckBox *m_earthquakeSpeechEnabled = nullptr;
	QLabel *m_earthquakeSpeechStatus = nullptr;
	QComboBox *m_casterVoice = nullptr;
	QComboBox *m_casterProfile = nullptr;
	QPushButton *m_casterPreview = nullptr;
	EarthquakeSpeechGate m_earthquakeSpeechGate;
	bool m_earthquakeSpeechActive = false;
	QSpinBox *m_commentSpeechRate = nullptr;
	QSpinBox *m_commentSpeechVolume = nullptr;
	QLineEdit *m_commentSpeechNgWords = nullptr;
	QLabel *m_commentSpeechStatus = nullptr;
	QLineEdit *m_videoTitleEdit = nullptr;
	QLineEdit *m_videoSourceEdit = nullptr;
	QLineEdit *m_videoPlatformEdit = nullptr;
	QCheckBox *m_videoRightsCheck = nullptr;
	QListWidget *m_videoQueueList = nullptr;
	QLabel *m_videoStatusLabel = nullptr;
	QCheckBox *m_videoAutoNextCheck = nullptr;
	QCheckBox *m_videoVoteEnabled = nullptr;
	QLabel *m_videoVoteLabel = nullptr;
	VideoVote m_videoVote;
	QElapsedTimer m_voteClock;
	QString m_voteRoom;
	bool m_videoVoteOffered = false;
	QTimer *m_videoPlaybackTimer = nullptr;
	QStringList m_videoAttachedSceneNames;
	QString m_currentVideoTitle;
	bool m_videoIsPlaying = false;
	QLineEdit *m_nicoLiveIdEdit = nullptr;
	QLabel *m_nicoStatusLabel = nullptr;
	QLabel *m_nicoCommentsLabel = nullptr;
	QStringList m_recentNicoComments;
	QLabel *m_clockLabel = nullptr;
	QLabel *m_stationScheduleLabel = nullptr;
	QLabel *m_streamingLabel = nullptr;
	QLabel *m_serviceStatusLabel = nullptr;
	QLabel *m_weatherLabel = nullptr;
	QLabel *m_alertsLabel = nullptr;
	QLabel *m_newsLabel = nullptr;
	QLabel *m_nicoRankingLabel = nullptr;
	QLabel *m_kickRankingLabel = nullptr;
	QLabel *m_reviewedAiLabel = nullptr;
	QLineEdit *m_areaCodeEdit = nullptr;
	QLineEdit *m_newsFeedEdit = nullptr;
	QLineEdit *m_rankingApiEdit = nullptr;
	QPushButton *m_startButton = nullptr;
	QPushButton *m_stopButton = nullptr;

	ProgramScheduler m_programScheduler;
	QComboBox *m_programSceneSelector = nullptr;
	QSpinBox *m_programDurationSpin = nullptr;
	QListWidget *m_programPlaylist = nullptr;
	QComboBox *m_emergencySceneSelector = nullptr;
	QSpinBox *m_emergencyDurationSpin = nullptr;
	QCheckBox *m_autoStartOnStreaming = nullptr;
	QLabel *m_programStatusLabel = nullptr;
	QPushButton *m_programStartButton = nullptr;
	QPushButton *m_programStopButton = nullptr;
	QTimer *m_programTimer = nullptr;
	QString m_lastAppliedScene;
	QStringList m_seenAlertItems;
	bool m_alertBaselineEstablished = false;
};
