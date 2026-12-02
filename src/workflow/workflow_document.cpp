#include "workflow_private.hpp"
#include "workflow_codec.hpp"
#include "workflow_expr.hpp"
#include "workflow_messages.hpp"
#include "../session/session_private.hpp"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QUuid>
#include <QUrl>
#include <algorithm>

namespace portbridge {
using namespace workflowDetail;

namespace {
bool isLoopController(const QString& type) {
    return type == QStringLiteral("loop") || type == QStringLiteral("forEach");
}

bool validHandleName(const QString& h) {
    if (h.isEmpty()) return true;
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9_\\-]{1,64}$"));
    return re.match(h).hasMatch();
}

QUrl sanitizeTemplatedUrl(QString rawUrl) {
    rawUrl = rawUrl.trimmed();
    static const QRegularExpression leadingBaseVar(QStringLiteral("^\\$\\{[^{}]+\\}"));
    static const QRegularExpression portVar(QStringLiteral(":\\$\\{[^{}]+\\}"));
    static const QRegularExpression anyVar(QStringLiteral("\\$\\{[^{}]+\\}"));
    rawUrl.replace(leadingBaseVar, QStringLiteral("http://placeholder:8080"));
    rawUrl.replace(portVar, QStringLiteral(":8080"));
    rawUrl.replace(anyVar, QStringLiteral("placeholder"));
    return QUrl(rawUrl);
}
} // namespace

QJsonObject workflowConnectionConfigToJson(const ConnectionConfig& c) {
    const QStringList kinds{"serial", "tcpClient", "tcpServer", "udp"};
    QJsonObject o{{"name", detail::text(c.name)}, {"kind", kinds.value(int(c.kind))}, {"localAddress", detail::text(c.localAddress)}, {"localPort", c.localPort}, {"remoteAddress", detail::text(c.remoteAddress)}, {"remotePort", c.remotePort}, {"serialPort", detail::text(c.serialPort)}, {"baudRate", c.baudRate}, {"dataBits", c.dataBits}, {"parity", detail::text(c.parity)}, {"stopBits", detail::text(c.stopBits)}, {"flowControl", detail::text(c.flowControl)}, {"receiveBufferBytes", double(c.receiveBufferBytes)}, {"sendBufferBytes", double(c.sendBufferBytes)}, {"sendQueueBytes", double(c.sendQueueBytes)}, {"connectTimeoutMs", c.connectTimeoutMs}, {"sequenceAnalysis", c.sequenceAnalysis}, {"sequenceOffset", double(c.sequenceOffset)}, {"sequenceBigEndian", c.sequenceBigEndian}, {"sequenceWindow", double(c.sequenceWindow)}};
    if (!c.framingMode.empty() && c.framingMode != "none") {
        o["framingMode"] = detail::text(c.framingMode);
        o["framingTimeoutMs"] = c.framingTimeoutMs;
        o["framingDelimiter"] = detail::text(c.framingDelimiter);
    }
    if (c.dtr) o["dtr"] = true;
    if (c.rts) o["rts"] = true;
    if (c.udpBroadcast) o["udpBroadcast"] = true;
    if (c.tcpKeepAlive) o["tcpKeepAlive"] = true;
    if (c.autoReconnect) { o["autoReconnect"] = true; o["reconnectIntervalMs"] = c.reconnectIntervalMs; }
    else if (c.reconnectIntervalMs != 3000) o["reconnectIntervalMs"] = c.reconnectIntervalMs;
    if (!c.multicastGroup.empty()) o["multicastGroup"] = detail::text(c.multicastGroup);
    return o;
}

bool workflowConnectionConfigFromJson(const QJsonObject& o, ConnectionConfig* out, QString* error) {
    if (error) error->clear();
    auto fail = [&](const QString& why) { if (error) *error = userMessage(why); return false; };
    if (!out || !boundedJson(o, 64 * 1024)) return fail("Invalid or oversized connection snapshot");
    ConnectionConfig c; const auto defaults = workflowConnectionConfigToJson(c);
    const QSet<QString> optionals{"framingMode", "framingTimeoutMs", "framingDelimiter", "dtr", "rts", "udpBroadcast", "tcpKeepAlive", "autoReconnect", "reconnectIntervalMs", "multicastGroup"};
    for (auto it = o.begin(); it != o.end(); ++it) if (!defaults.contains(it.key()) && !optionals.contains(it.key())) return fail("Unknown connection field: " + it.key());
    auto merged = defaults; for (auto it = o.begin(); it != o.end(); ++it) merged[it.key()] = it.value();
    const auto kind = merged["kind"].toString(); const QStringList kinds{"serial", "tcpClient", "tcpServer", "udp"};
    const auto index = kinds.indexOf(kind); if (index < 0) return fail("Unknown connection transport"); c.kind = TransportKind(index);
    for (const auto& key : {"name", "localAddress", "remoteAddress", "serialPort", "parity", "stopBits", "flowControl"}) if (!merged[key].isString() || merged[key].toString().size() > 4096) return fail("Invalid connection text field");
    for (const auto& key : {"localPort", "remotePort"}) if (!merged[key].isDouble() || !integer(merged[key], 0, 65535)) return fail("Invalid connection port");
    for (const auto& key : {"receiveBufferBytes", "sendBufferBytes", "sendQueueBytes"}) if (!merged[key].isDouble() || !integer(merged[key], 1, 1073741824)) return fail("Invalid connection capacity");
    for (const auto& key : {"baudRate", "dataBits", "connectTimeoutMs", "sequenceOffset", "sequenceWindow"}) if (!merged[key].isDouble()) return fail("Invalid connection serial/sequence settings");
    if (!integer(merged["baudRate"], 1, 4000000) || !integer(merged["dataBits"], 5, 8) || !integer(merged["connectTimeoutMs"], 1, 600000) || !integer(merged["sequenceOffset"], 0, 67108856) || !integer(merged["sequenceWindow"], 1, 1048576) || !merged["sequenceAnalysis"].isBool() || !merged["sequenceBigEndian"].isBool()) return fail("Invalid connection serial/sequence settings");
    if (o.contains("framingMode") && (!o["framingMode"].isString() || o["framingMode"].toString().size() > 64)) return fail("Invalid framing mode");
    if (o.contains("framingTimeoutMs") && (!o["framingTimeoutMs"].isDouble() || !integer(o["framingTimeoutMs"], 5, 5000))) return fail("Invalid framing timeout");
    if (o.contains("framingDelimiter") && (!o["framingDelimiter"].isString() || o["framingDelimiter"].toString().size() > 128)) return fail("Invalid framing delimiter");
    if (o.contains("reconnectIntervalMs") && (!o["reconnectIntervalMs"].isDouble() || !integer(o["reconnectIntervalMs"], 200, 60000))) return fail("Invalid reconnect interval");
    if (o.contains("multicastGroup") && (!o["multicastGroup"].isString() || o["multicastGroup"].toString().size() > 64)) return fail("Invalid multicast group");
    for (const auto& flag : {"dtr", "rts", "udpBroadcast", "tcpKeepAlive", "autoReconnect"}) if (o.contains(flag) && !o[flag].isBool()) return fail("Invalid connection flag");
    c.name = detail::utf8(merged["name"].toString()); c.localAddress = detail::utf8(merged["localAddress"].toString()); c.remoteAddress = detail::utf8(merged["remoteAddress"].toString()); c.serialPort = detail::utf8(merged["serialPort"].toString()); c.parity = detail::utf8(merged["parity"].toString()); c.stopBits = detail::utf8(merged["stopBits"].toString()); c.flowControl = detail::utf8(merged["flowControl"].toString());
    c.localPort = std::uint16_t(number(merged["localPort"], 0)); c.remotePort = std::uint16_t(number(merged["remotePort"], 0)); c.baudRate = number(merged["baudRate"], 0); c.dataBits = number(merged["dataBits"], 0); c.connectTimeoutMs = number(merged["connectTimeoutMs"], 0);
    c.receiveBufferBytes = size_t(merged["receiveBufferBytes"].toDouble()); c.sendBufferBytes = size_t(merged["sendBufferBytes"].toDouble()); c.sendQueueBytes = size_t(merged["sendQueueBytes"].toDouble()); c.sequenceAnalysis = merged["sequenceAnalysis"].toBool(); c.sequenceOffset = size_t(merged["sequenceOffset"].toDouble()); c.sequenceBigEndian = merged["sequenceBigEndian"].toBool(); c.sequenceWindow = size_t(merged["sequenceWindow"].toDouble());
    c.framingMode = o.contains("framingMode") ? detail::utf8(o["framingMode"].toString()) : "none";
    c.framingTimeoutMs = o.contains("framingTimeoutMs") ? number(o["framingTimeoutMs"], 20) : 20;
    c.framingDelimiter = o.contains("framingDelimiter") ? detail::utf8(o["framingDelimiter"].toString()) : "0D0A";
    c.dtr = o.value("dtr").toBool(false); c.rts = o.value("rts").toBool(false); c.udpBroadcast = o.value("udpBroadcast").toBool(false);
    c.tcpKeepAlive = o.value("tcpKeepAlive").toBool(false); c.autoReconnect = o.value("autoReconnect").toBool(false);
    c.reconnectIntervalMs = o.contains("reconnectIntervalMs") ? number(o["reconnectIntervalMs"], 3000) : 3000;
    c.multicastGroup = o.contains("multicastGroup") ? detail::utf8(o["multicastGroup"].toString()) : std::string();
    const auto why = detail::validateConfig(c); if (!why.isEmpty()) return fail(why); if (c.kind == TransportKind::Serial && c.serialPort.empty()) return fail("Serial port is required"); *out = c; return true;
}

