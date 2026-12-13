#include "comment-speech-service.hpp"

#include <QRegularExpression>
#include <QTimer>

#ifdef _WIN32
#include <objbase.h>
#include <sapi.h>
#endif

CommentSpeechService::CommentSpeechService(QObject *parent) : QObject(parent)
{
	m_pumpTimer = new QTimer(this);
	m_pumpTimer->setInterval(150);
	connect(m_pumpTimer, &QTimer::timeout, this, &CommentSpeechService::pump);
}

CommentSpeechService::~CommentSpeechService()
{
	stop();
#ifdef _WIN32
	if (m_voice) {
		m_voice->Release();
		m_voice = nullptr;
	}
	if (m_comInitialized)
		CoUninitialize();
#endif
}

bool CommentSpeechService::initialize()
{
#ifdef _WIN32
	if (m_voice)
		return true;

	const HRESULT comResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
	if (SUCCEEDED(comResult)) {
		m_comInitialized = true;
	} else if (comResult != RPC_E_CHANGED_MODE) {
		emit statusChanged(QStringLiteral("Windows音声サービスを初期化できません（COMエラー）"));
		return false;
	}

	const HRESULT createResult = CoCreateInstance(
		CLSID_SpVoice, nullptr, CLSCTX_ALL, IID_ISpVoice,
		reinterpret_cast<void **>(&m_voice));
	if (FAILED(createResult) || !m_voice) {
		if (m_comInitialized) {
			CoUninitialize();
			m_comInitialized = false;
		}
		emit statusChanged(QStringLiteral("Windows日本語音声エンジンを利用できません"));
		return false;
	}

	bool japaneseVoiceSelected = false;
	ISpObjectTokenCategory *voiceCategory = nullptr;
	IEnumSpObjectTokens *voices = nullptr;
	const HRESULT categoryResult = CoCreateInstance(
		CLSID_SpObjectTokenCategory, nullptr, CLSCTX_ALL, IID_ISpObjectTokenCategory,
		reinterpret_cast<void **>(&voiceCategory));
	if (SUCCEEDED(categoryResult) && voiceCategory) {
		if (SUCCEEDED(voiceCategory->SetId(SPCAT_VOICES, FALSE)))
			voiceCategory->EnumTokens(L"Language=411", nullptr, &voices);
		voiceCategory->Release();
	}
	if (voices) {
		ULONG count = 0;
		if (SUCCEEDED(voices->GetCount(&count))) {
			for (ULONG index = 0; index < count; ++index) {
				ISpObjectToken *token = nullptr;
				if (FAILED(voices->Item(index, &token)) || !token)
					continue;
				japaneseVoiceSelected = SUCCEEDED(m_voice->SetVoice(token));
				token->Release();
				if (japaneseVoiceSelected)
					break;
			}
		}
		voices->Release();
	}

	m_japaneseVoice = japaneseVoiceSelected;
	m_voice->SetRate(m_rate);
	m_voice->SetVolume(static_cast<USHORT>(m_volume));
	emit statusChanged(japaneseVoiceSelected
		? QStringLiteral("日本語音声を優先して選択しました")
		: QStringLiteral("日本語音声が見つからないためWindowsの標準音声を使用します"));
	return true;
#else
	emit statusChanged(QStringLiteral("コメント読み上げは現在Windows版のみ対応しています"));
	return false;
#endif
}

QMap<QString, QString> CommentSpeechService::japaneseVoices()
{
    QMap<QString, QString> result;
#ifdef _WIN32
    if (!initialize()) return result;
    ISpObjectTokenCategory *category = nullptr;
    IEnumSpObjectTokens *voices = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_SpObjectTokenCategory, nullptr, CLSCTX_ALL,
        IID_ISpObjectTokenCategory, reinterpret_cast<void **>(&category))) && category) {
        if (SUCCEEDED(category->SetId(SPCAT_VOICES, FALSE)))
            category->EnumTokens(L"Language=411", nullptr, &voices);
        category->Release();
    }
    if (voices) {
        ULONG count = 0;
        if (SUCCEEDED(voices->GetCount(&count))) {
            for (ULONG i = 0; i < count; ++i) {
                ISpObjectToken *token = nullptr;
                if (FAILED(voices->Item(i, &token)) || !token) continue;
                WCHAR *id = nullptr;
                WCHAR *name = nullptr;
                if (SUCCEEDED(token->GetId(&id)) && id) {
                    token->GetStringValue(nullptr, &name);
                    const QString key = QString::fromWCharArray(id);
                    result.insert(key, name ? QString::fromWCharArray(name) : key);
                }
                if (id) CoTaskMemFree(id);
                if (name) CoTaskMemFree(name);
                token->Release();
            }
        }
        voices->Release();
    }
