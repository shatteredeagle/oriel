// SPDX-License-Identifier: MIT
// `updates`: Settings, Updates (docs/updates.md). Asks the GitHub Releases of shatteredeagle/oriel for the latest published
// release, compares it with the running version, and on the user's press downloads the right file for this platform,
// checks it against the release's SHA256SUMS.txt and starts the install. The only built-in network endpoint of the app.
//   - Never installs by itself: update() is only called from the Update button.
//   - Nothing identifying is sent: a GET with User-Agent "Oriel/<version>", no token, no cookie, no body.
//   - Only https on github.com / api.github.com / the release-asset hosts is ever contacted, redirects included.
//   - The network is an INetFetcher, and the OS side (open a URL, hand an APK to the installer) is a std::function in Env,
//     so tests/app/tst_update.cpp runs every path with canned JSON and no network.
// Runs in the UI process (on Android too: the installer intent needs the Activity; the :core process is not involved).
#pragma once
#include <QList>
#include <QObject>
#include <QSettings>
#include <QString>
#include <QUrl>
#include <functional>
#include <memory>

class QNetworkAccessManager;

namespace abp {
namespace update {

struct Version {
    bool valid = false;
    int major = 0, minor = 0, patch = 0;
    QStringList pre;   // pre-release identifiers ("beta", "1"); empty = a release
};
// "0.2.1", "v0.2.1", "0.3.0-beta.1", "1.0.0+abc" (build metadata ignored). Anything else is invalid.
Version parseVersion(const QString &text);
// Semver precedence: -1, 0, 1. Invalid versions sort below every valid one (two invalid ones are equal).
int compareVersions(const QString &a, const QString &b);

enum class Target { LinuxAppImage, LinuxOther, MacOS, Android, Windows, Ios, Other };
Target currentTarget();   // from the build, and $APPIMAGE on Linux

struct Asset {
    QString name;
    QUrl url;
    qint64 size = 0;
    bool valid() const { return !name.isEmpty() && url.isValid(); }
};
struct Release {
    bool valid = false;
    QString tag, version, notes;
    QUrl pageUrl;
    QList<Asset> assets;
};
// Reads the JSON of GET /repos/<owner>/<repo>/releases/latest. A draft, a pre-release, a tag that is not a version, or JSON of
// the wrong shape is refused with `error` set (never shown raw to the user).
bool parseRelease(const QByteArray &json, Release *out, QString *error = nullptr);
// Reads the JSON array of GET /repos/<owner>/<repo>/releases?per_page=15 (the "include release candidates" channel). Drafts and
// entries that are not usable are skipped, pre-releases count, and `out` is the highest semantic version of the rest (invalid when
// none). Returns false only when the body is not a JSON array. At most kMaxListEntries entries are looked at.
constexpr int kMaxListEntries = 100;
bool parseReleaseList(const QByteArray &json, Release *out, QString *error = nullptr);
// The file to install on `target`, or an invalid Asset (Windows, Linux outside an AppImage, iOS: none; a release without a file for
// the platform: none).
Asset selectAsset(const Release &r, Target target);
Asset findChecksums(const Release &r);   // SHA256SUMS.txt
// The lower-case hex digest listed for `name` in a `sha256sum` output ("<hex>  name" or "<hex> *name"), or empty.
QString checksumFor(const QByteArray &sums, const QString &name);
// https, the default port, no credentials, and a host of GitHub's release path: github.com, api.github.com,
// objects.githubusercontent.com, release-assets.githubusercontent.com.
bool isAllowedUrl(const QUrl &u);
QString notesExcerpt(const QString &notes, int maxChars = 500);

struct FetchResult {
    int status = 0;          // HTTP status; 0 when no answer came
    QByteArray body;         // getBytes only
    QString error;           // transport error text; empty when an HTTP answer came
    bool timedOut = false;
    bool badUrl = false;     // a redirect left the allowed hosts or dropped https
    bool tooLarge = false;
    bool rateLimitHeader = false;   // X-RateLimit-Remaining: 0
};

// The injectable network layer. Callbacks arrive on the object's thread, once.
class INetFetcher {
public:
    virtual ~INetFetcher() = default;
    virtual void getBytes(const QUrl &url, qint64 maxBytes, std::function<void(const FetchResult &)> done) = 0;
    virtual void download(const QUrl &url, const QString &file, std::function<void(qint64, qint64)> progress,
                          std::function<void(const FetchResult &)> done) = 0;
    virtual void cancel() = 0;
};

// makeNam()-backed (the app's one way to make a manager; the requests are marked RequestGate::kControlRequest so the gate ignores them): manual redirect handling that re-checks isAllowedUrl at every hop, inactivity timeout, size cap.
class HttpFetcher : public QObject, public INetFetcher {
    Q_OBJECT
public:
    explicit HttpFetcher(const QString &userAgent, QObject *parent = nullptr);
    void getBytes(const QUrl &url, qint64 maxBytes, std::function<void(const FetchResult &)> done) override;
    void download(const QUrl &url, const QString &file, std::function<void(qint64, qint64)> progress,
                  std::function<void(const FetchResult &)> done) override;
    void cancel() override;
    void setUrlRuleForTests(std::function<bool(const QUrl &)> allow) { m_allow = std::move(allow); }   // tests only: a loopback server is not on the GitHub list
private:
    void start(const QUrl &url, int hops, qint64 maxBytes, const QString &file, std::function<void(qint64, qint64)> progress,
               std::function<void(const FetchResult &)> done);
    QString m_ua;
    QNetworkAccessManager *m_nam;
    QList<QObject *> m_replies;
    std::function<bool(const QUrl &)> m_allow;
    QStringList m_partials;   // files of downloads in flight, removed by cancel()
};

struct InstallOutcome {
    enum Kind { Started, NeedsPermission, Failed } kind = Failed;
};

// Everything the checker takes from the OS. defaultEnv() fills it for this build; tests replace pieces.
struct Env {
    Target target = Target::Other;
    QString currentVersion;
    QString appImagePath;          // $APPIMAGE (LinuxAppImage only)
    QString downloadDir;           // where the file goes; for LinuxAppImage the folder of the AppImage
    bool playInstall = false;      // installed from Google Play: no in-app update at all
    std::function<bool(const QUrl &)> openUrl;                       // browser or file opener
    std::function<InstallOutcome(const QString &)> installPackage;   // Android: the system package installer
    std::function<qint64()> nowMs;                                   // default: wall clock
    std::function<void()> quit;                                      // after restart() started the new AppImage
    std::function<bool(const QString &)> startProcess;               // restart(): start the replaced AppImage detached
};
Env defaultEnv();

#ifdef Q_OS_ANDROID
namespace android {   // src/app/android/update_android.cpp (JNI to org.oriel.UpdateInstall)
bool isPlayInstall();                  // installed by Google Play: the in-app update stays off
int installApk(const QString &path);   // 0 installer started, 1 the "install unknown apps" page was opened, 2 failed
}
#endif

} // namespace update

class UpdateChecker : public QObject {
    Q_OBJECT
    // idle | checking | upToDate | available | error | downloading | verifying | installed | failed
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)          // one readable line for the current state
    Q_PROPERTY(QString latestVersion READ latestVersion NOTIFY changed)
    Q_PROPERTY(QString notes READ notes NOTIFY changed)              // release notes excerpt, plain text
    Q_PROPERTY(double progress READ progress NOTIFY changed)         // 0..1 while downloading
    Q_PROPERTY(bool busy READ busy NOTIFY changed)                   // checking, downloading or verifying
    Q_PROPERTY(bool supported READ supported CONSTANT)               // false: the whole section stays hidden (Play installs)
    Q_PROPERTY(bool installVisible READ installVisible CONSTANT)     // false on iOS: no Update button
    Q_PROPERTY(bool canUpdate READ canUpdate NOTIFY changed)         // a newer version is waiting and the button may be pressed
    Q_PROPERTY(QString actionText READ actionText NOTIFY changed)    // "Update" or "Open release page"
    Q_PROPERTY(bool restartPending READ restartPending NOTIFY changed)   // AppImage replaced: restart() starts the new one
    Q_PROPERTY(QString currentVersion READ currentVersion CONSTANT)
    // "Include release candidates": persisted as updates/includePrereleases, default off. On: the check lists the recent releases and offers the highest newer version, pre-releases included.
    Q_PROPERTY(bool includePrereleases READ includePrereleases WRITE setIncludePrereleases NOTIFY changed)
public:
    explicit UpdateChecker(QObject *parent = nullptr);   // production: HttpFetcher, defaultEnv(), QSettings
    UpdateChecker(std::unique_ptr<update::INetFetcher> fetcher, update::Env env, QSettings *store, QObject *parent = nullptr);

