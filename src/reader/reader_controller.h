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
#include "annotation_store.h"
#include "book_search.h"
#include "bookbridge_client.h"
#include "chapter_document.h"
#include "chapter_fallback.h"
#include "epub_book.h"
#include "paginator.h"
#include "pool_tasks.h"
#include "position_converter.h"
#include "sentence_index.h"
#include "tts_engine.h"
#include "tts_reader.h"
#include <QColor>
#include <QImage>
#include <QObject>
#include <QRectF>
#include <QSettings>
#include <QTimer>
#include <QVariantList>
#include <functional>
#include <memory>

namespace abp {

class ReaderController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString serverUrl READ serverUrl NOTIFY serverChanged)
    Q_PROPERTY(QString user READ user NOTIFY serverChanged)
    Q_PROPERTY(bool configured READ configured NOTIFY serverChanged)
    Q_PROPERTY(bool needsPassword READ needsPassword NOTIFY serverChanged)   // address (and maybe user) are filled in, there is no working password yet
    Q_PROPERTY(QString connectionStatus READ connectionStatus NOTIFY connectionStatusChanged)
    Q_PROPERTY(bool available READ available NOTIFY availableChanged)       // word map ready for the loaded audiobook
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)             // progress / error text for the reader
    Q_PROPERTY(bool busy READ busy NOTIFY statusChanged)
    Q_PROPERTY(bool failed READ failed NOTIFY statusChanged)                // the book did not open and `status` says why: show it with Retry
    Q_PROPERTY(QString warning READ warning NOTIFY warningChanged)         // e.g. the EPUB is not the one the map was built for
    Q_PROPERTY(bool chapterLoading READ chapterLoading NOTIFY chapterLoadingChanged)   // a chapter is being built in the background ("Loading chapter…")
    Q_PROPERTY(bool isOpen READ isOpen NOTIFY openChanged)
    Q_PROPERTY(QString bookTitle READ bookTitle NOTIFY chapterChanged)
    Q_PROPERTY(QString chapterTitle READ chapterTitle NOTIFY chapterChanged)
    Q_PROPERTY(int chapterSpine READ chapterSpine NOTIFY chapterChanged)
    Q_PROPERTY(QVariantList toc READ toc NOTIFY chapterChanged)
    Q_PROPERTY(bool frontMatter READ frontMatter NOTIFY chapterChanged)      // the page on show is before the book's start-reading mark (cover, title page, contents)
    Q_PROPERTY(bool canGoToStart READ canGoToStart NOTIFY chapterChanged)    // the book has a start mark and the reader is not on it
    Q_PROPERTY(int page READ page NOTIFY pageChanged)                        // 0-based, within the chapter
    Q_PROPERTY(int pageCount READ pageCount NOTIFY pageChanged)
    Q_PROPERTY(bool following READ following NOTIFY followingChanged)
    // Follow mode, and the audio is in a stretch the word map has no points for (> kGapSeconds): the reader holds its place.
    Q_PROPERTY(bool audioInGap READ audioInGap NOTIFY audioInGapChanged)
    Q_PROPERTY(bool canPlayFromHere READ canPlayFromHere NOTIFY pageChanged)
    Q_PROPERTY(bool highlight READ highlight WRITE setHighlight NOTIFY displayChanged)
    Q_PROPERTY(double fontSize READ fontSize WRITE setFontSize NOTIFY displayChanged)   // points, 8..40
    Q_PROPERTY(QString fontFamily READ fontFamily WRITE setFontFamily NOTIFY displayChanged)   // "serif" | "sans"
    Q_PROPERTY(int lineHeight READ lineHeight WRITE setLineHeight NOTIFY displayChanged)   // percent of the font size, 110..200 (default 135)
    Q_PROPERTY(QString pageText READ pageText NOTIFY revisionChanged)       // plain text of the page on show (screen readers)
    Q_PROPERTY(QString theme READ theme WRITE setTheme NOTIFY displayChanged)   // "auto" | "light" | "dark" | "sepia"
    Q_PROPERTY(bool systemDark READ systemDark WRITE setSystemDark NOTIFY displayChanged)
    Q_PROPERTY(QColor pageColor READ pageColor NOTIFY displayChanged)
    Q_PROPERTY(QColor textColor READ textColor NOTIFY displayChanged)
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)           // changes whenever the page image changes
    Q_PROPERTY(bool nativePage READ nativePage CONSTANT)                     // true: show image://reader/page
    Q_PROPERTY(bool ebookOnly READ ebookOnly NOTIFY ebookOnlyChanged)        // an ebook item without audio: no follow, no word map
    Q_PROPERTY(double readProgress READ readProgress NOTIFY pageChanged)     // 0..1 of the whole book
    // search in the book
    Q_PROPERTY(QString searchQuery READ searchQuery NOTIFY searchChanged)
    Q_PROPERTY(QVariantList searchResults READ searchResults NOTIFY searchChanged)   // {index, spine, chapter, offset, html}
    Q_PROPERTY(bool searchRunning READ searchRunning NOTIFY searchChanged)
    Q_PROPERTY(int searchCount READ searchCount NOTIFY searchChanged)
    Q_PROPERTY(int searchCurrent READ searchCurrent NOTIFY searchChanged)           // index of the match on show, -1 none
    Q_PROPERTY(bool searchTruncated READ searchTruncated NOTIFY searchChanged)
    // text selection
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedText READ selectedText NOTIFY selectionChanged)
    Q_PROPERTY(QRectF selectionRect READ selectionRect NOTIFY selectionChanged)     // page coordinates (the stage item)
    // links and footnotes
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY historyChanged)
    // bookmarks and highlights (local, keyed by library item id)
    Q_PROPERTY(bool canAnnotate READ canAnnotate NOTIFY annotationsChanged)
    Q_PROPERTY(bool pageBookmarked READ pageBookmarked NOTIFY annotationsChanged)
    Q_PROPERTY(QVariantList bookmarks READ bookmarks NOTIFY annotationsChanged)    // {id, chapter, snippet, spine, off}
    Q_PROPERTY(QVariantList highlights READ highlights NOTIFY annotationsChanged)  // {id, chapter, text, note, spine, off}
    Q_PROPERTY(QObject *tts READ ttsObject CONSTANT)                         // TtsReader: "Listen to any ebook"
    // layout modes (docs/reader-modes.md). Only a host that sets modesEnabled (the desktop reader) gets anything but "paged".
    Q_PROPERTY(QString layoutMode READ layoutMode WRITE setLayoutMode NOTIFY layoutChanged)   // the setting: "paged" | "spread" | "scroll"
    Q_PROPERTY(QString effectiveMode READ effectiveMode NOTIFY layoutChanged)               // what is shown ("spread" falls back to "paged" when narrow)
    Q_PROPERTY(bool modesEnabled READ modesEnabled WRITE setModesEnabled NOTIFY layoutChanged)
    Q_PROPERTY(QString pageTurnAnimation READ pageTurnAnimation WRITE setPageTurnAnimation NOTIFY layoutChanged)   // "none" | "slide" | "fade"
    Q_PROPERTY(bool startChaptersOnRight READ startChaptersOnRight WRITE setStartChaptersOnRight NOTIFY layoutChanged)   // two pages: a chapter opens on the right page, the left one is blank
    Q_PROPERTY(bool rtl READ rtl NOTIFY chapterChanged)                                       // right-to-left book (page-progression-direction rtl or dir=rtl)
    Q_PROPERTY(double scrollPosition READ scrollPosition NOTIFY scrollChanged)               // scroll mode: top of the view, 0..1 of the scrollable height
    Q_PROPERTY(double scrollSize READ scrollSize NOTIFY scrollChanged)                       // scroll mode: view height / chapter height, 0..1

