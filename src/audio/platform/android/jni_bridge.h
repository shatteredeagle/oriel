// SPDX-License-Identifier: MIT
// JNI plumbing shared by Media3AudioOutput and AndroidMediaSession. Internal to the Android back end.
//
// Java calls arrive on arbitrary threads (ExoPlayer's, the Android main thread). The natives only emit a
// signal on the Relay; receivers connect with Qt::QueuedConnection, so everything is delivered on the Qt
// thread that created the Relay. There is no other shared state.
#pragma once
#include <QObject>
#include <QString>

namespace abp::android::detail {

// Keep in sync with org/oriel/NativeBridge.java.
enum Command { CmdPlay = 0, CmdPause, CmdToggle, CmdStop, CmdNext, CmdPrevious, CmdSeekTo, CmdSeekBy,
               CmdSetRate, CmdSleep, CmdBookmark };
enum SystemPauseReason { PauseFocusLoss = 1, PauseBecomingNoisy = 2, PauseOther = 3 };

class Relay : public QObject {
    Q_OBJECT
signals:
    void position(qint64 ms);
    void finished();
    void buffering(bool buffering);
    void error(const QString &message);
    void systemPause(int reason);
    void command(int cmd, double arg);
};

// The process-wide relay. The first call must be on the Qt thread of the core; it registers the natives
// and tells Java the native side is ready. Never nullptr, never deleted.
Relay *relay();

// The generation of the source the output handed to Java last. Java tags every position/finished report with the generation
// of the source it was playing; reports of an older one are dropped.
void setSourceGeneration(int gen);

// Delivers a Play that Java kept while the core booted. Call after the receiver of Relay::command is connected.
void replayPendingPlay();

// Hand the Android Context to PlayerBridge (it needs it to start the playback service). Idempotent.
void attachContext();

} // namespace abp::android::detail