    static constexpr qint64 kMinIntervalMs = 6LL * 3600 * 1000;   // between two automatic checks, across restarts
    static const char *kReleasesApi;      // https://api.github.com/repos/shatteredeagle/oriel/releases/latest
    static const char *kReleasesListApi;  // https://api.github.com/repos/shatteredeagle/oriel/releases?per_page=15 (release candidates on)
    static const char *kReleasePage;      // https://github.com/shatteredeagle/oriel/releases/latest

    QString state() const { return m_state; }
    QString message() const { return m_message; }
    QString latestVersion() const { return m_release.version; }
    QString notes() const { return m_notes; }
    double progress() const { return m_progress; }
    bool busy() const { return m_state == QLatin1String("checking") || m_state == QLatin1String("downloading") || m_state == QLatin1String("verifying"); }
    bool supported() const { return !m_env.playInstall; }
    bool installVisible() const { return m_env.target != update::Target::Ios; }
    bool canUpdate() const { return installVisible() && supported() && m_release.valid && (m_state == QLatin1String("available") || m_state == QLatin1String("failed")); }
    QString actionText() const;
    bool restartPending() const { return m_restartable; }   // independent of the check state
    QString currentVersion() const { return m_env.currentVersion; }
    qint64 lastCheckMs() const;
    bool includePrereleases() const;
    void setIncludePrereleases(bool on);