#endif
    return result;
}

bool CommentSpeechService::selectJapaneseVoice(const QString &id)
{
#ifdef _WIN32
    if (!japaneseVoices().contains(id)) return false;
    ISpObjectToken *token = nullptr;
    if (FAILED(CoCreateInstance(CLSID_SpObjectToken, nullptr, CLSCTX_ALL,
        IID_ISpObjectToken, reinterpret_cast<void **>(&token))) || !token) return false;
    const HRESULT opened = token->SetId(nullptr, reinterpret_cast<const WCHAR *>(id.utf16()), FALSE);
    const bool success = SUCCEEDED(opened) && SUCCEEDED(m_voice->SetVoice(token));
    token->Release();
    if (success) m_japaneseVoice = true;
    return success;
#else
    Q_UNUSED(id);
    return false;
#endif
}

void CommentSpeechService::setRate(int rate)
{
	m_rate = qBound(-10, rate, 10);
#ifdef _WIN32
	if (m_voice)
		m_voice->SetRate(m_rate);
#endif
}

void CommentSpeechService::setVolume(int volume)
{
	m_volume = qBound(0, volume, 100);
#ifdef _WIN32
	if (m_voice)
		m_voice->SetVolume(static_cast<USHORT>(m_volume));
#endif
}

void CommentSpeechService::enqueue(const QString &text)
{
	QString clean = text;
	clean.remove(QChar(0));
	clean.replace(QRegularExpression(QStringLiteral("[\\r\\n\\t]+")), QStringLiteral(" "));
	clean = clean.trimmed();
	if (clean.isEmpty())
		return;
	if (clean.size() > 180)
		clean = clean.left(179) + QChar(0x2026);
	if (m_pending.size() >= 20)
		m_pending.dequeue();
	m_pending.enqueue(clean);
	if (!m_pumpTimer->isActive())
		m_pumpTimer->start();
}

bool CommentSpeechService::speakPriority(const QString &text, int rate)
{
    if (text.trimmed().isEmpty() || !initialize() || !m_japaneseVoice)
        return false;
    m_pending.clear();
    m_pumpTimer->stop();
#ifdef _WIN32
    const QString plain = text.left(600);
    m_voice->SetRate(qBound(-10, rate, 10));
    const HRESULT result = m_voice->Speak(
        reinterpret_cast<const WCHAR *>(plain.utf16()),
        SPF_ASYNC | SPF_PURGEBEFORESPEAK | SPF_IS_NOT_XML, nullptr);
    if (FAILED(result)) {
        emit statusChanged(QStringLiteral("優先アナウンスの再生に失敗しました"));
        return false;
    }
    return true;
#else
    Q_UNUSED(rate);
    return false;
#endif
}

void CommentSpeechService::stop()
{
	m_pending.clear();
	m_pumpTimer->stop();
#ifdef _WIN32
	if (m_voice)
		m_voice->Speak(L"", SPF_ASYNC | SPF_PURGEBEFORESPEAK | SPF_IS_NOT_XML, nullptr);
#endif
}

void CommentSpeechService::pump()
{
#ifdef _WIN32
	if (!m_voice) {
		m_pumpTimer->stop();
		return;
	}
	if (m_voice->WaitUntilDone(0) == S_FALSE)
		return;
	if (m_pending.isEmpty()) {
		m_pumpTimer->stop();
		return;
	}
	const QString text = m_pending.dequeue();
	m_voice->SetRate(m_rate);
	const HRESULT result = m_voice->Speak(
		reinterpret_cast<const WCHAR *>(text.utf16()),
		SPF_ASYNC | SPF_IS_NOT_XML, nullptr);
	if (FAILED(result))
		emit statusChanged(QStringLiteral("コメント読み上げに失敗しました"));
#else
	m_pending.clear();
	m_pumpTimer->stop();
#endif
}
