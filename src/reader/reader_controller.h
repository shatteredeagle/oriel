// SPDX-License-Identifier: MIT
// ReaderController: everything the reader UI needs, as one QObject (context property `reader`).
//
//  * Settings for the ebook sync server (BookBridge): url and user in QSettings, password in the OS keychain.
//  * probe(absId): is there an EPUB and a ready word map for the audiobook that is loaded? -> `available`.
//  * open()/close(): load the EPUB, lay a chapter out into pages, show a page as an image (renderPage()).
//  * onAudioPosition(sec): in follow mode turns to the page that holds the narrator's position and marks the sentence
//    being read. Turning pages by hand pauses follow mode; jumpToAudio() resumes it; playFromHere() asks the player to
//    seek to the text on the current page (signal seekRequested). The reader never writes reading progress anywhere: the
//    audiobook's own progress sync carries the position, and BookBridge's sync-now is poked when the reader closes.
#pragma once
#include "alignment.h"
#include "cfi.h"
#include "api/token_store.h"
#include "bookbridge_client.h"
#include "chapter_document.h"
#include "chapter_fallback.h"
#include "epub_book.h"
#include "paginator.h"
#include "sentence_index.h"
#include "tts_engine.h"
#include "tts_reader.h"
#include <QColor>
#include <QImage>
#include <QObject>
#include <QSettings>
#include <QTimer>
#include <QVariantList>
#include <memory>

namespace abp {

class ReaderController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString serverUrl READ serverUrl NOTIFY serverChanged)
    Q_PROPERTY(QString user READ user NOTIFY serverChanged)
    Q_PROPERTY(bool configured READ configured NOTIFY serverChanged)
    Q_PROPERTY(QString connectionStatus READ connectionStatus NOTIFY connectionStatusChanged)
    Q_PROPERTY(bool available READ available NOTIFY availableChanged)       // word map ready for the loaded audiobook
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)             // progress / error text for the reader
    Q_PROPERTY(bool busy READ busy NOTIFY statusChanged)
    Q_PROPERTY(QString warning READ warning NOTIFY warningChanged)         // e.g. the EPUB is not the one the map was built for
    Q_PROPERTY(bool isOpen READ isOpen NOTIFY openChanged)
    Q_PROPERTY(QString bookTitle READ bookTitle NOTIFY chapterChanged)
    Q_PROPERTY(QString chapterTitle READ chapterTitle NOTIFY chapterChanged)
    Q_PROPERTY(int chapterSpine READ chapterSpine NOTIFY chapterChanged)
    Q_PROPERTY(QVariantList toc READ toc NOTIFY chapterChanged)
    Q_PROPERTY(int page READ page NOTIFY pageChanged)                        // 0-based, within the chapter
    Q_PROPERTY(int pageCount READ pageCount NOTIFY pageChanged)
    Q_PROPERTY(bool following READ following NOTIFY followingChanged)
    Q_PROPERTY(bool canPlayFromHere READ canPlayFromHere NOTIFY pageChanged)
    Q_PROPERTY(bool highlight READ highlight WRITE setHighlight NOTIFY displayChanged)
    Q_PROPERTY(double fontSize READ fontSize WRITE setFontSize NOTIFY displayChanged)   // points, 8..40
    Q_PROPERTY(QString fontFamily READ fontFamily WRITE setFontFamily NOTIFY displayChanged)   // "serif" | "sans"
    Q_PROPERTY(QString theme READ theme WRITE setTheme NOTIFY displayChanged)   // "auto" | "light" | "dark" | "sepia"
    Q_PROPERTY(bool systemDark READ systemDark WRITE setSystemDark NOTIFY displayChanged)
    Q_PROPERTY(QColor pageColor READ pageColor NOTIFY displayChanged)
    Q_PROPERTY(QColor textColor READ textColor NOTIFY displayChanged)
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)           // changes whenever the page image changes
    Q_PROPERTY(bool nativePage READ nativePage CONSTANT)                     // true: show image://reader/page
    Q_PROPERTY(bool ebookOnly READ ebookOnly NOTIFY ebookOnlyChanged)        // an ebook item without audio: no follow, no word map
    Q_PROPERTY(double readProgress READ readProgress NOTIFY pageChanged)     // 0..1 of the whole book
    Q_PROPERTY(QObject *tts READ ttsObject CONSTANT)                         // TtsReader: "Listen to any ebook"

