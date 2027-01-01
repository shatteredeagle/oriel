// SPDX-License-Identifier: MIT
#include "update_checker.h"
#include "api/request_gate.h"
#include "app_info.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#ifndef Q_OS_IOS   // QProcess is deleted on iOS
#include <QProcess>
#include <QProcessEnvironment>
#endif
#include <QPointer>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTimer>
#include <filesystem>
#include <memory>

namespace abp {
namespace update {

// ---------------------------------------------------------------- versions
Version parseVersion(const QString &text)
{
    static const QRegularExpression re(QStringLiteral(
        "^v?(0|[1-9]\\d{0,8})\\.(0|[1-9]\\d{0,8})\\.(0|[1-9]\\d{0,8})(?:-([0-9A-Za-z-]+(?:\\.[0-9A-Za-z-]+)*))?(?:\\+[0-9A-Za-z-]+(?:\\.[0-9A-Za-z-]+)*)?$"));
    Version v;
    const QRegularExpressionMatch m = re.match(text.trimmed());
    if (!m.hasMatch()) return v;
    v.valid = true;
    v.major = m.captured(1).toInt();
    v.minor = m.captured(2).toInt();
    v.patch = m.captured(3).toInt();
    if (!m.captured(4).isEmpty()) v.pre = m.captured(4).split(QLatin1Char('.'));
    return v;
}

namespace {
bool isNumeric(const QString &s)
{
    if (s.isEmpty()) return false;
    for (QChar c : s) if (!c.isDigit()) return false;
    return true;
}
int cmp(int a, int b) { return a < b ? -1 : a > b ? 1 : 0; }
}

int compareVersions(const QString &as, const QString &bs)
{
    const Version a = parseVersion(as), b = parseVersion(bs);
    if (!a.valid || !b.valid) return a.valid == b.valid ? 0 : (a.valid ? 1 : -1);
    if (int c = cmp(a.major, b.major)) return c;
    if (int c = cmp(a.minor, b.minor)) return c;
    if (int c = cmp(a.patch, b.patch)) return c;
    if (a.pre.isEmpty() || b.pre.isEmpty()) return a.pre.isEmpty() == b.pre.isEmpty() ? 0 : (a.pre.isEmpty() ? 1 : -1);   // a release beats its pre-releases
    const int n = qMin(a.pre.size(), b.pre.size());
    for (int i = 0; i < n; ++i) {
        const QString &x = a.pre[i], &y = b.pre[i];
        const bool nx = isNumeric(x), ny = isNumeric(y);
        if (nx && ny) {
            const qulonglong ux = x.toULongLong(), uy = y.toULongLong();
            if (ux != uy) return ux < uy ? -1 : 1;
        } else if (nx != ny) {
            return nx ? -1 : 1;   // numeric identifiers sort below alphanumeric ones
        } else if (int c = QString::compare(x, y)) {
            return c < 0 ? -1 : 1;
        }
    }
    return cmp(a.pre.size(), b.pre.size());
}

Target currentTarget()
{
#if defined(Q_OS_ANDROID)
    return Target::Android;
#elif defined(Q_OS_IOS)
    return Target::Ios;
#elif defined(Q_OS_MACOS)
    return Target::MacOS;
#elif defined(Q_OS_WIN)
    return Target::Windows;
#elif defined(Q_OS_LINUX)
    // the only Linux build in a release is the x86_64 AppImage
    if (!qEnvironmentVariable("APPIMAGE").isEmpty() && QSysInfo::currentCpuArchitecture() == QLatin1String("x86_64")) return Target::LinuxAppImage;
    return Target::LinuxOther;
#else
    return Target::Other;
#endif
}

// ---------------------------------------------------------------- release JSON
bool isAllowedUrl(const QUrl &u)
{
    static const QStringList hosts = {QStringLiteral("github.com"), QStringLiteral("api.github.com"),
                                      QStringLiteral("objects.githubusercontent.com"), QStringLiteral("release-assets.githubusercontent.com")};
    if (!u.isValid() || u.scheme() != QLatin1String("https")) return false;
    if (!u.userInfo().isEmpty()) return false;
    if (u.port() != -1 && u.port() != 443) return false;
    return hosts.contains(u.host().toLower());
}

// One release object (shared by /releases/latest and the list). `allowPre` lets a pre-release through; a draft never passes.
static bool parseReleaseObject(const QJsonObject &o, bool allowPre, Release *out, QString *error)
{
    auto bad = [&](const QString &why) { if (error) *error = why; if (out) *out = Release(); return false; };
    if (o.value(QLatin1String("draft")).toBool() || (!allowPre && o.value(QLatin1String("prerelease")).toBool())) return bad(QStringLiteral("draft or pre-release"));
    Release r;
    r.tag = o.value(QLatin1String("tag_name")).toString();
    const Version v = parseVersion(r.tag);
    if (!v.valid) return bad(QStringLiteral("tag is not a version"));
    r.version = r.tag.trimmed();
    if (r.version.startsWith(QLatin1Char('v'))) r.version.remove(0, 1);
    r.notes = o.value(QLatin1String("body")).toString();
    r.pageUrl = QUrl(o.value(QLatin1String("html_url")).toString());
    if (!isAllowedUrl(r.pageUrl)) r.pageUrl = QUrl(QString::fromLatin1(UpdateChecker::kReleasePage));
    if (!o.value(QLatin1String("assets")).isArray() && !o.value(QLatin1String("assets")).isUndefined()) return bad(QStringLiteral("assets is not a list"));
    for (const QJsonValue &av : o.value(QLatin1String("assets")).toArray()) {
        const QJsonObject ao = av.toObject();
        Asset a;
        a.name = ao.value(QLatin1String("name")).toString();
        a.url = QUrl(ao.value(QLatin1String("browser_download_url")).toString());
        a.size = qint64(ao.value(QLatin1String("size")).toDouble());
        if (a.name.isEmpty() || a.name.contains(QLatin1Char('/')) || a.name.contains(QLatin1Char('\\')) || a.name.startsWith(QLatin1Char('.'))) continue;
        if (!isAllowedUrl(a.url)) continue;
        r.assets.append(a);
    }
    r.valid = true;
    if (out) *out = r;
    return true;
}

bool parseRelease(const QByteArray &json, Release *out, QString *error)
{
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error) *error = QStringLiteral("not a JSON object");
        if (out) *out = Release();
        return false;
    }
    return parseReleaseObject(doc.object(), false, out, error);
}

