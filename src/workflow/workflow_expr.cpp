#include "workflow_expr.hpp"
#include "workflow_codec.hpp"
#include "workflow_private.hpp"
#include "portbridge/session_controller.hpp"
#include <QDateTime>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QUuid>
#include <cmath>

namespace portbridge::workflowDetail {

bool isTruthValue(const QJsonValue& val) {
    if (val.isBool()) return val.toBool();
    if (val.isDouble()) return std::isfinite(val.toDouble()) && val.toDouble() != 0.0;
    if (val.isString()) {
        const auto s = val.toString().trimmed();
        return !s.isEmpty() && s.compare(QStringLiteral("false"), Qt::CaseInsensitive) != 0 && s != QStringLiteral("0");
    }
    if (val.isArray()) return !val.toArray().isEmpty();
    if (val.isObject()) return !val.toObject().isEmpty();
    return false;
}

namespace {
enum class TokKind {
    End, Number, String, Bool, Null, Ident,
    LParen, RParen, LBracket, RBracket, Comma, Dot, Question, Colon,
    Plus, Minus, Star, Slash, Percent,
    Amp, Pipe, Caret, Tilde, Bang,
    Shl, Shr, Eq, Ne, Lt, Le, Gt, Ge, AndAnd, OrOr
};

struct Token {
    TokKind kind = TokKind::End;
    QString text;
    double num = 0.0;
    bool boolean = false;
};

bool tokenize(const QString& src, QVector<Token>* out, QString* err) {
    out->clear();
    const int n = int(src.size());
    if (n > 8192) {
        if (err) *err = QStringLiteral("Expression exceeds length limit");
        return false;
    }
    int i = 0;
    while (i < n) {
        if (out->size() >= 512) {
            if (err) *err = QStringLiteral("Expression exceeds token limit");
            return false;
        }
        const QChar c = src[i];
        if (c.isSpace()) { ++i; continue; }
        if (c == '"' || c == '\'') {
            const QChar quote = c;
            ++i;
            QString s;
            bool closed = false;
            while (i < n) {
                if (src[i] == '\\' && i + 1 < n) {
                    const QChar esc = src[i + 1];
                    if (esc == 'n') s += '\n';
                    else if (esc == 'r') s += '\r';
                    else if (esc == 't') s += '\t';
                    else s += esc;
                    i += 2;
                    continue;
                }
                if (src[i] == quote) { ++i; closed = true; break; }
                s += src[i++];
            }
            if (!closed) {
                if (err) *err = QStringLiteral("Unterminated string literal in expression");
                return false;
            }
            out->push_back({TokKind::String, s, 0.0, false});
            continue;
        }
        if (c.isDigit()) {
            const int start = i;
            if (c == '0' && i + 1 < n && (src[i + 1] == 'x' || src[i + 1] == 'X')) {
                i += 2;
                const int hexStart = i;
                while (i < n && ((src[i] >= '0' && src[i] <= '9') ||
                                 (src[i] >= 'a' && src[i] <= 'f') ||
                                 (src[i] >= 'A' && src[i] <= 'F'))) ++i;
                bool ok = false;
                const qulonglong v = src.mid(hexStart, i - hexStart).toULongLong(&ok, 16);
                if (!ok) {
                    if (err) *err = QStringLiteral("Invalid hex literal in expression");
                    return false;
                }
                out->push_back({TokKind::Number, src.mid(start, i - start), double(v), false});
                continue;
            }
            while (i < n && src[i].isDigit()) ++i;
            // Only consume '.' as decimal point when followed by a digit (not `.0` index after ident, since `c` started with digit)
            if (i + 1 < n && src[i] == '.' && src[i + 1].isDigit()) {
                ++i;
                while (i < n && src[i].isDigit()) ++i;
            }
            if (i < n && (src[i] == 'e' || src[i] == 'E')) {
                ++i;
                if (i < n && (src[i] == '+' || src[i] == '-')) ++i;
                while (i < n && src[i].isDigit()) ++i;
            }
            bool ok = false;
            const double val = src.mid(start, i - start).toDouble(&ok);
            if (!ok || !std::isfinite(val)) {
                if (err) *err = QStringLiteral("Invalid numeric literal in expression");
                return false;
            }
            out->push_back({TokKind::Number, src.mid(start, i - start), val, false});
            continue;
        }
        if (c.isLetter() || c == '_' || c == '$') {
            const int start = i;
            ++i;
            while (i < n && (src[i].isLetterOrNumber() || src[i] == '_')) ++i;
            const QString word = src.mid(start, i - start);
            if (word == QStringLiteral("true")) out->push_back({TokKind::Bool, word, 1.0, true});
            else if (word == QStringLiteral("false")) out->push_back({TokKind::Bool, word, 0.0, false});
            else if (word == QStringLiteral("null")) out->push_back({TokKind::Null, word, 0.0, false});
            else out->push_back({TokKind::Ident, word, 0.0, false});
            continue;
        }
        auto two = [&](const char* pat, TokKind kind) -> bool {
            if (i + 1 < n && src[i] == QLatin1Char(pat[0]) && src[i + 1] == QLatin1Char(pat[1])) {
                out->push_back({kind, QString::fromLatin1(pat, 2), 0.0, false});
                i += 2;
                return true;
            }
            return false;
        };
        if (two("&&", TokKind::AndAnd) || two("||", TokKind::OrOr) ||
            two("==", TokKind::Eq) || two("!=", TokKind::Ne) ||
            two("<=", TokKind::Le) || two(">=", TokKind::Ge) ||
            two("<<", TokKind::Shl) || two(">>", TokKind::Shr)) continue;

        TokKind single = TokKind::End;
        switch (c.unicode()) {
        case '(': single = TokKind::LParen; break;
        case ')': single = TokKind::RParen; break;
        case '[': single = TokKind::LBracket; break;
        case ']': single = TokKind::RBracket; break;
        case ',': single = TokKind::Comma; break;
        case '.': single = TokKind::Dot; break;
        case '?': single = TokKind::Question; break;
        case ':': single = TokKind::Colon; break;
        case '+': single = TokKind::Plus; break;
        case '-': single = TokKind::Minus; break;
        case '*': single = TokKind::Star; break;
        case '/': single = TokKind::Slash; break;
        case '%': single = TokKind::Percent; break;
        case '&': single = TokKind::Amp; break;
        case '|': single = TokKind::Pipe; break;
        case '^': single = TokKind::Caret; break;
        case '~': single = TokKind::Tilde; break;
        case '!': single = TokKind::Bang; break;
        case '<': single = TokKind::Lt; break;
        case '>': single = TokKind::Gt; break;
        default:
            if (err) *err = QStringLiteral("Unexpected character in expression: ") + QString(c);
            return false;
        }
        out->push_back({single, QString(c), 0.0, false});
        ++i;
    }
    out->push_back({TokKind::End, {}, 0.0, false});
    return true;
}

struct Parser {
    const QVector<Token>& toks;
    const QJsonObject& vars;
    int pos = 0;
    QString error;