QVector<WorkflowNodeDefinition> workflowNodeDefinitions() {
    auto def = [](QString type, QString name, QString group, QString protocol, QJsonObject defaults, QStringList outputs = {"success", "error"}) {
        return WorkflowNodeDefinition{type, name, group, protocol, name, outputs, defaults};
    };
    // Note: No node other than `ws` may contain "ws" (case-insensitive) in `name + " " + protocol`
    // so palette search for "WS" uniquely matches the WebSocket node.
    return {
        def("start", "开始", "流程控制", "START", {}, {"success"}),
        def("end", "结束", "流程控制", "END", {}, {}),
        def("delay", "延时", "流程控制", "DELAY", {{"duration", "1000"}}),
        def("branch", "条件分支", "流程控制", "IF", {{"variable", "status"}, {"expected", "ready"}, {"operator", "equals"}}, {"true", "false", "error"}),
        def("switch", "多路分支", "流程控制", "CASE", {{"source", "status"}, {"case1", "ok"}, {"case2", "busy"}, {"case3", "alarm"}}, {"case1", "case2", "case3", "default", "error"}),
        def("loop", "有限循环", "流程控制", "LOOP", {{"count", "3"}}, {"body", "done", "error"}),
        def("forEach", "数组遍历", "流程控制", "EACH", {{"source", "items"}, {"itemVariable", "item"}, {"indexVariable", "index"}}, {"body", "done", "error"}),
        def("raw", "使用连接方案", "通信与消息", "SESSION", {{"ownership", "borrow"}}),
        def("serialLines", "串口引脚控制", "通信与消息", "PIN", {{"dtr", "low"}, {"rts", "high"}, {"pulseMs", "100"}}),
        def("send", "发送数据", "通信与消息", "SEND", {{"format", "HEX"}, {"payload", "AA 55 01 00"}, {"resource", "raw"}}),
        def("sendWait", "发送并等待", "通信与消息", "WAIT", {{"format", "文本 / UTF-8"}, {"payload", "{\"action\":\"subscribe\",\"topic\":\"device.status\"}"}, {"match", "JSON 字段"}, {"path", "$.type"}, {"expected", "status"}, {"timeout", "5000"}, {"output", "message"}}),
        def("wait", "等待消息", "通信与消息", "RECEIVE", {{"match", "字节包含"}, {"expected", "ready"}, {"timeout", "5000"}, {"output", "message"}}),
        def("http", "HTTP 请求", "HTTP / WebSocket", "HTTP", {{"method", "POST"}, {"url", "http://127.0.0.1:8080/api/token"}, {"headers", "Content-Type: application/json"}, {"body", "{\"device\":\"bench-01\"}"}, {"connectTimeout", "3000"}, {"timeout", "10000"}, {"limit", "8"}, {"expectedStatus", "200"}, {"output", "httpResponse"}}),
        def("ws", "WebSocket 连接", "HTTP / WebSocket", "WS", {{"url", "ws://127.0.0.1:8081/events"}, {"headers", "Authorization: Bearer ${token}"}, {"subprotocol", ""}, {"timeout", "5000"}, {"limit", "8"}}),
        def("close", "关闭连接", "HTTP / WebSocket", "CLOSE", {{"code", "1000"}, {"reason", "流程完成"}}),
        def("extract", "提取 JSON 字段", "变量与验证", "JSON", {{"source", "httpResponse.body"}, {"path", "$.token"}, {"variable", "token"}}),
        def("binaryUnpack", "二进制解包", "变量与验证", "BIN", {{"source", "message"}, {"checksum", "none"}, {"fields", QJsonArray{QJsonObject{{"name", "tempC"}, {"offset", 3}, {"type", "uint16_be"}, {"scale", 0.1}, {"bias", 0.0}}}}}),
        def("regexExtract", "正则提取", "变量与验证", "REGEX", {{"source", "message.text"}, {"pattern", "Temp=([0-9.]+)C"}, {"variables", "tempC"}, {"valueType", "auto"}}),
        def("transform", "数据计算", "变量与验证", "CALC", {{"assignments", "regAddr = 40001 + index * 2\nscaled = rawValue * 0.1"}}),
        def("assert", "断言结果", "变量与验证", "ASSERT", {{"source", "message.device.state"}, {"expected", "ready"}, {"operator", "equals"}}),
        def("variable", "设置变量", "变量与验证", "VAR", {{"variable", "deviceId"}, {"value", "bench-01"}}),
        def("log", "步骤日志", "变量与验证", "LOG", {{"text", "设备响应已确认"}})
    };
}

QJsonObject WorkflowDocument::toJson() const {
    QJsonArray ns, es;
    for (const auto& n : nodes) ns.append(QJsonObject{{"id", n.id}, {"type", n.type}, {"title", n.title}, {"position", QJsonObject{{"x", n.position.x()}, {"y", n.position.y()}}}, {"parameters", n.parameters}});
    for (const auto& e : edges) es.append(QJsonObject{{"id", e.id}, {"from", e.from}, {"to", e.to}, {"port", e.port}});
    return {{"schemaVersion", 1}, {"workflowId", id}, {"name", name}, {"description", description}, {"nodes", ns}, {"edges", es}, {"variables", initialVariables}, {"limits", QJsonObject{{"maxSteps", limits.maxSteps}, {"maxDurationMs", limits.maxDurationMs}, {"maxMessageBytes", limits.maxMessageBytes}, {"observerQueueBytes", limits.observerQueueBytes}, {"maxVariableBytes", limits.maxVariableBytes}, {"maxLogEntries", limits.maxLogEntries}}}};
}

bool WorkflowDocument::fromJson(const QJsonObject& o, WorkflowDocument* out, QString* error) {
    if (error) error->clear();
    auto fail = [&](QString why) { if (error) *error = userMessage(why); return false; };
    if (!out || !boundedJson(o, 16 * 1024 * 1024)) return fail("Workflow exceeds JSON depth, entry or memory bounds");
    const QStringList root{"schemaVersion", "workflowId", "name", "description", "nodes", "edges", "variables", "limits"};
    for (auto it = o.begin(); it != o.end(); ++it) if (!root.contains(it.key())) return fail("Unsupported workflow field: " + it.key());
    if (!o["schemaVersion"].isDouble() || o["schemaVersion"].toDouble() != 1 || !o["nodes"].isArray() || !o["edges"].isArray() || !o["variables"].isObject() || !o["limits"].isObject()) return fail("Unsupported schema or invalid workflow fields");
    for (const auto& field : {"workflowId", "name", "description"}) if (!o[field].isString()) return fail("Invalid workflow metadata");
    if (o["nodes"].toArray().size() > 256 || o["edges"].toArray().size() > 512) return fail("Workflow exceeds 256 nodes or 512 edges");
    WorkflowDocument d; d.id = o["workflowId"].toString(); d.name = o["name"].toString(); d.description = o["description"].toString(); d.initialVariables = o["variables"].toObject();
    const auto l = o["limits"].toObject(); const auto defaults = d.toJson()["limits"].toObject();
    for (auto it = l.begin(); it != l.end(); ++it) if (!defaults.contains(it.key()) || !it.value().isDouble() || !integer(it.value(), 1, 67108864)) return fail("Invalid workflow limit: " + it.key());
    d.limits.maxSteps = number(l.value("maxSteps"), d.limits.maxSteps); d.limits.maxDurationMs = number(l.value("maxDurationMs"), d.limits.maxDurationMs); d.limits.maxMessageBytes = number(l.value("maxMessageBytes"), d.limits.maxMessageBytes); d.limits.observerQueueBytes = number(l.value("observerQueueBytes"), d.limits.observerQueueBytes); d.limits.maxVariableBytes = number(l.value("maxVariableBytes"), d.limits.maxVariableBytes); d.limits.maxLogEntries = number(l.value("maxLogEntries"), d.limits.maxLogEntries);
    for (const auto& item : o["nodes"].toArray()) {
        if (!item.isObject()) return fail("Node must be an object");
        const auto n = item.toObject();
        const QStringList fields{"id", "type", "title", "position", "parameters"}; for (auto it = n.begin(); it != n.end(); ++it) if (!fields.contains(it.key())) return fail("Unknown node field");
        if (!n["id"].isString() || !n["type"].isString() || !n["title"].isString() || !n["position"].isObject() || !n["parameters"].isObject()) return fail("Invalid node fields");
        const auto p = n["position"].toObject(); if (p.size() != 2 || !p["x"].isDouble() || !p["y"].isDouble() || !std::isfinite(p["x"].toDouble()) || !std::isfinite(p["y"].toDouble())) return fail("Invalid node position");
        d.nodes.append({n["id"].toString(), n["type"].toString(), n["title"].toString(), {p["x"].toDouble(), p["y"].toDouble()}, n["parameters"].toObject()});
    }
    for (const auto& item : o["edges"].toArray()) {
        if (!item.isObject()) return fail("Edge must be an object");
        const auto e = item.toObject();
        const QStringList fields{"id", "from", "to", "port"}; if (e.size() != 4) return fail("Invalid edge fields"); for (const auto& field : fields) if (!e[field].isString()) return fail("Invalid edge text");
        d.edges.append({e["id"].toString(), e["from"].toString(), e["to"].toString(), e["port"].toString()});
    }
    // Graph errors remain reviewable in the editor, but malformed/unknown schema
    // is rejected. Execution always requires validate() to pass.
    for (const auto& issue : d.validate()) if (issue.field == "type" || issue.field == "parameters" || issue.field == "limits") return fail(issue.message);
    *out = std::move(d); return true;
}