bool parseReleaseList(const QByteArray &json, Release *out, QString *error)
{
    if (out) *out = Release();
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isArray()) { if (error) *error = QStringLiteral("not a JSON array"); return false; }
    const QJsonArray arr = doc.array();
    Release best;
    const int n = qMin(int(arr.size()), kMaxListEntries);
    for (int i = 0; i < n; ++i) {
        if (!arr.at(i).isObject()) continue;
        Release r;
        if (!parseReleaseObject(arr.at(i).toObject(), true, &r, nullptr)) continue;   // drafts, odd tags, odd shapes: skipped one by one
        if (!best.valid || compareVersions(r.version, best.version) > 0) best = r;
    }
    if (out) *out = best;
    return true;
}

Asset selectAsset(const Release &r, Target target)
{
    QRegularExpression re;
    switch (target) {
    case Target::LinuxAppImage: re.setPattern(QStringLiteral("^oriel-.+-x86_64\\.AppImage$")); break;
    case Target::MacOS:         re.setPattern(QStringLiteral("^oriel-.+-macos-.+\\.dmg$")); break;
    case Target::Android:       re.setPattern(QStringLiteral("^oriel-.+-android-arm64(-.+)?\\.apk$")); break;
    default: return Asset();   // Windows has no installer asset yet; Linux outside an AppImage and iOS cannot self-install
    }
    re.setPatternOptions(QRegularExpression::CaseInsensitiveOption);
    QList<Asset> hits;
    for (const Asset &a : r.assets) if (re.match(a.name).hasMatch()) hits.append(a);
    if (hits.isEmpty()) return Asset();
    if (target == Target::MacOS && hits.size() > 1) {   // prefer the file built for this CPU
        const bool arm = QSysInfo::currentCpuArchitecture().startsWith(QLatin1String("arm")) || QSysInfo::currentCpuArchitecture() == QLatin1String("arm64");
        for (const Asset &a : hits)
            if (a.name.contains(arm ? QLatin1String("arm64") : QLatin1String("x86_64"), Qt::CaseInsensitive)) return a;
    }
    return hits.first();
}

