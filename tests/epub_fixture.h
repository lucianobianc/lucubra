#pragma once
#include <QBuffer>
#include <QDataStream>
#include <QFile>
#include <QImage>
#include <QList>
#include <QPair>

inline bool writeEpubFixture(const QString &path, bool legacyToc = true)
{
    QByteArray chapter = R"(<?xml version="1.0" encoding="UTF-8"?>
<html xmlns="http://www.w3.org/1999/xhtml"><head><title>Chapter One</title>
<link rel="stylesheet" type="text/css" href="style.css"/></head><body>
<h1 id="one">Chapter One</h1><img src="illustration.png" alt="Red illustration"/>
<p>The opening paragraph contains readable text. <a id="reference" href="two.xhtml#note">Note one</a> and <a href="https://example.org/reference">a web reference</a>.</p><h2 id="section">First Section</h2>)";
    for (int i = 0; i < 75; ++i)
        chapter += "<p>The quartz lantern illuminates a café and a quiet room. Reading this long chapter should preserve every bookmark.</p>";
    chapter += "</body></html>";

    QByteArray imageData;
    QBuffer buffer(&imageData);
    if (!buffer.open(QIODevice::WriteOnly)) return false;
    QImage image(80, 40, QImage::Format_RGB32);
    image.fill(Qt::red);
    if (!image.save(&buffer, "PNG")) return false;
    QList<QPair<QByteArray, QByteArray>> files{
        {"mimetype", "application/epub+zip"},
        {"META-INF/container.xml", R"(<?xml version="1.0"?>
<container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container">
<rootfiles><rootfile full-path="OEBPS/book.opf" media-type="application/oebps-package+xml"/></rootfiles></container>)"},
        {"OEBPS/book.opf", R"(<?xml version="1.0" encoding="UTF-8"?>
<package xmlns="http://www.idpf.org/2007/opf" version="3.0" unique-identifier="uid">
<metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:identifier id="uid">urn:lucubra:test</dc:identifier>
<dc:title>Lucubra EPUB fixture</dc:title><dc:language>en</dc:language>
<meta property="dcterms:modified">2026-01-01T00:00:00Z</meta></metadata>
<manifest><item id="one" href="one.xhtml" media-type="application/xhtml+xml"/>
<item id="two" href="two.xhtml" media-type="application/xhtml+xml"/>
<item id="nav" href="nav.xhtml" media-type="application/xhtml+xml" properties="nav"/>
<item id="toc" href="toc.ncx" media-type="application/x-dtbncx+xml"/>
<item id="css" href="style.css" media-type="text/css"/>
<item id="image" href="illustration.png" media-type="image/png"/></manifest>
<spine toc="toc"><itemref idref="one"/><itemref idref="two"/></spine></package>)"},
        {"OEBPS/nav.xhtml", R"(<html xmlns="http://www.w3.org/1999/xhtml" xmlns:epub="http://www.idpf.org/2007/ops">
<head><title>Contents</title></head><body><nav epub:type="toc"><ol>
<li><a href="one.xhtml#one">Chapter One</a><ol><li><a href="one.xhtml#section">First Section</a></li></ol></li>
<li><a href="two.xhtml#two">Chapter Two</a></li></ol></nav></body></html>)"},
        {"OEBPS/toc.ncx", R"(<ncx xmlns="http://www.daisy.org/z3986/2005/ncx/" version="2005-1">
<head><meta name="dtb:uid" content="urn:lucubra:test"/></head><docTitle><text>Lucubra EPUB fixture</text></docTitle>
<navMap><navPoint id="one" playOrder="1"><navLabel><text>Chapter One</text></navLabel><content src="one.xhtml#one"/>
<navPoint id="section" playOrder="2"><navLabel><text>First Section</text></navLabel><content src="one.xhtml#section"/></navPoint></navPoint>
<navPoint id="two" playOrder="3"><navLabel><text>Chapter Two</text></navLabel><content src="two.xhtml#two"/></navPoint></navMap></ncx>)"},
        {"OEBPS/one.xhtml", chapter},
        {"OEBPS/two.xhtml", R"(<html xmlns="http://www.w3.org/1999/xhtml"><head><title>Chapter Two</title></head>
<body><h1 id="two">Chapter Two</h1><p id="note">The final chapter ends the book. <a href="one.xhtml#reference">Back to text</a></p></body></html>)"},
        {"OEBPS/style.css", "body { font-family: serif; } h1 { color: #223366; } img { width: 80px; height: 40px; }"},
        {"OEBPS/illustration.png", imageData}
    };
    if (!legacyToc) {
        files.removeIf([](const auto &entry) { return entry.first == "OEBPS/toc.ncx"; });
        for (auto &entry : files) {
            if (entry.first == "OEBPS/book.opf") {
                entry.second.replace(R"(<item id="toc" href="toc.ncx" media-type="application/x-dtbncx+xml"/>)", "");
                entry.second.replace(R"(<spine toc="ncx">)", "<spine>");
            }
        }
    }
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    QDataStream zip(&file);
    zip.setByteOrder(QDataStream::LittleEndian);
    struct Entry { QByteArray name; quint32 checksum; quint32 size; quint32 offset; };
    QList<Entry> entries;
    // Store-only ZIP keeps this fixture independent of compression libraries.
    for (const auto &item : files) {
        quint32 checksum = 0xffffffff;
        for (unsigned char byte : item.second) {
            checksum ^= byte;
            for (int bit = 0; bit < 8; ++bit)
                checksum = (checksum >> 1) ^ ((checksum & 1) ? 0xedb88320 : 0);
        }
        checksum ^= 0xffffffff;
        const Entry entry{item.first, checksum, quint32(item.second.size()), quint32(file.pos())};
        zip << quint32(0x04034b50) << quint16(20) << quint16(0) << quint16(0) << quint16(0) << quint16(0x21)
            << entry.checksum << entry.size << entry.size << quint16(entry.name.size()) << quint16(0);
        zip.writeRawData(entry.name.constData(), entry.name.size());
        zip.writeRawData(item.second.constData(), item.second.size());
        entries.append(entry);
    }
    const auto directoryOffset = quint32(file.pos());
    for (const auto &entry : entries) {
        zip << quint32(0x02014b50) << quint16(20) << quint16(20) << quint16(0) << quint16(0)
            << quint16(0) << quint16(0x21) << entry.checksum << entry.size << entry.size
            << quint16(entry.name.size()) << quint16(0) << quint16(0) << quint16(0)
            << quint16(0) << quint32(0) << entry.offset;
        zip.writeRawData(entry.name.constData(), entry.name.size());
    }
    const auto directorySize = quint32(file.pos()) - directoryOffset;
    zip << quint32(0x06054b50) << quint16(0) << quint16(0) << quint16(entries.size())
        << quint16(entries.size()) << directorySize << directoryOffset << quint16(0);
    return zip.status() == QDataStream::Ok;
}
