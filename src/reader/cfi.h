// SPDX-License-Identifier: MIT
// EPUB CFI (Canonical Fragment Identifier) strings as Audiobookshelf stores them in `ebookLocation`:
//   epubcfi(/6/14!/4/2/4/1:17)  = spine item with itemref index 6 (the 7th: step = 2 * (index + 1)), then the
//   path inside that document (the same step list the BookBridge word map uses), then ":N" characters into a text node.
// Id assertions "[id]" are ignored, ranges use their start, and what a CFI cannot say (temporal/spatial offsets) is dropped.
#pragma once
#include <QString>

namespace abp::cfi {

struct Parsed {
    int spineIndex = -1;     // index into the OPF spine, -1 when the string is not a usable CFI
    QString path;            // "/4/2/4/1:17" (no id assertions), empty when the CFI only names the document
    bool valid() const { return spineIndex >= 0; }
};

Parsed parse(const QString &epubcfi);
QString make(int spineIndex, const QString &docPath);

} // namespace abp::cfi