Asset findChecksums(const Release &r)
{
    for (const Asset &a : r.assets) if (a.name == QLatin1String("SHA256SUMS.txt")) return a;
    return Asset();
}

QString checksumFor(const QByteArray &sums, const QString &name)
{
    static const QRegularExpression re(QStringLiteral("^([0-9a-fA-F]{64})[ \\t]+\\*?(.+?)\\s*$"));
    const QStringList lines = QString::fromUtf8(sums).split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        const QRegularExpressionMatch m = re.match(line.trimmed());
        if (m.hasMatch() && m.captured(2) == name) return m.captured(1).toLower();
    }
    return QString();
}

QString notesExcerpt(const QString &notes, int maxChars)
{
    QString s = notes;
    s.remove(QLatin1Char('\r'));
    // the release notes end with the fixed "Unsigned builds" footer after a rule: not part of what changed
    const int rule = s.indexOf(QRegularExpression(QStringLiteral("\\n---\\s*\\n")));
    if (rule > 0) s.truncate(rule);
    s.remove(QRegularExpression(QStringLiteral("^#{1,6}\\s*"), QRegularExpression::MultilineOption));
    s.remove(QLatin1Char('`'));
    s = s.trimmed();
    if (s.size() > maxChars) s = s.left(maxChars).trimmed() + QStringLiteral("...");
    return s;
}

// ---------------------------------------------------------------- HttpFetcher
HttpFetcher::HttpFetcher(const QString &userAgent, QObject *parent)
    : QObject(parent), m_ua(userAgent), m_nam(makeNam(this)), m_allow([](const QUrl &u) { return isAllowedUrl(u); })
{
}

void HttpFetcher::getBytes(const QUrl &url, qint64 maxBytes, std::function<void(const FetchResult &)> done)
{
    start(url, 0, maxBytes, QString(), nullptr, std::move(done));
}

void HttpFetcher::download(const QUrl &url, const QString &file, std::function<void(qint64, qint64)> progress,
                           std::function<void(const FetchResult &)> done)
{
    start(url, 0, 0, file, std::move(progress), std::move(done));
}

void HttpFetcher::cancel()
{
    const QList<QObject *> rs = m_replies;
    m_replies.clear();
    const QStringList parts = m_partials;
    m_partials.clear();
    for (const QString &p : parts) QFile::remove(p);   // the open handle is freed with the reply; an unlinked file goes with it
    for (QObject *o : rs) {
        o->disconnect();
        if (auto *r = qobject_cast<QNetworkReply *>(o)) r->abort();
        o->deleteLater();
    }
}