public:
    struct Options {
        QSettings *settings = nullptr;          // null: the default store
        ITokenStore *tokenStore = nullptr;      // null: OS keychain
        QNetworkAccessManager *nam = nullptr;
        QString cacheDir;                       // empty: <cache>/oriel/reader
        TtsEngine *ttsEngine = nullptr;          // tests: a fake speech engine (the reader takes it); null: the system engine, created on first use
    };
    explicit ReaderController(QObject *parent = nullptr);
    explicit ReaderController(const Options &opts, QObject *parent = nullptr);
    ~ReaderController() override;

    // ---- server settings
    QString serverUrl() const { return m_url; }
    QString user() const { return m_user; }
    bool configured() const { return m_client->isConfigured(); }
    QString connectionStatus() const { return m_connection; }
    Q_INVOKABLE void saveServer(const QString &url, const QString &user, const QString &password);
    Q_INVOKABLE void clearServer();
    Q_INVOKABLE void testConnection();
    BookBridgeClient *client() const { return m_client; }

    // ---- book availability
    bool available() const { return m_available; }
    QString status() const { return m_status; }
    QString warning() const { return m_warning; }
    bool busy() const { return m_busy; }
    // Audiobook loaded in the player (Audiobookshelf item id); "" when none. Resets the reader when it changes.
    Q_INVOKABLE void probe(const QString &absId);
    void setAudioChapters(const QVector<AudioChapter> &chapters);

    // ---- reading
    bool isOpen() const { return m_open; }
    QString bookTitle() const;
    QString chapterTitle() const;
    int chapterSpine() const { return m_curSpine; }
    QVariantList toc() const { return m_toc; }
    int page() const { return m_page; }
    int pageCount() const { return m_pager.pageCount(); }
    bool following() const { return m_following; }
    bool canPlayFromHere() const;
    Q_INVOKABLE void openReader();     // downloads the EPUB when needed, then shows the page of the audio position
    Q_INVOKABLE void closeReader();    // pokes BookBridge sync-now
    Q_INVOKABLE void nextPage();
    Q_INVOKABLE void prevPage();
    Q_INVOKABLE void goToToc(int index);
    Q_INVOKABLE void jumpToAudio();
    Q_INVOKABLE void playFromHere();
    Q_INVOKABLE void setViewport(double width, double height, double dpr);

    // ---- ebook items (Audiobookshelf items that have an ebook and, perhaps, no audio)
    //  openEbookItem() asks (signal ebookRequested) for the book; whoever owns the server connection answers with
    //  onEbookData(id, epub, startCfi) or onEbookFailed(id, error). While reading, the position goes back out as
    //  progressChanged(id, cfi, fraction, finished): after a short pause on a page, and when the reader closes.
    bool ebookOnly() const { return m_ebookOnly; }
    QString currentEbookId() const { return m_ebookId; }
    double readProgress() const;
    Q_INVOKABLE void openEbookItem(const QString &id, const QString &format = QStringLiteral("epub"));

    // ---- display
    bool highlight() const { return m_highlight; }
    void setHighlight(bool on);
    double fontSize() const { return m_fontPt; }
    void setFontSize(double pt);
    Q_INVOKABLE void stepFont(int dir) { setFontSize(m_fontPt + dir * 1.0); }
    QString fontFamily() const { return m_family; }
    void setFontFamily(const QString &f);
    QString theme() const { return m_theme; }
    void setTheme(const QString &t);
    bool systemDark() const { return m_systemDark; }
    void setSystemDark(bool d);
    QColor pageColor() const;
    QColor textColor() const;
    int revision() const { return m_revision; }
    bool nativePage() const { return true; }
    QImage renderPage();          // the current page at viewport size * dpr

    // ---- BEGIN text-to-speech support (used by TtsReader; see tts_reader.h)
    TtsReader *tts() const { return m_tts; }
    QObject *ttsObject() const { return m_tts; }
    const QString &chapterText() const { static const QString none; return m_cur ? m_cur->plainText() : none; }
    const SentenceIndex &sentenceIndex() const { return m_sentences; }
    int pageStartOffset() const { return m_pager.pageStart(m_page); }
    void speakAt(TextRange r);              // highlight r and turn to the page it starts on (not a user move)
    void clearSpoken();                     // drop the spoken highlight
    bool advanceChapterForSpeech();         // show the next chapter's first page (not a user move); false at the end
    // ---- END text-to-speech support

    // ---- test hooks
    QString currentSentence() const;    // text of the highlighted sentence ("" when none)
    TextRange currentSentenceRange() const { return m_sentenceRange; }
    int audioSpine() const { return m_audioPos.spineIndex; }

