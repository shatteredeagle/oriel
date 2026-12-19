// SPDX-License-Identifier: MIT
// JNI natives of org.oriel.auto.CoreBridge: what the Android Auto browse side (Java, LibraryCallback) asks of the core.
//   nativeSearch(query, limit)   -> String[] of 5 per hit (bookId, title, author, field, score), or null when no core
//                                   or an empty library; runs LibraryCatalog::search on the core's thread (blocking, ms).
//   nativeLoadBook(bookId, play) -> abp::android::loadBook queued onto the core's thread; false when no core.
// Registered once the core exists (startCore calls registerAutoBridge); Java threads only, never the Qt thread.
#pragma once

namespace abp::android {
// Android only; a no-op elsewhere.
void registerAutoBridge();
}