void HttpFetcher::start(const QUrl &url, int hops, qint64 maxBytes, const QString &file, std::function<void(qint64, qint64)> progress,
                        std::function<void(const FetchResult &)> done)
{
    if (!m_allow(url) || hops > 6) {
        FetchResult r; r.badUrl = true; r.error = QStringLiteral("blocked address");
        QTimer::singleShot(0, this, [done, r] { done(r); });
        return;
    }
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, m_ua);   // the only identifying header, and it is generic
    req.setRawHeader("Accept", file.isEmpty() ? "application/vnd.github+json" : "application/octet-stream");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);   // every hop is checked below
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    req.setAttribute(RequestGate::kControlRequest, true);   // like the gateway pairing calls: no Access headers (they must never reach GitHub), and a refusal is not "the app is blocked"
    req.setTransferTimeout(20000);   // no bytes for 20 s
    QNetworkReply *reply = m_nam->get(req);
    m_replies.append(reply);
    if (!file.isEmpty() && !m_partials.contains(file)) m_partials.append(file);
    auto out = std::make_shared<std::unique_ptr<QFile>>();
    auto tooLarge = std::make_shared<bool>(false);
    auto writeFail = std::make_shared<bool>(false);
    auto status = [reply] { return reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(); };
    connect(reply, &QNetworkReply::readyRead, this, [=] {
        const int st = status();
        if (st >= 300 && st < 400) { reply->readAll(); return; }   // a redirect body is not the payload
        if (file.isEmpty()) {
            if (reply->bytesAvailable() > maxBytes || reply->header(QNetworkRequest::ContentLengthHeader).toLongLong() > maxBytes) { *tooLarge = true; reply->abort(); }
            return;
        }
        if (st != 200) { reply->readAll(); return; }
        if (!*out) {
            auto f = std::make_unique<QFile>(file);
            if (!f->open(QIODevice::WriteOnly | QIODevice::Truncate)) { *writeFail = true; reply->abort(); return; }
            *out = std::move(f);
        }
        const QByteArray chunk = reply->readAll();
        if ((*out)->write(chunk) != chunk.size()) { *writeFail = true; reply->abort(); }
    });
    if (progress) connect(reply, &QNetworkReply::downloadProgress, this, [progress](qint64 a, qint64 b) { progress(a, b); });
    connect(reply, &QNetworkReply::finished, this, [=] {
        m_replies.removeAll(reply);
        reply->deleteLater();
        FetchResult r;
        const bool redirecting = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() / 100 == 3;
        if (!redirecting) m_partials.removeAll(file);
        r.status = status();
        r.rateLimitHeader = reply->rawHeader("X-RateLimit-Remaining") == "0";
        if (r.status >= 300 && r.status < 400 && r.status != 304) {
            const QUrl next = reply->url().resolved(QUrl(QString::fromUtf8(reply->rawHeader("Location"))));
            if (!m_allow(next)) { r.badUrl = true; r.error = QStringLiteral("redirect to a blocked address"); done(r); return; }
            start(next, hops + 1, maxBytes, file, progress, done);
            return;
        }
        if (*tooLarge) { r.tooLarge = true; r.error = QStringLiteral("answer too large"); done(r); return; }
        if (*writeFail) { r.error = QStringLiteral("cannot write the file"); done(r); return; }
        if (reply->error() != QNetworkReply::NoError && r.status == 0) {
            r.timedOut = reply->error() == QNetworkReply::TimeoutError;
            r.error = reply->errorString();
            done(r);
            return;
        }
        if (file.isEmpty()) r.body = reply->readAll();
        else {
            if (r.status == 200) {
                if (!*out) { auto f = std::make_unique<QFile>(file); if (f->open(QIODevice::WriteOnly | QIODevice::Truncate)) *out = std::move(f); }
                if (*out) { (*out)->write(reply->readAll()); (*out)->close(); }
            }
            out->reset();
        }
        done(r);
    });
}

