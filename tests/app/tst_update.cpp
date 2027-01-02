// SPDX-License-Identifier: MIT
// The update check (docs/updates.md): version compare, release JSON, asset choice per platform, SHA256SUMS, the URL allow-list
// and the whole check / download / verify / install flow against a fake network. Nothing here touches the network.
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>
#include "update_checker.h"

using namespace abp;
using namespace abp::update;

namespace {
const char *kBase = "https://github.com/shatteredeagle/oriel/releases/download/";

QByteArray releaseJson(const QString &tag, const QStringList &assetNames, bool prerelease = false, bool draft = false, qint64 size = 5)
{
    QJsonArray assets;
    for (const QString &n : assetNames)
        assets.append(QJsonObject{{"name", n}, {"size", size}, {"browser_download_url", QString::fromLatin1(kBase) + tag + "/" + n}});
    return QJsonDocument(QJsonObject{{"tag_name", tag}, {"prerelease", prerelease}, {"draft", draft}, {"body", "## What changed\n- one thing\n\n---\nUnsigned builds footer"},
                                      {"html_url", "https://github.com/shatteredeagle/oriel/releases/tag/" + tag}, {"assets", assets}}).toJson();
}
QString sha(const QByteArray &b) { return QString::fromLatin1(QCryptographicHash::hash(b, QCryptographicHash::Sha256).toHex()); }

class FakeFetcher : public INetFetcher {
public:
    QHash<QString, FetchResult> answers;     // url -> canned answer (getBytes: body; download: the file content is in body)
    QStringList asked;
    bool autoProgress = true;
    bool holdGet = false, holdDownload = false;      // never answer: a request still in flight
    int cancels = 0;
    void getBytes(const QUrl &url, qint64, std::function<void(const FetchResult &)> done) override
    {
        asked << url.toString();
        if (holdGet) return;
        done(answers.value(url.toString()));   // an unknown url answers status 0: "offline"
    }
    void download(const QUrl &url, const QString &file, std::function<void(qint64, qint64)> progress, std::function<void(const FetchResult &)> done) override
    {
        asked << url.toString();
        FetchResult r = answers.value(url.toString());
        if (r.status == 200) { QFile f(file); if (f.open(QIODevice::WriteOnly)) f.write(r.body); }
        if (holdDownload) return;
        if (autoProgress) progress(r.body.size() / 2, r.body.size());
        r.body.clear();
        done(r);
    }
    void cancel() override { cancels++; }
};

// a releases list as GitHub answers GET /releases: newest first, each entry like releaseJson
QByteArray listJson(const QList<QByteArray> &entries)
{
    QJsonArray a;
    for (const QByteArray &e : entries) a.append(QJsonDocument::fromJson(e).object());
    return QJsonDocument(a).toJson();
}
FetchResult ok(const QByteArray &b) { FetchResult r; r.status = 200; r.body = b; return r; }
FetchResult http(int s) { FetchResult r; r.status = s; return r; }
}

namespace {
QString api() { return QString::fromLatin1(UpdateChecker::kReleasesApi); }
QString listApi() { return QString::fromLatin1(UpdateChecker::kReleasesListApi); }

struct Rig {
    FakeFetcher *f = nullptr;
    std::unique_ptr<UpdateChecker> u;
    std::unique_ptr<QSettings> store;
    QTemporaryDir dir;
    QList<QUrl> opened;
    QStringList installed;
    qint64 now = 1000000000000LL;
    InstallOutcome::Kind installKind = InstallOutcome::Started;
    int quits = 0;
};
std::unique_ptr<Rig> make(Target t, const QString &cur = QStringLiteral("0.2.1"), const QString &appImage = QString())
{
    auto r = std::make_unique<Rig>();
    auto fetcher = std::make_unique<FakeFetcher>();
    r->f = fetcher.get();
    Env e;
    e.target = t; e.currentVersion = cur; e.appImagePath = appImage; e.downloadDir = r->dir.path() + "/dl";
    Rig *rp = r.get();
    e.openUrl = [rp](const QUrl &u) { rp->opened << u; return true; };
    e.installPackage = [rp](const QString &p) { rp->installed << p; InstallOutcome o; o.kind = rp->installKind; return o; };
    e.nowMs = [rp] { return rp->now; };
    e.quit = [rp] { rp->quits++; };
    e.startProcess = [](const QString &) { return true; };
    r->store = std::make_unique<QSettings>(r->dir.path() + "/s.ini", QSettings::IniFormat);
    r->u = std::make_unique<UpdateChecker>(std::move(fetcher), e, r->store.get());
    return r;
}
// a release 0.3.0 with a file for every platform plus the checksum list for the given payload of `name`
void offer(Rig &r, const QString &name, const QByteArray &payload, const QString &shaOverride = QString(), bool withSums = true)
{
    QStringList names = {name};
    if (withSums) names << "SHA256SUMS.txt";
    r.f->answers[api()] = ok(releaseJson("v0.3.0", names, false, false, payload.size()));
    const QString base = QString::fromLatin1(kBase) + "v0.3.0/";
    r.f->answers[base + name] = ok(payload);
    r.f->answers[base + "SHA256SUMS.txt"] = ok((shaOverride.isEmpty() ? sha(payload) : shaOverride).toUtf8() + "  " + name.toUtf8() + "\n");
}

}