QVector<WorkflowIssue> WorkflowDocument::validate() const {
    QVector<WorkflowIssue> issues;
    auto issue = [&](QString id, QString field, QString message) {
        if (issues.size() < 1024) issues.append({id, field, userMessage(message)});
    };
    if (nodes.size() > 256 || edges.size() > 512) { issue({}, "limits", "Workflow exceeds 256 nodes or 512 edges"); return issues; }
    if (limits.maxSteps < 1 || limits.maxSteps > 100000 || limits.maxDurationMs < 1 || limits.maxDurationMs > 3600000 || limits.maxMessageBytes < 1 || limits.maxMessageBytes > 16 * 1024 * 1024 || limits.observerQueueBytes < 256 || limits.observerQueueBytes > 64 * 1024 * 1024 || limits.maxVariableBytes < 256 || limits.maxVariableBytes > 64 * 1024 * 1024 || limits.maxLogEntries < 1 || limits.maxLogEntries > 10000)
        issue({}, "limits", "Workflow limits out of supported bounds");
    if (!boundedJson(initialVariables, std::max(256, limits.maxVariableBytes)))
        issue({}, "variables", "Initial variables exceed bounds");

    QMap<QString, WorkflowNodeDefinition> defs;
    for (const auto& d : workflowNodeDefinitions()) defs[d.type] = d;
    QMap<QString, const WorkflowNode*> index;
    int starts = 0, ends = 0;
    QString start;
    const QStringList common{"resource", "output", "handle", "retryCount", "retryIntervalMs", "note"};
    const QMap<QString, QStringList> extras{
        {"raw", {"config", "profile", "ownership", "timeout"}},
        {"serialLines", {"dtr", "rts", "pulseMs"}},
        {"send", {"target", "clientId", "broadcast", "encoding", "eol", "checksum", "messageType"}},
        {"sendWait", {"target", "clientId", "broadcast", "encoding", "eol", "checksum", "messageType", "framing", "sourceFilter", "expectedFormat", "operator"}},
        {"wait", {"framing", "sourceFilter", "messageType", "expectedFormat", "path", "operator", "checksum"}},
        {"http", {"bodyMode", "verifyTls", "caFile", "followRedirects", "maxResponseBytes", "connectTimeoutMs", "timeoutMs"}},
        {"ws", {"verifyTls", "caFile", "maxMessageBytes", "timeoutMs"}},
        {"extract", {"encoding"}},
        {"binaryUnpack", {"flatten"}},
        {"regexExtract", {}},
        {"transform", {}},
        {"switch", {"case4"}},
        {"forEach", {}},
        {"assert", {"relation", "expression"}},
        {"branch", {"source", "relation", "expression"}},
        {"variable", {"valueType"}},
        {"end", {"success", "error"}}
    };
    const QStringList validChecksums{"none", "ModbusCRC16", "CRC16CCITT", "CRC32", "XOR", "Sum8"};
    static const QRegularExpression simpleIdent(QStringLiteral("^[A-Za-z_][A-Za-z0-9_]*$"));

    for (const auto& n : nodes) {
        if (n.id.isEmpty() || n.id.size() > 128 || index.contains(n.id)) issue(n.id, "id", "Node IDs must be unique and bounded");
        else index[n.id] = &n;
        if (!defs.contains(n.type)) { issue(n.id, "type", "Unsupported node type: " + n.type); continue; }
        if (n.title.size() > 256 || !std::isfinite(n.position.x()) || !std::isfinite(n.position.y()) || std::abs(n.position.x()) > 1000000 || std::abs(n.position.y()) > 1000000)
            issue(n.id, "title", "Node title/position exceeds bounds");
        if (n.type == "start") { ++starts; start = n.id; }
        if (n.type == "end") ++ends;

        const auto& p = n.parameters;
        if (!boundedJson(p, 16 * 1024 * 1024)) issue(n.id, "parameters", "Node parameters exceed bounds");
        if (p.contains("verifyTls") && !p["verifyTls"].isBool()) issue(n.id, "verifyTls", "TLS verification must be a boolean");
        if (p.contains("caFile") && (!p["caFile"].isString() || p["caFile"].toString().size() > 4096)) issue(n.id, "caFile", "CA file path must be bounded text");
        if (p.contains("note") && (!p["note"].isString() || p["note"].toString().size() > 4096)) issue(n.id, "note", "Node parameters exceed bounds");
        if (p.contains("handle") && !validHandleName(text(p["handle"]))) issue(n.id, "handle", "Invalid resource handle name");
        if ((p.contains("retryCount") && !integer(p["retryCount"], 0, 10)) ||
            (p.contains("retryIntervalMs") && !integer(p["retryIntervalMs"], 0, 60000))) {
            issue(n.id, "retryCount", "Retry count must be 0..10 and retry interval 0..60000 ms");
        }
        for (const auto& capacity : {"maxResponseBytes", "maxMessageBytes"})
            if (p.contains(capacity) && !integer(p[capacity], 1, limits.maxMessageBytes))
                issue(n.id, capacity, "Response or message capacity must fit the workflow limit");
        if (p.contains("resource") && !text(p["resource"]).isEmpty() && !QStringList{"raw", "ws"}.contains(text(p["resource"])))
            issue(n.id, "resource", "Resource must be raw or ws");

        auto allowed = defs[n.type].defaults.keys();
        allowed += common;
        allowed += extras.value(n.type);
        for (auto it = p.begin(); it != p.end(); ++it)
            if (!allowed.contains(it.key()))
                issue(n.id, "parameters", "Unknown parameter: " + it.key());

        Parameters merged = defs[n.type].defaults;
        for (auto it = p.begin(); it != p.end(); ++it) merged[it.key()] = it.value();

        for (const auto& k : {"duration", "timeout", "connectTimeout", "timeoutMs", "connectTimeoutMs", "count", "limit"}) {
            if (merged.contains(k) && !text(merged[k]).contains("${") &&
                !integer(merged[k], 1, QString(k) == "limit" ? 16 : QString(k) == "count" ? 100000 : 3600000)) {
                issue(n.id, k, "Time, count or capacity must be a bounded positive integer");
            }
        }

        const auto opRelation = text(merged.value("relation", merged.value("operator", "equals")));
        const bool exprRelation = (n.type == "assert" || n.type == "branch") && opRelation == "expression";
        for (const auto& k : {"source", "variable", "path", "output"}) {
            if (!merged.contains(k)) continue;
            if ((n.type == "forEach" || n.type == "switch") && QString(k) == "source") continue;
            if (exprRelation && (QString(k) == "source" || QString(k) == "variable")) continue;
            if (!safePath(merged[k].toString()))
                issue(n.id, k, "Only safe dotted field paths are supported");
        }

        if (n.type == "http" || n.type == "ws") {
            const auto total = merged.value("timeoutMs", merged.value("timeout", 10000));
            const auto connect = merged.value("connectTimeoutMs", merged.value("connectTimeout", total));
            if (!integer(total, 1, 60000) || !integer(connect, 1, 60000) || number(connect, -1) > number(total, -1))
                issue(n.id, "timeout", "Protocol timeout must be 1..60000 ms and connect timeout cannot exceed total timeout");
            if (!integer(merged.value("limit", 8), 1, 8))
                issue(n.id, "limit", "HTTP/WebSocket message capacity must be 1..8 MiB");
            for (const auto& capacity : {"maxResponseBytes", "maxMessageBytes"})
                if (merged.contains(capacity) && !integer(merged[capacity], 1, std::min(limits.maxMessageBytes, 8 * 1024 * 1024)))
                    issue(n.id, capacity, "HTTP/WebSocket message capacity must be 1..8 MiB");
        }
        if (n.type == "http" || n.type == "ws") {
            const auto u = sanitizeTemplatedUrl(merged["url"].toString());
            const auto schemes = n.type == "http" ? QStringList{"http", "https"} : QStringList{"ws", "wss"};
            if (!u.isValid() || !schemes.contains(u.scheme()) || u.host().isEmpty() || u.port(1) < 1 || !u.userInfo().isEmpty())
                issue(n.id, "url", "Invalid protocol URL or embedded credentials");
        }
        if (n.type == "http") {
            const auto status = text(merged["expectedStatus"]);
            if (status != "2xx" && status != "any" && status != "任意状态" && !status.isEmpty() && !integer(status, 100, 599))
                issue(n.id, "expectedStatus", "Expected HTTP status must be any, 2xx, or 100..599");
            if (!QStringList{"GET", "POST", "PUT", "PATCH", "DELETE", "HEAD", "OPTIONS"}.contains(text(merged["method"])))
                issue(n.id, "method", "Unsupported HTTP method");
        }
        if (n.type == "raw") {
            const auto ownership = text(merged["ownership"]);
            if (!QStringList{"borrow", "owned", "借用已有连接", "流程建立并释放"}.contains(ownership))
                issue(n.id, "ownership", "Choose borrowed or owned resource");
            if (ownership == "owned" || ownership == "流程建立并释放") {
                ConnectionConfig c; QString why;
                if (!p["config"].isObject() || !workflowConnectionConfigFromJson(p["config"].toObject(), &c, &why))
                    issue(n.id, "config", "Owned raw resource requires an explicit valid config snapshot: " + why);
            }
        }
        if (n.type == "serialLines") {
            const QStringList lineModes{"keep", "high", "low"};
            if (!lineModes.contains(text(merged["dtr"])) || !lineModes.contains(text(merged["rts"])))
                issue(n.id, "dtr", "Serial line state must be keep, high, or low");
            if (!integer(merged.value("pulseMs", 0), 0, 10000))
                issue(n.id, "pulseMs", "Serial pulse duration must be 0..10000 ms");
        }
        if (p.contains("target") && !text(p["target"]).isEmpty() && !text(p["target"]).contains("${")) {
            const auto u = QUrl("udp://" + text(p["target"]));
            if (!u.isValid() || u.host().isEmpty() || u.port() < 1 || u.port() > 65535 || !u.userInfo().isEmpty() || !u.path().isEmpty())
                issue(n.id, "target", "Target must be host:port (IPv6 in brackets)");
        }
        if (p.contains("framing")) {
            const Parameters f = p["framing"].toObject();
            const auto mode = f["mode"].toString();
            const QStringList keys{"mode", "delimiter", "delimiterFormat", "includeDelimiter", "length", "headerBytes", "offset", "byteOrder", "includesHeader", "idleMs"};
            for (auto it = f.begin(); it != f.end(); ++it)
                if (!keys.contains(it.key())) issue(n.id, "framing", "Unknown framing field");
            if (!p["framing"].isObject() || !QStringList{"delimiter", "fixed", "lengthHeader", "timeout"}.contains(mode))
                issue(n.id, "framing", "Choose delimiter, fixed, lengthHeader, or timeout stream framing");
            if (mode == "fixed" && !integer(f["length"], 1, limits.maxMessageBytes))
                issue(n.id, "framing", "Fixed frame length out of bounds");
            if (mode == "delimiter" && (text(f["delimiter"]).isEmpty() || text(f["delimiter"]).size() > 256))
                issue(n.id, "framing", "Delimiter must contain 1..256 characters");
            if (mode == "lengthHeader" && (!integer(f["headerBytes"], 1, 4) || !integer(f.value("offset", 0), 0, 64) || !QStringList{"big", "little"}.contains(text(f.value("byteOrder", "big")))))
                issue(n.id, "framing", "Length header settings invalid");
            if (mode == "timeout" && f.contains("idleMs") && !integer(f["idleMs"], 5, 5000))
                issue(n.id, "framing", "Idle timeout framing must be 5..5000 ms");
        }
        if (p.contains("sourceFilter")) {
            const auto f = p["sourceFilter"].toObject();
            for (auto it = f.begin(); it != f.end(); ++it)
                if (!QStringList{"address", "port", "clientId"}.contains(it.key()))
                    issue(n.id, "sourceFilter", "Unknown source filter field");
            if (!p["sourceFilter"].isObject() || (f.contains("port") && !integer(f["port"], 1, 65535)) || (f.contains("address") && (text(f["address"]).isEmpty() || text(f["address"]).size() > 253)))
                issue(n.id, "sourceFilter", "Invalid receive source filter");
        }
        if (n.type == "send" || n.type == "sendWait") {
            const auto format = text(merged["format"]);
            if (!QStringList{"HEX", "hex", "text", "UTF-8", "文本 / UTF-8", "GBK", "文本 / GBK", "ASCII", "文本 / ASCII", "Latin-1", "文本 / Latin-1", "binary", "二进制变量"}.contains(format))
                issue(n.id, "format", "Unsupported payload format");
            if ((format == "HEX" || format == "hex") && !text(merged["payload"]).contains("${")) {
                QString why;
                encodePayload(text(merged["payload"]), true, "UTF-8", "none", &why);
                if (!why.isEmpty()) issue(n.id, "payload", why);
            }
            if (p.contains("checksum") && !validChecksums.contains(text(p["checksum"])))
                issue(n.id, "checksum", "Unsupported checksum kind");
        }
        if (n.type == "wait" || n.type == "sendWait") {
            const auto matcher = text(merged["match"]);
            if (!QStringList{"json", "JSON 字段", "prefix", "字节前缀", "contains", "字节包含", "equals", "字节相等", "regex", "正则表达式", "checksum", "校验码通过", "any", "任意完整消息"}.contains(matcher))
                issue(n.id, "match", "Unsupported message matcher");
            if ((matcher == "regex" || matcher == "正则表达式") && !text(merged["expected"]).contains("${")) {
                const QString pat = text(merged["expected"]);
                QRegularExpression re(pat);
                if (pat.isEmpty() || !re.isValid())
                    issue(n.id, "expected", "Invalid regular expression pattern");
            }
            if (matcher == "checksum" || matcher == "校验码通过") {
                const QString ck = text(merged.value("checksum", merged.value("expected", "ModbusCRC16")));
                if (!ck.isEmpty() && !validChecksums.contains(ck))
                    issue(n.id, "checksum", "Unsupported checksum kind");
            }
        }
        if (n.type == "binaryUnpack") {
            QString why;
            if (!validateBinaryUnpackFields(merged["fields"], &why))
                issue(n.id, "fields", why);
            if (!validChecksums.contains(text(merged.value("checksum", "none"))))
                issue(n.id, "checksum", "Unsupported checksum kind");
            if (p.contains("flatten") && !p["flatten"].isBool())
                issue(n.id, "flatten", "Node parameters exceed bounds");
        }
        if (n.type == "regexExtract") {
            const QString pat = text(merged["pattern"]);
            if (pat.isEmpty() || pat.size() > 2048) {
                issue(n.id, "pattern", "Invalid regular expression pattern");
            } else if (!pat.contains("${")) {
                QRegularExpression re(pat);
                if (!re.isValid()) issue(n.id, "pattern", "Invalid regular expression: " + re.errorString());
            }
            const QString varsCsv = text(merged["variables"]);
            for (const auto& part : varsCsv.split(',', Qt::SkipEmptyParts)) {
                if (!simpleIdent.match(part.trimmed()).hasMatch())
                    issue(n.id, "variables", "Output variable must be a simple bounded identifier");
            }
            if (!QStringList{"auto", "string", "number"}.contains(text(merged.value("valueType", "auto"))))
                issue(n.id, "valueType", "Unsupported comparison relation");
        }
        if (n.type == "transform") {
            QVector<QPair<QString, QString>> parsed;
            QString why;
            if (!parseTransformAssignments(text(merged["assignments"]), &parsed, &why))
                issue(n.id, "assignments", why);
        }
        if (n.type == "forEach") {
            if (text(merged["source"]).trimmed().isEmpty())
                issue(n.id, "source", "ForEach source must resolve to an array or list of at most 10000 items");
            for (const auto& vk : {"itemVariable", "indexVariable"}) {
                if (!simpleIdent.match(text(merged[vk])).hasMatch())
                    issue(n.id, vk, "Output variable must be a simple bounded identifier");
            }
        }
        if (n.type == "switch") {
            if (text(merged["source"]).trimmed().isEmpty())
                issue(n.id, "source", "Only safe dotted field paths are supported");
        }
        if (n.type == "assert" || n.type == "branch") {
            if (!QStringList{"equals", "notEquals", "contains", "greater", "greaterOrEqual", "less", "lessOrEqual", "exists", "regex", "expression"}.contains(opRelation))
                issue(n.id, "operator", "Unsupported comparison relation");
            if (opRelation == "expression") {
                const QString expr = text(merged.value("expression", merged.value("expected")));
                if (expr.trimmed().isEmpty())
                    issue(n.id, "expression", "Invalid expression syntax");
            }
        }
    }

    if (starts != 1) issue({}, "nodes", "Exactly one start node is required");
    if (!ends) issue({}, "nodes", "An end node is required");
    QSet<QString> edgeIds, outlets;
    QMap<QString, QStringList> adjacency;
    for (const auto& e : edges) {
        if (e.id.isEmpty() || e.id.size() > 128 || edgeIds.contains(e.id)) issue(e.from, "edges", "Edge IDs must be unique and bounded");
        edgeIds.insert(e.id);
        if (!index.contains(e.from) || !index.contains(e.to)) { issue(e.from, "edges", "Edge endpoint does not exist"); continue; }
        if (index[e.to]->type == "start" || e.from == e.to || !defs.value(index[e.from]->type).outputs.contains(e.port))
            issue(e.from, "edges", "Invalid edge endpoint or output port");
        const auto outlet = e.from + "/" + e.port;
        if (outlets.contains(outlet)) issue(e.from, "edges", "A control output can have only one edge");
        outlets.insert(outlet);
        adjacency[e.from].append(e.to);
    }
    QSet<QString> reachable;
    std::function<void(QString)> walk = [&](QString id) {
        if (reachable.contains(id)) return;
        reachable.insert(id);
        for (const auto& to : adjacency.value(id)) walk(to);
    };
    if (starts == 1) walk(start);
    for (const auto& n : nodes) {
        if (!reachable.contains(n.id)) issue(n.id, "edges", "Node is unreachable from start");
        const auto needed = n.type == "branch" ? QStringList{"true", "false"}
                          : isLoopController(n.type) ? QStringList{"body", "done"}
                          : n.type == "switch" ? QStringList{"default"}
                          : n.type == "end" ? QStringList{}
                          : QStringList{"success"};
        for (const auto& port : needed)
            if (!outlets.contains(n.id + "/" + port))
                issue(n.id, "edges", "Missing control output: " + port);
    }
    // Removing loop/forEach controllers must make the graph acyclic.
    QMap<QString, int> colors;
    std::function<void(QString)> dfs = [&](QString id) {
        if (!index.contains(id) || isLoopController(index[id]->type)) return;
        if (colors[id] == 1) { issue(id, "edges", "Cycle must return through a bounded loop node"); return; }
        if (colors[id] == 2) return;
        colors[id] = 1;
        for (const auto& to : adjacency.value(id)) dfs(to);
        colors[id] = 2;
    };
    for (const auto& n : nodes) dfs(n.id);

    // Every cycle must traverse a body edge, not only touch a loop/forEach node.
    QMap<QString, QStringList> withoutBody;
    for (const auto& e : edges)
        if (index.contains(e.from) && !(isLoopController(index[e.from]->type) && e.port == "body"))
            withoutBody[e.from].append(e.to);
    colors.clear();
    std::function<void(QString)> finiteDfs = [&](QString id) {
        if (colors[id] == 1) { issue(id, "edges", "Loop done edge cannot form a cycle"); return; }
        if (colors[id] == 2) return;
        colors[id] = 1;
        for (const auto& to : withoutBody.value(id)) finiteDfs(to);
        colors[id] = 2;
    };
    for (const auto& n : nodes) finiteDfs(n.id);

    for (const auto& n : nodes) {
        if (!isLoopController(n.type)) continue;
        QString body;
        for (const auto& e : edges) if (e.from == n.id && e.port == "body") body = e.to;
        QSet<QString> visited;
        std::function<bool(QString)> returns = [&](QString id) {
            if (id == n.id) return true;
            if (visited.contains(id)) return false;
            visited.insert(id);
            for (const auto& to : adjacency.value(id)) if (returns(to)) return true;
            return false;
        };
        if (!body.isEmpty() && !returns(body))
            issue(n.id, "edges", "Loop body must return to its loop controller");
    }
    return issues;
}