// ---------------------------------------------------------------- environment
Env defaultEnv()
{
    Env e;
    e.target = currentTarget();
    e.currentVersion = AppInfo::version();
    e.appImagePath = qEnvironmentVariable("APPIMAGE");
    e.openUrl = [](const QUrl &u) { return QDesktopServices::openUrl(u); };
    e.nowMs = [] { return QDateTime::currentMSecsSinceEpoch(); };
    e.quit = [] { QCoreApplication::quit(); };
#ifdef Q_OS_IOS
    e.startProcess = [](const QString &) { return false; };   // iOS cannot start another process; updates come from the App Store
#else
    e.startProcess = [](const QString &program) {
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        for (const char *k : {"APPDIR", "APPIMAGE", "ARGV0", "OWD", "QT_PLUGIN_PATH", "QT_QPA_PLATFORM_PLUGIN_PATH", "QML2_IMPORT_PATH", "QML_IMPORT_PATH"}) env.remove(QString::fromLatin1(k));
        env.insert(QStringLiteral("ORIEL_UPDATED_RESTART"), QStringLiteral("1"));   // main.cpp: wait for the old instance to let go of the lock
        QProcess p;
        p.setProgram(program);
        p.setProcessEnvironment(env);
        return p.startDetached();
    };
#endif
    switch (e.target) {
    case Target::LinuxAppImage: e.downloadDir = QFileInfo(e.appImagePath).absolutePath(); break;
    case Target::MacOS: e.downloadDir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation); break;
    case Target::Android: e.downloadDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/updates"); break;
    default: e.downloadDir = QStandardPaths::writableLocation(QStandardPaths::TempLocation); break;
    }
#ifdef ORIEL_PLAY_BUILD
    e.playInstall = true;   // CMake -DORIEL_PLAY_BUILD=ON: the Google Play build never updates itself
#endif
#ifdef Q_OS_ANDROID
    if (android::isPlayInstall()) e.playInstall = true;
    e.installPackage = [](const QString &path) {
        InstallOutcome o;
        switch (android::installApk(path)) { case 0: o.kind = InstallOutcome::Started; break; case 1: o.kind = InstallOutcome::NeedsPermission; break; default: o.kind = InstallOutcome::Failed; }
        return o;
    };
#endif
    return e;
}

} // namespace update

// ====================================================================== UpdateChecker
const char *UpdateChecker::kReleasesApi = "https://api.github.com/repos/shatteredeagle/oriel/releases/latest";
const char *UpdateChecker::kReleasesListApi = "https://api.github.com/repos/shatteredeagle/oriel/releases?per_page=15";
const char *UpdateChecker::kReleasePage = "https://github.com/shatteredeagle/oriel/releases/latest";

namespace {
const char *kLastCheckKey = "update/lastCheckMs";
const char *kIncludePreKey = "updates/includePrereleases";
}

bool UpdateChecker::includePrereleases() const
{
    return m_store && m_store->value(QLatin1String(kIncludePreKey), false).toBool();
}

void UpdateChecker::setIncludePrereleases(bool on)
{
    if (includePrereleases() == on) return;
    if (m_store) m_store->setValue(QLatin1String(kIncludePreKey), on);
    emit changed();
}

UpdateChecker::UpdateChecker(QObject *parent) : QObject(parent)
{
    m_env = update::defaultEnv();
    m_fetcher.reset(new update::HttpFetcher(QStringLiteral("Oriel/") + m_env.currentVersion, this));
    m_ownStore = std::make_unique<QSettings>();
    m_store = m_ownStore.get();
}

UpdateChecker::UpdateChecker(std::unique_ptr<update::INetFetcher> fetcher, update::Env env, QSettings *store, QObject *parent)
    : QObject(parent), m_fetcher(std::move(fetcher)), m_env(std::move(env)), m_store(store)
{
    if (!m_env.nowMs) m_env.nowMs = [] { return QDateTime::currentMSecsSinceEpoch(); };
}

qint64 UpdateChecker::lastCheckMs() const
{
    return m_store ? m_store->value(QLatin1String(kLastCheckKey), 0).toLongLong() : 0;
}

QString UpdateChecker::actionText() const
{
    using update::Target;
    const bool pageOnly = m_pageOnly || !m_release.valid || !update::selectAsset(m_release, m_env.target).valid();
    return pageOnly ? tr("Open release page") : tr("Update");
}

void UpdateChecker::setState(const QString &s, const QString &msg)
{
    m_state = s;
    m_message = msg;
    emit changed();
}