    const Token& peek() const { return toks[pos]; }
    Token take() { return toks[pos < toks.size() - 1 ? pos++ : pos]; }
    bool match(TokKind k) { if (peek().kind == k) { take(); return true; } return false; }

    bool toNum(const QJsonValue& v, double* out) {
        if (v.isDouble()) { *out = v.toDouble(); return std::isfinite(*out); }
        if (v.isBool()) { *out = v.toBool() ? 1.0 : 0.0; return true; }
        if (v.isString()) {
            bool ok = false;
            const double d = v.toString().trimmed().toDouble(&ok);
            if (ok && std::isfinite(d)) { *out = d; return true; }
        }
        error = QStringLiteral("Operand is not a valid finite number");
        return false;
    }

    QJsonValue parseExpr(int depth = 0) {
        if (!error.isEmpty()) return {};
        if (depth > 32) { error = QStringLiteral("Expression exceeds nesting depth limit"); return {}; }
        return parseTernary(depth);
    }

    QJsonValue parseTernary(int depth) {
        auto cond = parseOr(depth + 1);
        if (!error.isEmpty()) return {};
        if (match(TokKind::Question)) {
            const bool truth = isTruthValue(cond);
            auto whenTrue = parseExpr(depth + 1);
            if (!error.isEmpty()) return {};
            if (!match(TokKind::Colon)) { error = QStringLiteral("Expected ':' in ternary expression"); return {}; }
            auto whenFalse = parseExpr(depth + 1);
            if (!error.isEmpty()) return {};
            return truth ? whenTrue : whenFalse;
        }
        return cond;
    }