class TstUpdate : public QObject {
    Q_OBJECT
private slots:
    void versionCompare_data()
    {
        QTest::addColumn<QString>("a"); QTest::addColumn<QString>("b"); QTest::addColumn<int>("want");
        QTest::newRow("same") << "0.2.1" << "0.2.1" << 0;
        QTest::newRow("patch") << "0.2.1" << "0.2.10" << -1;          // numeric, not text order
        QTest::newRow("minor over patch") << "0.10.0" << "0.9.9" << 1;
        QTest::newRow("v prefix") << "v0.2.2" << "0.2.1" << 1;
        QTest::newRow("v on both") << "v1.0.0" << "v1.0.0" << 0;
        QTest::newRow("release beats its pre-release") << "1.0.0" << "1.0.0-beta.1" << 1;
        QTest::newRow("pre-release below next") << "1.0.0-rc.1" << "1.0.1" << -1;
        QTest::newRow("beta.2 vs beta.10") << "1.0.0-beta.2" << "1.0.0-beta.10" << -1;
        QTest::newRow("alpha vs beta") << "1.0.0-alpha" << "1.0.0-beta" << -1;
        QTest::newRow("numeric below alpha id") << "1.0.0-1" << "1.0.0-alpha" << -1;
        QTest::newRow("shorter pre-release below longer") << "1.0.0-alpha" << "1.0.0-alpha.1" << -1;
        QTest::newRow("build metadata ignored") << "0.2.1+abc123" << "0.2.1" << 0;
        QTest::newRow("dev build of next pre-release") << "0.3.0-beta.1+a1b2c3d" << "0.3.0" << -1;
        QTest::newRow("invalid sorts below") << "garbage" << "0.0.1" << -1;
        QTest::newRow("two invalid equal") << "x" << "y" << 0;
        QTest::newRow("leading zero invalid") << "01.2.3" << "0.0.1" << -1;
        QTest::newRow("two parts invalid") << "1.2" << "0.0.1" << -1;
    }
    void versionCompare()
    {
        QFETCH(QString, a); QFETCH(QString, b); QFETCH(int, want);
        QCOMPARE(compareVersions(a, b), want);
        QCOMPARE(compareVersions(b, a), -want);
    }

    void parseReleaseOk()
    {
        Release r; QString err;
        QVERIFY(parseRelease(releaseJson("v0.3.0", {"oriel-0.3.0-x86_64.AppImage", "SHA256SUMS.txt"}), &r, &err));
        QCOMPARE(r.version, QString("0.3.0"));
        QCOMPARE(r.assets.size(), 2);
        QCOMPARE(r.pageUrl.toString(), QString("https://github.com/shatteredeagle/oriel/releases/tag/v0.3.0"));
    }
    void parseReleaseRefuses()
    {
        Release r; QString err;
        QVERIFY(!parseRelease("not json", &r, &err));
        QVERIFY(!parseRelease("[1,2]", &r, &err));
        QVERIFY(!parseRelease("{}", &r, &err));
        QVERIFY(!parseRelease("{\"tag_name\":\"nightly\"}", &r, &err));
        QVERIFY(!parseRelease(releaseJson("v0.3.0", {}, true), &r, &err));    // pre-release
        QVERIFY(!parseRelease(releaseJson("v0.3.0", {}, false, true), &r, &err));   // draft
        QVERIFY(!parseRelease("{\"tag_name\":\"v1.0.0\",\"assets\":5}", &r, &err));
        QVERIFY(!r.valid);
    }
    void parseReleaseDropsBadAssets()
    {
        const QString base = QString::fromLatin1(kBase) + "v1.0.0/";
        auto asset = [](const QString &n, const QString &u) { return QJsonObject{{"name", n}, {"size", 1}, {"browser_download_url", u}}; };
        const QByteArray j = QJsonDocument(QJsonObject{{"tag_name", "v1.0.0"}, {"html_url", "http://evil.example/x"}, {"assets", QJsonArray{
            asset("../evil.apk", base + "evil.apk"),
            asset("oriel-1.0.0-android-arm64.apk", "http://example.invalid/a.apk"),
            asset("oriel-1.0.0-x86_64.AppImage", "https://evil.example/a.AppImage"),
            asset("ok.txt", base + "ok.txt")}}}).toJson();
        Release r;
        QVERIFY(parseRelease(j, &r));
        QCOMPARE(r.assets.size(), 1);
        QCOMPARE(r.assets[0].name, QString("ok.txt"));
        QCOMPARE(r.pageUrl.toString(), QString::fromLatin1(UpdateChecker::kReleasePage));   // an untrusted html_url falls back
    }

    void assetPerPlatform()
    {
        Release r;
        QVERIFY(parseRelease(releaseJson("v0.2.1", {"oriel-0.2.1-x86_64.AppImage", "oriel-0.2.1-macos-arm64-unsigned.dmg",
                                                     "oriel-0.2.1-android-arm64.apk", "oriel-0.2.1-android.aab", "SHA256SUMS.txt"}), &r));
        QCOMPARE(selectAsset(r, Target::LinuxAppImage).name, QString("oriel-0.2.1-x86_64.AppImage"));
        QCOMPARE(selectAsset(r, Target::MacOS).name, QString("oriel-0.2.1-macos-arm64-unsigned.dmg"));
        QCOMPARE(selectAsset(r, Target::Android).name, QString("oriel-0.2.1-android-arm64.apk"));   // never the .aab
        Release n;   // a notarized release names the dmg without "-unsigned"
        QVERIFY(parseRelease(releaseJson("v0.2.3", {"oriel-0.2.3-macos-arm64.dmg", "SHA256SUMS.txt"}), &n));
        QCOMPARE(selectAsset(n, Target::MacOS).name, QString("oriel-0.2.3-macos-arm64.dmg"));
        QVERIFY(!selectAsset(r, Target::Windows).valid());
        QVERIFY(!selectAsset(r, Target::LinuxOther).valid());
        QVERIFY(!selectAsset(r, Target::Ios).valid());
        QCOMPARE(findChecksums(r).name, QString("SHA256SUMS.txt"));
        Release only;
        QVERIFY(parseRelease(releaseJson("v0.2.1", {"oriel-0.2.1-x86_64.AppImage"}), &only));
        QVERIFY(!selectAsset(only, Target::Android).valid());   // no matching asset
        QVERIFY(!findChecksums(only).valid());
    }
    void checksumLines()
    {
        const QString h1(64, 'a'), h2 = QString(63, 'B') + "c";
        const QByteArray s = (h1 + "  oriel-1-x86_64.AppImage\r\n" + h2 + " *other file.dmg\n\ngarbage line\n" + QString(10, 'a') + "  short.txt\n").toUtf8();
        QCOMPARE(checksumFor(s, "oriel-1-x86_64.AppImage"), h1);
        QCOMPARE(checksumFor(s, "other file.dmg"), h2.toLower());
        QCOMPARE(checksumFor(s, "missing"), QString());
        QCOMPARE(checksumFor(s, "short.txt"), QString());
        QCOMPARE(checksumFor(QByteArray(), "x"), QString());
    }
    void urlAllowList()
    {
        QVERIFY(isAllowedUrl(QUrl("https://api.github.com/repos/a/b/releases/latest")));
        QVERIFY(isAllowedUrl(QUrl("https://github.com/a/b/releases/download/v1/x")));
        QVERIFY(isAllowedUrl(QUrl("https://objects.githubusercontent.com/x?y=1")));
        QVERIFY(isAllowedUrl(QUrl("https://release-assets.githubusercontent.com/x")));
        QVERIFY(!isAllowedUrl(QUrl("http://github.com/x")));
        QVERIFY(!isAllowedUrl(QUrl("https://evil.example/x")));
        QVERIFY(!isAllowedUrl(QUrl("https://github.com.evil.example/x")));
        QVERIFY(!isAllowedUrl(QUrl("https://evilgithub.com/x")));
        QVERIFY(!isAllowedUrl(QUrl("https://sub.github.com/x")));
        QVERIFY(!isAllowedUrl(QUrl("https://user:pw@github.com/x")));
        QVERIFY(!isAllowedUrl(QUrl("https://github.com:8443/x")));
        QVERIFY(!isAllowedUrl(QUrl("file:///etc/passwd")));
        QVERIFY(!isAllowedUrl(QUrl()));
    }
    void httpFetcherRefusesBlockedUrl()
    {
        HttpFetcher f("Oriel/0");
        FetchResult got; bool done = false;
        f.getBytes(QUrl("http://127.0.0.1:9/x"), 100, [&](const FetchResult &r) { got = r; done = true; });
        QTRY_VERIFY(done);
        QVERIFY(got.badUrl);
        QCOMPARE(got.status, 0);
    }