bool UpdateChecker::checkOnStart(bool enabled)
{
    if (!enabled || !supported() || m_checkedThisLaunch || busy()) return false;
    m_checkedThisLaunch = true;
    const qint64 last = lastCheckMs(), now = m_env.nowMs();
    if (last > 0 && now >= last && now - last < kMinIntervalMs) return false;
    runCheck(true);
    return true;
}

void UpdateChecker::checkNow()
{
    if (busy() || !supported()) return;
    m_checkedThisLaunch = true;
    runCheck(false);
}

void UpdateChecker::runCheck(bool startup)
{
    const quint64 gen = ++m_gen;
    m_progress = 0;
    m_pageOnly = false;   // a pending restart (m_restartable) is deliberately kept: the new file is on disk whatever the next check says
    if (m_store) m_store->setValue(QLatin1String(kLastCheckKey), qint64(m_env.nowMs()));   // the attempt counts from its start, so a quit mid-request still holds the interval
    setState(QStringLiteral("checking"), tr("Checking for updates..."));
    const bool list = includePrereleases();   // read once: the answer is parsed the way it was asked for
    m_fetcher->getBytes(QUrl(QString::fromLatin1(list ? kReleasesListApi : kReleasesApi)), list ? (4 << 20) : (1 << 20), [this, gen, startup, list](const update::FetchResult &r) {
        if (gen != m_gen) return;
        onRelease(r, startup, list);
    });
}

QString UpdateChecker::errorFor(const update::FetchResult &r) const
{
    if (r.timedOut) return tr("GitHub did not answer in time. Check your connection and try again.");
    if (r.badUrl) return tr("GitHub sent Oriel to an address it does not trust, so nothing was fetched.");
    if (r.tooLarge) return tr("GitHub sent a larger answer than expected, so it was ignored.");
    if (r.status == 429 || r.status == 403 || r.rateLimitHeader) return tr("GitHub is limiting requests from this connection right now. Try again in a little while.");
    if (r.status == 404) return tr("No published release was found.");
    if (r.status >= 500) return tr("GitHub is having trouble (HTTP %1). Try again later.").arg(r.status);
    if (r.status == 0) return tr("Could not reach GitHub. Check your connection and try again.");
    return tr("GitHub answered with an unexpected status (HTTP %1).").arg(r.status);
}

void UpdateChecker::onRelease(const update::FetchResult &r, bool startup, bool list)
{
    m_release = update::Release();
    m_notes.clear();
    if (r.status != 200 || !r.error.isEmpty()) { setState(QStringLiteral("error"), errorFor(r)); return; }
    update::Release rel;
    const bool ok = list ? update::parseReleaseList(r.body, &rel) : update::parseRelease(r.body, &rel);
    if (!ok) { setState(QStringLiteral("error"), tr("GitHub sent an answer Oriel could not read.")); return; }
    if (!rel.valid || update::compareVersions(rel.version, m_env.currentVersion) <= 0) {
        setState(QStringLiteral("upToDate"), tr("You are on the latest version %1").arg(m_env.currentVersion));
        return;
    }
    m_release = rel;
    m_notes = update::notesExcerpt(rel.notes);
    setState(QStringLiteral("available"), tr("Version %1 is available").arg(rel.version));
    if (startup) emit updateFound(rel.version);
}

void UpdateChecker::fail(const QString &msg)
{
    ++m_gen;
    setState(QStringLiteral("failed"), msg);
}

void UpdateChecker::cancel()
{
    if (!busy()) return;
    ++m_gen;
    m_fetcher->cancel();
    if (!m_activePart.isEmpty()) { QFile::remove(m_activePart); m_activePart.clear(); }
    setState(m_release.valid ? QStringLiteral("available") : QStringLiteral("idle"), m_release.valid ? tr("Version %1 is available").arg(m_release.version) : QString());
}