void autoLayoutWorkflow(WorkflowDocument* document, bool horizontal) {
    if (!document || document->nodes.isEmpty()) return;
    QMap<QString, int> nodeIdx;
    for (int i = 0; i < document->nodes.size(); ++i)
        nodeIdx[document->nodes[i].id] = i;

    QString startId;
    for (const auto& n : document->nodes)
        if (n.type == QStringLiteral("start")) { startId = n.id; break; }
    if (startId.isEmpty()) startId = document->nodes.first().id;

    // Break loop-return back-edges via BFS tree discovery so ranks stay strictly acyclic.
    QMap<QString, int> bfsDepth;
    QStringList queue{startId};
    bfsDepth[startId] = 0;
    for (int head = 0; head < queue.size(); ++head) {
        const QString u = queue[head];
        for (const auto& e : document->edges) {
            if (e.from == u && nodeIdx.contains(e.to) && !bfsDepth.contains(e.to)) {
                bfsDepth[e.to] = bfsDepth[u] + 1;
                queue.append(e.to);
            }
        }
    }

    QMap<QString, int> layer = bfsDepth;
    const int maxPasses = document->nodes.size() + 2;
    for (int pass = 0; pass < maxPasses; ++pass) {
        bool changed = false;
        for (const auto& e : document->edges) {
            if (!nodeIdx.contains(e.from) || !nodeIdx.contains(e.to)) continue;
            // Ignore back-edges returning into an ancestor loop/forEach controller
            if (isLoopController(document->nodes[nodeIdx[e.to]].type) &&
                bfsDepth.value(e.from, 0) >= bfsDepth.value(e.to, 0)) {
                continue;
            }
            if (bfsDepth.value(e.from, 0) > bfsDepth.value(e.to, 0) &&
                isLoopController(document->nodes[nodeIdx[e.from]].type) == false) {
                continue;
            }
            const int candidate = layer.value(e.from, 0) + 1;
            if (candidate > layer.value(e.to, 0) && candidate <= document->nodes.size()) {
                layer[e.to] = candidate;
                changed = true;
            }
        }
        if (!changed) break;
    }

    int maxLayer = 0;
    for (auto it = layer.cbegin(); it != layer.cend(); ++it)
        maxLayer = std::max(maxLayer, it.value());

    QMap<int, QStringList> buckets;
    QStringList orphans;
    for (const auto& n : document->nodes) {
        if (layer.contains(n.id)) buckets[layer[n.id]].append(n.id);
        else orphans.append(n.id);
    }

    auto portWeight = [](const QString& port) -> double {
        if (port == QStringLiteral("success") || port == QStringLiteral("true") || port == QStringLiteral("case1") || port == QStringLiteral("body")) return 0.0;
        if (port == QStringLiteral("case2")) return 0.3;
        if (port == QStringLiteral("false") || port == QStringLiteral("case3") || port == QStringLiteral("done")) return 0.6;
        if (port == QStringLiteral("default")) return 0.8;
        return 1.2; // error
    };

    QMap<QString, double> orderPos;
    for (int l = 0; l <= maxLayer; ++l) {
        auto& list = buckets[l];
        if (l > 0 && list.size() > 1) {
            std::stable_sort(list.begin(), list.end(), [&](const QString& a, const QString& b) {
                auto bary = [&](const QString& target) -> double {
                    double sum = 0.0; int cnt = 0;
                    for (const auto& e : document->edges) {
                        if (e.to == target && orderPos.contains(e.from)) {
                            sum += orderPos[e.from] + portWeight(e.port);
                            ++cnt;
                        }
                    }
                    return cnt ? (sum / cnt) : 999.0;
                };
                return bary(a) < bary(b);
            });
        }
        for (int i = 0; i < list.size(); ++i)
            orderPos[list[i]] = double(i);
    }

    const double stepPrimary = horizontal ? 304.0 : 210.0;
    const double stepSecondary = horizontal ? 206.0 : 292.0;
    int tallestBucket = 1;
    for (const auto& list : buckets) tallestBucket = std::max(tallestBucket, int(list.size()));

    for (int l = 0; l <= maxLayer; ++l) {
        const auto& list = buckets[l];
        const double offset = (tallestBucket - list.size()) * stepSecondary * 0.5;
        for (int i = 0; i < list.size(); ++i) {
            auto& node = document->nodes[nodeIdx[list[i]]];
            const double p = 44.0 + l * stepPrimary;
            const double s = 84.0 + offset + i * stepSecondary;
            node.position = horizontal ? QPointF(p, s) : QPointF(s, p);
        }
    }
    const double orphanY = 84.0 + tallestBucket * stepSecondary + 40.0;
    for (int i = 0; i < orphans.size(); ++i) {
        document->nodes[nodeIdx[orphans[i]]].position = QPointF(44.0 + i * 292.0, orphanY);
    }
}

