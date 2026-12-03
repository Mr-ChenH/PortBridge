#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QRandomGenerator>
#include <QString>
#include <QStringList>
#include <QTcpServer>
#include <QTcpSocket>
#include <functional>

namespace portbridge {

// Local-only (127.0.0.1) Read-Only-First Controlled MCP / JSON-RPC 2.0 HTTP Bridge.
// Security & safety contracts:
// - Default OFF; user must explicitly enable.
// - Strictly binds to 127.0.0.1 (QHostAddress::LocalHost).
// - Every request MUST include `Authorization: Bearer <token>`.
// - Read-only tools (`list_sessions`, `read_recent_records`, `get_parsed_fields`) are safe queries.
// - Write tool (`send_payload`) is disabled by default (`allowWrite = false`) and requires explicit opt-in.
class LocalMcpBridge : public QObject {
public:
    struct Handlers {
        std::function<QJsonArray()> listSessions;
        std::function<QJsonArray(int limit)> readRecentRecords;
        std::function<QJsonArray()> getParsedFields;
        std::function<QJsonObject(const QString& payload, bool hex)> sendPayload;
    };

    explicit LocalMcpBridge(QObject* parent = nullptr)
        : QObject(parent), server_(new QTcpServer(this)) {
        regenerateToken();
        QObject::connect(server_, &QTcpServer::newConnection, this, [this] {
            while (auto* sock = server_->nextPendingConnection()) {
                handleConnection(sock);
            }
        });
    }

    ~LocalMcpBridge() override { stop(); }

    void setHandlers(Handlers h) { handlers_ = std::move(h); }
    void setAllowWriteTools(bool allow) { allowWrite_ = allow; }
    bool allowWriteTools() const { return allowWrite_; }
    void setOnAuditLog(std::function<void(const QString&)> cb) { onAuditLog_ = std::move(cb); }

    QString bearerToken() const { return token_; }
    QString regenerateToken() {
        QByteArray raw(24, '\0');
        for (int i = 0; i < raw.size(); ++i)
            raw[i] = static_cast<char>(QRandomGenerator::system()->generate() & 0xFF);
        token_ = QString::fromLatin1(raw.toHex());
        return token_;
    }

    bool start(std::uint16_t port = 0, QString* error = nullptr) {
        if (error) error->clear();
        if (server_->isListening()) return true;
        if (!server_->listen(QHostAddress::LocalHost, port)) {
            if (error) *error = QStringLiteral("本地 MCP 桥接启动失败：%1").arg(server_->errorString());
            return false;
        }
        appendAudit(QStringLiteral("START http://127.0.0.1:%1/mcp (只读=%2)")
            .arg(server_->serverPort()).arg(allowWrite_ ? QStringLiteral("否/允许写入") : QStringLiteral("是")));
        return true;
    }

    void stop() {
        if (server_->isListening()) {
            const auto p = server_->serverPort();
            server_->close();
            appendAudit(QStringLiteral("STOP 127.0.0.1:%1").arg(p));
        }
    }

    bool isListening() const { return server_->isListening(); }
    std::uint16_t serverPort() const { return server_->serverPort(); }
    QString endpointUrl() const {
        return server_->isListening()
            ? QStringLiteral("http://127.0.0.1:%1/mcp").arg(server_->serverPort())
            : QStringLiteral("未启动");
    }
    QStringList auditLog() const { return auditLog_; }

private:
    void appendAudit(const QString& line) {
        const QString entry = QStringLiteral("[%1] %2")
            .arg(QDateTime::currentDateTime().toString("hh:mm:ss"), line);
        auditLog_.push_back(entry);
        while (auditLog_.size() > 80) auditLog_.removeFirst();
        if (onAuditLog_) onAuditLog_(entry);
    }

    static void writeHttpResponse(QTcpSocket* sock, int statusCode, const char* statusText, const QByteArray& jsonBody) {
        QByteArray resp;
        resp.append("HTTP/1.1 ");
        resp.append(QByteArray::number(statusCode));
        resp.append(' ');
        resp.append(statusText);
        resp.append("\r\nContent-Type: application/json; charset=utf-8\r\n");
        resp.append("Connection: close\r\n");
        resp.append("Content-Length: ");
        resp.append(QByteArray::number(jsonBody.size()));
        resp.append("\r\n\r\n");
        resp.append(jsonBody);
        sock->write(resp);
        sock->flush();
        sock->disconnectFromHost();
    }