void UpdateChecker::openReleasePage()
{
    const QUrl page = update::isAllowedUrl(m_release.pageUrl) ? m_release.pageUrl : QUrl(QString::fromLatin1(kReleasePage));
    if (m_env.openUrl && m_env.openUrl(page)) setState(QStringLiteral("available"), tr("Opened the release page in your browser."));
    else setState(QStringLiteral("failed"), tr("Could not open the release page: %1").arg(page.toString()));
}

void UpdateChecker::update()
{
    using update::Target;
    if (!canUpdate()) return;
    const update::Asset asset = update::selectAsset(m_release, m_env.target);
    if (m_pageOnly || !asset.valid()) { openReleasePage(); return; }
    const update::Asset sums = update::findChecksums(m_release);
    if (!sums.valid()) {
        m_pageOnly = true;
        fail(tr("This release has no SHA256SUMS.txt, so the download cannot be checked. Nothing was installed."));
        return;
    }
    const QString dir = m_env.downloadDir;
    if (m_env.target == Target::LinuxAppImage && (m_env.appImagePath.isEmpty() || !QFileInfo(m_env.appImagePath).isFile() || !QFileInfo(dir).isWritable())) {
        m_pageOnly = true;
        fail(tr("Oriel cannot replace its own file here (the folder is not writable). Use Open release page instead."));
        return;
    }
    if (!QDir().mkpath(dir)) { fail(tr("Cannot create the download folder.")); return; }
    {   // partial downloads of earlier tries: ".oriel-<v>-....part" (dot-prefixed, so hidden) on every platform
        // Only our own names in a shared folder (Downloads, the AppImage's folder): an unrelated "*.part" there is someone's download.
        // The private updates folder of Android holds nothing else, so every partial in it is ours.
        const QStringList pats = m_env.target == Target::Android ? QStringList{QStringLiteral(".oriel-*.part"), QStringLiteral("*.part")}
                                                                  : QStringList{QStringLiteral(".oriel-*.part")};
        const QStringList stale = QDir(dir).entryList(pats, QDir::Files | QDir::Hidden);
        for (const QString &f : stale) QFile::remove(dir + QLatin1Char('/') + f);
    }
    if (m_env.target == Target::Android) {   // old downloaded APKs
        const QStringList old = QDir(dir).entryList({QStringLiteral("oriel-*.apk")}, QDir::Files);
        for (const QString &f : old) QFile::remove(dir + QLatin1Char('/') + f);
    }
    const quint64 gen = ++m_gen;
    m_progress = 0;
    setState(QStringLiteral("downloading"), tr("Downloading %1...").arg(asset.name));
    m_fetcher->getBytes(sums.url, 1 << 20, [this, gen, asset](const update::FetchResult &r) {
        if (gen != m_gen) return;
        if (r.status != 200 || !r.error.isEmpty()) { fail(tr("Could not download the checksum list. %1 Nothing was installed.").arg(errorFor(r))); return; }
        const QString sha = update::checksumFor(r.body, asset.name);
        if (sha.isEmpty()) { m_pageOnly = true; fail(tr("The checksum list has no entry for %1. Nothing was installed.").arg(asset.name)); return; }
        downloadAsset(asset, sha);
    });
}

void UpdateChecker::downloadAsset(const update::Asset &a, const QString &sha)
{
    const quint64 gen = m_gen;
    const QString part = m_env.downloadDir + QStringLiteral("/.") + a.name + QStringLiteral(".part");
    QFile::remove(part);
    m_activePart = part;
    m_fetcher->download(a.url, part,
        [this, gen, a](qint64 done, qint64 total) {
            if (gen != m_gen) return;
            const qint64 t = total > 0 ? total : a.size;
            m_progress = t > 0 ? qBound(0.0, double(done) / double(t), 1.0) : 0;
            m_message = tr("Downloading %1 (%2%)").arg(a.name).arg(int(m_progress * 100));
            emit changed();
        },
        [this, gen, a, part, sha](const update::FetchResult &r) {
            if (gen != m_gen) { QFile::remove(part); return; }
            m_activePart.clear();
            if (r.status != 200 || !r.error.isEmpty()) { QFile::remove(part); fail(tr("The download failed. %1 Nothing was installed.").arg(errorFor(r))); return; }
            finishDownload(a, part, sha);
        });
}

