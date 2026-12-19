// SPDX-License-Identifier: MIT
// The headless core as a process: an OrielCore (single writer, data dir lock) hosted by a CoreServer on a plain
// QCoreApplication. On Android the playback service does this inside its own process (src/app/android); on the desktop it is
// `oriel --core`, which lets the whole UI be exercised against the IPC path (`oriel --remote`).
#pragma once
#include <QString>

namespace abp::remote {

// Socket name: $ABP_REMOTE_SOCKET, else defaultSocketName().
QString socketNameFromEnv();
// Runs until the process is told to quit. Returns the exit code (2: another core already serves the socket).
int runCoreProcess(int argc, char *argv[]);

} // namespace abp::remote