    void handleConnection(QTcpSocket* sock) {
        auto buf = std::make_shared<QByteArray>();
        QObject::connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
        QObject::connect(sock, &QTcpSocket::readyRead, sock, [this, sock, buf] {
            buf->append(sock->readAll());
            if (buf->size() > 256 * 1024) {
                writeHttpResponse(sock, 413, "Payload Too Large", R"({"error":"payload too large"})");
                return;
            }
            const int headerEnd = buf->indexOf("\r\n\r\n");
            if (headerEnd < 0) return;

            const QByteArray headerBytes = buf->left(headerEnd);
            const QList<QByteArray> lines = headerBytes.split('\n');
            if (lines.isEmpty()) {
                writeHttpResponse(sock, 400, "Bad Request", R"({"error":"empty request"})");
                return;
            }
            const QList<QByteArray> reqParts = lines[0].trimmed().split(' ');
            const QByteArray method = reqParts.size() >= 1 ? reqParts[0].toUpper() : QByteArray();
            const QByteArray path = reqParts.size() >= 2 ? reqParts[1] : QByteArray("/");

            int contentLength = 0;
            QString authHeader;
            for (int i = 1; i < lines.size(); ++i) {
                const QByteArray line = lines[i].trimmed();
                const int colon = line.indexOf(':');
                if (colon <= 0) continue;
                const QByteArray key = line.left(colon).trimmed().toLower();
                const QByteArray val = line.mid(colon + 1).trimmed();
                if (key == "content-length") contentLength = val.toInt();
                else if (key == "authorization") authHeader = QString::fromUtf8(val);
            }

            const int bodyStart = headerEnd + 4;
            if (buf->size() < bodyStart + contentLength) return; // Wait for full body
            const QByteArray body = buf->mid(bodyStart, contentLength);

            // Strict Bearer token check on ALL endpoints
            if (authHeader != QStringLiteral("Bearer ") + token_) {
                appendAudit(QStringLiteral("401 UNAUTHORIZED %1 %2").arg(QString::fromLatin1(method), QString::fromLatin1(path)));
                writeHttpResponse(sock, 401, "Unauthorized", R"({"error":"missing or invalid Bearer token"})");
                return;
            }

            if (method == "GET" && path == "/health") {
                QJsonObject health{
                    {"ok", true},
                    {"server", "PortBridge Local MCP Bridge"},
                    {"readOnly", !allowWrite_}
                };
                writeHttpResponse(sock, 200, "OK", QJsonDocument(health).toJson(QJsonDocument::Compact));
                return;
            }

            if (method != "POST" || (path != "/mcp" && path != "/")) {
                writeHttpResponse(sock, 404, "Not Found", R"({"error":"use POST /mcp or GET /health"})");
                return;
            }

            QJsonParseError pe;
            const auto doc = QJsonDocument::fromJson(body, &pe);
            if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
                writeHttpResponse(sock, 400, "Bad Request", R"({"jsonrpc":"2.0","error":{"code":-32700,"message":"Parse error"}})");
                return;
            }
            const QJsonObject resp = dispatchJsonRpc(doc.object());
            writeHttpResponse(sock, 200, "OK", QJsonDocument(resp).toJson(QJsonDocument::Compact));
        });
    }

