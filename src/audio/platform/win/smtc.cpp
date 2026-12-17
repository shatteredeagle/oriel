// SPDX-License-Identifier: MIT
// SMTC implementation. C++/WinRT headers must come before Qt (Qt defines keyword macros such
// as `signals` / `emit` that must not leak into the WinRT headers), so they are first here.
#ifndef NOMINMAX
#  define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shobjidl.h>
#include <systemmediatransportcontrolsinterop.h>
#include <unknwn.h>
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Storage.Streams.h>

#include "smtc.h"
#include <QBuffer>
#include <QGuiApplication>
#include <QImage>
#include <QPointer>
#include <QtDebug>
#include <algorithm>
#include <chrono>

namespace wf = winrt::Windows::Foundation;
namespace wm = winrt::Windows::Media;
namespace ws = winrt::Windows::Storage::Streams;

namespace abp {

namespace {

constexpr wchar_t kWindowClass[] = L"oriel_smtc_host";
constexpr wchar_t kAppUserModelId[] = L"org.oriel.client";
constexpr int kMaxArtEdge = 512;          // px; SMTC shows a small thumbnail
constexpr qint64 kTimelineEveryMs = 5000;  // Windows extrapolates the position while playing

wf::TimeSpan toTimeSpan(double sec)
{
    if (!(sec > 0)) return wf::TimeSpan{0};
    return std::chrono::duration_cast<wf::TimeSpan>(std::chrono::duration<double>(sec));
}

double toSeconds(wf::TimeSpan t)
{
    return std::chrono::duration_cast<std::chrono::duration<double>>(t).count();
}

winrt::hstring toHString(const QString &s)
{
    return winrt::hstring(reinterpret_cast<const wchar_t *>(s.utf16()), static_cast<uint32_t>(s.size()));
}

LRESULT CALLBACK hostWndProc(HWND h, UINT m, WPARAM w, LPARAM l) { return DefWindowProcW(h, m, w, l); }

// SMTC needs a top-level window of this process. The Qt window may not exist yet when the
// session starts, so we own a tiny hidden one (never shown, no taskbar button).
HWND createHostWindow()
{
    const HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = hostWndProc;
    wc.hInstance = inst;
    wc.lpszClassName = kWindowClass;
    RegisterClassExW(&wc);  // fails harmlessly if already registered
    return CreateWindowExW(WS_EX_TOOLWINDOW, kWindowClass, L"oriel", WS_POPUP, 0, 0, 0, 0,
                           nullptr, nullptr, inst, nullptr);
}

// Cover thumbnail from a local file: decode, shrink and re-encode as PNG in memory, so the
// stream is small and SMTC never needs file access.
ws::RandomAccessStreamReference thumbnailFromFile(const QString &path)
{
    QImage img(path);
    if (img.isNull()) return nullptr;
    if (img.width() > kMaxArtEdge || img.height() > kMaxArtEdge)
        img = img.scaled(kMaxArtEdge, kMaxArtEdge, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QByteArray png;
    QBuffer buf(&png);
    buf.open(QIODevice::WriteOnly);
    if (!img.save(&buf, "PNG")) return nullptr;
    ws::InMemoryRandomAccessStream stream;
    ws::DataWriter writer(stream);
    writer.WriteBytes(winrt::array_view<const uint8_t>(reinterpret_cast<const uint8_t *>(png.constData()),
                                                       reinterpret_cast<const uint8_t *>(png.constData()) + png.size()));
    writer.StoreAsync().get();   // in-memory: completes immediately
    writer.DetachStream();
    stream.Seek(0);
    return ws::RandomAccessStreamReference::CreateFromStream(stream);
}

} // namespace

struct SmtcMediaSession::Impl {
    HWND hwnd = nullptr;
    wm::SystemMediaTransportControls smtc{nullptr};
    winrt::event_token buttonToken{};
    winrt::event_token seekToken{};
    bool started = false;
};

SmtcMediaSession::SmtcMediaSession(QObject *parent)
    : IPlatformMediaSession(parent), d_(std::make_unique<Impl>())
{
}

SmtcMediaSession::~SmtcMediaSession()
{
    try {
        if (d_->smtc) {
            if (d_->buttonToken.value) d_->smtc.ButtonPressed(d_->buttonToken);
            if (d_->seekToken.value) d_->smtc.PlaybackPositionChangeRequested(d_->seekToken);
            d_->smtc.IsEnabled(false);
        }
    } catch (...) {
    }
    d_->smtc = nullptr;
    if (d_->hwnd) DestroyWindow(d_->hwnd);
}

bool SmtcMediaSession::start()
{
    if (d_->started) return true;
    try {
        // A stable AppUserModelID gives the overlay a proper app identity instead of the exe name.
        SetCurrentProcessExplicitAppUserModelID(kAppUserModelId);

        d_->hwnd = createHostWindow();
        if (!d_->hwnd) {
            qWarning() << "SMTC: cannot create the host window, error" << GetLastError();
            return false;
        }
        auto interop = winrt::get_activation_factory<wm::SystemMediaTransportControls,
                                                     ISystemMediaTransportControlsInterop>();
        winrt::check_hresult(interop->GetForWindow(d_->hwnd, winrt::guid_of<wm::SystemMediaTransportControls>(),
                                                    winrt::put_abi(d_->smtc)));

        QPointer<SmtcMediaSession> guard(this);
        // WinRT raises these on a thread-pool thread: hop to the Qt thread before emitting.
        d_->buttonToken = d_->smtc.ButtonPressed(
            [guard](wm::SystemMediaTransportControls const &,
                    wm::SystemMediaTransportControlsButtonPressedEventArgs const &args) {
                const auto button = args.Button();
                QMetaObject::invokeMethod(
                    qApp,
                    [guard, button] {
                        if (!guard) return;
                        using B = wm::SystemMediaTransportControlsButton;
                        switch (button) {
                        case B::Play: emit guard->playRequested(); break;
                        case B::Pause: emit guard->pauseRequested(); break;
                        case B::Stop: emit guard->stopRequested(); break;
                        case B::Next: emit guard->nextRequested(); break;
                        case B::Previous: emit guard->previousRequested(); break;
                        case B::FastForward: emit guard->seekByRequested(kForwardSec); break;
                        case B::Rewind: emit guard->seekByRequested(-kRewindSec); break;
                        default: break;
                        }
                    },
                    Qt::QueuedConnection);
            });
        d_->seekToken = d_->smtc.PlaybackPositionChangeRequested(
            [guard](wm::SystemMediaTransportControls const &,
                    wm::PlaybackPositionChangeRequestedEventArgs const &args) {
                const double sec = toSeconds(args.RequestedPlaybackPosition());
                QMetaObject::invokeMethod(
                    qApp, [guard, sec] { if (guard) emit guard->seekRequested(sec); }, Qt::QueuedConnection);
            });

        d_->smtc.IsEnabled(false);  // enabled once a book is loaded
        d_->started = true;
        sinceTimeline_.start();
        return true;
    } catch (const winrt::hresult_error &e) {
        qWarning().noquote() << "SMTC unavailable:" << QString::fromWCharArray(e.message().c_str());
        return false;
    }
}

void SmtcMediaSession::applyEnabled()
{
    if (!d_->started) return;
    try {
        const bool active = status_ != PlaybackStatus::Stopped;
        auto &s = d_->smtc;
        s.IsEnabled(active);
        s.IsPlayEnabled(active);
        s.IsPauseEnabled(active);
        s.IsStopEnabled(active);
        s.IsNextEnabled(active && canNext_);
        s.IsPreviousEnabled(active && canPrev_);
        s.IsFastForwardEnabled(active);
        s.IsRewindEnabled(active);
    } catch (const winrt::hresult_error &e) {
        qWarning().noquote() << "SMTC buttons:" << QString::fromWCharArray(e.message().c_str());
    }
}

void SmtcMediaSession::updateMetadata(const MediaMetadata &m)
{
    meta_ = m;
    if (!d_->started) return;
    try {
        auto updater = d_->smtc.DisplayUpdater();
        const bool empty = m.title.isEmpty() && m.artist.isEmpty();
        if (empty) {
            updater.ClearAll();
            updater.Update();
            shownArt_.clear();
        } else {
            updater.Type(wm::MediaPlaybackType::Music);
            auto music = updater.MusicProperties();
            music.Title(toHString(m.title));
            music.Artist(toHString(m.artist));
            // The overlay has no chapter line, so the chapter goes in the album slot.
            music.AlbumTitle(toHString(m.chapterTitle.isEmpty() ? m.album : m.chapterTitle));
            if (m.artUrl != shownArt_) {
                shownArt_ = m.artUrl;
                ws::RandomAccessStreamReference thumb{nullptr};
                if (m.artUrl.isLocalFile())
                    thumb = thumbnailFromFile(m.artUrl.toLocalFile());
                else if (m.artUrl.scheme() == QLatin1String("http") || m.artUrl.scheme() == QLatin1String("https"))
                    thumb = ws::RandomAccessStreamReference::CreateFromUri(
                        wf::Uri(toHString(m.artUrl.toString(QUrl::FullyEncoded))));
                updater.Thumbnail(thumb);  // nullptr clears it
            }
            updater.Update();
        }
    } catch (const winrt::hresult_error &e) {
        qWarning().noquote() << "SMTC metadata:" << QString::fromWCharArray(e.message().c_str());
    }
    pushTimeline();  // the duration may have changed
}

void SmtcMediaSession::updatePlayback(PlaybackStatus s, double rate)
{
    status_ = s;
    rate_ = rate > 0 ? rate : 1.0;
    if (!d_->started) return;
    try {
        wm::MediaPlaybackStatus st = wm::MediaPlaybackStatus::Closed;
        switch (s) {
        case PlaybackStatus::Playing: st = wm::MediaPlaybackStatus::Playing; break;
        case PlaybackStatus::Paused: st = wm::MediaPlaybackStatus::Paused; break;
        case PlaybackStatus::Stopped: st = wm::MediaPlaybackStatus::Stopped; break;
        }
        d_->smtc.PlaybackStatus(st);
        d_->smtc.PlaybackRate(rate_);
    } catch (const winrt::hresult_error &e) {
        qWarning().noquote() << "SMTC status:" << QString::fromWCharArray(e.message().c_str());
    }
    applyEnabled();
    pushTimeline();
}

void SmtcMediaSession::updatePosition(double absSec)
{
    posSec_ = absSec;
    // Called several times a second. Windows advances the bar itself while Playing, so only
    // resync now and then (and on every state change / seek, which call pushTimeline directly).
    if (d_->started && status_ == PlaybackStatus::Playing && sinceTimeline_.hasExpired(kTimelineEveryMs))
        pushTimeline();
}

void SmtcMediaSession::notifySeeked(double absSec)
{
    posSec_ = absSec;
    pushTimeline();
}

void SmtcMediaSession::setCapabilities(bool canGoNext, bool canGoPrevious)
{
    canNext_ = canGoNext;
    canPrev_ = canGoPrevious;
    applyEnabled();
}

void SmtcMediaSession::pushTimeline()
{
    if (!d_->started) return;
    sinceTimeline_.restart();
    try {
        const double dur = meta_.durationSec > 0 ? meta_.durationSec : 0;
        const double pos = dur > 0 ? std::min(std::max(posSec_, 0.0), dur) : std::max(posSec_, 0.0);
        wm::SystemMediaTransportControlsTimelineProperties t;
        t.StartTime(toTimeSpan(0));
        t.MinSeekTime(toTimeSpan(0));
        t.EndTime(toTimeSpan(dur));
        t.MaxSeekTime(toTimeSpan(dur));
        t.Position(toTimeSpan(pos));
        d_->smtc.UpdateTimelineProperties(t);
    } catch (const winrt::hresult_error &e) {
        qWarning().noquote() << "SMTC timeline:" << QString::fromWCharArray(e.message().c_str());
    }
}

} // namespace abp