    QJsonValue parseOr(int depth) {
        auto left = parseAnd(depth + 1);
        while (error.isEmpty() && match(TokKind::OrOr)) {
            auto right = parseAnd(depth + 1);
            if (!error.isEmpty()) return {};
            left = isTruthValue(left) || isTruthValue(right);
        }
        return left;
    }

    QJsonValue parseAnd(int depth) {
        auto left = parseBitOr(depth + 1);
        while (error.isEmpty() && match(TokKind::AndAnd)) {
            auto right = parseBitOr(depth + 1);
            if (!error.isEmpty()) return {};
            left = isTruthValue(left) && isTruthValue(right);
        }
        return left;
    }

    QJsonValue parseBitOr(int depth) {
        auto left = parseBitXor(depth + 1);
        while (error.isEmpty() && match(TokKind::Pipe)) {
            auto right = parseBitXor(depth + 1);
            double a = 0, b = 0;
            if (!toNum(left, &a) || !toNum(right, &b)) return {};
            left = double(qint64(a) | qint64(b));
        }
        return left;
    }

    QJsonValue parseBitXor(int depth) {
        auto left = parseBitAnd(depth + 1);
        while (error.isEmpty() && match(TokKind::Caret)) {
            auto right = parseBitAnd(depth + 1);
            double a = 0, b = 0;
            if (!toNum(left, &a) || !toNum(right, &b)) return {};
            left = double(qint64(a) ^ qint64(b));
        }
        return left;
    }

    QJsonValue parseBitAnd(int depth) {
        auto left = parseEquality(depth + 1);
        while (error.isEmpty() && match(TokKind::Amp)) {
            auto right = parseEquality(depth + 1);
            double a = 0, b = 0;
            if (!toNum(left, &a) || !toNum(right, &b)) return {};
            left = double(qint64(a) & qint64(b));
        }
        return left;
    }

    QJsonValue parseEquality(int depth) {
        auto left = parseRelational(depth + 1);
        while (error.isEmpty() && (peek().kind == TokKind::Eq || peek().kind == TokKind::Ne)) {
            const auto op = take().kind;
            auto right = parseRelational(depth + 1);
            if (!error.isEmpty()) return {};
            bool eq = (left == right);
            if (!eq) {
                double a = 0, b = 0;
                const QString saved = error;
                if (toNum(left, &a) && toNum(right, &b)) eq = (a == b);
                else { error = saved; eq = (text(left) == text(right)); }
            }
            left = (op == TokKind::Eq) ? eq : !eq;
        }
        return left;
    }

    QJsonValue parseRelational(int depth) {
        auto left = parseShift(depth + 1);
        while (error.isEmpty() && (peek().kind == TokKind::Lt || peek().kind == TokKind::Le ||
                                   peek().kind == TokKind::Gt || peek().kind == TokKind::Ge)) {
            const auto op = take().kind;
            auto right = parseShift(depth + 1);
            if (!error.isEmpty()) return {};
            double a = 0, b = 0;
            if (!toNum(left, &a) || !toNum(right, &b)) return {};
            if (op == TokKind::Lt) left = (a < b);
            else if (op == TokKind::Le) left = (a <= b);
            else if (op == TokKind::Gt) left = (a > b);
            else left = (a >= b);
        }
        return left;
    }