    // ---------------------------------------------------------------- the check
    // ------------------------------------------------ release candidates (updates/includePrereleases)
    void listParseRefusesNonArrays()
    {
        Release r;
        QVERIFY(!parseReleaseList("not json", &r));
        QVERIFY(!parseReleaseList("{}", &r));
        QVERIFY(!parseReleaseList(releaseJson("v0.3.0", {}), &r));   // one object, not a list
        QVERIFY(!parseReleaseList("", &r));
        QVERIFY(!r.valid);
        QVERIFY(parseReleaseList("[]", &r));
        QVERIFY(!r.valid);   // empty: nothing to offer, not an error
    }
    void listParseSkipsDraftsAndJunk()
    {
        Release r;
        QVERIFY(parseReleaseList(listJson({releaseJson("v0.9.0", {}, false, true), releaseJson("v0.9.1-rc.1", {}, true, true)}), &r));
        QVERIFY(!r.valid);   // only drafts
        QVERIFY(parseReleaseList("[1, null, \"x\", [], {\"tag_name\":\"nightly\"}, {\"tag_name\":\"v0.4.0\",\"assets\":5}]", &r));
        QVERIFY(!r.valid);   // junk and a bad entry are skipped one by one
    }
    void listParseOnlyPrereleases()
    {
        Release r;
        QVERIFY(parseReleaseList(listJson({releaseJson("v0.3.2-rc.7", {}, true), releaseJson("v0.3.2-rc.6", {}, true)}), &r));
        QVERIFY(r.valid);
        QCOMPARE(r.version, QString("0.3.2-rc.7"));
    }
    void listParsePicksTheHighestNotTheFirst()
    {
        Release r;
        // GitHub orders by date; a backport tag or an old re-publish can come first
        QVERIFY(parseReleaseList(listJson({releaseJson("v0.3.1", {}), releaseJson("v0.3.2-rc.6", {}, true), releaseJson("v0.3.2-rc.10", {}, true),
                                           releaseJson("v0.3.2-rc.7", {}, true), releaseJson("v0.3.0", {})}), &r));
        QCOMPARE(r.version, QString("0.3.2-rc.10"));   // numeric, not text, compare
        QVERIFY(parseReleaseList(listJson({releaseJson("v0.3.2-rc.7", {}, true), releaseJson("v0.3.2", {}), releaseJson("v0.3.1", {})}), &r));
        QCOMPARE(r.version, QString("0.3.2"));   // the final release beats its candidate
        QVERIFY(parseReleaseList(listJson({releaseJson("v0.3.2-rc.7", {}, true), releaseJson("v0.3.2-rc.6", {}, true)}), &r));
        QCOMPARE(r.version, QString("0.3.2-rc.7"));
        QVERIFY(parseReleaseList(listJson({releaseJson("v0.4.0", {}, false, true), releaseJson("v0.3.1", {})}), &r));
        QCOMPARE(r.version, QString("0.3.1"));   // a draft never wins
    }
    void listParseHostileAssetsInAPrerelease()
    {
        const QString base = QString::fromLatin1(kBase) + "v0.5.0-rc.1/";
        QJsonArray assets;
        auto add = [&](const QString &n, const QString &u) { assets.append(QJsonObject{{"name", n}, {"size", 1}, {"browser_download_url", u}}); };
        add("../evil.AppImage", base + "x");
        add("a/b.apk", base + "x");
        add(".hidden", base + "x");
        add("oriel-1-x86_64.AppImage", "http://github.com/x");
        add("oriel-2-x86_64.AppImage", "https://evil.example/oriel-2-x86_64.AppImage");
        add("oriel-3-x86_64.AppImage", "https://user:pw@github.com/x");
        add("oriel-0.5.0-rc.1-x86_64.AppImage", base + "oriel-0.5.0-rc.1-x86_64.AppImage");
        const QByteArray entry = QJsonDocument(QJsonObject{{"tag_name", "v0.5.0-rc.1"}, {"prerelease", true}, {"draft", false},
                                                           {"html_url", "https://evil.example/page"}, {"assets", assets}}).toJson();
        Release r;
        QVERIFY(parseReleaseList(listJson({entry}), &r));
        QVERIFY(r.valid);
        QCOMPARE(r.assets.size(), 1);
        QCOMPARE(r.assets.first().name, QString("oriel-0.5.0-rc.1-x86_64.AppImage"));
        QCOMPARE(r.pageUrl.toString(), QString::fromLatin1(UpdateChecker::kReleasePage));   // a foreign page url is replaced
    }
    void listParseVeryLargeLists()
    {
        QList<QByteArray> many;
        for (int i = 0; i < 5000; ++i) many << releaseJson(QString("v0.1.%1").arg(i), {});
        Release r;
        QVERIFY(parseReleaseList(listJson(many), &r));
        QVERIFY(r.valid);
        QCOMPARE(r.version, QString("0.1.%1").arg(kMaxListEntries - 1));   // only the first kMaxListEntries entries are read
    }
    void preferenceDefaultsOffAndPersists()
    {
        auto r = make(Target::LinuxOther);
        QVERIFY(!r->u->includePrereleases());
        QVERIFY(!r->store->contains("updates/includePrereleases"));   // reading never writes
        QSignalSpy spy(r->u.get(), &UpdateChecker::changed);
        r->u->setIncludePrereleases(true);
        QVERIFY(r->u->includePrereleases());
        QCOMPARE(spy.count(), 1);
        r->u->setIncludePrereleases(true);
        QCOMPARE(spy.count(), 1);   // no change, no signal
        r->store->sync();
        QSettings again(r->dir.path() + "/s.ini", QSettings::IniFormat);
        QVERIFY(again.value("updates/includePrereleases").toBool());
        UpdateChecker next(std::make_unique<FakeFetcher>(), Env(), &again);   // a later launch
        QVERIFY(next.includePrereleases());
        next.setIncludePrereleases(false);
        QVERIFY(!next.includePrereleases());
    }
    void offUsesTheLatestPath()
    {
        auto r = make(Target::LinuxOther, "0.3.1");
        r->f->answers[api()] = ok(releaseJson("v0.3.1", {}));
        r->f->answers[listApi()] = ok(listJson({releaseJson("v0.3.2-rc.7", {}, true)}));
        r->u->checkNow();
        QCOMPARE(r->f->asked, QStringList{api()});   // exactly the request of today, never the list
        QCOMPARE(r->u->state(), QString("upToDate"));
        QVERIFY(QString::fromLatin1(UpdateChecker::kReleasesApi).endsWith("/releases/latest"));
        QCOMPARE(listApi(), QString("https://api.github.com/repos/shatteredeagle/oriel/releases?per_page=15"));
    }
    void onOffersTheHighestNewerCandidate()
    {
        auto r = make(Target::LinuxOther, "0.3.1");
        r->u->setIncludePrereleases(true);
        r->f->answers[listApi()] = ok(listJson({releaseJson("v0.3.2-rc.7", {}, true), releaseJson("v0.3.2-rc.6", {}, true), releaseJson("v0.3.1", {})}));
        r->u->checkNow();
        QCOMPARE(r->f->asked, QStringList{listApi()});   // one request, the list only
        QCOMPARE(r->u->state(), QString("available"));
        QCOMPARE(r->u->latestVersion(), QString("0.3.2-rc.7"));
        QVERIFY(r->u->canUpdate());
    }
    void onRunningAnOlderCandidateOffersTheNextOne()
    {
        auto r = make(Target::LinuxOther, "0.3.2-rc.6");
        r->u->setIncludePrereleases(true);
        r->f->answers[listApi()] = ok(listJson({releaseJson("v0.3.2-rc.7", {}, true), releaseJson("v0.3.2-rc.6", {}, true)}));
        r->u->checkNow();
        QCOMPARE(r->u->latestVersion(), QString("0.3.2-rc.7"));
        r->f->answers[listApi()] = ok(listJson({releaseJson("v0.3.2", {}), releaseJson("v0.3.2-rc.7", {}, true)}));
        r->u->checkNow();
        QCOMPARE(r->u->latestVersion(), QString("0.3.2"));
    }
    void onIgnoresLowerOrEqualAndEmpty()
    {
        auto r = make(Target::LinuxOther, "0.3.2-rc.7");
        r->u->setIncludePrereleases(true);
        r->f->answers[listApi()] = ok(listJson({releaseJson("v0.3.2-rc.7", {}, true), releaseJson("v0.3.2-rc.6", {}, true), releaseJson("v0.3.1", {})}));
        r->u->checkNow();
        QCOMPARE(r->u->state(), QString("upToDate"));
        QVERIFY(!r->u->canUpdate());
        r->f->answers[listApi()] = ok("[]");
        r->u->checkNow();
        QCOMPARE(r->u->state(), QString("upToDate"));
        r->f->answers[listApi()] = ok(listJson({releaseJson("v9.0.0", {}, true, true)}));   // a draft
        r->u->checkNow();
        QCOMPARE(r->u->state(), QString("upToDate"));
        r->f->answers[listApi()] = ok("{\"tag_name\":\"v9.0.0\"}");   // the wrong shape for this channel
        r->u->checkNow();
        QCOMPARE(r->u->state(), QString("error"));
        r->f->answers[listApi()] = http(403);
        r->u->checkNow();
        QCOMPARE(r->u->state(), QString("error"));
    }
    void onKeepsThePlayStoreAndIosRules()
    {
        Env e;
        auto r = make(Target::LinuxOther);
        auto fetcher = std::make_unique<FakeFetcher>();
        FakeFetcher *fp = fetcher.get();
        e.target = Target::Android; e.currentVersion = "0.3.1"; e.playInstall = true; e.nowMs = [] { return qint64(5); };
        UpdateChecker play(std::move(fetcher), e, r->store.get());
        play.setIncludePrereleases(true);
        QVERIFY(!play.checkOnStart(true));
        play.checkNow();
        QCOMPARE(fp->asked.size(), 0);   // Play builds never ask, whatever the switch says
        QVERIFY(!play.canUpdate());
    }
    void onStartupCheckUsesTheList()
    {
        auto r = make(Target::LinuxOther, "0.3.1");
        r->u->setIncludePrereleases(true);
        r->f->answers[listApi()] = ok(listJson({releaseJson("v0.3.2-rc.7", {}, true)}));
        QSignalSpy found(r->u.get(), &UpdateChecker::updateFound);
        QVERIFY(r->u->checkOnStart(true));
        QCOMPARE(found.count(), 1);
        QCOMPARE(r->f->asked, QStringList{listApi()});
        r->u->checkNow();   // the manual button always asks
        QCOMPARE(r->f->asked.size(), 2);
        UpdateChecker again(std::make_unique<FakeFetcher>(), Env(), r->store.get());
        QVERIFY(again.includePrereleases());   // a later launch keeps the choice
    }

