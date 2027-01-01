#pragma once

#include "portbridge/analysis_pipeline.hpp"
#include "portbridge/session_controller.hpp"
#include "ui/ansi_sgr_parser.hpp"
#include "ui/record_model.hpp"
#include <QColor>
#include <QDateTime>
#include <QFont>
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QString>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <cstdint>
#include <deque>
#include <functional>
#include <vector>

namespace portbridge::ui {

// Composite reuse helper (CRP + SRP + L-1 fix):
// Unifies foreground and background session-tab record consumption, ANSI SGR / keyword coloring,
// and per-tab live protocol analysis caching so switching tabs never drops colors or decoded fields.
inline void appendSegmentsToDocumentWithAnsi(
    QTextDocument* doc,
    AnsiSgrParser& ansiParser,
    const std::deque<RecordModel::TextSegment>& segments,
    bool allowAnsi,
    bool darkTheme,
    const std::function<QColor(Direction)>& textInk,
    const std::function<QColor(Direction)>& textFill,
    std::uint64_t& omittedChars) {
    if (!doc) return;
    for (const auto& segment : segments) {
        const auto previous = doc->characterCount();
        QTextCursor cursor(doc);
        cursor.movePosition(QTextCursor::End);
        int insertedChars = 0;

        if (allowAnsi && segment.direction == Direction::Receive) {
            const auto spans = ansiParser.feed(segment.text, darkTheme);
            for (const auto& span : spans) {
                QTextCharFormat format;
                format.setForeground(span.hasFg ? span.fg : textInk(Direction::Receive));
                format.setBackground(span.hasBg ? span.bg : textFill(Direction::Receive));
                format.setFontWeight(span.bold ? QFont::Bold : QFont::Medium);
                format.setProperty(QTextFormat::UserProperty, int(Direction::Receive));
                if (span.hasFg || span.hasBg) {
                    format.setProperty(QTextFormat::UserProperty + 1, true);
                } else {
                    const QColor kw = AnsiSgrParser::keywordHighlightColor(span.text, darkTheme);
                    if (kw.isValid()) {
                        format.setForeground(kw);
                        format.setFontWeight(QFont::DemiBold);
                        format.setProperty(QTextFormat::UserProperty + 1, true);
                    }
                }
                cursor.insertText(span.text, format);
                insertedChars += span.text.size();
            }
        } else {
            QTextCharFormat format;
            format.setForeground(textInk(segment.direction));
            format.setBackground(textFill(segment.direction));
            format.setFontWeight(QFont::Medium);
            format.setProperty(QTextFormat::UserProperty, int(segment.direction));
            cursor.insertText(segment.text, format);
            insertedChars = segment.text.size();
        }

        const auto trimmed = previous + insertedChars - doc->characterCount();
        if (trimmed > 0) omittedChars += std::uint64_t(trimmed);
        if (doc->characterCount() > 1024 * 1024) {
            const int amount = doc->characterCount() - 1024 * 1024;
            omittedChars += std::uint64_t(amount);
            QTextCursor trim(doc);
            trim.setPosition(0);
            trim.setPosition(amount, QTextCursor::KeepAnchor);
            trim.removeSelectedText();
            trim.insertText(QStringLiteral("[文本显示达到上限，前部已裁剪]\n"));
        }
    }
}

inline std::deque<RecordModel::TextSegment> consumeContiguousDisplayRecords(
    const std::vector<DataRecord>& records,
    bool highSpeed,
    RecordModel* model,
    AnsiSgrParser& ansiParser,
    std::uint64_t& lastDisplaySequence) {
    std::deque<RecordModel::TextSegment> text;
    if (!model || records.empty()) return text;
    std::vector<DataRecord> contiguous;
    auto flush = [&] {
        if (!contiguous.empty()) {
            model->append(contiguous, highSpeed);
            auto segs = model->takeStreamSegments();
            for (auto& s : segs) text.push_back(std::move(s));
            contiguous.clear();
        }
    };
    for (const auto& record : records) {
        if (lastDisplaySequence && record.sequence != lastDisplaySequence + 1) {
            flush();
            model->resetDecoders();
            ansiParser.reset();
            if (!highSpeed)
                text.push_back({Direction::System, QStringLiteral("\n[显示记录不连续；跨块解码状态已重置]\n")});
        }
        contiguous.push_back(record);
        lastDisplaySequence = record.sequence;
    }
    flush();
    return text;
}

inline void cacheDecodedFieldsFromBatch(
    QMap<QString, QJsonObject>& fieldCache,
    const AnalysisBatch& batch,
    const QString& canonicalSessionId) {
    for (const auto& frame : batch.decodedFrames) {
        const QString timeStr = QDateTime::fromMSecsSinceEpoch(qint64(frame.timestampUs / 1000)).toString("hh:mm:ss.zzz");
        for (const auto& res : frame.results) {
            for (const auto& f : res.fields) {
                const QString key = f.stableChannelKey();
                const QString valText = f.unit.isEmpty() ? f.valueText : QStringLiteral("%1 %2").arg(f.valueText, f.unit);
                fieldCache[key] = QJsonObject{
                    {"channelKey", key},
                    {"sessionId", canonicalSessionId},
                    {"rule", res.ruleName},
                    {"field", f.fieldName},
                    {"value", valText},
                    {"rawText", f.rawText},
                    {"updatedAt", timeStr},
                    {"timestampUs", QString::number(frame.timestampUs)}
                };
            }
        }
    }
}

} // namespace portbridge::ui