    QJsonValue parseShift(int depth) {
        auto left = parseAdditive(depth + 1);
        while (error.isEmpty() && (peek().kind == TokKind::Shl || peek().kind == TokKind::Shr)) {
            const auto op = take().kind;
            auto right = parseAdditive(depth + 1);
            double a = 0, b = 0;
            if (!toNum(left, &a) || !toNum(right, &b)) return {};
            const int shift = int(b);
            if (shift < 0 || shift > 62) { error = QStringLiteral("Bit shift count must be 0..62"); return {}; }
            left = double(op == TokKind::Shl ? (qint64(a) << shift) : (qint64(a) >> shift));
        }
        return left;
    }

    QJsonValue parseAdditive(int depth) {
        auto left = parseMultiplicative(depth + 1);
        while (error.isEmpty() && (peek().kind == TokKind::Plus || peek().kind == TokKind::Minus)) {
            const auto op = take().kind;
            auto right = parseMultiplicative(depth + 1);
            if (!error.isEmpty()) return {};
            if (op == TokKind::Plus && (left.isString() || right.isString())) {
                // If either side is explicitly a string (and not both numbers), concatenate unless both parse cleanly?
                // Wait: in JS/expression DSLs, `"01 " + hex(x, 2)` should concatenate strings!
                // Whereas if left or right is a string variable holding "10" vs "prefix ", wait:
                // Only concatenate when at least one side cannot be numeric OR is a non-numeric string OR actually wait:
                // If someone writes `"prefix " + x`, `"prefix "` is a string so concatenate!
                // What if `loop.iteration` is number `1` and someone writes `count + 1` where `count` was stored as string `"3"`?
                // Let's check: if BOTH sides are QJsonValue::Double -> numeric add. If one side is String and the other is Double, if the string is NOT a pure number -> string concat; if BOTH are String -> string concat!
                if (left.isString() && right.isString()) {
                    const QString joined = left.toString() + right.toString();
                    if (joined.size() > 1024 * 1024) { error = QStringLiteral("Substituted text exceeds message limit"); return {}; }
                    left = joined;
                    continue;
                }
                bool aNum = false, bNum = false;
                const double a = text(left).trimmed().toDouble(&aNum);
                const double b = text(right).trimmed().toDouble(&bNum);
                if (aNum && bNum && std::isfinite(a) && std::isfinite(b) && !(left.isString() && left.toString().contains(' ')) && !(right.isString() && right.toString().contains(' '))) {
                    left = a + b;
                } else {
                    const QString joined = text(left) + text(right);
                    if (joined.size() > 1024 * 1024) { error = QStringLiteral("Substituted text exceeds message limit"); return {}; }
                    left = joined;
                }
                continue;
            }
            double a = 0, b = 0;
            if (!toNum(left, &a) || !toNum(right, &b)) return {};
            const double r = (op == TokKind::Plus) ? (a + b) : (a - b);
            if (!std::isfinite(r)) { error = QStringLiteral("Numeric overflow in expression"); return {}; }
            left = std::abs(r - std::round(r * 1e9) / 1e9) < 1e-12 ? std::round(r * 1e9) / 1e9 : r;
        }
        return left;
    }

    QJsonValue parseMultiplicative(int depth) {
        auto left = parseUnary(depth + 1);
        while (error.isEmpty() && (peek().kind == TokKind::Star || peek().kind == TokKind::Slash || peek().kind == TokKind::Percent)) {
            const auto op = take().kind;
            auto right = parseUnary(depth + 1);
            double a = 0, b = 0;
            if (!toNum(left, &a) || !toNum(right, &b)) return {};
            if ((op == TokKind::Slash || op == TokKind::Percent) && b == 0.0) {
                error = QStringLiteral("Division or modulo by zero in expression");
                return {};
            }
            double r = 0.0;
            if (op == TokKind::Star) r = a * b;
            else if (op == TokKind::Slash) r = a / b;
            else r = std::fmod(a, b);
            if (!std::isfinite(r)) { error = QStringLiteral("Numeric overflow in expression"); return {}; }
            left = std::abs(r - std::round(r * 1e9) / 1e9) < 1e-12 ? std::round(r * 1e9) / 1e9 : r;
        }
        return left;
    }

