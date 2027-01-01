// SPDX-License-Identifier: MIT
// ReaderController end to end on the fixture book: probe, open, follow mode, manual turns, play-from-here, highlight.
#include <QCryptographicHash>
#include "mock_bb.h"
#include "reader_controller.h"
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace abp;

static QByteArray fixture(const char *n)
{
    QFile f(QStringLiteral(ABP_FIXTURES_DIR "/") + QString::fromLatin1(n));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

struct MemStore : ITokenStore {
    QHash<QString, QString> data;
    void read(const QString &a, std::function<void(const QString &, const QString &)> cb) override { cb(data.value(a), {}); }
    void write(const QString &a, const QString &t, std::function<void(const QString &)> cb) override { data[a] = t; cb({}); }
    void remove(const QString &a, std::function<void(const QString &)> cb) override { data.remove(a); cb({}); }
};

class TstController : public QObject {
    Q_OBJECT
    MockBb *m_srv = nullptr;
    QTemporaryDir m_dir;
    MemStore m_store;
    std::unique_ptr<QSettings> m_settings;
    std::unique_ptr<ReaderController> m_r;
    WordMap m_map;

    void setupServer()
    {
        m_srv = new MockBb;
        const QByteArray epub = fixture("tiny.epub");
        m_srv->routes["GET /koreader/device-sync/manifest"] = {{200, QJsonDocument(QJsonObject{{"books", QJsonArray{QJsonObject{
            {"abs_id", "fixture-book"}, {"title", "T"}, {"size", epub.size()}, {"content_hash", "h"},
            {"download_path", "/koreader/device-sync/books/fixture-book/download"}}}}}).toJson()}};
        m_srv->routes["GET /koreader/device-sync/books/fixture-book/download"] = {{200, epub, "application/epub+zip"}};
        m_srv->routes["GET /koreader/device-sync/books/fixture-book/word-map"] = {{200, fixture("tiny-wordmap.json"), "application/json", "\"e1\""}};
        m_srv->routes["POST /koreader/device-sync/books/fixture-book/sync-now"] = {{202, "{}"}};
    }
    void makeReader(bool configure = true)
    {
        m_settings = std::make_unique<QSettings>(m_dir.filePath(QStringLiteral("s%1.ini").arg(QRandomGenerator::global()->generate())), QSettings::IniFormat);
        ReaderController::Options o;
        o.settings = m_settings.get();
        o.tokenStore = &m_store;
        o.cacheDir = m_dir.filePath(QStringLiteral("cache"));
        m_r = std::make_unique<ReaderController>(o);
        m_r->setAllowPlainProfileForTests(true);   // the mock server is plain http on 127.0.0.1; the strict rules have their own test
        if (configure) m_r->saveServer(m_srv->base().toString(), QStringLiteral("alice"), QStringLiteral("pw"));
    }
    void openOnFixture()
    {
        makeReader();
        m_r->setViewport(260, 120, 1);
        m_r->setFontSize(13);
        m_r->probe(QStringLiteral("fixture-book"));
        QTRY_VERIFY(m_r->available());
        m_r->openReader();
        QTRY_VERIFY(m_r->isOpen());
    }
    // the audio second of the fixture word that starts at this text
    double secondsOf(const QString &startsWith, int chapter)
    {
        // the fixture's k-th word is at 1 + 0.35k (+2 s between chapters); search the text through the controller's own chain
        for (int i = 0; i < m_map.pointCount(); ++i) {
            if (m_map.chapterAt(i) != chapter) continue;
            m_r->onAudioPosition(m_map.timeAt(i));
            if (m_r->currentSentence().startsWith(startsWith) || startsWith.isEmpty()) return m_map.timeAt(i);
        }
        return -1;
    }
private slots:
    void initTestCase() { setupServer(); m_map = WordMap::parse(fixture("tiny-wordmap.json")); QVERIFY(m_map.isValid()); }
    void cleanupTestCase() { delete m_srv; }
    void hiddenUntilConfigured();
    void credentialsGoToTheKeychainNotTheSettings();
    void bookBridgeLoginDoesNotPassToAnotherAccount();
    void profileFillsAddressOnlyWhenNothingIsSaved();
    void signInIsTriedAgainstTheProfileAddress();
    void profileHasOneAddressForTheGatewayAndOneForHome();
    void setCredentialsStoresTheKeyLikeASavedPassword();
    void inviteReplacesAnOlderAccountsServer();
    void profileAddressRules();
    void rejectedManagedLoginAsksForRefetchOnce();
    void personalProfileAsksForTheLoginOnlyWhenNoneWorks();
    void signInThatTheServerRejectsLeavesTheAddress();
    void bookBridgeLoginFromBeforeAccountsIsAdopted();
    void probeFindsBookAndMap();
    void probeUnknownBook();
    void followTurnsPagesAndMarksSentence();
    void manualTurnPausesFollowAndJumpResumes();
    void landingOnAudioPageResumesFollow();
    void playFromHereSeeks();
    void highlightCanBeTurnedOff();
    void highlightIsDrawn();
    void fontChangeKeepsPlace();
    void lineHeightAndPageText();
    void tocNavigation();
    void closeSendsSyncNow();
    void warnsWhenEpubDiffers();
    void fallbackByTitle();
};

void TstController::hiddenUntilConfigured()
{
    makeReader(false);
    QVERIFY(!m_r->configured());
    m_r->probe(QStringLiteral("fixture-book"));
    QTest::qWait(50);
    QVERIFY(!m_r->available());
    QVERIFY(!m_r->busy());
    QCOMPARE(m_srv->seen.size(), 0);
}

void TstController::credentialsGoToTheKeychainNotTheSettings()
{
    makeReader();
    QVERIFY(m_r->configured());
    QCOMPARE(m_r->user(), QStringLiteral("alice"));
    QCOMPARE(m_store.data.value(QStringLiteral("bookbridge:alice")), QStringLiteral("pw"));
    m_settings->sync();
    QFile f(m_settings->fileName());
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QByteArray ini = f.readAll();
    QVERIFY(ini.contains("alice"));
    QVERIFY(!ini.contains("pw"));
    // a new controller on the same settings reads the password back from the store
    ReaderController::Options o;
    o.settings = m_settings.get();
    o.tokenStore = &m_store;
    o.cacheDir = m_dir.filePath(QStringLiteral("cache"));
    ReaderController again(o);
    QVERIFY(again.configured());
    again.clearServer();
    QVERIFY(!again.configured());
    QVERIFY(m_store.data.isEmpty());
    QVERIFY(m_settings->value(QStringLiteral("bookbridge/url")).toString().isEmpty());
}

// The gateway profile fills in the address (and user); it never overrides a saved server and refuses odd URLs.
void TstController::profileFillsAddressOnlyWhenNothingIsSaved()
{
    m_store.data.clear();
    makeReader(false);
    m_r->applyProfile(QStringLiteral("file:///etc/passwd"), QStringLiteral("x"));
    m_r->applyProfile(QStringLiteral("https://u:p@bb.example/koreader"), QStringLiteral("x"));
    QVERIFY(m_r->serverUrl().isEmpty());
    QSignalSpy applied(m_r.get(), &ReaderController::profileApplied);
    m_r->applyProfile(QStringLiteral("https://bb.example/koreader/"), QStringLiteral("jesse"));
    QCOMPARE(applied.count(), 1);
    QCOMPARE(m_r->serverUrl(), QStringLiteral("https://bb.example/koreader"));
    QCOMPARE(m_r->user(), QStringLiteral("jesse"));
    QVERIFY(m_r->needsPassword());
    QVERIFY(!m_r->configured());
    QCOMPARE(m_settings->value(QStringLiteral("bookbridge/url")).toString(), QStringLiteral("https://bb.example/koreader"));
    QVERIFY(m_store.data.isEmpty());                                   // no password anywhere
    m_r->applyProfile(QStringLiteral("https://other.example/koreader"), QStringLiteral("eve"));   // a filled-in address is kept
    QCOMPARE(m_r->serverUrl(), QStringLiteral("https://bb.example/koreader"));
    makeReader(true);                                                  // a saved, working server is never replaced
    const QString saved = m_r->serverUrl();
    m_r->applyProfile(QStringLiteral("https://other.example/koreader"), QStringLiteral("eve"));
    QCOMPARE(m_r->serverUrl(), saved);
}

void TstController::signInIsTriedAgainstTheProfileAddress()
{
    makeReader(false);
    m_r->applyProfile(m_srv->base().toString(), QString());
    QVERIFY(m_r->needsPassword());
    QSignalSpy ok(m_r.get(), &ReaderController::credentialsAccepted);
    m_r->offerCredentials(QStringLiteral("alice"), QStringLiteral("pw"));
    QVERIFY(!m_r->needsPassword());                                    // the trial is running: not asked yet
    QTRY_COMPARE(ok.count(), 1);
    QVERIFY(m_r->configured());
    QCOMPARE(m_r->user(), QStringLiteral("alice"));
    QCOMPARE(m_settings->value(QStringLiteral("bookbridge/user")).toString(), QStringLiteral("alice"));
    QVERIFY(!m_store.data.isEmpty());                                  // kept like a saved password
}

void TstController::profileHasOneAddressForTheGatewayAndOneForHome()
{
    m_store.data.clear();
    makeReader(false);
    // the gateway address does not exist in the test; the home address is the mock server
    m_r->applyProfile(QStringLiteral("https://gw.example/koreader"), QString(), m_srv->base().toString());
    QCOMPARE(m_settings->value(QStringLiteral("bookbridge/lanUrl")).toString(), m_srv->base().toString());
    m_r->setViaGateway(false);                                         // reaching Audiobookshelf directly at home
    QSignalSpy ok(m_r.get(), &ReaderController::credentialsAccepted);
    m_r->offerCredentials(QStringLiteral("alice"), QStringLiteral("pw"));
    QTRY_COMPARE(ok.count(), 1);                                       // the trial used the home address
    QCOMPARE(m_r->serverUrl(), QStringLiteral("https://gw.example/koreader"));   // Settings still shows the gateway one
    QCOMPARE(m_r->client()->baseUrl().toString(), m_srv->base().toString());
    m_r->setViaGateway(true);                                          // now through the gateway
    QCOMPARE(m_r->client()->baseUrl().toString(), QStringLiteral("https://gw.example/koreader"));
    QVERIFY(m_r->configured());                                        // same login, no new password
    m_r->setViaGateway(false);
    QCOMPARE(m_r->client()->baseUrl().toString(), m_srv->base().toString());
    m_r->saveServer(QStringLiteral("https://typed.example/koreader"), QStringLiteral("alice"), QStringLiteral("pw"));   // a typed address stands alone
    m_r->setViaGateway(true); m_r->setViaGateway(false);
    QCOMPARE(m_r->client()->baseUrl().toString(), QStringLiteral("https://typed.example/koreader"));
}

// The invite path: the server hands over the ebook sync key; it goes to the keychain, the settings hold only the user and a flag.
void TstController::setCredentialsStoresTheKeyLikeASavedPassword()
{
    m_store.data.clear();
    makeReader(false);
    QVERIFY(!m_r->setCredentials(QStringLiteral("chuck"), QStringLiteral("kosync-key")));   // no address yet: nothing happens
    QVERIFY(m_store.data.isEmpty());
    m_r->applyProfile(m_srv->base().toString(), QStringLiteral("chuck"));
    QVERIFY(!m_r->setCredentials(QStringLiteral("chuck"), QString()));
    QVERIFY(m_r->setCredentials(QStringLiteral("chuck"), QStringLiteral("kosync-key")));
    QVERIFY(m_r->configured());
    QVERIFY(m_r->managedByServer());
    QCOMPARE(m_r->user(), QStringLiteral("chuck"));
    QCOMPARE(m_store.data.value(QStringLiteral("bookbridge:chuck")), QStringLiteral("kosync-key"));
    m_settings->sync();
    QFile f(m_settings->fileName());
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QByteArray ini = f.readAll();
    QVERIFY(ini.contains("chuck"));
    QVERIFY(!ini.contains("kosync-key"));                                  // never in a settings file
    QVERIFY(m_settings->value(QStringLiteral("bookbridge/managed")).toBool());
    // the client sends md5(key) as x-auth-key, as for a typed password
    m_srv->seen.clear();
    m_r->testConnection();
    QTRY_VERIFY(m_r->connectionStatus().startsWith(QStringLiteral("Connected")));   // the answer is in before the test ends (the mock's queue is shared)
    QVERIFY(!m_srv->seen.isEmpty());
    QCOMPARE(m_srv->seen.last().headers.value("x-auth-user"), QByteArray("chuck"));
    QCOMPARE(m_srv->seen.last().headers.value("x-auth-key"), QCryptographicHash::hash("kosync-key", QCryptographicHash::Md5).toHex());
    // a new controller on the same settings is still managed and reads the key back
    ReaderController::Options o;
    o.settings = m_settings.get();
    o.tokenStore = &m_store;
    o.cacheDir = m_dir.filePath(QStringLiteral("cache"));
    ReaderController again(o);
    QVERIFY(again.configured());
    QVERIFY(again.managedByServer());
    // a typed save is the person's own: no longer "set up by your server"
    again.saveServer(m_srv->base().toString(), QStringLiteral("chuck"), QStringLiteral("typed"));
    QVERIFY(!again.managedByServer());
    QVERIFY(!m_settings->contains(QStringLiteral("bookbridge/managed")));
    again.clearServer();
}

void TstController::inviteReplacesAnOlderAccountsServer()
{
    m_store.data.clear();
    makeReader(true);                                                      // an older login for another user, working
    QVERIFY(m_r->configured());
    const QString oldUser = m_r->user();
    m_r->applyInvite(m_srv->base().toString(), QStringLiteral("chuck"), QString(), QStringLiteral("kosync-key"));
    QCOMPARE(m_r->user(), QStringLiteral("chuck"));
    QVERIFY(m_r->configured());
    QVERIFY(m_r->managedByServer());
    QVERIFY(!m_store.data.contains(QStringLiteral("bookbridge:") + oldUser));   // the other person's password is gone
    QCOMPARE(m_store.data.value(QStringLiteral("bookbridge:chuck")), QStringLiteral("kosync-key"));
    // the same user again (Refetch): only the key changes
    m_r->applyInvite(m_srv->base().toString(), QStringLiteral("chuck"), QString(), QStringLiteral("rotated"));
    QCOMPARE(m_store.data.value(QStringLiteral("bookbridge:chuck")), QStringLiteral("rotated"));
    QCOMPARE(m_store.data.size(), 1);
    m_r->applyInvite(QStringLiteral("file:///etc/passwd"), QStringLiteral("eve"), QString(), QStringLiteral("k"));   // an odd address changes nothing
    QCOMPARE(m_r->user(), QStringLiteral("chuck"));
}

void TstController::signInThatTheServerRejectsLeavesTheAddress()
{
    m_store.data.clear();   // the store outlives the tests: the one before kept a password
    makeReader(false);
    const auto manifestKey = QByteArray("GET /koreader/device-sync/manifest");
    const auto savedManifest = m_srv->routes[manifestKey];   // the server is shared by the tests: put it back afterwards
    m_srv->routes[manifestKey].prepend({401, "{}"});
    m_r->applyProfile(m_srv->base().toString(), QStringLiteral("jesse"));
    QSignalSpy ok(m_r.get(), &ReaderController::credentialsAccepted);
    m_r->offerCredentials(QStringLiteral("alice"), QStringLiteral("nope"));
    QTRY_VERIFY(m_r->needsPassword());                                 // asked once, with the address and user still filled in
    QCOMPARE(ok.count(), 0);
    QVERIFY(!m_r->configured());
    QCOMPARE(m_r->user(), QStringLiteral("jesse"));                    // the profile's user, not the Audiobookshelf one
    QVERIFY(!m_r->serverUrl().isEmpty());
    QVERIFY(m_store.data.isEmpty());
    m_srv->routes[manifestKey] = savedManifest;
}

// R3S-13: the BookBridge login belongs to the account that saved it.
void TstController::bookBridgeLoginDoesNotPassToAnotherAccount()
{
    makeReader(false);
    m_r->setAccount(QStringLiteral("alice@https://abs.example"));
    m_r->saveServer(m_srv->base().toString(), QStringLiteral("alice"), QStringLiteral("pw"));
    QVERIFY(m_r->configured());
    QCOMPARE(m_settings->value(QStringLiteral("bookbridge/account")).toString(), QStringLiteral("alice@https://abs.example"));
    m_r->setAccount(QStringLiteral("alice@https://abs.example"));   // the same account signing in again keeps it
    QVERIFY(m_r->configured());
    // another account (a new controller on the same settings, as after a restart and a different sign-in) does not inherit it
    ReaderController::Options o;
    o.settings = m_settings.get();
    o.tokenStore = &m_store;
    o.cacheDir = m_dir.filePath(QStringLiteral("cache"));
    ReaderController next(o);
    QVERIFY(next.configured());
    next.setAccount(QStringLiteral("bob@https://abs.example"));
    QVERIFY(!next.configured());
    QVERIFY(m_store.data.isEmpty());
    QVERIFY(m_settings->value(QStringLiteral("bookbridge/url")).toString().isEmpty());
}
// A login saved before accounts were recorded is adopted by the first account that signs in.
void TstController::bookBridgeLoginFromBeforeAccountsIsAdopted()
{
    makeReader();                                  // saved with no account known
    QVERIFY(m_settings->value(QStringLiteral("bookbridge/account")).toString().isEmpty());
    m_r->setAccount(QStringLiteral("alice@https://abs.example"));
    QVERIFY(m_r->configured());
    QCOMPARE(m_settings->value(QStringLiteral("bookbridge/account")).toString(), QStringLiteral("alice@https://abs.example"));
}

void TstController::probeFindsBookAndMap()
{
    makeReader();
    QSignalSpy avail(m_r.get(), &ReaderController::availableChanged);
    m_r->probe(QStringLiteral("fixture-book"));
    QTRY_VERIFY(m_r->available());
    QCOMPARE(avail.count(), 1);
    QVERIFY(!m_r->busy());
    // switching to another book hides the reader again
    m_r->probe(QStringLiteral("other"));
    QVERIFY(!m_r->available());
    QTRY_VERIFY(!m_r->busy());
    QVERIFY(!m_r->available());
}

void TstController::probeUnknownBook()
{
    makeReader();
    m_r->probe(QStringLiteral("not-in-manifest"));
    QTRY_VERIFY(!m_r->busy());
    QVERIFY(!m_r->available());
    QVERIFY(m_r->status().isEmpty());
    // wrong password: a clear message, not available
    m_srv->routes["GET /koreader/device-sync/manifest"].prepend({401, "{}"});
    makeReader();
    m_r->probe(QStringLiteral("fixture-book"));
    QTRY_VERIFY(!m_r->busy());
    QVERIFY(m_r->status().contains(QStringLiteral("rejected")));
    QVERIFY(!m_r->available());
}

void TstController::followTurnsPagesAndMarksSentence()
{
    openOnFixture();
    QVERIFY(m_r->pageCount() > 1);
    QVERIFY(m_r->following());
    // before any audio: chapter one, page one
    int last = -1;
    for (int i = 0; i < m_map.pointCount(); i += 2) {
        m_r->onAudioPosition(m_map.timeAt(i));
        QVERIFY(m_r->following());
        QVERIFY2(m_r->chapterSpine() == 1 + m_map.chapterAt(i), "chapter follows the audio");
        // the page never goes backwards inside a chapter
        if (i > 0 && m_map.chapterAt(i) == m_map.chapterAt(i - 2)) QVERIFY(m_r->page() >= last);
        last = m_r->page();
        QVERIFY(!m_r->currentSentence().isEmpty());
    }
    // sentence at the first words
    m_r->onAudioPosition(m_map.timeAt(0));
    QCOMPARE(m_r->chapterSpine(), 1);
    QCOMPARE(m_r->page(), 0);
    QCOMPARE(m_r->currentSentence(), QStringLiteral("One"));
    m_r->onAudioPosition(m_map.timeAt(2));
    QCOMPARE(m_r->currentSentence(), QStringLiteral("Mr. Alder opened the door."));
    // one second later inside the same sentence: no change of sentence range
    const TextRange r = m_r->currentSentenceRange();
    m_r->onAudioPosition(m_map.timeAt(3));
    QCOMPARE(m_r->currentSentenceRange().start, r.start);
    // a quoted sentence with a dialogue tag stays one sentence
    secondsOf(QStringLiteral("“"), 0);   // curly quote not in the fixture: just walks, returns -1
    double t = secondsOf(QStringLiteral("\"Is anyone here?\" he asked."), 0);
    QVERIFY(t > 0);
    QCOMPARE(m_r->currentSentence(), QStringLiteral("\"Is anyone here?\" he asked."));
    // the end of the book: last chapter
    m_r->onAudioPosition(m_map.duration() + 50);
    QCOMPARE(m_r->chapterSpine(), 2);
    QCOMPARE(m_r->page(), m_r->pageCount() - 1);
}

void TstController::manualTurnPausesFollowAndJumpResumes()
{
    openOnFixture();
    m_r->onAudioPosition(m_map.timeAt(0));
    QCOMPARE(m_r->page(), 0);
    QSignalSpy fol(m_r.get(), &ReaderController::followingChanged);
    m_r->nextPage();
    QCOMPARE(m_r->page(), 1);
    QVERIFY(!m_r->following());
    QCOMPARE(fol.count(), 1);
    // audio moves on within page 0: the reader stays where the user put it
    m_r->onAudioPosition(m_map.timeAt(4));
    QCOMPARE(m_r->page(), 1);
    // audio into a later chapter: still no jump
    m_r->onAudioPosition(m_map.duration() - 1);
    QCOMPARE(m_r->chapterSpine(), 1);
    m_r->jumpToAudio();
    QVERIFY(m_r->following());
    QCOMPARE(m_r->chapterSpine(), 2);
    QCOMPARE(m_r->page(), m_r->pageCount() - 1);
    // and follow works again afterwards
    m_r->onAudioPosition(m_map.timeAt(0));
    QCOMPARE(m_r->chapterSpine(), 1);
    QCOMPARE(m_r->page(), 0);
}

void TstController::landingOnAudioPageResumesFollow()
{
    openOnFixture();
    m_r->onAudioPosition(m_map.timeAt(0));
    m_r->nextPage();
    QVERIFY(!m_r->following());
    m_r->prevPage();                  // back to the page the audio is on
    QVERIFY(m_r->following());
    // paging across a chapter edge by hand
    m_r->onAudioPosition(m_map.duration() + 5);        // last page of the last chapter
    const int spine = m_r->chapterSpine();
    for (int i = 0; i < 40 && m_r->chapterSpine() == spine; ++i) m_r->prevPage();
    QCOMPARE(m_r->chapterSpine(), spine - 1);
    QCOMPARE(m_r->page(), m_r->pageCount() - 1);      // arrived on the previous chapter's last page
    QVERIFY(!m_r->following());
    m_r->nextPage();
    QCOMPARE(m_r->chapterSpine(), spine);
    QCOMPARE(m_r->page(), 0);
}

void TstController::playFromHereSeeks()
{
    openOnFixture();
    m_r->onAudioPosition(m_map.timeAt(0));
    m_r->nextPage();
    m_r->nextPage();
    const int page = m_r->page();
    QVERIFY(page >= 2);
    QSignalSpy seek(m_r.get(), &ReaderController::seekRequested);
    m_r->playFromHere();
    QCOMPARE(seek.count(), 1);
    const double sec = seek[0][0].toDouble();
    QVERIFY(m_r->following());
    // the player reports that position: the reader stays on this page, and the sentence is on it
    m_r->onAudioPosition(sec);
    QCOMPARE(m_r->page(), page);
    QVERIFY(!m_r->currentSentence().isEmpty());
    // the time is where the page's first word is spoken
    const int pt = m_map.pointForSeconds(sec);
    QVERIFY(pt > 0);
    m_r->onAudioPosition(m_map.timeAt(pt - 1));
    QVERIFY(m_r->page() <= page);
    QVERIFY(seek.count() == 1);
}

void TstController::highlightCanBeTurnedOff()
{
    openOnFixture();
    m_r->onAudioPosition(m_map.timeAt(2));
    QVERIFY(!m_r->currentSentence().isEmpty());
    m_r->setHighlight(false);
    QVERIFY(m_r->currentSentence().isEmpty());
    m_r->onAudioPosition(m_map.timeAt(8));
    QVERIFY(m_r->currentSentence().isEmpty());
    QCOMPARE(m_settings->value(QStringLiteral("reader/highlight")).toBool(), false);
    m_r->setHighlight(true);
    QVERIFY(!m_r->currentSentence().isEmpty());
}

static int countPixels(const QImage &img, QColor c)
{
    int n = 0;
    for (int y = 0; y < img.height(); ++y)
        for (int x = 0; x < img.width(); ++x) n += QColor(img.pixel(x, y)) == c;
    return n;
}

void TstController::highlightIsDrawn()
{
    openOnFixture();
    m_r->setTheme(QStringLiteral("light"));
    m_r->onAudioPosition(m_map.timeAt(2));
    QImage on = m_r->renderPage();
    QCOMPARE(on.size(), QSize(260, 120));
    QVERIFY(countPixels(on, QColor("#ffe98a")) > 200);                     // the sentence background
    QVERIFY(countPixels(on, QColor("#fdfdfc")) > 200);                     // the page background
    m_r->setHighlight(false);
    QCOMPARE(countPixels(m_r->renderPage(), QColor("#ffe98a")), 0);
    m_r->setHighlight(true);
    m_r->setTheme(QStringLiteral("dark"));
    QImage dark = m_r->renderPage();
    QVERIFY(countPixels(dark, QColor("#5b5120")) > 200);
    QCOMPARE(m_r->pageColor(), QColor("#1d1e20"));
    m_r->setTheme(QStringLiteral("auto"));
    m_r->setSystemDark(true);
    QCOMPARE(m_r->pageColor(), QColor("#1d1e20"));
    m_r->setSystemDark(false);
    QCOMPARE(m_r->pageColor(), QColor("#fdfdfc"));
    // high-dpi: same logical size, twice the pixels
    m_r->setViewport(260, 120, 2);
    QCOMPARE(m_r->renderPage().size(), QSize(520, 240));
    // the page changes between turns, the revision tells QML to refetch
    const int rev = m_r->revision();
    m_r->nextPage();
    QVERIFY(m_r->revision() > rev);
}

void TstController::fontChangeKeepsPlace()
{
    openOnFixture();
    // audio at the middle of chapter one
    int a, b;
    m_map.chapterRange(0, &a, &b);
    m_r->onAudioPosition(m_map.timeAt((a + b) / 2));
    const QString sentence = m_r->currentSentence();
    const int pages = m_r->pageCount();
    m_r->stepFont(+6);
    QTRY_VERIFY(m_r->pageCount() > pages);
    QCOMPARE(m_r->currentSentence(), sentence);
    QVERIFY(m_r->following());
    // the sentence is on the current page: its start offset lies within [pageStart, pageEnd)
    m_r->onAudioPosition(m_map.timeAt((a + b) / 2));
    QVERIFY(m_r->following());
    m_r->setFontFamily(QStringLiteral("sans"));
    QCOMPARE(m_r->fontFamily(), QStringLiteral("sans"));
    QCOMPARE(m_r->currentSentence(), sentence);
    m_r->setFontSize(100);
    QCOMPARE(m_r->fontSize(), 40.0);       // clamped
    m_r->setFontSize(13);
    // viewport change re-lays out after the debounce
    m_r->setViewport(400, 300, 1);
    QTRY_VERIFY(m_r->pageCount() < pages + 20);
    QCOMPARE(m_r->currentSentence(), sentence);
}

void TstController::lineHeightAndPageText()
{
    openOnFixture();
    QCOMPARE(m_r->lineHeight(), 135);
    const QString before = m_r->pageText();
    QVERIFY(!before.isEmpty());
    QVERIFY(m_r->chapterText().contains(before.left(12)));       // the page text is a slice of the chapter text
    const int pages = m_r->pageCount();
    m_r->setLineHeight(500);
    QCOMPARE(m_r->lineHeight(), 200);                            // clamped
    QVERIFY(m_r->pageCount() >= pages);                          // looser lines never make more room
    m_r->setLineHeight(135);
    QCOMPARE(m_settings->value(QStringLiteral("reader/lineHeight")).toInt(), 135);
    m_r->closeReader();
    QVERIFY(m_r->pageText().isEmpty());
}

void TstController::tocNavigation()
{
    openOnFixture();
    const QVariantList toc = m_r->toc();
    QCOMPARE(toc.size(), 3);
    QCOMPARE(toc[1].toMap().value("title").toString(), QStringLiteral("Two"));
    m_r->goToToc(1);
    QCOMPARE(m_r->chapterSpine(), 2);
    QCOMPARE(m_r->chapterTitle(), QStringLiteral("Two"));
    QCOMPARE(m_r->bookTitle(), QStringLiteral("The Tiny Test Book"));
    QVERIFY(!m_r->following());
    m_r->goToToc(2);                       // "Late in Two" is an anchor inside chapter two
    QCOMPARE(m_r->chapterSpine(), 2);
    m_r->goToToc(99);                      // ignored
    QCOMPARE(m_r->chapterSpine(), 2);
}

void TstController::closeSendsSyncNow()
{
    openOnFixture();
    const int before = m_srv->count("POST /koreader/device-sync/books/fixture-book/sync-now");
    m_r->closeReader();
    QVERIFY(!m_r->isOpen());
    QTRY_COMPARE(m_srv->count("POST /koreader/device-sync/books/fixture-book/sync-now"), before + 1);
    // reopening uses the downloaded book without another download
    const int dl = m_srv->count("GET /koreader/device-sync/books/fixture-book/download");
    m_r->openReader();
    QVERIFY(m_r->isOpen());
    QCOMPARE(m_srv->count("GET /koreader/device-sync/books/fixture-book/download"), dl);
}

void TstController::warnsWhenEpubDiffers()
{
    // a word map that names another EPUB hash
    QJsonObject o = QJsonDocument::fromJson(fixture("tiny-wordmap.json")).object();
    o["epub"] = QJsonObject{{"sha256", "00ff"}};
    m_srv->routes["GET /koreader/device-sync/books/fixture-book/word-map"] = {{200, QJsonDocument(o).toJson(), "application/json"}};
    openOnFixture();
    QVERIFY(!m_r->warning().isEmpty());
    QVERIFY(m_r->isOpen());                 // still opens
    m_r->probe(QStringLiteral("zzz"));
    QVERIFY(m_r->warning().isEmpty());
    m_srv->routes["GET /koreader/device-sync/books/fixture-book/word-map"] = {{200, fixture("tiny-wordmap.json"), "application/json", "\"e1\""}};
}

void TstController::fallbackByTitle()
{
    auto book = EpubBook::open(fixture("tiny.epub"));
    ChapterFallback fb({{"Opening Credits", 0}, {"Chapter One", 10}, {"Chapter 2", 200}, {"Epilogue", 400}}, book.get());
    QCOMPARE(fb.secondsForSpine(1), 10.0);      // "One" matches "Chapter One"
    QCOMPARE(fb.secondsForSpine(2), 200.0);     // "Two" matches "Chapter 2"
    QCOMPARE(fb.secondsForSpine(0), -1.0);      // the nav document has no TOC entry
    QCOMPARE(fb.spineForSeconds(250), 2);
    QCOMPARE(fb.spineForSeconds(5), -1);
    QCOMPARE(fb.spineForSeconds(450), -1);
    QCOMPARE(ChapterFallback::normalize(QStringLiteral("CHAPTER TWELVE: Fire!")), QStringLiteral("12 fire"));
    QCOMPARE(ChapterFallback::normalize(QStringLiteral("Chapter 7")), QStringLiteral("7"));
}

QTEST_MAIN(TstController)
#include "tst_controller.moc"

// M4: the ebook sync address must be https; the home address only http(s) to a private-range, .lan, .local or localhost host. Anything else is ignored.
void TstController::profileAddressRules()
{
    m_store.data.clear();
    makeReader(false);
    m_r->setAllowPlainProfileForTests(false);
    m_r->applyProfile(QStringLiteral("http://bb.example/koreader"), QStringLiteral("x"));               // plain http to a public host
    QVERIFY(m_r->serverUrl().isEmpty());
    m_r->applyProfile(QStringLiteral("http://192.168.1.5/koreader"), QStringLiteral("x"));              // the main address is https only, even at home
    QVERIFY(m_r->serverUrl().isEmpty());
    const QStringList ok = {QStringLiteral("http://192.168.1.5:8080/k"), QStringLiteral("http://10.1.2.3/k"), QStringLiteral("https://172.20.0.9/k"),
                            QStringLiteral("http://bookbridge.lan/k"), QStringLiteral("http://nas.local:3000"), QStringLiteral("http://localhost:3000"),
                            QStringLiteral("http://[fd00::5]/k"), QStringLiteral("http://127.0.0.1:9/k")};
    const QStringList bad = {QStringLiteral("http://8.8.8.8/k"), QStringLiteral("http://172.32.0.1/k"), QStringLiteral("https://bb.example/k"),
                             QStringLiteral("http://evil.example.lan.evil.com/k"), QStringLiteral("http://lan/k"), QStringLiteral("ftp://192.168.1.5/k"),
                             QStringLiteral("http://user:pw@192.168.1.5/k"), QStringLiteral("http://[2001:db8::1]/k")};
    for (const QString &u : ok) {
        makeReader(false);
        m_r->setAllowPlainProfileForTests(false);
        m_r->applyProfile(QStringLiteral("https://gw.example/koreader"), QString(), u);
        QVERIFY2(!m_settings->value(QStringLiteral("bookbridge/lanUrl")).toString().isEmpty(), qPrintable(u));
    }
    for (const QString &u : bad) {
        makeReader(false);
        m_r->setAllowPlainProfileForTests(false);
        m_r->applyProfile(QStringLiteral("https://gw.example/koreader"), QString(), u);
        QVERIFY2(m_settings->value(QStringLiteral("bookbridge/lanUrl")).toString().isEmpty(), qPrintable(u));
    }
    // applyInvite follows the same rules
    makeReader(false);
    m_r->setAllowPlainProfileForTests(false);
    m_r->applyInvite(QStringLiteral("http://bb.example/k"), QStringLiteral("chuck"), QString(), QStringLiteral("key"));
    QVERIFY(m_r->serverUrl().isEmpty());
    QVERIFY(m_store.data.isEmpty());
    m_r->applyInvite(QStringLiteral("https://bb.example/k"), QStringLiteral("chuck"), QStringLiteral("http://8.8.8.8/k"), QStringLiteral("key"));
    QCOMPARE(m_r->serverUrl(), QStringLiteral("https://bb.example/k"));
    QVERIFY(m_settings->value(QStringLiteral("bookbridge/lanUrl")).toString().isEmpty());
}

// A managed login the server rejects (rotated key): ask for a refetch once, not in a loop; a working answer re-arms it.
void TstController::rejectedManagedLoginAsksForRefetchOnce()
{
    m_store.data.clear();
    makeReader(false);
    m_r->applyProfile(m_srv->base().toString(), QStringLiteral("chuck"));
    QVERIFY(m_r->setCredentials(QStringLiteral("chuck"), QStringLiteral("old-key")));
    QSignalSpy asked(m_r.get(), &ReaderController::managedLoginRejected);
    const auto manifestKey = QByteArray("GET /koreader/device-sync/manifest");
    const auto savedManifest = m_srv->routes[manifestKey];   // the mock server is shared by every test: restore it at the end
    m_srv->routes[manifestKey] = {{401, "{}"}};
    m_r->testConnection();
    QTRY_COMPARE(asked.count(), 1);
    m_r->testConnection();
    QTRY_VERIFY(m_r->connectionStatus().contains(QStringLiteral("rejected")));
    QTest::qWait(100);
    QCOMPARE(asked.count(), 1);                                        // once, not a loop
    // a manual setup is the person's own: never refetched
    m_r->saveServer(m_srv->base().toString(), QStringLiteral("chuck"), QStringLiteral("typed"));
    m_r->testConnection();
    QTest::qWait(200);
    QCOMPARE(asked.count(), 1);
    m_srv->routes[manifestKey] = savedManifest;
}

void TstController::personalProfileAsksForTheLoginOnlyWhenNoneWorks()
{
    const QString base = m_srv->base().toString();
    // nothing saved: the first profile of a person-linked device asks once, silently
    m_store.data.clear();
    makeReader(false);
    QSignalSpy ask(m_r.get(), &ReaderController::adoptLoginWanted);
    m_r->gatewayProfile(base, QStringLiteral("chuck"), QString(), false);   // a shared (owner) profile never asks
    QCOMPARE(ask.count(), 0);
    m_r->gatewayProfile(base, QStringLiteral("chuck"), QString(), true);
    QCOMPARE(ask.count(), 1);
    // the call failed: the next refresh asks once more, then not again this launch
    m_r->gatewayProfile(base, QStringLiteral("chuck"), QString(), true);
    QCOMPARE(ask.count(), 2);
    m_r->gatewayProfile(base, QStringLiteral("chuck"), QString(), true);
    QCOMPARE(ask.count(), 2);
    // the gateway delivered it: stored as a managed login, no further ask, no message
    makeReader(false);
    QSignalSpy ask2(m_r.get(), &ReaderController::adoptLoginWanted);
    m_r->gatewayProfile(base, QStringLiteral("chuck"), QString(), true);
    QCOMPARE(ask2.count(), 1);
    m_r->applyInvite(base, QStringLiteral("chuck"), QString(), QStringLiteral("kosync-key"));
    QVERIFY(m_r->managedByServer());
    QVERIFY(m_r->connectionStatus().isEmpty());
    m_r->gatewayProfile(base, QStringLiteral("chuck"), QString(), true);
    QCOMPARE(ask2.count(), 1);
    // a login the person typed is never replaced
    m_store.data.clear();
    makeReader(false);
    QSignalSpy ask3(m_r.get(), &ReaderController::adoptLoginWanted);
    m_r->applyProfile(base, QStringLiteral("chuck"));
    m_r->saveServer(base, QStringLiteral("chuck"), QStringLiteral("typed"));
    m_r->gatewayProfile(base, QStringLiteral("chuck"), QString(), true);
    QCOMPARE(ask3.count(), 0);
    QVERIFY(!m_r->managedByServer());
}