    void upToDate()
    {
        auto r = make(Target::LinuxOther);
        r->f->answers[api()] = ok(releaseJson("v0.2.1", {}));
        r->u->checkNow();
        QCOMPARE(r->u->state(), QString("upToDate"));
        QCOMPARE(r->u->message(), QString("You are on the latest version 0.2.1"));
        QVERIFY(!r->u->canUpdate());
        QCOMPARE(r->f->asked, QStringList{api()});
    }
    void olderReleaseIsIgnored()
    {
        auto r = make(Target::LinuxOther, "0.2.1");
        r->f->answers[api()] = ok(releaseJson("v0.2.0", {}));
        r->u->checkNow();
        QCOMPARE(r->u->state(), QString("upToDate"));
        r->f->answers[api()] = ok(releaseJson("0.2.1", {}));   // no v, same version
        r->u->checkNow();
        QCOMPARE(r->u->state(), QString("upToDate"));
    }
    void newerIsOffered()
    {
        auto r = make(Target::LinuxOther);
        r->f->answers[api()] = ok(releaseJson("v0.2.10", {}));   // 0.2.10 > 0.2.1
        r->u->checkNow();
        QCOMPARE(r->u->state(), QString("available"));
        QCOMPARE(r->u->latestVersion(), QString("0.2.10"));
        QCOMPARE(r->u->message(), QString("Version 0.2.10 is available"));
        QVERIFY(r->u->notes().contains("one thing"));
        QVERIFY(!r->u->notes().contains("footer"));
        QVERIFY(r->u->canUpdate());
        QCOMPARE(r->u->actionText(), QString("Open release page"));   // no file for this platform
    }
    void errorsAreReadable()
    {
        auto r = make(Target::LinuxOther);
        auto run = [&](const FetchResult &fr) { r->f->answers[api()] = fr; r->u->checkNow(); return r->u->message(); };
        QCOMPARE(r->u->state(), QString("idle"));
        QVERIFY(run(FetchResult()).contains("Could not reach GitHub"));      // offline
        QCOMPARE(r->u->state(), QString("error"));
        QVERIFY(run(http(403)).contains("limiting requests"));
        QVERIFY(run(http(429)).contains("limiting requests"));
        QVERIFY(run(http(404)).contains("No published release"));
        QVERIFY(run(http(503)).contains("HTTP 503"));
        FetchResult to; to.timedOut = true; to.error = "t";
        QVERIFY(run(to).contains("did not answer in time"));
        QVERIFY(run(ok("<html>not json</html>")).contains("could not read"));
        QVERIFY(run(ok("{\"tag_name\":\"v9.9.9\",\"prerelease\":true}")).contains("could not read"));
        QVERIFY(!r->u->canUpdate());
        QVERIFY(!r->u->busy());
    }