    QJsonValue parseUnary(int depth) {
        if (depth > 36) { error = QStringLiteral("Expression exceeds nesting depth limit"); return {}; }
        if (match(TokKind::Minus)) {
            auto v = parseUnary(depth + 1);
            double a = 0;
            if (!toNum(v, &a)) return {};
            return -a;
        }
        if (match(TokKind::Plus)) {
            auto v = parseUnary(depth + 1);
            double a = 0;
            if (!toNum(v, &a)) return {};
            return a;
        }
        if (match(TokKind::Bang)) {
            auto v = parseUnary(depth + 1);
            if (!error.isEmpty()) return {};
            return !isTruthValue(v);
        }
        if (match(TokKind::Tilde)) {
            auto v = parseUnary(depth + 1);
            double a = 0;
            if (!toNum(v, &a)) return {};
            return double(~qint64(a));
        }
        return parsePostfix(depth + 1);
    }

    QJsonValue stepField(QJsonValue current, const QString& key, const QString& pathForError) {
        if (current.isString()) {
            QJsonParseError pe;
            const auto doc = QJsonDocument::fromJson(current.toString().toUtf8(), &pe);
            if (pe.error == QJsonParseError::NoError) {
                current = doc.isObject() ? QJsonValue(doc.object()) : QJsonValue(doc.array());
            }
        }
        if (current.isObject() && current.toObject().contains(key)) {
            return current.toObject().value(key);
        }
        if (current.isArray()) {
            bool idxOk = false;
            const int idx = key.toInt(&idxOk);
            const auto arr = current.toArray();
            if (idxOk && idx >= 0 && idx < arr.size()) return arr[idx];
        }
        error = QStringLiteral("Missing substitution variable: ") + pathForError;
        return {};
    }