public:
    static constexpr double kSpreadGap = 48;          // between the two pages of a spread
    static constexpr double kSpreadMinWidth = 860;    // narrower than this, a spread falls back to one page
    Q_PROPERTY(double spreadMinWidth READ spreadMinWidth CONSTANT)
    static double spreadMinWidth() { return kSpreadMinWidth; }
    struct Options {
        QSettings *settings = nullptr;          // null: the default store
        ITokenStore *tokenStore = nullptr;      // null: OS keychain
        QNetworkAccessManager *nam = nullptr;
        QString cacheDir;                       // empty: <cache>/oriel/reader
        QString annotationsPath;                // empty: <app data>/reader/annotations.json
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
    bool needsPassword() const { return !m_url.isEmpty() && !m_client->isConfigured() && m_testing != QLatin1String("auto"); }
    // Defaults from the gateway profile (/session `profile`): fills the address and user name when nothing is saved yet. Never touches a
    // saved server, never carries a password. http(s) only.
    // `lanUrl` (optional) is the address to use while Audiobookshelf is reached directly on the home network; `url` is used through the gateway.
    Q_INVOKABLE void applyProfile(const QString &url, const QString &user, const QString &lanUrl = QString());
    // How Audiobookshelf is reached right now: through the gateway (the profile's `url`) or directly (its `lanUrl`, when it has one).
    void setViaGateway(bool viaGateway);
    // At sign-in: the Audiobookshelf user name and password are tried once against the filled-in address (the profile user name when
    // there is one). Works when both use the same login; on success the password is kept like a saved one, on failure nothing changes
    // and the user is asked once. The password is not kept anywhere here.
    // The server set the ebook sync login up (invite, or Refetch): `key` is the plain KOSync secret (BookBridgeClient sends its md5). It goes to
    // the keychain like a saved password, never to a settings file. Needs the address (applyProfile / applyInvite). Returns false without one.
    Q_INVOKABLE bool setCredentials(const QString &user, const QString &key);
    // applyProfile + setCredentials for a person who just joined by invite: an older, different ebook sync server or user is replaced first.
    Q_INVOKABLE void applyInvite(const QString &url, const QString &user, const QString &lanUrl, const QString &key);
    Q_PROPERTY(bool managedByServer READ managedByServer NOTIFY serverChanged)   // the login came from the gateway (Settings shows "Set up by your server")
    // Tests only: lets a profile carry plain http addresses to any host, which the app otherwise refuses.
    // The /session profile: applyProfile, then, for a device linked to a person (`personal`) that has no ebook sync login at all,
    // asks for the login once per launch (adoptLoginWanted -> POST /device/credentials, the Refetch path). After a failure it asks once
    // more at the next refresh. A login the person typed (or any working one) is never replaced.
    Q_INVOKABLE void gatewayProfile(const QString &url, const QString &user, const QString &lanUrl, bool personal = false);
    void setAllowPlainProfileForTests(bool on) { m_allowPlainProfile = on; }
    bool managedByServer() const { return m_managed && configured(); }
    Q_INVOKABLE void offerCredentials(const QString &absUser, const QString &password);
    // The Audiobookshelf account ("user@server") that is signed in. The BookBridge login belongs to the account that saved it: when
    // another account signs in, it is cleared instead of being used for the new one (R3S-13). A login saved before accounts were
    // recorded is adopted by the first account that signs in.
    void setAccount(const QString &accountTag);
    Q_INVOKABLE void testConnection();
    BookBridgeClient *client() const { return m_client; }

    // ---- book availability
    bool available() const { return m_available; }
    QString status() const { return m_status; }
    QString warning() const { return m_warning; }
    bool busy() const { return m_busy; }
    bool failed() const { return !m_open && !m_busy && !m_status.isEmpty() && !m_formatRefused; }
    // Audiobook loaded in the player (Audiobookshelf item id); "" when none. Resets the reader when it changes.
    Q_INVOKABLE void probe(const QString &absId);
    void setAudioChapters(const QVector<AudioChapter> &chapters);

    // ---- reading
    bool isOpen() const { return m_open; }
    QString bookTitle() const;
    QString chapterTitle() const;
    int chapterSpine() const { return m_curSpine; }
    QVariantList toc() const { return m_toc; }
    bool frontMatter() const;
    bool canGoToStart() const;
    bool notStarted(int spine, int offset) const;
    int page() const { return qMax(0, m_page); }
    int pageCount() const { return m_pager.pageCount(); }
    bool following() const { return m_following; }
    bool audioInGap() const { return m_inGapShown; }
    bool canPlayFromHere() const;
    Q_INVOKABLE void openReader();     // downloads the EPUB when needed, then shows the page of the audio position
    Q_INVOKABLE void closeReader();    // pokes BookBridge sync-now
    Q_INVOKABLE void nextPage();
    Q_INVOKABLE void prevPage();
    Q_INVOKABLE void goToToc(int index);
    Q_INVOKABLE void goToStart();        // "Start of story": the book's start-reading mark
    Q_INVOKABLE void jumpToAudio();
    Q_INVOKABLE void playFromHere();
    Q_INVOKABLE void setViewport(double width, double height, double dpr);
    // First chapter-wide and book-wide moves (Home/End, Ctrl+Home/End, chapter keys). All count as user navigation.
    Q_INVOKABLE void nextChapter();
    Q_INVOKABLE void prevChapter();
    Q_INVOKABLE void chapterStart();
    Q_INVOKABLE void chapterEnd();
    Q_INVOKABLE void bookStart();
    Q_INVOKABLE void bookEnd();
    // ---- layout modes
    QString layoutMode() const { return m_mode; }
    void setLayoutMode(const QString &m);
    QString effectiveMode() const { return m_scroll ? QStringLiteral("scroll") : m_slots == 2 ? QStringLiteral("spread") : QStringLiteral("paged"); }
    bool modesEnabled() const { return m_modesEnabled; }
    void setModesEnabled(bool on);
    QString pageTurnAnimation() const { return m_anim; }
    void setPageTurnAnimation(const QString &a);
    int pagesShown() const { return m_slots; }
    bool startChaptersOnRight() const { return m_startRight; }
    void setStartChaptersOnRight(bool on);
    bool rtl() const { return m_book && m_book->rtl(); }
    // Scroll mode, a selection being dragged with the pointer at (x, y) in page coordinates: when the pointer is past the top or
    // bottom edge (or within a few pixels of it) the view scrolls toward it, faster the further out it is, and the selection
    // follows. Call it on a timer while the drag lasts. True when the view moved.
    Q_INVOKABLE bool autoScrollSelection(double x, double y);
    double scrollPosition() const;
    double scrollSize() const;
    // Scroll mode: move the view by this many pixels (positive: down). True when it moved. Never crosses a chapter.
    Q_INVOKABLE bool scrollBy(double px);
    Q_INVOKABLE void scrollLines(int n);                  // n text lines, negative: up
    Q_INVOKABLE void scrollToFraction(double f);          // the scrollbar: 0..1 of the scrollable height
    Q_INVOKABLE bool atChapterEnd() const;
    void notePagedToEnd();
    Q_INVOKABLE bool atChapterStart() const;
    // The span of document positions in view: the page (the two pages of a spread), or the scrolled window.
    int viewStart() const;
    int viewEnd() const;

    // ---- ebook items (Audiobookshelf items that have an ebook and, perhaps, no audio)
    //  openEbookItem() asks (signal ebookRequested) for the book; whoever owns the server connection answers with
    //  onEbookData(id, epub, startCfi) or onEbookFailed(id, error). While reading, the position goes back out as
    //  progressChanged(id, cfi, fraction, finished): after a short pause on a page, and when the reader closes.
    bool ebookOnly() const { return m_ebookOnly; }
    Q_INVOKABLE QString currentEbookId() const { return m_ebookId; }
    double readProgress() const;
    // Tries again after a failed open (download, parse, probe): same book, same format.
    Q_INVOKABLE void retry();
    Q_INVOKABLE void openEbookItem(const QString &id, const QString &format = QStringLiteral("epub"));

    // ---- continue between listening and reading (docs/sync.md)
    // Converts a position of the audiobook `absId` (word map, own session: see PositionConverter) -> positionConverted(token, result).
    //   toAudio false: audio second `sec` -> {ok, cfi, chapter};  true: EPUB CFI `cfi` -> {ok, sec, chapter}.
    Q_INVOKABLE void convertPosition(const QString &token, const QString &absId, bool toAudio, const QString &cfi, double sec);
    // Shows the ebook `id` (opening or open, nothing moved by the user since the open request) at `cfi`: the place where the user stopped
    // listening. The position is NOT saved until the user turns a page. False: another book, the user already moved, or it is the same
    // place anyway. Emits locationAdopted(chapter) when it moved the reader.
    Q_INVOKABLE bool adoptLocation(const QString &id, const QString &cfi, const QString &chapter);
    // Undo of adoptLocation: back to the reader's own saved place (also not saved until the user moves).
    Q_INVOKABLE void restoreOwnLocation();
    bool locationIsAdopted() const { return m_adopted; }

    // ---- search (Ctrl+F). Runs in short slices; results arrive while it runs. Case-insensitive, at least two characters.
    QString searchQuery() const { return m_search->query(); }
    QVariantList searchResults() const { return m_searchList; }
    bool searchRunning() const { return m_search->running(); }
    int searchCount() const { return m_search->hits().size(); }
    int searchCurrent() const { return m_matchCur; }
    bool searchTruncated() const { return m_search->truncated(); }
    Q_INVOKABLE void search(const QString &query);
    Q_INVOKABLE void clearSearch();
    Q_INVOKABLE void goToMatch(int index);
    Q_INVOKABLE void nextMatch();
    Q_INVOKABLE void prevMatch();

    // ---- selection. Coordinates are in the page image (the QML stage item), y from the top of the page.
    bool hasSelection() const { return m_selAnchor >= 0 && m_selAnchor != m_selFocus; }
    QString selectedText() const;
    QRectF selectionRect() const;
    Q_INVOKABLE void beginSelection(double x, double y);
    Q_INVOKABLE void extendSelection(double x, double y);
    Q_INVOKABLE void selectWordAt(double x, double y);
    Q_INVOKABLE void selectSentenceAt(double x, double y);
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE bool copySelection();
    Q_INVOKABLE QRectF offsetRect(int docPos) const;     // where a document position is on the current page (empty when off it)
    TextRange selectionRange() const;
    TextRange highlightRange(const QString &id) const;    // where a saved highlight is in the current chapter (test hook)

    // ---- links and footnotes
    bool canGoBack() const { return !m_history.isEmpty(); }
    // A tap on the page: opens a link or a highlight under the point. False when there was nothing there (turn the page).
    Q_INVOKABLE bool tapAt(double x, double y);
    Q_INVOKABLE void goBack();
    Q_INVOKABLE void jumpToFootnote();                  // from the footnote popup: go to where the note lives
    Q_INVOKABLE bool openExternal(const QString &url);  // only http(s); QML asks the user first (externalLinkRequested)
    static void setUrlOpener(std::function<bool(const QUrl &)> f);

    // ---- bookmarks and highlights
    bool canAnnotate() const { return m_open && m_cur && !bookKey().isEmpty(); }
    bool pageBookmarked() const;
    QVariantList bookmarks() const;
    QVariantList highlights() const;
    Q_INVOKABLE void toggleBookmark();
    Q_INVOKABLE void goToBookmark(const QString &id);
    Q_INVOKABLE void removeBookmark(const QString &id);
    Q_INVOKABLE QString addHighlight(const QString &note = QString());   // from the selection; "" when none
    Q_INVOKABLE void removeHighlight(const QString &id);
    // Undo of the last removeBookmark / removeHighlight with this id (the removed entry is kept until the next removal).
    Q_INVOKABLE void restoreRemoved(const QString &id);
    Q_INVOKABLE void setHighlightNote(const QString &id, const QString &note);
    Q_INVOKABLE void goToHighlight(const QString &id);
    QString bookKey() const { return m_ebookOnly ? m_ebookId : m_absId; }

    // ---- display
    bool highlight() const { return m_highlight; }
    void setHighlight(bool on);
    double fontSize() const { return m_fontPt; }
    void setFontSize(double pt);
    Q_INVOKABLE void stepFont(int dir) { setFontSize(m_fontPt + dir * 1.0); }
    QString fontFamily() const { return m_family; }
    void setFontFamily(const QString &f);
    int lineHeight() const { return m_lineHeight; }
    void setLineHeight(int percent);
    QString pageText() const;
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
    int pageStartOffset() const { return viewStart(); }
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
    // Parse books on a worker thread (the app) or inline (default: tests and tools that want the result at once).
    void setAsyncOpen(bool on) { m_asyncOpen = on; }
    // Build chapters (parse, styles, images, text) on a pool thread (the app) or inline (default: tests and tools that want the result at once).
    void setAsyncBuild(bool on);
    bool chapterLoading() const { return m_loadSpine >= 0; }
    bool parsing() const { return m_parsing; }
    // Another device moved the reading position of the ebook that is open: show that place. False: not this book, not open, or already there.
    bool followRemoteCfi(const QString &id, const QString &cfi);
    void onEbookFailed(const QString &id, const QString &error);

signals:
    void serverChanged();
    void connectionStatusChanged();
    void profileApplied();                  // the address was filled in from the gateway profile
    void adoptLoginWanted();                // a person-linked device has no ebook sync login: fetch it from the gateway (silent)
    void managedLoginRejected();            // the server refused the login it gave us (rotated key): fetch it again from the gateway, once
    void credentialsAccepted();             // offerCredentials worked: ebook sync is on
    void availableChanged();
    void statusChanged();
    void warningChanged();
    void openChanged();
    void chapterLoadingChanged();
    void chapterLoaded();                   // a chapter that was being built is now on show (TtsReader continues from it)
    void chapterChanged();
    void pageChanged();
    void followingChanged();
    void audioInGapChanged();
    void displayChanged();
    void revisionChanged();
    void seekRequested(double sec);
    void ebookOnlyChanged();
    void userNavigated();                   // the user turned the page or jumped (not the audio, not speech)
    void ebookRequested(const QString &id);
    void positionConverted(const QString &token, const QVariantMap &result);
    void locationAdopted(const QString &chapter);
    void progressChanged(const QString &id, const QString &cfi, double fraction, bool finished);
    void layoutChanged();
    void scrollChanged();
    void searchChanged();
    void selectionChanged();
    void historyChanged();
    void annotationsChanged();
    void externalLinkRequested(const QString &url);
    void footnoteRequested(const QString &text);
    void highlightActivated(const QString &id);

private:
    QString profileAddress(const QString &raw) const;      // https only
    QString profileLanAddress(const QString &raw) const;   // http(s) to a private-range host only
    void setStatus(const QString &text, bool busy);
    void setAvailable(bool a);
    void loadServerSettings();
    void applyConfig(const QString &password);
    void reset();
    void startProbe();
    void onWordMap(const QString &absId, const QByteArray &json);
    void onEpub(const QString &absId, const QByteArray &epub);
    struct ParsedEpub { std::unique_ptr<EpubBook> book; QString error, sha; };
    // Opens the EPUB (zip index, OPF, TOC, optional SHA-256) on a pool thread and calls `done` on the GUI thread; stale results are dropped.
    void parseEpub(const QByteArray &epub, bool hash, std::function<void(ParsedEpub &)> done);
    void commitEbook(const QString &id, ParsedEpub &p, const QString &startCfi);
    RenderOptions renderOptions() const;
    QSizeF textSize() const { return QSizeF(m_colW, m_viewport.height()); }   // one page column
    const ChapterDocument *docFor(int spine);
    // ---- background chapter builds (R3S-6)
    using DocCb = std::function<void(std::shared_ptr<ChapterDocument>)>;
    bool docAvailable(int spine) const;         // docFor() would not have to build it
    bool showReady(int spine) const;            // showChapter() would not have to build it
    // False: the chapter is at hand (or builds are inline), carry on now. True: it is being built and `then` runs when it is
    // ready, unless the user moved elsewhere, the reader was closed or the book changed meanwhile.
    bool awaitDoc(int spine, bool forShow, std::function<void()> then);
    void startNav(int spine, quint64 gen, std::function<void()> then);
    // Builds on a pool thread and calls `cb` on the GUI thread (not at all after reset()). strict: a result made for other
    // display settings than the current ones comes back null.
    void buildAsync(int spine, bool strict, DocCb cb);
    void cancelNav();
    void setLoading(int spine);
    void prefetchForAudio(int spine);
    void requestPlain(int spine);
    QString optionsKey(const RenderOptions &o) const;
    bool showChapter(int spine, int anchorOffset);
    void setPage(int p, bool byUser);
    void relayout();
    void relayoutKeeping(int anchor);
    QString layoutKey(int spine) const;
    void stashCurrent();
    int pairBase(int p) const;                  // the left page of the pair that holds page p (two pages); p otherwise
    double slotX(int slot) const;               // where logical page slot 0/1 of a spread is drawn (mirrored for right-to-left books)
    void userMoved();
    void applyAudio(bool force);
    void updateGapState();
    bool acceptAfterGap(const TextPosition &np);
    void finishOpen();
    bool audioOnCurrentPage() const;
    void bump();
    void updateHighlight();
    int adjacentSpine(int from, int dir) const;
    void buildToc();
    QFont baseFont() const;
    void scheduleSave();
    void flushProgress();
    // features (reader_features.cpp)
    void initFeatures(const QString &annotationsPath);
    void resetFeatures();
    QString plainFor(int spine);
    void onSearchHits();
    int hitTest(double x, double y, bool exact) const;
    QRectF charRect(int pos) const;
    void setSelection(int a, int b);
    bool activateLink(const QString &href, bool noteref);
    void jumpTo(int spine, int offset, bool remember);
    void rememberPlace();
    int resolveOffset(int spine, const QString &cfi, int hint);
    QString currentLocation() const;             // the CFI of the first character of the page on show
    bool showCfi(const QString &cfi);
    int cfiOffset(const QString &cfi, int *spine);
    bool applyMode();
    bool viewContains(int off) const;
    qreal docHeight() const;
    qreal lineStep() const;
    qreal maxScroll() const;
    qreal yForOffset(int off) const;
    void setScrollY(qreal y, bool byUser);
    void updateScrollView();
    void showPosition(int off, bool byUser);          // scroll mode: only when it is not in view; paged: the page that holds it
    void rebuildAnnotationCache();
    QString snippetAt(int spine, int off);

    struct Place { int spine = 0, offset = 0; };
    struct HlRange { QString id; int start = 0, end = 0; };

    QSettings *m_settings;
    ITokenStore *m_store;
    BookBridgeClient *m_client;
    QString m_url, m_lanUrl, m_user, m_connection;
    bool m_viaGateway = true;
    QString effectiveUrl() const { return (!m_viaGateway && !m_lanUrl.isEmpty()) ? m_lanUrl : m_url; }
    QString m_account;   // the signed-in account that owns the BookBridge login

    QString m_absId, m_testing;
    int m_adoptAsks = 0;                    // adoptLoginWanted sent this launch (at most 2: the first, and one retry after a failure)
    bool m_refetchAsked = false;            // managedLoginRejected was sent since the last working answer
    bool m_allowPlainProfile = false;       // tests only: a profile address may be plain http to any host (the test server is on 127.0.0.1)
    bool m_managed = false;                 // bookbridge/managed: set by setCredentials, cleared by a manual save or Remove
    QString m_autoPw;                       // offerCredentials: the password under trial (m_testing == "auto"), cleared on the answer
    QString m_playerBook;                   // what the player has loaded, kept while a plain ebook is open
    bool m_ebookOnly = false;
    bool m_formatRefused = false;       // a PDF and the like: no point in Retry
    QString m_ebookId, m_ebookFormat, m_startCfi, m_lastSavedCfi;
    QTimer m_save;
    PositionConverter *m_conv = nullptr;
    bool m_pagedToEnd = false;              // the end of the last chapter was reached by paging, not by a jump
    bool m_endReported = false;             // that arrival has been sent as finished already
    bool m_pagingNow = false;               // inside nextPage()/scrollBy(): moves are paging, not jumps
    bool m_holdSave = false;                // an adopted location is on show: nothing is saved until the user moves
    bool m_adopted = false;                 // the reader shows a location adopted from the audio
    int m_navCount = 0;                     // user navigations since the ebook was requested
    QString m_pendingAdoptCfi, m_pendingAdoptChapter;   // the conversion answered before the EPUB arrived
    QString m_openedCfi;     // where an ebook item opened: the same place is not a reading position to save
    QString m_ownCfi;                       // the reader's own saved place (what the host passed for this open)
    QTimer m_relayout;
    bool m_probing = false;
    bool m_available = false, m_busy = false, m_open = false, m_wantOpen = false;
    QString m_status, m_warning;
    qint64 m_manifestAt = 0;
    std::shared_ptr<EpubBook> m_book;        // shared: a chapter build on a pool thread holds it while the reader closes
    bool m_asyncOpen = false, m_parsing = false;
    bool m_asyncBuild = false, m_forceSync = false;
    PoolTasks m_tasks;                        // running pool builds; the destructor waits for them
    quint64 m_navGen = 0, m_buildEpoch = 0;   // newest navigation that waits for a build; bumped by reset() to drop every running build
    int m_loadSpine = -1;
    bool m_followAfterLoad = false, m_openedAfterLoad = false;   // work that belongs after the chapter that is being built is on show
    QSet<int> m_audioPrefetch, m_plainPending;
    quint64 m_parseGen = 0;
    std::shared_ptr<WordMap> m_wordMap;
    std::unique_ptr<Alignment> m_align;
    QVector<AudioChapter> m_audioChapters;
    ChapterFallback m_fallback;

    std::shared_ptr<ChapterDocument> m_cur;
    int m_curSpine = -1, m_page = 0;
    Paginator m_pager;
    SentenceIndex m_sentences;
    QList<std::shared_ptr<ChapterDocument>> m_lru;       // built (not laid out) chapters from docFor()
    // Laid-out chapters keyed by everything that decides the layout (spine, font, size, line height, width, height): a rotation
    // back or a return to a chapter shows its pages again without parsing or laying it out.
    struct Laid { QString key; std::shared_ptr<ChapterDocument> doc; Paginator pager; };
    static constexpr int kLaidCache = 3;
    QList<Laid> m_laid;
    QString m_curKey;
    int m_lastLayoutMs = 0;
    qint64 m_burstStart = 0;
    QVariantList m_toc;
    QVector<int> m_tocFragmentSpine;

    BookSearch *m_search = nullptr;
    QVariantList m_searchList;
    int m_matchCur = -1;
    QHash<int, QString> m_plainCache;
    int m_selAnchor = -1, m_selFocus = -1;
    QVector<Place> m_history;
    Place m_footTarget;
    bool m_footValid = false;
    std::unique_ptr<AnnotationStore> m_annots;
    EbookBookmark m_removedBookmark;     // for restoreRemoved(); id empty when none
    EbookHighlight m_removedHighlight;
    QVector<HlRange> m_hlRanges;
    QVector<int> m_bookmarkOffsets;      // offsets of this chapter's bookmarks

    double m_audioSec = -1;
    TextPosition m_audioPos;                // the position the reader shows; held, not extrapolated, inside a gap
    bool m_gapNow = false;                  // the audio is in a map gap (regardless of follow mode)
    bool m_inGapShown = false;              // audioInGap: gap and follow mode and a map
    bool m_guardAfterGap = false;           // a gap just ended: the first point(s) are checked against the held position
    TextPosition m_pendingBack;             // a point behind the held position, waiting for a second one to agree
    TextRange m_sentenceRange;
    TextRange m_spokenRange;                // sentence being read aloud by TtsReader (wins over the audio's)
    TtsReader *m_tts = nullptr;
    bool m_following = true;

    bool m_highlight = true;
    double m_fontPt = 13;
    int m_lineHeight = 135;
    QString m_family = QStringLiteral("serif"), m_theme = QStringLiteral("auto");
    bool m_systemDark = false;
    QSizeF m_viewport{600, 800};            // the whole reading area; textSize() is one column of it
    QString m_mode = QStringLiteral("paged"), m_anim = QStringLiteral("none");
    bool m_modesEnabled = false;
    int m_slots = 1;                        // pages shown side by side (1 or 2)
    bool m_startRight = false;              // two pages: chapters start on the right page (the left of the first pair is blank, m_page == -1)
    bool m_scroll = false;
    double m_colW = 600;
    qreal m_scrollY = 0;
    int m_scrollStart = 0, m_scrollEnd = 0;
    bool m_lastBookmarked = false;
    double m_dpr = 1;
    int m_revision = 0;
};

} // namespace abp
