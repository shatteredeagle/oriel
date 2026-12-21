// SPDX-License-Identifier: MIT
// Builds small EPUBs in memory for tests (stored zip, no compression): a many-chapter book for benchmarks and a
// right-to-left book. Not shipped.
#pragma once
#include <QByteArray>
#include <QList>
#include <QPair>
#include <QString>

namespace epubmaker {

inline quint32 crc32(const QByteArray &d)
{
    quint32 table[256];
    for (quint32 i = 0; i < 256; ++i) {
        quint32 c = i;
        for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        table[i] = c;
    }
    quint32 c = 0xFFFFFFFFu;
    for (char ch : d) c = table[(c ^ uchar(ch)) & 0xff] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

inline void put16(QByteArray &b, quint16 v) { b.append(char(v & 0xff)); b.append(char(v >> 8)); }
inline void put32(QByteArray &b, quint32 v) { put16(b, quint16(v & 0xffff)); put16(b, quint16(v >> 16)); }

inline QByteArray zip(const QList<QPair<QString, QByteArray>> &files)
{
    QByteArray out, dir;
    for (const auto &f : files) {
        const QByteArray name = f.first.toUtf8();
        const quint32 off = quint32(out.size()), crc = crc32(f.second);
        put32(out, 0x04034b50); put16(out, 20); put16(out, 0); put16(out, 0); put16(out, 0); put16(out, 0x21);
        put32(out, crc); put32(out, quint32(f.second.size())); put32(out, quint32(f.second.size()));
        put16(out, quint16(name.size())); put16(out, 0);
        out += name; out += f.second;
        put32(dir, 0x02014b50); put16(dir, 20); put16(dir, 20); put16(dir, 0); put16(dir, 0); put16(dir, 0); put16(dir, 0x21);
        put32(dir, crc); put32(dir, quint32(f.second.size())); put32(dir, quint32(f.second.size()));
        put16(dir, quint16(name.size())); put16(dir, 0); put16(dir, 0); put16(dir, 0); put16(dir, 0); put32(dir, 0); put32(dir, off);
        dir += name;
    }
    const quint32 dirOff = quint32(out.size());
    out += dir;
    put32(out, 0x06054b50); put16(out, 0); put16(out, 0); put16(out, quint16(files.size())); put16(out, quint16(files.size()));
    put32(out, quint32(dir.size())); put32(out, dirOff); put16(out, 0);
    return out;
}

struct Options {
    bool rtlSpine = false;       // <spine page-progression-direction="rtl">
    bool ltrSpine = false;       // <spine page-progression-direction="ltr"> (explicit left to right)
    bool rtlHtml = false;        // dir="rtl" on <html> of every chapter
    QString language = QStringLiteral("en");
    int guideText = -1;          // <guide><reference type="text"> pointing at this chapter (the "start reading" mark)
    int landmarkBody = -1;       // EPUB 3 nav landmarks: bodymatter pointing at this chapter
};

// chapters: (title, body xhtml). Returns the epub bytes.
inline QByteArray make(const QList<QPair<QString, QString>> &chapters, const Options &o = {})
{
    QString manifest, spine;
    QList<QPair<QString, QByteArray>> files;
    files << qMakePair(QStringLiteral("mimetype"), QByteArray("application/epub+zip"));
    files << qMakePair(QStringLiteral("META-INF/container.xml"), QByteArray(
        "<?xml version=\"1.0\"?><container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">"
        "<rootfiles><rootfile full-path=\"OEBPS/content.opf\" media-type=\"application/oebps-package+xml\"/></rootfiles></container>"));
    for (int i = 0; i < chapters.size(); ++i) {
        manifest += QStringLiteral("<item id=\"c%1\" href=\"c%1.xhtml\" media-type=\"application/xhtml+xml\"/>").arg(i);
        spine += QStringLiteral("<itemref idref=\"c%1\"/>").arg(i);
        const QString html = QStringLiteral("<?xml version=\"1.0\" encoding=\"utf-8\"?><html xmlns=\"http://www.w3.org/1999/xhtml\"%1><head><title>%2</title></head><body>%3</body></html>")
            .arg(o.rtlHtml ? QStringLiteral(" dir=\"rtl\"") : QString(), chapters[i].first.toHtmlEscaped(), chapters[i].second);
        files << qMakePair(QStringLiteral("OEBPS/c%1.xhtml").arg(i), html.toUtf8());
    }
    if (o.landmarkBody >= 0) {
        manifest += QStringLiteral("<item id=\"nav\" href=\"nav.xhtml\" media-type=\"application/xhtml+xml\" properties=\"nav\"/>");
        files << qMakePair(QStringLiteral("OEBPS/nav.xhtml"), QStringLiteral(
            "<?xml version=\"1.0\" encoding=\"utf-8\"?><html xmlns=\"http://www.w3.org/1999/xhtml\" xmlns:epub=\"http://www.idpf.org/2007/ops\"><head><title>n</title></head><body>"
            "<nav epub:type=\"toc\"><ol><li><a href=\"c0.xhtml\">Start</a></li></ol></nav>"
            "<nav epub:type=\"landmarks\"><ol><li><a epub:type=\"bodymatter\" href=\"c%1.xhtml\">Start</a></li></ol></nav></body></html>").arg(o.landmarkBody).toUtf8());
    }
    const QString guide = o.guideText >= 0 ? QStringLiteral("<guide><reference type=\"text\" title=\"Beginning\" href=\"c%1.xhtml#x\"/></guide>").arg(o.guideText) : QString();
    const QString opf = QStringLiteral("<?xml version=\"1.0\" encoding=\"utf-8\"?><package xmlns=\"http://www.idpf.org/2007/opf\" version=\"3.0\" unique-identifier=\"id\">"
        "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:identifier id=\"id\">urn:x:1</dc:identifier><dc:title>Test</dc:title><dc:language>%1</dc:language></metadata>"
        "<manifest>%2</manifest><spine%3>%4</spine>%5</package>")
        .arg(o.language, manifest, o.rtlSpine ? QStringLiteral(" page-progression-direction=\"rtl\"") : o.ltrSpine ? QStringLiteral(" page-progression-direction=\"ltr\"") : QString(), spine, guide);
    files << qMakePair(QStringLiteral("OEBPS/content.opf"), opf.toUtf8());
    return zip(files);
}

// A paragraph of `words` words, lightly varied so lines break differently.
inline QString lorem(int words, int seed = 0)
{
    static const char *w[] = {"the", "reader", "turns", "a", "page", "slowly", "while", "evening", "light", "falls", "across", "quiet",
                              "river", "and", "old", "stones", "remember", "every", "traveller", "who", "passed", "this", "way"};
    QString s;
    for (int i = 0; i < words; ++i) { s += QLatin1String(w[(i * 7 + seed * 3 + i / 5) % 23]); s += QLatin1Char(i % 17 == 16 ? '.' : ' '); }
    return s;
}

} // namespace epubmaker