    QJsonValue callFunction(const QString& fn, const QVector<QJsonValue>& args) {
        auto needArgs = [&](int low, int high) -> bool {
            if (args.size() < low || args.size() > high) {
                error = QStringLiteral("Invalid argument count for function: ") + fn;
                return false;
            }
            return true;
        };
        if (fn == QStringLiteral("hex")) {
            if (!needArgs(1, 2)) return {};
            double v = 0, w = 2;
            if (!toNum(args[0], &v)) return {};
            if (args.size() == 2 && !toNum(args[1], &w)) return {};
            const int width = std::clamp(int(w), 1, 16);
            const quint64 u = static_cast<quint64>(qint64(v));
            return QString::number(u, 16).toUpper().rightJustified(width, QLatin1Char('0'));
        }
        if (fn == QStringLiteral("hexBytes") || fn == QStringLiteral("hexBytesLe")) {
            if (!needArgs(1, 2)) return {};
            double v = 0, cnt = 2;
            if (!toNum(args[0], &v)) return {};
            if (args.size() == 2 && !toNum(args[1], &cnt)) return {};
            const int bytes = std::clamp(int(cnt), 1, 8);
            const quint64 u = static_cast<quint64>(qint64(v));
            QStringList parts;
            for (int i = 0; i < bytes; ++i) {
                const int shift = (fn == QStringLiteral("hexBytesLe") ? i : (bytes - 1 - i)) * 8;
                parts.append(QString::number((u >> shift) & 0xFFu, 16).toUpper().rightJustified(2, QLatin1Char('0')));
            }
            return parts.join(QLatin1Char(' '));
        }
        if (fn == QStringLiteral("crc16")) {
            if (!needArgs(1, 1)) return {};
            QByteArray raw;
            QString why;
            if (!parseHexBytes(text(args[0]), &raw, &why)) { error = why; return {}; }
            const auto withCrc = appendChecksum(raw, QStringLiteral("ModbusCRC16"), &why);
            if (!why.isEmpty() || withCrc.size() < 2) { error = why; return {}; }
            return formatUpperHex(withCrc.right(2));
        }
        if (fn == QStringLiteral("len")) {
            if (!needArgs(1, 1)) return {};
            if (args[0].isArray()) return args[0].toArray().size();
            if (args[0].isObject()) return args[0].toObject().size();
            return text(args[0]).size();
        }
        if (fn == QStringLiteral("trim")) {
            if (!needArgs(1, 1)) return {};
            return text(args[0]).trimmed();
        }
        if (fn == QStringLiteral("upper")) {
            if (!needArgs(1, 1)) return {};
            return text(args[0]).toUpper();
        }
        if (fn == QStringLiteral("lower")) {
            if (!needArgs(1, 1)) return {};
            return text(args[0]).toLower();
        }
        if (fn == QStringLiteral("slice") || fn == QStringLiteral("substr")) {
            if (!needArgs(2, 3)) return {};
            double start = 0, count = -1;
            if (!toNum(args[1], &start)) return {};
            if (args.size() == 3 && !toNum(args[2], &count)) return {};
            if (args[0].isArray()) {
                const auto arr = args[0].toArray();
                const int s = std::clamp(int(start), 0, int(arr.size()));
                const int c = count < 0 ? int(arr.size()) - s : std::clamp(int(count), 0, int(arr.size()) - s);
                QJsonArray sub;
                for (int i = 0; i < c; ++i) sub.append(arr[s + i]);
                return sub;
            }
            const auto str = text(args[0]);
            const int s = std::clamp(int(start), 0, int(str.size()));
            return count < 0 ? str.mid(s) : str.mid(s, std::max(0, int(count)));
        }
        if (fn == QStringLiteral("int")) {
            if (!needArgs(1, 2)) return {};
            if (args.size() == 2) {
                double base = 10;
                if (!toNum(args[1], &base)) return {};
                bool ok = false;
                const qint64 parsed = text(args[0]).trimmed().toLongLong(&ok, std::clamp(int(base), 2, 36));
                if (!ok) { error = QStringLiteral("Cannot parse integer in int()"); return {}; }
                return double(parsed);
            }
            double v = 0;
            if (!toNum(args[0], &v)) return {};
            return double(qint64(v));
        }
        if (fn == QStringLiteral("float")) {
            if (!needArgs(1, 1)) return {};
            double v = 0;
            if (!toNum(args[0], &v)) return {};
            return v;
        }
        if (fn == QStringLiteral("str")) {
            if (!needArgs(1, 1)) return {};
            return text(args[0]);
        }
        if (fn == QStringLiteral("bool")) {
            if (!needArgs(1, 1)) return {};
            return isTruthValue(args[0]);
        }
        if (fn == QStringLiteral("abs")) {
            if (!needArgs(1, 1)) return {};
            double v = 0;
            if (!toNum(args[0], &v)) return {};
            return std::abs(v);
        }
        if (fn == QStringLiteral("round")) {
            if (!needArgs(1, 2)) return {};
            double v = 0, digits = 0;
            if (!toNum(args[0], &v)) return {};
            if (args.size() == 2 && !toNum(args[1], &digits)) return {};
            const double factor = std::pow(10.0, std::clamp(int(digits), 0, 9));
            return std::round(v * factor) / factor;
        }
        if (fn == QStringLiteral("min") || fn == QStringLiteral("max")) {
            if (!needArgs(2, 2)) return {};
            double a = 0, b = 0;
            if (!toNum(args[0], &a) || !toNum(args[1], &b)) return {};
            return fn == QStringLiteral("min") ? std::min(a, b) : std::max(a, b);
        }
        if (fn == QStringLiteral("nowMs")) {
            if (!needArgs(0, 0)) return {};
            return double(QDateTime::currentMSecsSinceEpoch());
        }
        if (fn == QStringLiteral("isoTime")) {
            if (!needArgs(0, 0)) return {};
            return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
        }
        if (fn == QStringLiteral("uuid")) {
            if (!needArgs(0, 0)) return {};
            return QUuid::createUuid().toString(QUuid::WithoutBraces);
        }
        if (fn == QStringLiteral("randomInt")) {
            if (!needArgs(2, 2)) return {};
            double low = 0, high = 100;
            if (!toNum(args[0], &low) || !toNum(args[1], &high)) return {};
            const qint64 lo = std::min(qint64(low), qint64(high));
            const qint64 hi = std::max(qint64(low), qint64(high));
            if (lo == hi) return double(lo);
            return double(QRandomGenerator::global()->bounded(lo, hi + 1));
        }
        error = QStringLiteral("Unsupported expression function: ") + fn;
        return {};
    }

