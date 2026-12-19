// SPDX-License-Identifier: MIT
.pragma library
.import "../components/Fmt.js" as Fmt
// Status text shared by the phone pages (same wording as the desktop LibraryView.status).

function status(progress, finished, durationSec, ebookProgress, hasEbook) {
    if (finished) return qsTr("Finished")
    if (durationSec > 0 && hasEbook === true) {
        var parts = []
        if (progress > 0) parts.push(qsTr("Listened %1%").arg(Math.round(progress * 100)))
        if (ebookProgress > 0) parts.push(qsTr("Read %1%").arg(Math.round(ebookProgress * 100)))
        return parts.length ? parts.join(" · ") : Fmt.duration(durationSec)
    }
    if (durationSec <= 0)
        return progress > 0 ? qsTr("Ebook · %1% read").arg(Math.round(progress * 100)) : qsTr("Ebook")
    if (progress > 0) return qsTr("%1% · %2 left").arg(Math.round(progress * 100)).arg(Fmt.duration(durationSec * (1 - progress)))
    return Fmt.duration(durationSec)
}

function sizeText(bytes) {
    if (bytes >= 1073741824) return (bytes / 1073741824).toFixed(1) + " GB"
    return Math.max(1, Math.round(bytes / 1048576)) + " MB"
}
