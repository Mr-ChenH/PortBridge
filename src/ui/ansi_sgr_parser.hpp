#pragma once

#include <QColor>
#include <QFont>
#include <QRegularExpression>
#include <QString>
#include <QTextCharFormat>
#include <QVector>

namespace portbridge::ui {

struct AnsiTextSpan {
    QString text;
    bool hasFg = false;
    QColor fg;
    bool hasBg = false;
    QColor bg;
    bool bold = false;
};

// Stateful streaming ANSI SGR escape parser.
// Correctly preserves partial ESC sequences split across receive chunks
// (e.g. "\x1b[3" + "1mHello\x1b[0m") and decodes 16-color, bright, and 256-color SGR.
class AnsiSgrParser {
public:
    void reset() {
        pending_.clear();
        hasFg_ = false;
        hasBg_ = false;
        bold_ = false;
    }

    QVector<AnsiTextSpan> feed(const QString& input, bool darkTheme) {
        QVector<AnsiTextSpan> out;
        if (input.isEmpty()) return out;
        const QString buf = pending_ + input;
        pending_.clear();

        QString acc;
        auto flushAcc = [&]() {
            if (acc.isEmpty()) return;
            AnsiTextSpan span;
            span.text = acc;
            span.hasFg = hasFg_;
            span.fg = fg_;
            span.hasBg = hasBg_;
            span.bg = bg_;
            span.bold = bold_;
            out.push_back(std::move(span));
            acc.clear();
        };

        const qsizetype n = buf.size();
        qsizetype i = 0;
        while (i < n) {
            if (buf[i] == QChar(0x1B)) {
                if (i + 1 >= n) {
                    // Split right after ESC
                    pending_ = buf.mid(i);
                    break;
                }
                if (buf[i + 1] == QLatin1Char('[')) {
                    // CSI sequence: ESC [ params finalByte(0x40..0x7E)
                    qsizetype j = i + 2;
                    while (j < n && (buf[j].unicode() < 0x40 || buf[j].unicode() > 0x7E)) {
                        if (j - i > 64) break; // guard against malformed runaway sequence
                        ++j;
                    }
                    if (j >= n) {
                        // Incomplete CSI split across chunks
                        pending_ = buf.mid(i);
                        break;
                    }
                    if (j - i <= 64) {
                        flushAcc();
                        if (buf[j] == QLatin1Char('m')) {
                            applySgr(buf.mid(i + 2, j - (i + 2)), darkTheme);
                        }
                        i = j + 1;
                        continue;
                    }
                }
            }
            acc.append(buf[i]);
            ++i;
        }
        flushAcc();
        return out;
    }

    static bool containsAnsi(const QString& text) {
        return text.contains(QChar(0x1B));
    }

    static QColor keywordHighlightColor(const QString& line, bool darkTheme) {
        if (line.contains(QStringLiteral("ERROR"), Qt::CaseInsensitive) ||
            line.contains(QStringLiteral("FATAL"), Qt::CaseInsensitive) ||
            line.contains(QStringLiteral("FAIL"), Qt::CaseInsensitive))
            return darkTheme ? QColor("#ff6961") : QColor("#c62828");
        if (line.contains(QStringLiteral("WARN"), Qt::CaseInsensitive))
            return darkTheme ? QColor("#ffb340") : QColor("#b26a00");
        return QColor();
    }

private:
    static QColor standard16Color(int idx, bool bright, bool darkTheme) {
        static const char* kDarkNormal[8] = {"#1c1c1e", "#ff453a", "#30d158", "#ffd60a", "#0a84ff", "#bf5af2", "#64d2ff", "#e5e5ea"};
        static const char* kDarkBright[8] = {"#636366", "#ff6961", "#5ef284", "#ffe66d", "#5ac8fa", "#da8fff", "#99e6ff", "#ffffff"};
        static const char* kLightNormal[8] = {"#1d1d1f", "#c62828", "#2e7d32", "#9e6b00", "#0066cc", "#8e24aa", "#00838f", "#5c5c60"};
        static const char* kLightBright[8] = {"#6e6e73", "#e53935", "#43a047", "#c68400", "#1e88e5", "#ab47bc", "#00acc1", "#1d1d1f"};
        const int c = std::clamp(idx, 0, 7);
        if (darkTheme) return QColor(bright ? kDarkBright[c] : kDarkNormal[c]);
        return QColor(bright ? kLightBright[c] : kLightNormal[c]);
    }

    static QColor xterm256Color(int code, bool darkTheme) {
        if (code < 8) return standard16Color(code, false, darkTheme);
        if (code < 16) return standard16Color(code - 8, true, darkTheme);
        if (code >= 16 && code <= 231) {
            const int v = code - 16;
            const int r = (v / 36) ? (55 + (v / 36) * 40) : 0;
            const int g = ((v / 6) % 6) ? (55 + ((v / 6) % 6) * 40) : 0;
            const int b = (v % 6) ? (55 + (v % 6) * 40) : 0;
            return QColor(r, g, b);
        }
        if (code >= 232 && code <= 255) {
            const int gray = 8 + (code - 232) * 10;
            return QColor(gray, gray, gray);
        }
        return QColor();
    }

    void applySgr(const QString& params, bool darkTheme) {
        if (params.isEmpty()) { hasFg_ = hasBg_ = bold_ = false; return; }
        const QStringList parts = params.split(';');
        for (int i = 0; i < parts.size(); ++i) {
            bool ok = false;
            const int code = parts[i].isEmpty() ? 0 : parts[i].toInt(&ok);
            if (!ok) continue;
            if (code == 0) { hasFg_ = hasBg_ = bold_ = false; }
            else if (code == 1) { bold_ = true; }
            else if (code == 22) { bold_ = false; }
            else if (code >= 30 && code <= 37) { hasFg_ = true; fg_ = standard16Color(code - 30, bold_, darkTheme); }
            else if (code == 39) { hasFg_ = false; }
            else if (code >= 40 && code <= 47) { hasBg_ = true; bg_ = standard16Color(code - 40, false, darkTheme); }
            else if (code == 49) { hasBg_ = false; }
            else if (code >= 90 && code <= 97) { hasFg_ = true; fg_ = standard16Color(code - 90, true, darkTheme); }
            else if (code >= 100 && code <= 107) { hasBg_ = true; bg_ = standard16Color(code - 100, true, darkTheme); }
            else if ((code == 38 || code == 48) && i + 2 < parts.size() && parts[i + 1] == QStringLiteral("5")) {
                const int idx = parts[i + 2].toInt(&ok);
                if (ok) {
                    if (code == 38) { hasFg_ = true; fg_ = xterm256Color(idx, darkTheme); }
                    else { hasBg_ = true; bg_ = xterm256Color(idx, darkTheme); }
                }
                i += 2;
            }
        }
    }

    QString pending_;
    bool hasFg_ = false;
    QColor fg_;
    bool hasBg_ = false;
    QColor bg_;
    bool bold_ = false;
};

} // namespace portbridge::ui