    QJsonObject dispatchJsonRpc(const QJsonObject& req) {
        const QJsonValue id = req.value("id");
        const QString method = req.value("method").toString();
        const QJsonObject params = req.value("params").toObject();

        auto okResp = [&](const QJsonValue& result) {
            return QJsonObject{{"jsonrpc", "2.0"}, {"id", id}, {"result", result}};
        };
        auto errResp = [&](int code, const QString& msg) {
            return QJsonObject{{"jsonrpc", "2.0"}, {"id", id}, {"error", QJsonObject{{"code", code}, {"message", msg}}}};
        };

        appendAudit(QStringLiteral("RPC %1").arg(method));

        if (method == QStringLiteral("initialize")) {
            return okResp(QJsonObject{
                {"protocolVersion", "2024-11-05"},
                {"serverInfo", QJsonObject{{"name", "PortBridge"}, {"version", "2.0.0"}}},
                {"capabilities", QJsonObject{{"tools", QJsonObject{}}}}
            });
        }

        if (method == QStringLiteral("tools/list")) {
            QJsonArray tools;
            tools.append(QJsonObject{
                {"name", "list_sessions"},
                {"description", "List active PortBridge communication sessions, endpoints, and RX/TX byte counters (read-only)."},
                {"inputSchema", QJsonObject{{"type", "object"}, {"properties", QJsonObject{}}}}
            });
            tools.append(QJsonObject{
                {"name", "read_recent_records"},
                {"description", "Read recent received/transmitted communication records from the active workbench session (read-only)."},
                {"inputSchema", QJsonObject{
                    {"type", "object"},
                    {"properties", QJsonObject{{"limit", QJsonObject{{"type", "integer"}, {"default", 50}}}}}
                }}
            });
            tools.append(QJsonObject{
                {"name", "get_parsed_fields"},
                {"description", "Read latest protocol-decoded field values from the live analysis board (read-only)."},
                {"inputSchema", QJsonObject{{"type", "object"}, {"properties", QJsonObject{}}}}
            });
            if (allowWrite_) {
                tools.append(QJsonObject{
                    {"name", "send_payload"},
                    {"description", "Send a HEX or text payload on the active connected session (requires write tools enabled)."},
                    {"inputSchema", QJsonObject{
                        {"type", "object"},
                        {"properties", QJsonObject{
                            {"payload", QJsonObject{{"type", "string"}}},
                            {"hex", QJsonObject{{"type", "boolean"}, {"default", false}}}
                        }},
                        {"required", QJsonArray{"payload"}}
                    }}
                });
            }
            return okResp(QJsonObject{{"tools", tools}});
        }

        if (method == QStringLiteral("tools/call")) {
            const QString toolName = params.value("name").toString();
            const QJsonObject args = params.value("arguments").toObject();
            appendAudit(QStringLiteral("TOOL %1").arg(toolName));

            auto wrapText = [](const QJsonValue& v) {
                const QString text = v.isArray()
                    ? QString::fromUtf8(QJsonDocument(v.toArray()).toJson(QJsonDocument::Compact))
                    : QString::fromUtf8(QJsonDocument(v.toObject()).toJson(QJsonDocument::Compact));
                return QJsonObject{
                    {"content", QJsonArray{QJsonObject{{"type", "text"}, {"text", text}}}},
                    {"structuredContent", v}
                };
            };

            if (toolName == QStringLiteral("list_sessions")) {
                return okResp(wrapText(handlers_.listSessions ? handlers_.listSessions() : QJsonArray{}));
            }
            if (toolName == QStringLiteral("read_recent_records")) {
                const int limit = std::clamp(args.value("limit").toInt(50), 1, 200);
                return okResp(wrapText(handlers_.readRecentRecords ? handlers_.readRecentRecords(limit) : QJsonArray{}));
            }
            if (toolName == QStringLiteral("get_parsed_fields")) {
                return okResp(wrapText(handlers_.getParsedFields ? handlers_.getParsedFields() : QJsonArray{}));
            }
            if (toolName == QStringLiteral("send_payload")) {
                if (!allowWrite_) {
                    appendAudit(QStringLiteral("DENIED send_payload (read-only mode)"));
                    return errResp(-32001, QStringLiteral("写操作已禁用：本地 MCP 桥接当前处于只读保护模式。"));
                }
                const QString payload = args.value("payload").toString();
                const bool hex = args.value("hex").toBool(false);
                if (!handlers_.sendPayload) return errResp(-32603, QStringLiteral("发送处理器未就绪"));
                return okResp(wrapText(handlers_.sendPayload(payload, hex)));
            }
            return errResp(-32601, QStringLiteral("未知工具：%1").arg(toolName));
        }

        return errResp(-32601, QStringLiteral("不支持的方法：%1").arg(method));
    }

    QTcpServer* server_ = nullptr;
    QString token_;
    bool allowWrite_ = false;
    Handlers handlers_;
    QStringList auditLog_;
    std::function<void(const QString&)> onAuditLog_;
};

} // namespace portbridge