    // ---------------------------------------------------------------- start-up policy
    void startupRespectsTheSwitchAndThrottle()
    {
        auto r = make(Target::LinuxOther);
        r->f->answers[api()] = ok(releaseJson("v0.2.1", {}));
        QVERIFY(!r->u->checkOnStart(false));
        QVERIFY(r->f->asked.isEmpty());
        QVERIFY(r->u->checkOnStart(true));
        QCOMPARE(r->f->asked.size(), 1);
        QVERIFY(!r->u->checkOnStart(true));            // once per launch
        QCOMPARE(r->f->asked.size(), 1);
        QVERIFY(r->store->value("update/lastCheckMs").toLongLong() > 0);
        QCOMPARE(r->u->lastCheckMs(), r->store->value("update/lastCheckMs").toLongLong());
    }
    void startupThrottleAcrossRestarts()
    {
        QTemporaryDir d; QSettings st(d.path() + "/s.ini", QSettings::IniFormat);
        qint64 now = 5000000000000LL;
        auto build = [&](FakeFetcher **out) {
            auto f = std::make_unique<FakeFetcher>(); *out = f.get();
            f->answers[api()] = ok(releaseJson("v0.2.1", {}));
            Env e; e.target = Target::LinuxOther; e.currentVersion = "0.2.1"; e.nowMs = [&now] { return now; };
            return std::make_unique<UpdateChecker>(std::move(f), e, &st);
        };
        FakeFetcher *f1 = nullptr, *f2 = nullptr, *f3 = nullptr;
        auto a = build(&f1);
        QVERIFY(a->checkOnStart(true)); QCOMPARE(f1->asked.size(), 1);
        now += 3600LL * 1000;                              // restart after 1 h
        auto b = build(&f2);
        QVERIFY(!b->checkOnStart(true)); QCOMPARE(f2->asked.size(), 0);
        b->checkNow();                                     // the button ignores the throttle
        QCOMPARE(f2->asked.size(), 1);
        now += UpdateChecker::kMinIntervalMs + 1;          // restart after the interval
        auto c = build(&f3);
        QVERIFY(c->checkOnStart(true)); QCOMPARE(f3->asked.size(), 1);
    }
    void startupAnnouncesOnlyOnStartup()
    {
        auto r = make(Target::LinuxOther);
        r->f->answers[api()] = ok(releaseJson("v0.3.0", {}));
        QSignalSpy found(r->u.get(), &UpdateChecker::updateFound);
        r->u->checkNow();
        QCOMPARE(found.count(), 0);
        auto s = make(Target::LinuxOther);
        s->f->answers[api()] = ok(releaseJson("v0.3.0", {}));
        QSignalSpy found2(s->u.get(), &UpdateChecker::updateFound);
        s->u->checkOnStart(true);
        QCOMPARE(found2.count(), 1);
        QCOMPARE(found2.first().first().toString(), QString("0.3.0"));
    }
    void playInstallIsInert()
    {
        auto r = make(Target::Android);
        Env e; e.target = Target::Android; e.currentVersion = "0.2.1"; e.playInstall = true;
        auto f = std::make_unique<FakeFetcher>(); FakeFetcher *fp = f.get();
        UpdateChecker u(std::move(f), e, r->store.get());
        QVERIFY(!u.supported());
        QVERIFY(!u.checkOnStart(true));
        u.checkNow();
        QVERIFY(fp->asked.isEmpty());
        QCOMPARE(u.state(), QString("idle"));
    }
    void iosHidesInstall()
    {
        auto r = make(Target::Ios);
        r->f->answers[api()] = ok(releaseJson("v0.3.0", {}));
        r->u->checkNow();
        QCOMPARE(r->u->state(), QString("available"));
        QVERIFY(!r->u->installVisible());
        QVERIFY(!r->u->canUpdate());
        r->u->update();
        QVERIFY(r->opened.isEmpty());
    }