QString workflowLibraryDirectory() {
    const QString dir = detail::storageDirectory() + QStringLiteral("/workflows");
    QDir().mkpath(dir);
    return dir;
}

QVector<SavedWorkflowInfo> listSavedWorkflows() {
    QVector<SavedWorkflowInfo> list;
    QDir dir(workflowLibraryDirectory());
    const auto entries = dir.entryInfoList({QStringLiteral("*.pbflow.json")}, QDir::Files, QDir::Time);
    for (const auto& info : entries) {
        if (info.size() > 16 * 1024 * 1024) continue;
        QFile f(info.absoluteFilePath());
        if (!f.open(QIODevice::ReadOnly)) continue;
        QJsonParseError pe;
        const auto json = QJsonDocument::fromJson(f.readAll(), &pe);
        if (pe.error != QJsonParseError::NoError || !json.isObject()) continue;
        const auto obj = json.object();
        SavedWorkflowInfo item;
        item.fileName = info.fileName();
        item.path = info.absoluteFilePath();
        item.id = obj.value(QStringLiteral("workflowId")).toString();
        item.name = obj.value(QStringLiteral("name")).toString(info.completeBaseName());
        item.description = obj.value(QStringLiteral("description")).toString();
        item.nodeCount = obj.value(QStringLiteral("nodes")).toArray().size();
        item.modifiedMs = info.lastModified().toMSecsSinceEpoch();
        list.push_back(std::move(item));
    }
    return list;
}