    QJsonValue parsePostfix(int depth) {
        auto val = parsePrimary(depth + 1);
        while (error.isEmpty()) {
            if (match(TokKind::Dot)) {
                if (peek().kind == TokKind::Ident || peek().kind == TokKind::Number) {
                    const auto member = take().text;
                    val = stepField(val, member, member);
                } else {
                    error = QStringLiteral("Expected field name or index after '.'");
                    return {};
                }
            } else if (match(TokKind::LBracket)) {
                auto idxVal = parseExpr(depth + 1);
                if (!error.isEmpty()) return {};
                if (!match(TokKind::RBracket)) {
                    error = QStringLiteral("Expected closing ']' in subscript");
                    return {};
                }
                const auto key = idxVal.isDouble() ? QString::number(qint64(idxVal.toDouble())) : text(idxVal);
                val = stepField(val, key, key);
            } else {
                break;
            }
        }
        return val;
    }

    QJsonValue parsePrimary(int depth) {
        const auto t = peek();
        if (t.kind == TokKind::Number) { take(); return t.num; }
        if (t.kind == TokKind::String) { take(); return t.text; }
        if (t.kind == TokKind::Bool) { take(); return t.boolean; }
        if (t.kind == TokKind::Null) { take(); return QJsonValue(QJsonValue::Null); }
        if (match(TokKind::LParen)) {
            auto inner = parseExpr(depth + 1);
            if (!error.isEmpty()) return {};
            if (!match(TokKind::RParen)) {
                error = QStringLiteral("Expected closing ')' in expression");
                return {};
            }
            return inner;
        }
        if (t.kind == TokKind::Ident) {
            take();
            if (t.text == QStringLiteral("$")) {
                return vars;
            }
            if (match(TokKind::LParen)) {
                // Special form: exists(ident.path) or exists("ident.path")
                if (t.text == QStringLiteral("exists")) {
                    if (peek().kind == TokKind::String) {
                        const auto pathStr = take().text;
                        if (!match(TokKind::RParen)) { error = QStringLiteral("Expected ')' after exists()"); return {}; }
                        bool ok = false;
                        lookup(vars, pathStr, &ok);
                        return ok;
                    }
                    QString dotted;
                    if (peek().kind == TokKind::Ident) {
                        dotted = take().text;
                        while (match(TokKind::Dot) && (peek().kind == TokKind::Ident || peek().kind == TokKind::Number)) {
                            dotted += QLatin1Char('.') + take().text;
                        }
                    }
                    if (!match(TokKind::RParen)) { error = QStringLiteral("Expected ')' after exists()"); return {}; }
                    bool ok = false;
                    lookup(vars, dotted, &ok);
                    return ok;
                }
                QVector<QJsonValue> args;
                if (!match(TokKind::RParen)) {
                    while (true) {
                        if (args.size() >= 16) { error = QStringLiteral("Too many function arguments"); return {}; }
                        args.push_back(parseExpr(depth + 1));
                        if (!error.isEmpty()) return {};
                        if (match(TokKind::Comma)) continue;
                        if (match(TokKind::RParen)) break;
                        error = QStringLiteral("Expected ',' or ')' in function call");
                        return {};
                    }
                }
                return callFunction(t.text, args);
            }
            if (!vars.contains(t.text)) {
                error = QStringLiteral("Missing substitution variable: ") + t.text;
                return {};
            }
            return vars.value(t.text);
        }
        error = QStringLiteral("Invalid expression syntax");
        return {};
    }
};
} // namespace

QJsonValue evaluateExpression(const QString& expr, const QJsonObject& vars, QString* error) {
    if (error) error->clear();
    const QString trimmed = expr.trimmed();
    if (trimmed.isEmpty()) {
        if (error) *error = QStringLiteral("Expression cannot be empty");
        return {};
    }
    // Fast path: 100% compatible dotted path lookup (`a.b.0`, `$.token`, etc.),
    // except literal keywords true/false/null which evaluate as constants when used in expressions.
    if (trimmed != QStringLiteral("true") && trimmed != QStringLiteral("false") &&
        trimmed != QStringLiteral("null") && safePath(trimmed)) {
        bool ok = false;
        const auto found = lookup(vars, trimmed, &ok);
        if (!ok) {
            if (error) *error = QStringLiteral("Missing substitution variable: ") + trimmed;
            return {};
        }
        return found;
    }
    QVector<Token> toks;
    QString why;
    if (!tokenize(trimmed, &toks, &why)) {
        if (error) *error = why;
        return {};
    }
    Parser parser{toks, vars, 0, {}};
    const auto result = parser.parseExpr(0);
    if (parser.error.isEmpty() && parser.peek().kind != TokKind::End) {
        parser.error = QStringLiteral("Unexpected trailing token in expression: ") + parser.peek().text;
    }
    if (!parser.error.isEmpty()) {
        if (error) *error = parser.error;
        return {};
    }
    return result;
}

bool parseTransformAssignments(const QString& script, QVector<QPair<QString, QString>>* out, QString* error) {
    if (error) error->clear();
    if (!out) return false;
    out->clear();
    if (script.size() > 65536) {
        if (error) *error = QStringLiteral("Transform assignments exceed 64 KiB limit");
        return false;
    }
    static const QRegularExpression ident(QStringLiteral("^[A-Za-z_][A-Za-z0-9_]*$"));
    const auto lines = script.split('\n');
    if (lines.size() > 128) {
        if (error) *error = QStringLiteral("Transform supports at most 128 assignments per node");
        return false;
    }
    for (const auto& rawLine : lines) {
        const auto line = rawLine.trimmed();
        if (line.isEmpty() || line.startsWith('#') || line.startsWith(QStringLiteral("//"))) continue;
        int eqPos = -1;
        for (int i = 0; i < line.size(); ++i) {
            if (line[i] == '=') {
                const QChar prev = i > 0 ? line[i - 1] : QChar();
                const QChar next = i + 1 < line.size() ? line[i + 1] : QChar();
                if (prev != '=' && prev != '!' && prev != '<' && prev != '>' && next != '=') {
                    eqPos = i;
                    break;
                }
            }
        }
        if (eqPos <= 0) {
            if (error) *error = QStringLiteral("Transform line must be `variable = expression`");
            return false;
        }
        const QString lhs = line.left(eqPos).trimmed();
        const QString rhs = line.mid(eqPos + 1).trimmed();
        if (lhs.size() > 128 || !ident.match(lhs).hasMatch() || rhs.isEmpty()) {
            if (error) *error = QStringLiteral("Transform target must be a valid variable identifier");
            return false;
        }
        out->push_back({lhs, rhs});
    }
    if (out->isEmpty()) {
        if (error) *error = QStringLiteral("Transform node requires at least one assignment");
        return false;
    }
    return true;
}

} // namespace portbridge::workflowDetail