    // ---------------------------------------------------------------- install flows
    void windowsOpensThePage()
    {
        auto r = make(Target::Windows);
        r->f->answers[api()] = ok(releaseJson("v0.3.0", {"oriel-0.3.0-windows-x64.zip"}));
        r->u->checkNow();
        QCOMPARE(r->u->actionText(), QString("Open release page"));
        r->u->update();
        QCOMPARE(r->opened.size(), 1);
        QCOMPARE(r->opened[0].toString(), QString("https://github.com/shatteredeagle/oriel/releases/tag/v0.3.0"));
        QCOMPARE(r->f->asked.size(), 1);   // nothing downloaded
    }
    void androidDownloadsVerifiesInstalls()
    {
        auto r = make(Target::Android);
        const QString name = "oriel-0.3.0-android-arm64.apk";
        offer(*r, name, "APKDATA");
        r->u->checkNow();
        QCOMPARE(r->u->actionText(), QString("Update"));
        r->u->update();
        QCOMPARE(r->u->state(), QString("installed"));
        QCOMPARE(r->installed, QStringList{r->dir.path() + "/dl/" + name});
        QVERIFY(QFileInfo::exists(r->installed[0]));
        QVERIFY(QDir(r->dir.path() + "/dl").entryList(QDir::Files | QDir::Hidden).filter(".part").isEmpty());
        QVERIFY(!r->u->restartPending());
    }
    void androidNeedsPermissionThenRetries()
    {
        auto r = make(Target::Android);
        offer(*r, "oriel-0.3.0-android-arm64.apk", "APKDATA");
        r->installKind = InstallOutcome::NeedsPermission;
        r->u->checkNow(); r->u->update();
        QCOMPARE(r->u->state(), QString("available"));
        QVERIFY(r->u->message().contains("Allow Oriel to install apps"));
        QVERIFY(r->u->canUpdate());
        r->installKind = InstallOutcome::Started;
        r->u->update();
        QCOMPARE(r->u->state(), QString("installed"));
        QCOMPARE(r->installed.size(), 2);
    }
    void androidInstallerFailure()
    {
        auto r = make(Target::Android);
        offer(*r, "oriel-0.3.0-android-arm64.apk", "APKDATA");
        r->installKind = InstallOutcome::Failed;
        r->u->checkNow(); r->u->update();
        QCOMPARE(r->u->state(), QString("failed"));
        QVERIFY(r->u->canUpdate());   // can try again
    }
    void checksumMismatchIsRefused()
    {
        auto r = make(Target::Android);
        const QString name = "oriel-0.3.0-android-arm64.apk";
        offer(*r, name, "APKDATA", sha("SOMETHING ELSE"));
        r->u->checkNow(); r->u->update();
        QCOMPARE(r->u->state(), QString("failed"));
        QVERIFY(r->u->message().contains("does not match its checksum"));
        QVERIFY(r->installed.isEmpty());
        QVERIFY(QDir(r->dir.path() + "/dl").entryList(QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty());   // deleted
    }
    void missingChecksumFileIsRefused()
    {
        auto r = make(Target::Android);
        offer(*r, "oriel-0.3.0-android-arm64.apk", "APKDATA", QString(), false);
        r->u->checkNow(); r->u->update();
        QCOMPARE(r->u->state(), QString("failed"));
        QVERIFY(r->u->message().contains("no SHA256SUMS.txt"));
        QVERIFY(r->installed.isEmpty());
        QCOMPARE(r->u->actionText(), QString("Open release page"));
        r->u->update();
        QCOMPARE(r->opened.size(), 1);
    }
    void checksumListWithoutTheFileIsRefused()
    {
        auto r = make(Target::Android);
        const QString name = "oriel-0.3.0-android-arm64.apk";
        offer(*r, name, "APKDATA");
        r->f->answers[QString::fromLatin1(kBase) + "v0.3.0/SHA256SUMS.txt"] = ok(QString(64, 'a').toUtf8() + "  other.apk\n");
        r->u->checkNow(); r->u->update();
        QCOMPARE(r->u->state(), QString("failed"));
        QVERIFY(r->installed.isEmpty());
    }
    void downloadFailureIsReported()
    {
        auto r = make(Target::Android);
        const QString name = "oriel-0.3.0-android-arm64.apk";
        offer(*r, name, "APKDATA");
        r->f->answers[QString::fromLatin1(kBase) + "v0.3.0/" + name] = http(404);
        r->u->checkNow(); r->u->update();
        QCOMPARE(r->u->state(), QString("failed"));
        QVERIFY(r->u->message().contains("Nothing was installed"));
        QVERIFY(r->installed.isEmpty());
    }
    void noMatchingAssetOpensThePage()
    {
        auto r = make(Target::Android);
        r->f->answers[api()] = ok(releaseJson("v0.3.0", {"oriel-0.3.0-x86_64.AppImage", "SHA256SUMS.txt"}));
        r->u->checkNow();
        QCOMPARE(r->u->actionText(), QString("Open release page"));
        r->u->update();
        QCOMPARE(r->opened.size(), 1);
        QVERIFY(r->installed.isEmpty());
    }
    void macOpensTheDmg()
    {
        auto r = make(Target::MacOS);
        const QString name = "oriel-0.3.0-macos-arm64-unsigned.dmg";
        offer(*r, name, "DMGDATA");
        r->u->checkNow(); r->u->update();
        QCOMPARE(r->u->state(), QString("installed"));
        QCOMPARE(r->opened.size(), 1);
        QCOMPARE(r->opened[0].toLocalFile(), r->dir.path() + "/dl/" + name);
    }
    void appImageIsReplacedAtomically()
    {
        QTemporaryDir d;
        const QString app = d.path() + "/Oriel.AppImage";
        { QFile f(app); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("OLD"); }
        auto r = make(Target::LinuxAppImage, "0.2.1", app);
        r->u.reset();
        // rebuild with the download dir next to the AppImage, as defaultEnv() does
        auto fetcher = std::make_unique<FakeFetcher>(); FakeFetcher *fp = fetcher.get();
        Env e; e.target = Target::LinuxAppImage; e.currentVersion = "0.2.1"; e.appImagePath = app; e.downloadDir = d.path();
        int started = 0, quit = 0;
        e.startProcess = [&](const QString &p) { started++; return p == app; };
        e.quit = [&] { quit++; };
        e.openUrl = [](const QUrl &) { return true; };
        UpdateChecker u(std::move(fetcher), e, r->store.get());
        const QString name = "oriel-0.3.0-x86_64.AppImage";
        const QByteArray payload = QByteArray("\x7f" "ELF") + "NEWPROGRAM";
        fp->answers[api()] = ok(releaseJson("v0.3.0", {name, "SHA256SUMS.txt"}, false, false, payload.size()));
        fp->answers[QString::fromLatin1(kBase) + "v0.3.0/" + name] = ok(payload);
        fp->answers[QString::fromLatin1(kBase) + "v0.3.0/SHA256SUMS.txt"] = ok(sha(payload).toUtf8() + "  " + name.toUtf8() + "\n");
        u.checkNow();
        QCOMPARE(u.actionText(), QString("Update"));
        u.update();
        QCOMPARE(u.state(), QString("installed"));
        QVERIFY(u.restartPending());
        QFile f(app); QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), payload);
        QVERIFY(QFileInfo(app).permissions().testFlag(QFileDevice::ExeOwner));
        QCOMPARE(QDir(d.path()).entryList(QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot), QStringList{"Oriel.AppImage"});   // no .part left
        u.restart();
        QCOMPARE(started, 1);
        QCOMPARE(quit, 1);
    }
    void appImageNotAnElfIsRefused()
    {
        QTemporaryDir d;
        const QString app = d.path() + "/Oriel.AppImage";
        { QFile f(app); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("OLD"); }
        auto r = make(Target::LinuxAppImage, "0.2.1", app);
        auto fetcher = std::make_unique<FakeFetcher>(); FakeFetcher *fp = fetcher.get();
        Env e; e.target = Target::LinuxAppImage; e.currentVersion = "0.2.1"; e.appImagePath = app; e.downloadDir = d.path();
        e.openUrl = [](const QUrl &) { return true; };
        UpdateChecker u(std::move(fetcher), e, r->store.get());
        const QString name = "oriel-0.3.0-x86_64.AppImage";
        const QByteArray payload = "<html>a login page</html>";
        fp->answers[api()] = ok(releaseJson("v0.3.0", {name, "SHA256SUMS.txt"}, false, false, payload.size()));
        fp->answers[QString::fromLatin1(kBase) + "v0.3.0/" + name] = ok(payload);
        fp->answers[QString::fromLatin1(kBase) + "v0.3.0/SHA256SUMS.txt"] = ok(sha(payload).toUtf8() + "  " + name.toUtf8() + "\n");
        u.checkNow(); u.update();
        QCOMPARE(u.state(), QString("failed"));
        QFile f(app); QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("OLD"));   // untouched
    }
    void cancelOnTheRealFetcherRemovesTheStalledPartial()
    {
        QTcpServer srv;
        QVERIFY(srv.listen(QHostAddress::LocalHost));
        QTcpSocket *conn = nullptr;
        connect(&srv, &QTcpServer::newConnection, this, [&] {
            conn = srv.nextPendingConnection();
            auto answer = [conn] {
                if (conn->readAll().isEmpty()) return;
                conn->write("HTTP/1.1 200 OK\r\nContent-Length: 100000\r\n\r\n" + QByteArray(2000, 'x'));   // part of the body, then silence
                conn->flush();
            };
            connect(conn, &QTcpSocket::readyRead, conn, answer);
            answer();   // the request may already be here
        });
        QTemporaryDir d;
        const QString file = d.path() + "/.oriel-x.part";
        HttpFetcher f("Oriel/test");
        f.setUrlRuleForTests([](const QUrl &) { return true; });
        bool done = false;
        
        f.download(QUrl(QString("http://127.0.0.1:%1/a").arg(srv.serverPort())), file, [](qint64, qint64) {}, [&](const FetchResult &) { done = true; });
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(file), 5000);   // created when the first body bytes arrive
        f.cancel();
        QVERIFY(!QFileInfo::exists(file));
        QTest::qWait(200);
        QVERIFY2(!done, "no callback after cancel");
        QVERIFY(!QFileInfo::exists(file));
    }
    void aSharedFolderKeepsForeignPartials()
    {
        for (Target t : {Target::MacOS, Target::LinuxAppImage}) {
            QTemporaryDir d;
            QDir().mkpath(d.path() + "/dl");
            const QString app = d.path() + "/dl/Oriel.AppImage";
            { QFile f(app); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("OLD"); }
            auto r = make(t, "0.2.1", t == Target::LinuxAppImage ? app : QString());
            QString name = t == Target::MacOS ? "oriel-0.3.0-macos-arm64-unsigned.dmg" : "oriel-0.3.0-x86_64.AppImage";
            offer(*r, name, QByteArray("\x7f" "ELF") + "NEW");
            const auto answers = r->f->answers;
            r->u.reset();
            auto fetcher = std::make_unique<FakeFetcher>(); FakeFetcher *fp = fetcher.get();
            fp->answers = answers; fp->holdDownload = true;
            Env e; e.target = t; e.currentVersion = "0.2.1"; e.appImagePath = app; e.downloadDir = d.path() + "/dl";
            e.openUrl = [](const QUrl &) { return true; };
            UpdateChecker u(std::move(fetcher), e, r->store.get());
            for (const char *n : {"/dl/foo.part", "/dl/.oriel-0.2.9-old.part"}) { QFile f(d.path() + n); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("x"); }
            u.checkNow(); u.update();
            QVERIFY2(QFileInfo::exists(d.path() + "/dl/foo.part"), "an unrelated .part must survive");
            QVERIFY(!QFileInfo::exists(d.path() + "/dl/.oriel-0.2.9-old.part"));
        }
    }
    void cancelRemovesThePartialDownload()
    {
        auto r = make(Target::Android);
        const QString name = "oriel-0.3.0-android-arm64.apk";
        offer(*r, name, "APKDATA");
        r->u->checkNow();
        r->f->holdDownload = true;
        r->u->update();
        QCOMPARE(r->u->state(), QString("downloading"));
        const QString part = r->dir.path() + "/dl/." + name + ".part";
        QVERIFY(QFileInfo::exists(part));
        r->u->cancel();
        QCOMPARE(r->f->cancels, 1);
        QVERIFY(!QFileInfo::exists(part));
        QCOMPARE(r->u->state(), QString("available"));
        QVERIFY(r->installed.isEmpty());
    }
    void staleDotPartialsAreClearedOnEveryPlatform()
    {
        auto r = make(Target::MacOS);
        const QString name = "oriel-0.3.0-macos-arm64-unsigned.dmg";
        offer(*r, name, "DMGDATA");
        QDir().mkpath(r->dir.path() + "/dl");
        for (const char *n : {"/dl/.oriel-0.2.9-macos-arm64-unsigned.dmg.part", "/dl/old.part"}) { QFile f(r->dir.path() + n); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("x"); }
        QFile keep(r->dir.path() + "/dl/notes.txt"); QVERIFY(keep.open(QIODevice::WriteOnly)); keep.close();
        r->u->checkNow(); r->f->holdDownload = true; r->u->update();
        QVERIFY(!QFileInfo::exists(r->dir.path() + "/dl/.oriel-0.2.9-macos-arm64-unsigned.dmg.part"));
        QVERIFY2(QFileInfo::exists(r->dir.path() + "/dl/old.part"), "macOS downloads folder is shared: a foreign .part stays");
        QVERIFY(QFileInfo::exists(r->dir.path() + "/dl/notes.txt"));
    }
    void pendingRestartSurvivesCheckNow()
    {
        QTemporaryDir d;
        const QString app = d.path() + "/Oriel.AppImage";
        { QFile f(app); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("OLD"); }
        auto r = make(Target::LinuxAppImage, "0.2.1", app);
        auto fetcher = std::make_unique<FakeFetcher>(); FakeFetcher *fp = fetcher.get();
        Env e; e.target = Target::LinuxAppImage; e.currentVersion = "0.2.1"; e.appImagePath = app; e.downloadDir = d.path();
        e.openUrl = [](const QUrl &) { return true; };
        UpdateChecker u(std::move(fetcher), e, r->store.get());
        const QString name = "oriel-0.3.0-x86_64.AppImage";
        const QByteArray payload = QByteArray("\x7f" "ELF") + "NEW";
        fp->answers[api()] = ok(releaseJson("v0.3.0", {name, "SHA256SUMS.txt"}, false, false, payload.size()));
        fp->answers[QString::fromLatin1(kBase) + "v0.3.0/" + name] = ok(payload);
        fp->answers[QString::fromLatin1(kBase) + "v0.3.0/SHA256SUMS.txt"] = ok(sha(payload).toUtf8() + "  " + name.toUtf8() + "\n");
        u.checkNow(); u.update();
        QVERIFY(u.restartPending());
        u.checkNow();                                  // the running copy is still old: it reports 0.3.0 available again
        QCOMPARE(u.state(), QString("available"));
        QVERIFY2(u.restartPending(), "Restart now must stay");
        fp->answers[api()] = http(503);
        u.checkNow();
        QCOMPARE(u.state(), QString("error"));
        QVERIFY(u.restartPending());
    }
    void theAttemptCountsFromItsStart()
    {
        auto r = make(Target::LinuxOther);
        r->f->holdGet = true;
        QVERIFY(r->u->checkOnStart(true));
        QCOMPARE(r->u->state(), QString("checking"));
        QCOMPARE(r->u->lastCheckMs(), r->now);          // recorded before any answer: quitting now still counts
        // a new launch an hour later stays quiet; the button is exempt
        r->now += 3600LL * 1000;
        auto f2 = std::make_unique<FakeFetcher>(); FakeFetcher *p2 = f2.get();
        Env e; e.target = Target::LinuxOther; e.currentVersion = "0.2.1"; e.nowMs = [&r] { return r->now; };
        UpdateChecker next(std::move(f2), e, r->store.get());
        QVERIFY(!next.checkOnStart(true));
        QVERIFY(p2->asked.isEmpty());
        next.checkNow();
        QCOMPARE(p2->asked.size(), 1);
    }
    void updateNeedsAnOfferedRelease()
    {
        auto r = make(Target::Android);
        r->u->update();   // nothing checked yet: no effect
        QVERIFY(r->f->asked.isEmpty());
        QCOMPARE(r->u->state(), QString("idle"));
    }
};

QTEST_GUILESS_MAIN(TstUpdate)
#include "tst_update.moc"