public slots:
    void onAudioPosition(double sec);
    void onEbookData(const QString &id, const QByteArray &epub, const QString &startCfi);
    void onEbookFailed(const QString &id, const QString &error);

signals:
    void serverChanged();
    void connectionStatusChanged();
    void availableChanged();
    void statusChanged();
    void warningChanged();
    void openChanged();
    void chapterChanged();
    void pageChanged();
    void followingChanged();
    void displayChanged();
    void revisionChanged();
    void seekRequested(double sec);
    void ebookOnlyChanged();
    void userNavigated();                   // the user turned the page or jumped (not the audio, not speech)
    void ebookRequested(const QString &id);
    void progressChanged(const QString &id, const QString &cfi, double fraction, bool finished);

private:
    void setStatus(const QString &text, bool busy);
    void setAvailable(bool a);
    void loadServerSettings();
    void applyConfig(const QString &password);
    void reset();
    void startProbe();
    void onWordMap(const QString &absId, const QByteArray &json);
    void onEpub(const QString &absId, const QByteArray &epub);
    RenderOptions renderOptions() const;
    QSizeF textSize() const { return m_viewport; }
    const ChapterDocument *docFor(int spine);
    bool showChapter(int spine, int anchorOffset);
    void setPage(int p, bool byUser);
    void relayout();
    void userMoved();
    void applyAudio(bool force);
    void finishOpen();
    bool audioOnCurrentPage() const;
    void bump();
    void updateHighlight();
    int adjacentSpine(int from, int dir) const;
    void buildToc();
    QFont baseFont() const;
    void scheduleSave();
    void flushProgress();

    QSettings *m_settings;
    ITokenStore *m_store;
    BookBridgeClient *m_client;
    QString m_url, m_user, m_connection;

    QString m_absId, m_testing;
    QString m_playerBook;                   // what the player has loaded, kept while a plain ebook is open
    bool m_ebookOnly = false;
    QString m_ebookId, m_startCfi, m_lastSavedCfi;
    QTimer m_save;
    QTimer m_relayout;
    bool m_probing = false;
    bool m_available = false, m_busy = false, m_open = false, m_wantOpen = false;
    QString m_status, m_warning;
    qint64 m_manifestAt = 0;
    std::unique_ptr<EpubBook> m_book;
    std::shared_ptr<WordMap> m_wordMap;
    std::unique_ptr<Alignment> m_align;
    QVector<AudioChapter> m_audioChapters;
    ChapterFallback m_fallback;

    std::shared_ptr<ChapterDocument> m_cur;
    int m_curSpine = -1, m_page = 0;
    Paginator m_pager;
    SentenceIndex m_sentences;
    QList<std::shared_ptr<ChapterDocument>> m_lru;
    QVariantList m_toc;
    QVector<int> m_tocFragmentSpine;

    double m_audioSec = -1;
    TextPosition m_audioPos;
    TextRange m_sentenceRange;
    TextRange m_spokenRange;                // sentence being read aloud by TtsReader (wins over the audio's)
    TtsReader *m_tts = nullptr;
    bool m_following = true;

    bool m_highlight = true;
    double m_fontPt = 13;
    QString m_family = QStringLiteral("serif"), m_theme = QStringLiteral("auto");
    bool m_systemDark = false;
    QSizeF m_viewport{600, 800};
    double m_dpr = 1;
    int m_revision = 0;
};

} // namespace abp
