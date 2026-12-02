#pragma once
#include <QByteArrayView>
#include <QString>
#include <QStringDecoder>
#include <algorithm>
#include <cstdint>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace portbridge {
struct ByteTextPage {
    QString text;
    bool invalidUtf8 = false;
    qsizetype begin = 0, end = 0;
};
// Validate a single scalar before adjusting page boundaries. Invalid bytes
// stay in their original page and are reported by the stateless decoder.
inline int utf8ScalarBytes(QByteArrayView raw, qsizetype at) {
    if (at < 0 || at >= raw.size()) return 0;
    const auto first = static_cast<unsigned char>(raw[at]);
    const int count = first < 0x80 ? 1 : first >= 0xC2 && first <= 0xDF ? 2 :
                      first >= 0xE0 && first <= 0xEF ? 3 : first >= 0xF0 && first <= 0xF4 ? 4 : 0;
    if (!count || at + count > raw.size()) return 0;
    for (int i = 1; i < count; ++i) {
        const auto ch = static_cast<unsigned char>(raw[at + i]);
        if (ch < 0x80 || ch > 0xBF) return 0;
    }
    if (count >= 3) {
        const auto second = static_cast<unsigned char>(raw[at + 1]);
        if ((first == 0xE0 && second < 0xA0) || (first == 0xED && second >= 0xA0) ||
            (first == 0xF0 && second < 0x90) || (first == 0xF4 && second >= 0x90)) return 0;
    }
    return count;
}
inline ByteTextPage byteTextPage(QByteArrayView raw, qsizetype offset, qsizetype length) {
    ByteTextPage page;
    page.begin = std::clamp<qsizetype>(offset, 0, raw.size());
    page.end = page.begin + std::clamp<qsizetype>(length, 0, raw.size() - page.begin);
    // A character belongs to the page containing its first byte. Read at most
    // three extra bytes at the end; omit those continuation bytes on the next page.
    for (int back = 1; back <= 3 && page.begin - back >= 0; ++back) {
        const auto lead = page.begin - back;
        const int count = utf8ScalarBytes(raw, lead);
        if (count > back) { page.begin = lead + count; break; }
    }
    for (int back = 1; back <= 3 && page.end - back >= 0; ++back) {
        const auto lead = page.end - back;
        const int count = utf8ScalarBytes(raw, lead);
        if (count > back) { page.end = lead + count; break; }
    }
    if (page.begin > page.end) page.begin = page.end;
    QStringDecoder decoder(QStringDecoder::Utf8, QStringConverter::Flag::Stateless);
    const QString decoded = decoder(raw.sliced(page.begin, page.end - page.begin));
    page.invalidUtf8 = decoder.hasError();
    for (QChar ch : decoded) {
        const auto value = ch.unicode();
        if ((value < 32 && ch != '\n' && ch != '\t') || value == 127)
            page.text += QStringLiteral("\\x%1").arg(QString::number(value,16).rightJustified(2,QChar('0')).toUpper());
        else page.text += ch;
    }
    return page;
}
inline bool isGbkPair(unsigned char lead, unsigned char trail) {
    return lead >= 0x81 && lead <= 0xFE && trail >= 0x40 && trail <= 0xFE && trail != 0x7F;
}
inline QString decodeGbkBytes(QByteArrayView raw, std::uint8_t* pendingLead = nullptr, bool* invalidOut = nullptr) {
    QString out;
    bool invalid = false;
    qsizetype i = 0;
    auto decodePair = [&](unsigned char a, unsigned char b) {
#ifdef _WIN32
        const char pair[2]{char(a), char(b)};
        wchar_t wide[4]{};
        const int n = MultiByteToWideChar(936, MB_ERR_INVALID_CHARS, pair, 2, wide, 4);
        if (n > 0) { out.append(reinterpret_cast<const QChar*>(wide), n); return; }
#endif
        invalid = true;
        out += QChar::ReplacementCharacter;
    };
    if (pendingLead && *pendingLead != 0 && !raw.isEmpty()) {
        const unsigned char lead = *pendingLead;
        *pendingLead = 0;
        const unsigned char first = static_cast<unsigned char>(raw[0]);
        if (isGbkPair(lead, first)) {
            decodePair(lead, first);
            i = 1;
        } else {
            invalid = true;
            out += QChar::ReplacementCharacter;
        }
    }
    while (i < raw.size()) {
        const unsigned char b = static_cast<unsigned char>(raw[i]);
        if (b < 0x80) {
            out += QChar(b);
            ++i;
        } else if (i + 1 < raw.size() && isGbkPair(b, static_cast<unsigned char>(raw[i + 1]))) {
            decodePair(b, static_cast<unsigned char>(raw[i + 1]));
            i += 2;
        } else if (i + 1 == raw.size() && pendingLead && b >= 0x81 && b <= 0xFE) {
            *pendingLead = b;
            ++i;
        } else {
            invalid = true;
            out += QChar::ReplacementCharacter;
            ++i;
        }
    }
    if (invalidOut) *invalidOut = invalid;
    return out;
}
inline ByteTextPage gbkTextPage(QByteArrayView raw, qsizetype offset, qsizetype length) {
    ByteTextPage page;
    const qsizetype rawBegin = std::clamp<qsizetype>(offset, 0, raw.size());
    const qsizetype rawEnd = rawBegin + std::clamp<qsizetype>(length, 0, raw.size() - rawBegin);
    page.begin = rawBegin;
    page.end = rawEnd;
    qsizetype sync = rawBegin;
    while (sync > 0 && static_cast<unsigned char>(raw[sync - 1]) >= 0x40) --sync;
    for (qsizetype pos = sync; pos < std::min<qsizetype>(raw.size(), rawEnd + 1);) {
        const int step = (pos + 1 < raw.size() && isGbkPair(static_cast<unsigned char>(raw[pos]), static_cast<unsigned char>(raw[pos + 1]))) ? 2 : 1;
        if (pos < rawBegin && pos + step > rawBegin) page.begin = pos + step;
        if (pos < rawEnd && pos + step > rawEnd) page.end = pos + step;
        pos += step;
    }
    if (page.begin > page.end) page.begin = page.end;
    bool invalid = false;
    const QString decoded = decodeGbkBytes(raw.sliced(page.begin, page.end - page.begin), nullptr, &invalid);
    page.invalidUtf8 = invalid;
    for (QChar ch : decoded) {
        const auto value = ch.unicode();
        if ((value < 32 && ch != '\n' && ch != '\t') || value == 127)
            page.text += QStringLiteral("\\x%1").arg(QString::number(value,16).rightJustified(2,QChar('0')).toUpper());
        else page.text += ch;
    }
    return page;
}
}