    // The check the app makes once per launch: no-op when `enabled` is false, unsupported, already done this launch, or the last
    // check (any launch) is younger than kMinIntervalMs. Never blocks; the result arrives as a state change.
    Q_INVOKABLE bool checkOnStart(bool enabled = true);
    Q_INVOKABLE void checkNow();     // the button: always asks
    Q_INVOKABLE void update();       // the Update button: download, verify, install (or open the release page)
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void restart();      // AppImage: start the replaced file and quit
signals:
    void changed();
    void updateFound(const QString &version);   // only for the start-up check: the app shows a small notice
private:
    void setState(const QString &s, const QString &msg);
    void runCheck(bool startup);
    void onRelease(const update::FetchResult &r, bool startup, bool list);
    void fail(const QString &msg);
    void downloadAsset(const update::Asset &a, const QString &sha);
    void finishDownload(const update::Asset &a, const QString &part, const QString &sha);
    void openReleasePage();
    QString errorFor(const update::FetchResult &r) const;

    std::unique_ptr<update::INetFetcher> m_fetcher;
    update::Env m_env;
    QSettings *m_store = nullptr;
    std::unique_ptr<QSettings> m_ownStore;
    QString m_state = QStringLiteral("idle"), m_message, m_notes;
    update::Release m_release;
    double m_progress = 0;
    bool m_checkedThisLaunch = false;
    bool m_restartable = false;
    bool m_pageOnly = false;   // this release cannot be installed here (no checksum, folder not writable): the button opens the page
    QString m_activePart;   // the partial download in flight (removed on cancel)
    quint64 m_gen = 0;   // bumps on every run/cancel so a late callback of an older run is ignored
};

} // namespace abp
