// SPDX-License-Identifier: MIT
// Chapter-level alignment for books without a word map (or chapters the map does not cover): match an EPUB chapter to
// an audiobook chapter by title. Titles are normalised ("Chapter 12", "12", "CHAPTER TWELVE: Fire" -> "12" / words).
#pragma once
#include "epub_book.h"
#include <QString>
#include <QVector>

namespace abp {

struct AudioChapter {
    QString title;
    double startSec = 0;
};

class ChapterFallback {
public:
    ChapterFallback() = default;
    ChapterFallback(QVector<AudioChapter> audio, const EpubBook *book) : m_audio(std::move(audio)), m_book(book) {}
    // Start of the audio chapter that matches this spine item's title, or -1.
    double secondsForSpine(int spineIndex) const;
    // Spine item whose title matches the audio chapter that contains sec, or -1.
    int spineForSeconds(double sec) const;
    // "Chapter 12: The Fire" -> "12 the fire"; used for matching, exposed for tests.
    static QString normalize(const QString &title);

private:
    QVector<AudioChapter> m_audio;
    const EpubBook *m_book = nullptr;
};

} // namespace abp