QVector<WorkflowTemplateInfo> workflowTemplates() {
    return {
        {"modbus_rtu", QStringLiteral("Modbus RTU 温湿度轮询与阈值断言"), QStringLiteral("03H 读保持寄存器 → 自动追加 CRC16 → 20ms 空闲合包 → int16/uint16 缩放解包 → 复合范围断言"), QStringLiteral("工控 Modbus")},
        {"modbus_write_verify", QStringLiteral("Modbus RTU 写寄存器与回读闭环校验"), QStringLiteral("06H 写入设定值 → 延时稳定 → 03H 回读该寄存器 → 解包断言写入值生效"), QStringLiteral("工控 Modbus")},
        {"mcu_hil", QStringLiteral("MCU 硬件复位与启动固件自检 (HIL)"), QStringLiteral("DTR/RTS 100ms 硬件复位脉冲 → 等待 Boot 横幅 → 查询版本 → 正则提取固件号"), QStringLiteral("嵌入式与 MCU")},
        {"uart_gbk_cli", QStringLiteral("中文串口设备 GBK 指令与多路状态分发"), QStringLiteral("GBK 编码下发中文查询指令 → GBK 响应匹配 → 正则提取状态码与电压 → Switch 分流"), QStringLiteral("嵌入式与 MCU")},
        {"at_init", QStringLiteral("4G / Wi-Fi 模组 AT 初始化与驻网体检"), QStringLiteral("AT 握手重试 → SIM 卡 CPIN 检查 → AT+CSQ 信号强度正则提取 → 达标判定分支"), QStringLiteral("AT 通信模组")},
        {"serial_http_hil", QStringLiteral("串口遥测注入 + HTTP 云端落库交叉验证"), QStringLiteral("命名串口句柄上报传感器帧 → 网关转发等待 → HTTP 无状态查询接口 → 端云一致性断言"), QStringLiteral("跨协议联调")},
        {"dual_port_loopback", QStringLiteral("双端口对发透传完整性产测 (A口 → B口)"), QStringLiteral("多资源池同时绑定 tab1 与 tab2 → 发送带 CRC32 帧 → 对端接收并校验零丢字节"), QStringLiteral("跨协议联调")},
        {"login", QStringLiteral("设备登录鉴权与 WebSocket 订阅"), QStringLiteral("HTTP 获取凭据 → 提取 JSON Token → WebSocket 握手订阅 → 断言业务响应"), QStringLiteral("跨协议联调")},
        {"udp", QStringLiteral("UDP 指令响应校验"), QStringLiteral("绑定连接方案 → HEX 报文收发匹配前缀 → 校验报文长度"), QStringLiteral("网络协议")},
        {"tcp_header_unpack", QStringLiteral("TCP 长度头拆包与多字段二进制解包"), QStringLiteral("TCP lengthHeader 2字节大端拆粘包 → 解包状态字与 float 电压 → 范围校验"), QStringLiteral("网络协议")},
        {"foreach_patrol", QStringLiteral("多从站 / 多寄存器批量遍历巡检"), QStringLiteral("初始变量配置从站数组 → ForEach 遍历 → 动态拼装各站请求帧与 CRC → 汇总巡检记录"), QStringLiteral("批量自动化")},
        {"blank", QStringLiteral("空白自定义流程"), QStringLiteral("从零组合多协议通信、字节解包、表达式计算与控制流步骤"), QStringLiteral("基础")}
    };
}