void UpdateChecker::finishDownload(const update::Asset &a, const QString &part, const QString &sha)
{
    using update::Target;
    setState(QStringLiteral("verifying"), tr("Checking the download..."));
    QFile f(part);
    if (!f.open(QIODevice::ReadOnly)) { fail(tr("Could not read the downloaded file. Nothing was installed.")); return; }
    if (a.size > 0 && f.size() != a.size) { f.close(); QFile::remove(part); fail(tr("The downloaded file has the wrong size and was deleted. Nothing was installed.")); return; }
    QCryptographicHash h(QCryptographicHash::Sha256);
    if (!h.addData(&f)) { f.close(); QFile::remove(part); fail(tr("Could not read the downloaded file. Nothing was installed.")); return; }
    const QString got = QString::fromLatin1(h.result().toHex());
    char magic[4] = {0, 0, 0, 0};
    f.seek(0);
    f.read(magic, 4);
    f.close();
    if (got != sha) {
        QFile::remove(part);
        fail(tr("The downloaded file does not match its checksum and was deleted. Nothing was installed."));
        return;
    }
    const QString dir = m_env.downloadDir;
    if (m_env.target == Target::LinuxAppImage) {
        if (!(magic[0] == 0x7f && magic[1] == 'E' && magic[2] == 'L' && magic[3] == 'F')) { QFile::remove(part); fail(tr("The downloaded file is not a program. Nothing was installed.")); return; }
        QFile::setPermissions(part, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner | QFileDevice::ReadGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::ExeOther);
        std::error_code ec;
        std::filesystem::rename(part.toStdString(), m_env.appImagePath.toStdString(), ec);   // atomic replace on one filesystem; the running copy keeps its inode
        if (ec) { QFile::remove(part); m_pageOnly = true; fail(tr("Could not replace the AppImage (%1). Use Open release page instead.").arg(QString::fromStdString(ec.message()))); return; }
        m_restartable = true;
        setState(QStringLiteral("installed"), tr("Updated to version %1. Restart Oriel to use it.").arg(m_release.version));
        return;
    }
    const QString dest = dir + QLatin1Char('/') + a.name;
    QFile::remove(dest);
    if (!QFile::rename(part, dest)) { QFile::remove(part); fail(tr("Could not save the downloaded file. Nothing was installed.")); return; }
    if (m_env.target == Target::MacOS) {
        if (m_env.openUrl && m_env.openUrl(QUrl::fromLocalFile(dest))) setState(QStringLiteral("installed"), tr("Downloaded %1 to your Downloads folder and opened it. Drag Oriel to Applications to finish the update.").arg(a.name));
        else fail(tr("Downloaded %1 to your Downloads folder, but could not open it.").arg(a.name));
        return;
    }
    if (m_env.target == Target::Android && m_env.installPackage) {
        const update::InstallOutcome o = m_env.installPackage(dest);
        if (o.kind == update::InstallOutcome::Started) setState(QStringLiteral("installed"), tr("The Android installer is open. Confirm there to finish the update."));
        else if (o.kind == update::InstallOutcome::NeedsPermission) setState(QStringLiteral("available"), tr("Allow Oriel to install apps on the settings page that just opened, then press Update again."));
        else fail(tr("Android could not start the installer. Nothing was installed."));
        return;
    }
    QFile::remove(dest);
    openReleasePage();
}

void UpdateChecker::restart()
{
    if (!restartPending() || !m_env.startProcess) return;
    if (m_env.startProcess(m_env.appImagePath)) {
        if (m_env.quit) m_env.quit();
    } else {
        setState(QStringLiteral("installed"), tr("Updated, but Oriel could not start the new version. Start it yourself from %1.").arg(m_env.appImagePath));
    }
}

} // namespace abp