WorkflowDocument WorkflowDocument::templateDocument(const QString& key) {
    QMap<QString, WorkflowNodeDefinition> defs;
    for (const auto& def : workflowNodeDefinitions()) defs[def.type] = def;

    // Preserve byte-for-byte compatibility for existing canonical templates ("login", "udp", "blank")
    if (key == "login" || key == "udp" || key == "blank" || key.isEmpty()) {
        WorkflowDocument d;
        d.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        d.name = key == "login" ? QStringLiteral("设备登录与订阅") : key == "udp" ? QStringLiteral("UDP 指令响应") : QStringLiteral("未命名流程");
        const QStringList types = key == "login" ? QStringList{"start", "http", "extract", "ws", "sendWait", "assert", "close", "end"}
                                : key == "udp" ? QStringList{"start", "raw", "sendWait", "assert", "end"}
                                : QStringList{"start", "end"};
        for (int i = 0; i < types.size(); ++i) {
            const auto def = defs[types[i]];
            d.nodes.append({QString("n%1").arg(i + 1), def.type, def.name, QPointF(40 + (i % 4) * 280, 80 + (i / 4) * 240), def.defaults});
            if (i) d.edges.append({QString("e%1").arg(i), d.nodes[i - 1].id, d.nodes[i].id, "success"});
        }
        if (key == "udp") {
            d.nodes[2].parameters = {{"resource", "raw"}, {"format", "HEX"}, {"payload", "AA 55 01 00"}, {"match", "字节前缀"}, {"expectedFormat", "HEX"}, {"expected", "AA 55"}, {"timeout", "3000"}};
            d.nodes[3].parameters = {{"source", "message.length"}, {"expected", "8"}};
        }
        if (key == "login") d.nodes[4].parameters["resource"] = "ws";
        return d;
    }

    WorkflowDocument d;
    d.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    auto addNode = [&](const QString& id, const QString& type, const QString& title, const QJsonObject& overrides = {}) {
        auto params = defs[type].defaults;
        for (auto it = overrides.begin(); it != overrides.end(); ++it) params[it.key()] = it.value();
        d.nodes.append({id, type, title, {}, params});
    };
    int edgeSeq = 0;
    auto link = [&](const QString& from, const QString& to, const QString& port = QStringLiteral("success")) {
        d.edges.append({QString("e%1").arg(++edgeSeq), from, to, port});
    };

    if (key == "modbus_rtu") {
        d.name = QStringLiteral("Modbus RTU 传感器轮询与阈值断言");
        d.description = QStringLiteral("借用串口主站会话，自动追加 ModbusCRC16 读取保持寄存器，按 20 ms 空闲超时合包后解包温湿度并断言范围。");
        d.initialVariables = {{"slaveId", 1}, {"minTempC", 10.0}, {"maxTempC", 45.0}};
        addNode("n1", "start", QStringLiteral("开始"));
        addNode("n2", "raw", QStringLiteral("绑定 Modbus 串口"), {{"handle", "modbus_uart"}, {"ownership", "borrow"}});
        addNode("n3", "sendWait", QStringLiteral("读温湿度寄存器 (03H)"), {
            {"handle", "modbus_uart"}, {"resource", "raw"}, {"format", "HEX"},
            {"payload", "${hex(slaveId, 2)} 03 00 00 00 02"}, {"checksum", "ModbusCRC16"},
            {"match", "校验码通过"}, {"expected", "ModbusCRC16"}, {"timeout", "1500"},
            {"output", "rtuReply"}, {"retryCount", 2}, {"retryIntervalMs", 200},
            {"framing", QJsonObject{{"mode", "timeout"}, {"idleMs", 20}}}
        });
        addNode("n4", "binaryUnpack", QStringLiteral("解包温度与湿度"), {
            {"source", "rtuReply"}, {"checksum", "ModbusCRC16"},
            {"fields", QJsonArray{
                QJsonObject{{"name", "tempC"}, {"offset", 3}, {"type", "int16_be"}, {"scale", 0.1}, {"bias", 0.0}},
                QJsonObject{{"name", "humidityPct"}, {"offset", 5}, {"type", "uint16_be"}, {"scale", 0.1}, {"bias", 0.0}}
            }}
        });
        addNode("n5", "assert", QStringLiteral("断言温湿度合理范围"), {
            {"operator", "expression"},
            {"expression", "tempC >= minTempC && tempC <= maxTempC && humidityPct >= 0 && humidityPct <= 100"}
        });
        addNode("n6", "log", QStringLiteral("输出采集结果"), {{"text", "从站 #${slaveId} 温度=${tempC}°C 湿度=${humidityPct}%RH"}});
        addNode("n7", "end", QStringLiteral("完成"));
        link("n1", "n2"); link("n2", "n3"); link("n3", "n4"); link("n4", "n5"); link("n5", "n6"); link("n6", "n7");
        autoLayoutWorkflow(&d, true);
        return d;
    }

    if (key == "mcu_hil") {
        d.name = QStringLiteral("MCU 硬件复位与启动自检 (HIL)");
        d.description = QStringLiteral("通过 DTR/RTS 100ms 脉冲自动硬件复位 MCU，等待串口启动横幅并查询提取固件版本。");
        addNode("n1", "start", QStringLiteral("开始"));
        addNode("n2", "raw", QStringLiteral("绑定 MCU 调试串口"), {{"handle", "mcu"}, {"ownership", "borrow"}});
        addNode("n3", "serialLines", QStringLiteral("RTS 脉冲硬件复位"), {{"handle", "mcu"}, {"dtr", "low"}, {"rts", "high"}, {"pulseMs", "100"}});
        addNode("n4", "wait", QStringLiteral("等待 Boot OK"), {
            {"handle", "mcu"}, {"resource", "raw"}, {"match", "字节包含"}, {"expected", "Boot OK"},
            {"timeout", "3000"}, {"output", "bootBanner"},
            {"framing", QJsonObject{{"mode", "delimiter"}, {"delimiter", "0A"}, {"delimiterFormat", "HEX"}}}
        });
        addNode("n5", "sendWait", QStringLiteral("查询固件版本"), {
            {"handle", "mcu"}, {"resource", "raw"}, {"format", "文本 / UTF-8"}, {"payload", "ver"}, {"eol", "CRLF"},
            {"match", "正则表达式"}, {"expected", "FW:v([0-9]+\\.[0-9]+\\.[0-9]+)"}, {"timeout", "1500"}, {"output", "verReply"},
            {"framing", QJsonObject{{"mode", "delimiter"}, {"delimiter", "0A"}, {"delimiterFormat", "HEX"}}}
        });
        addNode("n6", "regexExtract", QStringLiteral("提取版本号"), {
            {"source", "verReply.text"}, {"pattern", "FW:v([0-9]+\\.[0-9]+\\.[0-9]+)"}, {"variables", "fwVersion"}, {"valueType", "string"}
        });
        addNode("n7", "log", QStringLiteral("记录自检结论"), {{"text", "MCU 复位自检成功，当前固件版本 v${fwVersion}"}});
        addNode("n8", "end", QStringLiteral("完成"));
        link("n1", "n2"); link("n2", "n3"); link("n3", "n4"); link("n4", "n5"); link("n5", "n6"); link("n6", "n7"); link("n7", "n8");
        autoLayoutWorkflow(&d, true);
        return d;
    }

    if (key == "at_init") {
        d.name = QStringLiteral("4G / Wi-Fi 模组 AT 指令初始化");
        d.description = QStringLiteral("带自动重试的 AT 握手、SIM 卡在位确认与信号质量 CSQ 提取判定。");
        d.initialVariables = {{"minRssi", 10}};
        addNode("n1", "start", QStringLiteral("开始"));
        addNode("n2", "raw", QStringLiteral("绑定模组串口"), {{"handle", "modem"}, {"ownership", "borrow"}});
        addNode("n3", "sendWait", QStringLiteral("AT 握手探测"), {
            {"handle", "modem"}, {"resource", "raw"}, {"format", "文本 / ASCII"}, {"payload", "AT"}, {"eol", "CRLF"},
            {"match", "字节包含"}, {"expected", "OK"}, {"timeout", "1000"}, {"retryCount", 3}, {"retryIntervalMs", 300},
            {"framing", QJsonObject{{"mode", "timeout"}, {"idleMs", 30}}}
        });
        addNode("n4", "sendWait", QStringLiteral("检查 SIM 卡状态"), {
            {"handle", "modem"}, {"resource", "raw"}, {"format", "文本 / ASCII"}, {"payload", "AT+CPIN?"}, {"eol", "CRLF"},
            {"match", "字节包含"}, {"expected", "READY"}, {"timeout", "1500"},
            {"framing", QJsonObject{{"mode", "timeout"}, {"idleMs", 30}}}
        });
        addNode("n5", "sendWait", QStringLiteral("查询信号质量 AT+CSQ"), {
            {"handle", "modem"}, {"resource", "raw"}, {"format", "文本 / ASCII"}, {"payload", "AT+CSQ"}, {"eol", "CRLF"},
            {"match", "正则表达式"}, {"expected", "\\+CSQ:\\s*(\\d+),(\\d+)"}, {"timeout", "1500"}, {"output", "csqMsg"},
            {"framing", QJsonObject{{"mode", "timeout"}, {"idleMs", 30}}}
        });
        addNode("n6", "regexExtract", QStringLiteral("提取 RSSI 与误码率"), {
            {"source", "csqMsg.text"}, {"pattern", "\\+CSQ:\\s*(\\d+),(\\d+)"}, {"variables", "rssi,ber"}, {"valueType", "number"}
        });
        addNode("n7", "branch", QStringLiteral("信号强度达标？"), {
            {"operator", "expression"}, {"expression", "rssi >= minRssi && rssi != 99"}
        });
        addNode("n8", "log", QStringLiteral("信号良好"), {{"text", "模组就绪：RSSI=${rssi}, BER=${ber}"}});
        addNode("n9", "end", QStringLiteral("初始化成功"));
        addNode("n10", "end", QStringLiteral("信号弱告警"), {{"success", false}, {"error", "模组信号过弱或未知 (RSSI=${rssi})"}});
        link("n1", "n2"); link("n2", "n3"); link("n3", "n4"); link("n4", "n5"); link("n5", "n6"); link("n6", "n7");
        link("n7", "n8", "true"); link("n8", "n9"); link("n7", "n10", "false");
        autoLayoutWorkflow(&d, true);
        return d;
    }

    if (key == "serial_http_hil") {
        d.name = QStringLiteral("串口遥测上报 + HTTP 后端交叉验证");
        d.description = QStringLiteral("演示跨协议同场并发：保持串口在线发送模拟传感器帧，同时无状态调用 HTTP 接口校验网关已上报落库。");
        d.initialVariables = {{"apiBase", "http://127.0.0.1:8080"}, {"expectedTemp", 26.5}};
        addNode("n1", "start", QStringLiteral("开始"));
        addNode("n2", "raw", QStringLiteral("绑定设备串口"), {{"handle", "sensor_uart"}, {"ownership", "borrow"}});
        addNode("n3", "send", QStringLiteral("注入传感器上报帧"), {
            {"handle", "sensor_uart"}, {"resource", "raw"}, {"format", "HEX"},
            {"payload", "AA 55 01 01 09"}, {"checksum", "ModbusCRC16"}
        });
        addNode("n4", "delay", QStringLiteral("等待网关转发"), {{"duration", "500"}});
        addNode("n5", "http", QStringLiteral("HTTP 查询后端最新状态"), {
            {"method", "GET"}, {"url", "${apiBase}/api/devices/latest"}, {"headers", "Accept: application/json"},
            {"body", ""}, {"connectTimeout", "2000"}, {"timeout", "5000"}, {"expectedStatus", "200"}, {"output", "apiResp"},
            {"retryCount", 2}, {"retryIntervalMs", 400}
        });
        addNode("n6", "extract", QStringLiteral("提取后端温度字段"), {
            {"source", "apiResp.body"}, {"path", "$.temperature"}, {"variable", "cloudTemp"}
        });
        addNode("n7", "assert", QStringLiteral("断言端云数据一致"), {
            {"operator", "expression"}, {"expression", "abs(cloudTemp - expectedTemp) < 0.2"}
        });
        addNode("n8", "end", QStringLiteral("完成"));
        link("n1", "n2"); link("n2", "n3"); link("n3", "n4"); link("n4", "n5"); link("n5", "n6"); link("n6", "n7"); link("n7", "n8");
        autoLayoutWorkflow(&d, true);
        return d;
    }

    if (key == "tcp_header_unpack") {
        d.name = QStringLiteral("TCP 长度头拆包与二进制解包");
        d.description = QStringLiteral("按 2 字节大端长度头自动拆包粘包，并一次性解包序列号、状态码与浮点电压。");
        addNode("n1", "start", QStringLiteral("开始"));
        addNode("n2", "raw", QStringLiteral("借用 TCP 客户端会话"), {{"handle", "plc_tcp"}, {"ownership", "borrow"}});
        addNode("n3", "sendWait", QStringLiteral("请求设备状态帧"), {
            {"handle", "plc_tcp"}, {"resource", "raw"}, {"format", "HEX"}, {"payload", "00 04 10 01 00 00"},
            {"match", "any"}, {"timeout", "3000"}, {"output", "plcFrame"},
            {"framing", QJsonObject{{"mode", "lengthHeader"}, {"headerBytes", 2}, {"offset", 0}, {"byteOrder", "big"}, {"includesHeader", false}}}
        });
        addNode("n4", "binaryUnpack", QStringLiteral("解包报文头部与电压"), {
            {"source", "plcFrame"},
            {"fields", QJsonArray{
                QJsonObject{{"name", "cmdCode"}, {"offset", 0}, {"type", "uint8"}},
                QJsonObject{{"name", "statusFlag"}, {"offset", 1}, {"type", "uint8"}},
                QJsonObject{{"name", "voltageV"}, {"offset", 2}, {"type", "float_be"}, {"scale", 1.0}, {"bias", 0.0}}
            }}
        });
        addNode("n5", "assert", QStringLiteral("校验电压正常 (22–26V)"), {
            {"operator", "expression"}, {"expression", "statusFlag == 0 && voltageV >= 22.0 && voltageV <= 26.0"}
        });
        addNode("n6", "end", QStringLiteral("完成"));
        link("n1", "n2"); link("n2", "n3"); link("n3", "n4"); link("n4", "n5"); link("n5", "n6");
        autoLayoutWorkflow(&d, true);
        return d;
    }

    if (key == "modbus_write_verify") {
        d.name = QStringLiteral("Modbus RTU 写寄存器与回读闭环校验");
        d.description = QStringLiteral("使用 06H 功能码向目标保持寄存器写入设定值，延时等待落盘后使用 03H 回读并断言数值完全一致。");
        d.initialVariables = {{"slaveId", 1}, {"targetReg", 16}, {"targetVal", 350}};
        addNode("n1", "start", QStringLiteral("开始"));
        addNode("n2", "raw", QStringLiteral("绑定 Modbus 总线"), {{"handle", "modbus_uart"}, {"ownership", "borrow"}});
        addNode("n3", "sendWait", QStringLiteral("06H 写入设定值"), {
            {"handle", "modbus_uart"}, {"resource", "raw"}, {"format", "HEX"},
            {"payload", "${hex(slaveId, 2)} 06 ${hexBytes(targetReg, 2)} ${hexBytes(targetVal, 2)}"},
            {"checksum", "ModbusCRC16"}, {"match", "校验码通过"}, {"expected", "ModbusCRC16"},
            {"timeout", "1200"}, {"output", "writeEcho"}, {"retryCount", 2}, {"retryIntervalMs", 200},
            {"framing", QJsonObject{{"mode", "timeout"}, {"idleMs", 20}}}
        });
        addNode("n4", "delay", QStringLiteral("等待设备落盘稳定"), {{"duration", "60"}});
        addNode("n5", "sendWait", QStringLiteral("03H 回读目标寄存器"), {
            {"handle", "modbus_uart"}, {"resource", "raw"}, {"format", "HEX"},
            {"payload", "${hex(slaveId, 2)} 03 ${hexBytes(targetReg, 2)} 00 01"},
            {"checksum", "ModbusCRC16"}, {"match", "校验码通过"}, {"expected", "ModbusCRC16"},
            {"timeout", "1200"}, {"output", "readBack"}, {"retryCount", 2}, {"retryIntervalMs", 200},
            {"framing", QJsonObject{{"mode", "timeout"}, {"idleMs", 20}}}
        });
        addNode("n6", "binaryUnpack", QStringLiteral("解包回读寄存器值"), {
            {"source", "readBack"}, {"checksum", "ModbusCRC16"},
            {"fields", QJsonArray{QJsonObject{{"name", "actualVal"}, {"offset", 3}, {"type", "uint16_be"}, {"scale", 1.0}, {"bias", 0.0}}}}
        });
        addNode("n7", "assert", QStringLiteral("断言回读值等于设定值"), {
            {"operator", "expression"}, {"expression", "actualVal == targetVal"}
        });
        addNode("n8", "log", QStringLiteral("闭环校验通过"), {{"text", "寄存器 0x${hex(targetReg, 4)} 写入回读一致：${actualVal}"}});
        addNode("n9", "end", QStringLiteral("完成"));
        link("n1", "n2"); link("n2", "n3"); link("n3", "n4"); link("n4", "n5"); link("n5", "n6"); link("n6", "n7"); link("n7", "n8"); link("n8", "n9");
        autoLayoutWorkflow(&d, true);
        return d;
    }

    if (key == "uart_gbk_cli") {
        d.name = QStringLiteral("中文串口设备 GBK 指令与多路状态分发");
        d.description = QStringLiteral("以 GBK 编码发送中文查询指令，解析中文回显中的状态与母线电压，并通过 Switch 多路分支处理正常/忙碌/告警。");
        addNode("n1", "start", QStringLiteral("开始"));
        addNode("n2", "raw", QStringLiteral("绑定中文工控串口"), {{"handle", "gbk_uart"}, {"ownership", "borrow"}});
        addNode("n3", "sendWait", QStringLiteral("发送 GBK 状态查询"), {
            {"handle", "gbk_uart"}, {"resource", "raw"}, {"format", "文本 / GBK"},
            {"payload", "查询状态"}, {"eol", "CRLF"},
            {"match", "正则表达式"}, {"expectedFormat", "GBK"},
            {"expected", "状态=([^,]+),电压=([0-9.]+)V"}, {"timeout", "2000"}, {"output", "gbkReply"},
            {"framing", QJsonObject{{"mode", "delimiter"}, {"delimiter", "0A"}, {"delimiterFormat", "HEX"}}}
        });
        addNode("n4", "regexExtract", QStringLiteral("提取中文状态与电压"), {
            {"source", "gbkReply.textGbk"}, {"pattern", "状态=([^,]+),电压=([0-9.]+)V"},
            {"variables", "devState,busVolt"}, {"valueType", "auto"}
        });
        addNode("n5", "switch", QStringLiteral("按设备状态分流"), {
            {"source", "devState"}, {"case1", "正常"}, {"case2", "校准中"}, {"case3", "过压告警"}
        });
        addNode("n6", "log", QStringLiteral("设备运行正常"), {{"text", "状态=${devState}，母线电压=${busVolt}V"}});
        addNode("n7", "log", QStringLiteral("设备校准中"), {{"text", "设备处于校准态，当前电压=${busVolt}V"}});
        addNode("n8", "end", QStringLiteral("告警终止"), {{"success", false}, {"error", "检测到设备告警或未知状态：${devState} (${busVolt}V)"}});
        addNode("n9", "end", QStringLiteral("完成"));
        link("n1", "n2"); link("n2", "n3"); link("n3", "n4"); link("n4", "n5");
        link("n5", "n6", "case1"); link("n6", "n9");
        link("n5", "n7", "case2"); link("n7", "n9");
        link("n5", "n8", "case3"); link("n5", "n8", "default");
        autoLayoutWorkflow(&d, true);
        return d;
    }

    if (key == "dual_port_loopback") {
        d.name = QStringLiteral("双端口对发透传完整性产测 (A口 → B口)");
        d.description = QStringLiteral("使用多资源池同时借用工作台 tab1 (发送端) 与 tab2 (接收端)，先在 B 口挂载监听再由 A 口发送带 CRC32 校验的数据帧，验证物理链路或透传模块零误码。");
        d.initialVariables = {{"txHandle", "tab1"}, {"rxHandle", "tab2"}};
        addNode("n1", "start", QStringLiteral("开始"));
        addNode("n2", "raw", QStringLiteral("绑定发送端会话 (tab1)"), {{"handle", "tab1"}, {"ownership", "borrow"}});
        addNode("n3", "raw", QStringLiteral("绑定接收端会话 (tab2)"), {{"handle", "tab2"}, {"ownership", "borrow"}});
        addNode("n4", "send", QStringLiteral("A 口发送测试帧 + CRC32"), {
            {"handle", "tab1"}, {"resource", "raw"}, {"format", "HEX"},
            {"payload", "AA 55 10 20 30 40"}, {"checksum", "CRC32"}
        });
        addNode("n5", "wait", QStringLiteral("B 口接收并校验 CRC32"), {
            {"handle", "tab2"}, {"resource", "raw"}, {"match", "校验码通过"}, {"expected", "CRC32"},
            {"timeout", "2000"}, {"output", "rxFrame"},
            {"framing", QJsonObject{{"mode", "timeout"}, {"idleMs", 25}}}
        });
        addNode("n6", "assert", QStringLiteral("断言透传帧长度完整"), {
            {"operator", "expression"}, {"expression", "rxFrame.length == 10"}
        });
        addNode("n7", "log", QStringLiteral("记录透传产测结果"), {{"text", "A→B 双口透传校验通过，接收报文: ${rxFrame.hex}"}});
        addNode("n8", "end", QStringLiteral("产测通过"));
        link("n1", "n2"); link("n2", "n3"); link("n3", "n4"); link("n4", "n5"); link("n5", "n6"); link("n6", "n7"); link("n7", "n8");
        autoLayoutWorkflow(&d, true);
        return d;
    }

    if (key == "foreach_patrol") {
        d.name = QStringLiteral("多从站 / 多寄存器批量遍历巡检");
        d.description = QStringLiteral("使用初始变量配置从站地址列表，通过 ForEach + 数据计算节点循环拼装各站轮询报文。");
        d.initialVariables = {{"slaves", QJsonArray{1, 2, 3, 4}}, {"baseReg", 256}};
        addNode("n1", "start", QStringLiteral("开始"));
        addNode("n2", "forEach", QStringLiteral("遍历从站地址"), {
            {"source", "slaves"}, {"itemVariable", "slave"}, {"indexVariable", "idx"}
        });
        addNode("n3", "transform", QStringLiteral("计算当前站轮询帧"), {
            {"assignments", "regOffset = baseReg + idx * 2\nreqHex = hex(slave, 2) + \" 03 \" + hexBytes(regOffset, 2) + \" 00 02\""}
        });
        addNode("n4", "log", QStringLiteral("输出巡检报文预览"), {
            {"text", "第 ${idx + 1} 站 (地址=${slave}) -> 待发报文: ${reqHex} ${crc16(reqHex)}"}
        });
        addNode("n5", "end", QStringLiteral("巡检完成"));
        link("n1", "n2"); link("n2", "n3", "body"); link("n3", "n4"); link("n4", "n2"); link("n2", "n5", "done");
        autoLayoutWorkflow(&d, true);
        return d;
    }

    return templateDocument("blank");
}

} // namespace portbridge
