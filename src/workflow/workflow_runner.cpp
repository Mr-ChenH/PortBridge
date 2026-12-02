#include "workflow_private.hpp"
#include "workflow_codec.hpp"
#include "workflow_expr.hpp"
#include "workflow_messages.hpp"
#include "portbridge/workflow_protocol.hpp"
#include "portbridge/workspace_project.hpp"
#include <QDateTime>
#include <QElapsedTimer>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QUuid>
#include <QUrl>
#include <algorithm>
#include <deque>
#include <memory>

namespace portbridge {
using namespace workflowDetail;

struct WorkflowRunner::Impl {
    struct RawSlot {
        QPointer<SessionController> session;
        std::unique_ptr<SessionController> internalOwned;
        bool ownsConnection = false;
        std::uint64_t epoch = 0;
        std::uint64_t observer = 0;
        QByteArray assembly;
        std::uint64_t assemblyClient = 0;
        qint64 lastAssemblyRxMs = 0;
    };

    struct ForEachState {
        bool initialized = false;
        QJsonArray items;
        int index = 0;
    };

    WorkflowRunner* q;
    std::function<SessionController*()> sessionProvider;
    std::function<SessionController*(const QString&)> namedSessionProvider;
    std::function<QStringList()> namedSessionsListingProvider;
    std::function<QVector<ConnectionConfig>()> profilesProvider;

    WorkflowDocument plan;
    QMap<QString, WorkflowNode> nodes;
    QMap<QString, QString> edges;
    QMap<QString, WorkflowNodeResult> results;
    QMap<QString, int> loops;
    QMap<QString, ForEachState> forEachStates;
    QMap<QString, int> retriesDone;
    QSet<QString> traversedEdges;
    QSet<QString> bpSet;
    QJsonObject vars;
    QVector<WorkflowLogEntry> entries;

    WorkflowRunState state = WorkflowRunState::Idle;
    QString id, current, next, operation, waitingKind, activeHandle;
    QPointer<SessionController> provided;
    std::uint64_t providedEpoch = 0;

    // Multi-Resource Pool: independent Raw slots + WS slots + stateless HTTP client
    std::map<QString, RawSlot> rawPool;
    QMap<QString, QPointer<WorkflowProtocolClient>> wsPool;
    QMap<QString, QString> lastBoundKind; // per-handle most recently bound kind ("raw" or "ws")
    QPointer<WorkflowProtocolClient> httpClient;

    bool scheduled = false, inOperation = false, stepMode = false, singleNodeRun = false;
    QString justSteppedPastBreakpoint;
    bool pulseRestoreDtr = false, pulseRestoreRts = false;
    std::uint64_t generation = 0, operationSequence = 0;
    int steps = 0;
    qint64 deadline = 0, delayEnd = 0;
    QElapsedTimer clock, nodeClock;
    QTimer timer;

    struct RuntimeParameters : Parameters {
        using Parameters::operator=;
        QJsonValue operator[](const QString& key) const { return value(key); }
    };
    RuntimeParameters params;

    explicit Impl(WorkflowRunner* owner) : q(owner) {
        timer.setInterval(5);
        timer.setTimerType(Qt::PreciseTimer);
        QObject::connect(&timer, &QTimer::timeout, q, [this] { tick(); });
    }

    bool active() const { return state == WorkflowRunState::Running || state == WorkflowRunState::Paused; }
    bool live(std::uint64_t token) const { return active() && generation == token; }
    QString freshOperation() { return id + "/op/" + QString::number(++operationSequence); }

    static QString normalizeHandle(const QJsonObject& p) {
        const auto h = text(p.value(QStringLiteral("handle"))).trimmed();
        return h.isEmpty() ? QStringLiteral("default") : h;
    }

    void disarmSlot(RawSlot& slot) {
        if (slot.observer && slot.session) slot.session->removeRawObserver(slot.observer);
        slot.observer = 0;
        slot.assembly.clear();
        slot.assemblyClient = 0;
        slot.lastAssemblyRxMs = 0;
    }

    void disarmAll() {
        for (auto& kv : rawPool) disarmSlot(kv.second);
    }

    void releaseRawHandle(const QString& handle) {
        auto it = rawPool.find(handle);
        if (it == rawPool.end()) return;
        disarmSlot(it->second);
        auto old = it->second.session;
        const bool owned = it->second.ownsConnection;
        const auto epoch = it->second.epoch;
        auto internal = std::move(it->second.internalOwned);
        rawPool.erase(it);
        if (lastBoundKind.value(handle) == QStringLiteral("raw")) {
            if (wsPool.contains(handle)) lastBoundKind[handle] = QStringLiteral("ws");
            else lastBoundKind.remove(handle);
        }
        // Never close a manual user replacement if the epoch already changed.
        if (old && owned && old->sessionEpoch() == epoch) old->stop();
        internal.reset();
    }

    void releaseAllRaw() {
        QStringList handles;
        for (const auto& kv : rawPool) handles.append(kv.first);
        for (const auto& h : handles) releaseRawHandle(h);
        rawPool.clear();
    }

    void releaseWsHandle(const QString& handle) {
        auto old = wsPool.take(handle);
        if (lastBoundKind.value(handle) == QStringLiteral("ws")) {
            if (rawPool.find(handle) != rawPool.end()) lastBoundKind[handle] = QStringLiteral("raw");
            else lastBoundKind.remove(handle);
        }
        if (old) {
            QObject::disconnect(old, nullptr, q, nullptr);
            old->cancelAll();
            old->deleteLater();
        }
    }

    void releaseAllProtocol() {
        const auto wsKeys = wsPool.keys();
        for (const auto& k : wsKeys) releaseWsHandle(k);
        wsPool.clear();
        auto oldHttp = httpClient;
        httpClient = nullptr;
        if (oldHttp) {
            QObject::disconnect(oldHttp, nullptr, q, nullptr);
            oldHttp->cancelAll();
            oldHttp->deleteLater();
        }
        lastBoundKind.clear();
    }

    bool sessionAlreadyUsedByPool(const SessionController* target) const {
        if (!target) return false;
        for (const auto& kv : rawPool)
            if (kv.second.session == target) return true;
        return false;
    }

    void finish(WorkflowRunState outcome, const QString& why) {
        if (!active()) return;
        const auto token = ++generation;
        state = outcome;
        timer.stop();
        scheduled = false;
        inOperation = false;
        stepMode = false;
        singleNodeRun = false;
        justSteppedPastBreakpoint.clear();
        operation.clear();
        waitingKind.clear();
        activeHandle.clear();
        next.clear();

        if (results.contains(current) && results[current].state == WorkflowNodeState::Running) {
            auto& result = results[current];
            result.state = WorkflowNodeState::Failed;
            result.detail = userMessage(why).left(2048);
            result.elapsedMs = nodeClock.elapsed();
            result.output = {{"cancelled", outcome == WorkflowRunState::Stopped}};
            if (entries.size() >= plan.limits.maxLogEntries) entries.removeFirst();
            entries.append({current, nodes.value(current).title,
                            outcome == WorkflowRunState::Stopped ? QStringLiteral("已停止") : QStringLiteral("失败"),
                            result.detail, QDateTime::currentMSecsSinceEpoch(), result.elapsedMs});
        }
        for (auto it = results.begin(); it != results.end(); ++it)
            if (it->state == WorkflowNodeState::Pending) it->state = WorkflowNodeState::Skipped;

        releaseAllProtocol();
        releaseAllRaw();

        if (generation != token) return;
        emit q->nodeChanged(current); if (generation != token) return;
        emit q->logsChanged(); if (generation != token) return;
        emit q->resourceChanged(); if (generation != token) return;
        emit q->stateChanged(); if (generation != token) return;
        emit q->finished(outcome == WorkflowRunState::Completed, userMessage(why));
    }

    bool storeVariable(const QString& key, const QJsonValue& value, QString* why) {
        static const QRegularExpression name(QStringLiteral("^[A-Za-z_][A-Za-z0-9_]*$"));
        if (key.size() > 128 || !name.match(key).hasMatch()) {
            *why = QStringLiteral("Output variable must be a simple bounded identifier");
            return false;
        }
        auto candidate = vars;
        candidate[key] = value;
        if (!boundedJson(candidate, plan.limits.maxVariableBytes)) {
            *why = QStringLiteral("Runtime variables exceed memory/depth/entry bounds");
            return false;
        }
        vars = std::move(candidate);
        return true;
    }

    QJsonValue substitute(const QJsonValue& value, QString* why, int depth = 0) {
        if (depth > 16) { *why = QStringLiteral("Substitution exceeds JSON depth limit"); return {}; }
        if (value.isObject()) {
            QJsonObject o;
            const auto source = value.toObject();
            for (auto it = source.begin(); it != source.end(); ++it) {
                o[it.key()] = substitute(it.value(), why, depth + 1);
                if (!why->isEmpty()) return {};
            }
            return o;
        }
        if (value.isArray()) {
            QJsonArray a;
            for (const auto& item : value.toArray()) {
                a.append(substitute(item, why, depth + 1));
                if (!why->isEmpty()) return {};
            }
            return a;
        }
        if (!value.isString()) return value;
        const auto input = value.toString();
        static const QRegularExpression pattern(QStringLiteral("\\$\\{([^{}]+)\\}"));
        auto matches = pattern.globalMatch(input);
        QString output;
        qsizetype position = 0;
        while (matches.hasNext()) {
            const auto match = matches.next();
            const QJsonValue evaluated = evaluateExpression(match.captured(1), vars, why);
            if (!why->isEmpty()) return {};
            if (match.capturedStart() == 0 && match.capturedLength() == input.size()) return evaluated;
            output += input.mid(position, match.capturedStart() - position);
            output += text(evaluated);
            position = match.capturedEnd();
            if (output.size() > plan.limits.maxMessageBytes) {
                *why = QStringLiteral("Substituted text exceeds message limit");
                return {};
            }
        }
        output += input.mid(position);
        if (output.size() > plan.limits.maxMessageBytes) {
            *why = QStringLiteral("Substituted text exceeds message limit");
            return {};
        }
        return output;
    }

    bool compare(const QJsonValue& actual, const QJsonValue& expected, const QString& relation, bool* valid) {
        *valid = true;
        if (relation == "exists") return !actual.isUndefined();
        if (relation == "equals") return actual == expected || text(actual) == text(expected);
        if (relation == "notEquals") return !(actual == expected || text(actual) == text(expected));
        if (relation == "contains") return text(actual).contains(text(expected));
        if (relation == "regex") {
            QRegularExpression re(text(expected));
            if (!re.isValid()) { *valid = false; return false; }
            return re.match(text(actual)).hasMatch();
        }
        bool aOk = false, bOk = false;
        const auto a = text(actual).toDouble(&aOk), b = text(expected).toDouble(&bOk);
        if (!aOk || !bOk || !std::isfinite(a) || !std::isfinite(b)) { *valid = false; return false; }
        if (relation == "greater") return a > b;
        if (relation == "greaterOrEqual") return a >= b;
        if (relation == "less") return a < b;
        if (relation == "lessOrEqual") return a <= b;
        *valid = false;
        return false;
    }

    bool payload(QByteArray* out, QString* why) {
        const auto format = text(params["format"]);
        if (format == "binary" || format == "二进制变量") {
            bool ok = false;
            const auto v = lookup(vars, text(params["payload"]), &ok);
            if (!ok || !v.isObject() || !v.toObject()["bytesBase64"].isString()) {
                *why = QStringLiteral("Binary payload variable must contain bytesBase64");
                return false;
            }
            const auto decoded = QByteArray::fromBase64Encoding(
                v.toObject()["bytesBase64"].toString().toLatin1(),
                QByteArray::AbortOnBase64DecodingErrors);
            if (!decoded) { *why = QStringLiteral("Invalid binary variable base64"); return false; }
            *out = decoded.decoded;
        } else {
            const bool isHex = (format == "HEX" || format == "hex");
            QString enc = text(params.value("encoding", "UTF-8"));
            if (format == "GBK" || format == "文本 / GBK") enc = QStringLiteral("GBK");
            else if (format == "ASCII" || format == "文本 / ASCII") enc = QStringLiteral("ASCII");
            else if (format == "Latin-1" || format == "文本 / Latin-1") enc = QStringLiteral("Latin-1");
            *out = encodePayload(text(params["payload"]), isHex, enc, text(params.value("eol", "none")), why);
        }
        if (why->isEmpty()) {
            const QString ck = text(params.value("checksum", "none"));
            if (!ck.isEmpty() && ck != QStringLiteral("none")) {
                *out = appendChecksum(*out, ck, why);
            }
        }
        if (why->isEmpty() && out->size() > plan.limits.maxMessageBytes)
            *why = QStringLiteral("Send payload exceeds message limit");
        return why->isEmpty();
    }

    void queueStep() {
        if (!active() || state == WorkflowRunState::Paused || inOperation || scheduled) return;
        scheduled = true;
        const auto token = generation;
        QTimer::singleShot(0, q, [this, token] {
            if (generation != token) return;
            scheduled = false;
            if (!live(token) || state != WorkflowRunState::Running || inOperation) return;
            if (!next.isEmpty() && bpSet.contains(next) && justSteppedPastBreakpoint != next) {
                justSteppedPastBreakpoint = next;
                stepMode = false;
                state = WorkflowRunState::Paused;
                emit q->stateChanged();
                if (live(token)) emit q->breakpointHit(next);
                return;
            }
            justSteppedPastBreakpoint.clear();
            step();
        });
    }

    void complete(bool success, QJsonObject output = {}, QString detail = {}, QString port = {}) {
        if (!active() || !inOperation) return;
        const auto token = generation;
        const auto node = nodes.value(current);
        disarmAll();
        inOperation = false;
        waitingKind.clear();
        activeHandle.clear();
        operation.clear();

        // Check node-level Retry Policy before finalizing failure
        if (!success) {
            const Parameters nodeParams(node.parameters);
            const int maxRetries = std::clamp(number(nodeParams.value("retryCount", 0), 0), 0, 10);
            const int used = retriesDone.value(current, 0);
            if (used < maxRetries) {
                retriesDone[current] = used + 1;
                const int intervalMs = std::clamp(number(nodeParams.value("retryIntervalMs", 500), 500), 0, 60000);
                const QString retryMsg = QStringLiteral("第 %1/%2 次重试（上次原因：%3）")
                                             .arg(used + 1).arg(maxRetries).arg(userMessage(detail).left(512));
                if (entries.size() >= plan.limits.maxLogEntries) entries.removeFirst();
                entries.append({current, node.title, QStringLiteral("重试"), retryMsg,
                                QDateTime::currentMSecsSinceEpoch(), nodeClock.elapsed()});
                emit q->logsChanged();
                if (!live(token)) return;
                next = current;
                if (intervalMs > 0) {
                    inOperation = true;
                    waitingKind = QStringLiteral("retryDelay");
                    delayEnd = clock.elapsed() + intervalMs;
                } else {
                    queueStep();
                }
                return;
            }
        }
        retriesDone.remove(current);

        if (!boundedJson(output, plan.limits.maxVariableBytes)) {
            success = false; output = {}; detail = QStringLiteral("Node output exceeds memory/depth/entry bounds");
        }
        QJsonObject retained;
        for (auto it = results.begin(); it != results.end(); ++it)
            if (it.key() != current) retained[it.key()] = it->output;
        retained[current] = output;
        if (!boundedJson(retained, plan.limits.maxVariableBytes)) {
            success = false; output = {}; detail = QStringLiteral("Aggregate node results exceed memory bounds");
        }
        if (node.type != "log") detail = userMessage(detail);
        results[current] = {success ? WorkflowNodeState::Succeeded : WorkflowNodeState::Failed, output, detail.left(2048), nodeClock.elapsed()};
        WorkflowLogEntry entry{current, node.title, success ? QStringLiteral("成功") : QStringLiteral("失败"),
                               detail.left(2048), QDateTime::currentMSecsSinceEpoch(), nodeClock.elapsed()};
        if (entries.size() >= plan.limits.maxLogEntries) entries.removeFirst();
        entries.append(entry);

        if (singleNodeRun) {
            emit q->nodeChanged(current); if (!live(token)) return;
            emit q->logsChanged(); if (!live(token)) return;
            emit q->variablesChanged(); if (!live(token)) return;
            finish(success ? WorkflowRunState::Completed : WorkflowRunState::Failed,
                   success ? QStringLiteral("Single-node test completed") : detail);
            return;
        }

        if (port.isEmpty()) port = success ? QStringLiteral("success") : QStringLiteral("error");
        const QString edgeKey = current + QLatin1Char('/') + port;
        const auto following = edges.value(edgeKey);
        if (!following.isEmpty()) traversedEdges.insert(edgeKey);
        next = following;

        emit q->nodeChanged(current); if (!live(token)) return;
        emit q->logsChanged(); if (!live(token)) return;
        emit q->variablesChanged(); if (!live(token)) return;

        if (!success && following.isEmpty()) { finish(WorkflowRunState::Failed, detail); return; }
        if (node.type == "end") { finish(success ? WorkflowRunState::Completed : WorkflowRunState::Failed, success ? QString{} : detail); return; }
        if (following.isEmpty()) { finish(WorkflowRunState::Failed, "Missing execution output: " + port); return; }

        if (stepMode) {
            stepMode = false;
            state = WorkflowRunState::Paused;
            emit q->stateChanged();
            return;
        }
        queueStep();
    }

    WorkflowProtocolClient* ensureHttpClient() {
        if (httpClient) return httpClient;
        auto* client = new WorkflowProtocolClient(q);
        httpClient = client;
        const auto token = generation;
        QObject::connect(client, &WorkflowProtocolClient::operationFinished, q,
            [this, token](const QString& op, const QJsonObject& result, const QString& error) {
                if (!live(token) || !inOperation || op != operation || waitingKind != QStringLiteral("http")) return;
                if (!error.isEmpty()) { complete(false, result, error); return; }
                QString why;
                const auto outputName = text(params.value("output", "httpResponse"));
                if (!storeVariable(outputName, result, &why)) { complete(false, result, why); return; }
                const auto expected = text(params.value("expectedStatus", "any"));
                const auto status = number(result["status"], 0);
                const bool ok = expected.isEmpty() || expected == "any" || expected == "任意状态" ||
                                (expected == "2xx" ? (status >= 200 && status < 300) : status == number(expected, -1));
                complete(ok, result,
                         ok ? QString("HTTP %1 response received").arg(status)
                            : QString("HTTP %1 does not match expected %2").arg(status).arg(expected));
            });
        QObject::connect(client, &WorkflowProtocolClient::protocolError, q, [this, token](const QString& error) {
            if (!live(token) || waitingKind != QStringLiteral("http")) return;
            if (inOperation) complete(false, {}, error);
        });
        return client;
    }

    WorkflowProtocolClient* ensureWsClient(const QString& handle) {
        if (wsPool.contains(handle) && wsPool[handle]) return wsPool[handle];
        auto* client = new WorkflowProtocolClient(q);
        wsPool[handle] = client;
        const auto token = generation;
        QObject::connect(client, &WorkflowProtocolClient::operationFinished, q,
            [this, token, handle](const QString& op, const QJsonObject& result, const QString& error) {
                if (!live(token) || !inOperation || op != operation) return;
                if (!error.isEmpty()) {
                    if (waitingKind == QStringLiteral("wsConnect")) releaseWsHandle(handle);
                    complete(false, result, error);
                    return;
                }
                if (waitingKind == QStringLiteral("wsConnect")) {
                    lastBoundKind[handle] = QStringLiteral("ws");
                    emit q->resourceChanged();
                    if (live(token)) complete(true, result, QStringLiteral("WebSocket handshake completed"));
                } else if (waitingKind == QStringLiteral("wsSendWait")) {
                    // Wait remains armed until matching business frame or deadline
                } else if (waitingKind == QStringLiteral("wsClose")) {
                    releaseWsHandle(handle);
                    emit q->resourceChanged();
                    if (live(token)) complete(true, result, QStringLiteral("WebSocket closed"));
                } else {
                    complete(true, result, QStringLiteral("WebSocket send completed locally"));
                }
            });
        QObject::connect(client, &WorkflowProtocolClient::webSocketClosed, q,
            [this, token, handle](int code, const QString& reason, bool peerInitiated) {
                if (!live(token) || !peerInitiated) return;
                const auto detail = QStringLiteral("WebSocket 对端关闭（代码 %1）：%2").arg(code).arg(reason.left(256));
                const QJsonObject close{{"closed", true}, {"peerInitiated", true}, {"peerCode", code}, {"peerReason", reason}};
                releaseWsHandle(handle);
                emit q->resourceChanged();
                if (!live(token)) return;
                if (inOperation) complete(false, close, detail);
                else finish(WorkflowRunState::Failed, detail);
            });
        QObject::connect(client, &WorkflowProtocolClient::webSocketMessage, q,
            [this, token, handle](const QByteArray& data, bool binary) {
                if (live(token) && inOperation && activeHandle == handle &&
                    (waitingKind == QStringLiteral("wsWait") || waitingKind == QStringLiteral("wsSendWait"))) {
                    message(data, binary, true);
                }
            });
        QObject::connect(client, &WorkflowProtocolClient::protocolError, q,
            [this, token, handle](const QString& error) {
                if (!live(token)) return;
                releaseWsHandle(handle);
                emit q->resourceChanged();
                if (!live(token)) return;
                if (inOperation) complete(false, {}, error);
                else finish(WorkflowRunState::Failed, error);
            });
        QObject::connect(client, &WorkflowProtocolClient::stateChanged, q,
            [this, token, handle] {
                if (!live(token)) return;
                emit q->resourceChanged();
                if (!live(token)) return;
                auto ptr = wsPool.value(handle);
                if (ptr && !ptr->webSocketConnected() &&
                    !(waitingKind == QStringLiteral("wsClose") && activeHandle == handle) &&
                    !(waitingKind == QStringLiteral("wsConnect") && activeHandle == handle)) {
                    releaseWsHandle(handle);
                    if (inOperation) complete(false, {}, QStringLiteral("WebSocket disconnected"));
                    else finish(WorkflowRunState::Failed, QStringLiteral("WebSocket disconnected"));
                }
            });
        return client;
    }

    QString resolveTargetKind(const QString& handle) const {
        const auto explicitKind = text(params.value(QStringLiteral("resource")));
        if (explicitKind == QStringLiteral("raw") || explicitKind == QStringLiteral("ws"))
            return explicitKind;
        if (lastBoundKind.contains(handle)) return lastBoundKind.value(handle);
        if (rawPool.find(handle) != rawPool.end()) return QStringLiteral("raw");
        if (wsPool.contains(handle)) return QStringLiteral("ws");
        return {};
    }

    bool armWait(const QString& handle, const QString& kind, QString* why) {
        const auto timeout = number(params.value("timeout", 5000), 5000);
        deadline = clock.elapsed() + timeout;
        activeHandle = handle;
        if (kind == QStringLiteral("ws")) {
            auto ws = wsPool.value(handle);
            if (!ws || !ws->webSocketConnected()) {
                *why = QStringLiteral("Requested resource is not bound");
                return false;
            }
            waitingKind = QStringLiteral("wsWait");
            return true;
        }
        auto it = rawPool.find(handle);
        if (kind != QStringLiteral("raw") || it == rawPool.end() || !it->second.session || !it->second.session->connected()) {
            *why = rawPool.empty() && wsPool.isEmpty()
                       ? QStringLiteral("A connected raw or WebSocket resource is required")
                       : QStringLiteral("Requested resource is not bound");
            return false;
        }
        auto& slot = it->second;
        const auto cfg = slot.session->config();
        const bool sessionAlreadyFramed = !cfg.framingMode.empty() && cfg.framingMode != "none";
        if (cfg.kind != TransportKind::Udp && !params["framing"].isObject() && !sessionAlreadyFramed) {
            *why = QStringLiteral("TCP/serial waiting requires explicit stream framing");
            return false;
        }
        if (cfg.kind == TransportKind::TcpServer && text(params["sourceFilter"].toObject()["clientId"]).isEmpty()) {
            *why = QStringLiteral("TCP server wait requires a sourceFilter.clientId");
            return false;
        }
        disarmSlot(slot);
        slot.observer = slot.session->observeRaw(size_t(plan.limits.observerQueueBytes), why);
        if (!slot.observer) return false;
        waitingKind = QStringLiteral("rawWait");
        return true;
    }

    bool sendRaw(const QString& handle, const QByteArray& bytes, QString* why) {
        auto it = rawPool.find(handle);
        if (it == rawPool.end() || !it->second.session || !it->second.session->connected() ||
            it->second.session->sessionEpoch() != it->second.epoch) {
            *why = QStringLiteral("Raw resource is disconnected or replaced");
            return false;
        }
        bool idOk = true;
        std::uint64_t client = 0;
        if (params.contains("clientId") && !text(params["clientId"]).isEmpty())
            client = text(params["clientId"]).toULongLong(&idOk);
        if (!idOk) { *why = QStringLiteral("Invalid TCP client ID"); return false; }
        std::optional<Endpoint> target;
        if (!text(params["target"]).isEmpty()) {
            const auto u = QUrl("udp://" + text(params["target"]));
            if (!u.isValid() || u.host().isEmpty() || u.port() < 1 || u.port() > 65535) {
                *why = QStringLiteral("Invalid request target");
                return false;
            }
            target = Endpoint{u.host().toStdString(), std::uint16_t(u.port())};
        }
        if (!it->second.session->send(bytes, client, params["broadcast"].toBool(), target)) {
            *why = QStringLiteral("Send was rejected before admission");
            return false;
        }
        return true;
    }

    void step() {
        if (!active() || state != WorkflowRunState::Running || inOperation) return;
        if (clock.elapsed() >= plan.limits.maxDurationMs || ++steps > plan.limits.maxSteps) {
            finish(WorkflowRunState::Failed, "Workflow deadline or maximum steps exceeded");
            return;
        }
        const auto token = generation;
        current = next;
        const auto node = nodes.value(current);
        if (node.id.isEmpty()) { finish(WorkflowRunState::Failed, "Execution node does not exist"); return; }
        inOperation = true;
        nodeClock.restart();
        results[current].state = WorkflowNodeState::Running;
        emit q->nodeChanged(current);
        if (!live(token)) return;

        for (const auto& kv : rawPool) {
            if (!kv.second.session || kv.second.session->sessionEpoch() != kv.second.epoch) {
                finish(WorkflowRunState::Failed, "Raw session was destroyed or manually replaced");
                return;
            }
        }

        QJsonObject input = node.parameters;
        // Parse header structure BEFORE variable substitution to prevent CRLF header injection
        if ((node.type == "http" || node.type == "ws") && input["headers"].isString()) {
            const auto headers = input["headers"].toString();
            if (headers.size() > 16 * 1024) { complete(false, {}, "Request headers exceed limit"); return; }
            const auto trimmed = headers.trimmed();
            static const QRegularExpression wholeVariable(QStringLiteral("^\\$\\{[^{}]+\\}$"));
            if (trimmed.startsWith('{')) {
                QJsonParseError error;
                const auto parsed = QJsonDocument::fromJson(trimmed.toUtf8(), &error);
                if (error.error != QJsonParseError::NoError || !parsed.isObject()) {
                    complete(false, {}, "Headers must be a JSON object or Name: value lines");
                    return;
                }
                input["headers"] = parsed.object();
            } else if (!wholeVariable.match(trimmed).hasMatch()) {
                QJsonObject parsed;
                QSet<QString> names;
                const auto lines = headers.split('\n');
                if (lines.size() > 64) { complete(false, {}, "Too many request headers"); return; }
                for (const auto& rawLine : lines) {
                    const auto line = rawLine.trimmed();
                    if (line.isEmpty()) continue;
                    const auto colon = line.indexOf(':');
                    if (colon <= 0) { complete(false, {}, "Headers must contain Name: value lines"); return; }
                    const auto name = line.left(colon).trimmed();
                    if (names.contains(name.toLower())) { complete(false, {}, "Duplicate request header"); return; }
                    names.insert(name.toLower());
                    parsed[name] = line.mid(colon + 1).trimmed();
                }
                input["headers"] = parsed;
            } else {
                input["headers"] = trimmed;
            }
        }
        if (node.type == "http" && input["body"].isString()) {
            const auto body = input["body"].toString();
            QJsonParseError e;
            const auto doc = QJsonDocument::fromJson(body.toUtf8(), &e);
            const bool jsonMode = text(input["bodyMode"]) == "json" ||
                                  (text(input["bodyMode"]).isEmpty() && (body.trimmed().startsWith('{') || body.trimmed().startsWith('[')));
            if (jsonMode) {
                if (e.error != QJsonParseError::NoError) { complete(false, {}, "JSON request body is invalid"); return; }
                input["body"] = doc.isObject() ? QJsonValue(doc.object()) : QJsonValue(doc.array());
            }
        }
        // `transform` and `expression`-mode `assert`/`branch` evaluate expressions directly against `vars`
        QJsonObject rawUnsubstituted = input;
        if (node.type == "transform") input.remove("assignments");
        if ((node.type == "assert" || node.type == "branch") &&
            text(Parameters(input).value("relation", input.value("operator"))) == "expression") {
            input.remove("expression");
        }

        QString why;
        params = substitute(input, &why).toObject();
        if (!why.isEmpty() || !boundedJson(params, 16 * 1024 * 1024)) {
            complete(false, {}, why.isEmpty() ? QStringLiteral("Resolved parameters exceed bounds") : why);
            return;
        }
        if (rawUnsubstituted.contains("assignments")) params.insert("assignments", rawUnsubstituted["assignments"]);
        if (rawUnsubstituted.contains("expression")) params.insert("expression", rawUnsubstituted["expression"]);

        if ((node.type == "http" || node.type == "ws") &&
            !params["headers"].isUndefined() && !params["headers"].isNull() && !params["headers"].isObject()) {
            complete(false, {}, "Headers variable must be an object");
            return;
        }

        operation = freshOperation();
        const auto type = node.type;

        if (type == "start") {
            complete(true, {{"runId", id}}, "Run started with immutable configuration");
            return;
        }
        if (type == "end") {
            const bool ok = params.value("success", true).toBool(true);
            complete(ok, {}, ok ? QStringLiteral("Workflow completed") : text(params.value("error", "Failure end reached")));
            return;
        }
        if (type == "delay") {
            waitingKind = QStringLiteral("delay");
            delayEnd = clock.elapsed() + std::max(1, number(params.value("duration", 1000), 1000));
            return;
        }
        if (type == "loop") {
            const int count = number(params.value("count", 3), 3);
            auto& iteration = loops[current];
            const bool body = iteration < count;
            if (body) ++iteration; else iteration = 0;
            QJsonObject loopObj{{"iteration", iteration}, {"index", std::max(0, iteration - 1)}, {"count", count}};
            vars[QStringLiteral("loop")] = loopObj;
            complete(true, loopObj, body ? QStringLiteral("Loop body") : QStringLiteral("Loop completed"),
                     body ? QStringLiteral("body") : QStringLiteral("done"));
            return;
        }
        if (type == "forEach") {
            auto& st = forEachStates[current];
            if (!st.initialized) {
                const QString srcExpr = text(params["source"]).trimmed();
                QJsonValue resolved;
                if (srcExpr.startsWith('[')) {
                    QJsonParseError pe;
                    const auto doc = QJsonDocument::fromJson(srcExpr.toUtf8(), &pe);
                    if (pe.error == QJsonParseError::NoError && doc.isArray()) resolved = doc.array();
                } else {
                    resolved = evaluateExpression(srcExpr, vars, &why);
                    if (!why.isEmpty()) {
                        // Also allow simple comma-separated literals like "1, 2, 3"
                        why.clear();
                        QJsonArray csvArr;
                        for (const auto& piece : srcExpr.split(',', Qt::SkipEmptyParts)) {
                            const auto t = piece.trimmed();
                            bool numOk = false;
                            const double d = t.toDouble(&numOk);
                            csvArr.append(numOk && std::isfinite(d) ? QJsonValue(d) : QJsonValue(t));
                        }
                        if (!csvArr.isEmpty()) resolved = csvArr;
                    }
                }
                if (!resolved.isArray() || resolved.toArray().size() > 10000) {
                    complete(false, {}, "ForEach source must resolve to an array or list of at most 10000 items");
                    return;
                }
                st.items = resolved.toArray();
                st.index = 0;
                st.initialized = true;
            }
            if (st.index < st.items.size()) {
                const int idx = st.index++;
                const QJsonValue itemVal = st.items[idx];
                const QString itemKey = text(params.value("itemVariable", "item"));
                const QString indexKey = text(params.value("indexVariable", "index"));
                if (!storeVariable(itemKey, itemVal, &why) || !storeVariable(indexKey, idx, &why)) {
                    st = {};
                    complete(false, {}, why);
                    return;
                }
                complete(true, {{"index", idx}, {"count", st.items.size()}, {"item", itemVal}},
                         "ForEach body", "body");
            } else {
                const int total = st.items.size();
                st = {};
                complete(true, {{"count", total}}, "ForEach completed", "done");
            }
            return;
        }
        if (type == "switch") {
            const QString src = text(params["source"]).trimmed();
            const QJsonValue actual = evaluateExpression(src, vars, &why);
            if (!why.isEmpty()) { complete(false, {}, why); return; }
            QString chosenPort = QStringLiteral("default");
            for (const auto& portName : {QStringLiteral("case1"), QStringLiteral("case2"), QStringLiteral("case3"), QStringLiteral("case4")}) {
                if (!params.contains(portName)) continue;
                const QJsonValue expected = params[portName];
                if (!text(expected).isEmpty() && (actual == expected || text(actual) == text(expected))) {
                    if (edges.contains(current + QLatin1Char('/') + portName)) {
                        chosenPort = portName;
                    }
                    break;
                }
            }
            complete(true, {{"actual", actual}, {"port", chosenPort}},
                     chosenPort == QStringLiteral("default") ? QStringLiteral("Switch default") : QStringLiteral("Switch matched"),
                     chosenPort);
            return;
        }
        if (type == "transform") {
            QVector<QPair<QString, QString>> assignments;
            if (!parseTransformAssignments(text(params["assignments"]), &assignments, &why)) {
                complete(false, {}, why);
                return;
            }
            QJsonObject updated;
            for (const auto& pair : assignments) {
                const QJsonValue val = evaluateExpression(pair.second, vars, &why);
                if (!why.isEmpty()) { complete(false, {}, why); return; }
                if (!storeVariable(pair.first, val, &why)) { complete(false, {}, why); return; }
                updated[pair.first] = val;
            }
            complete(true, updated, "Transform completed");
            return;
        }
        if (type == "variable") {
            const auto key = text(params["variable"]);
            auto value = params["value"];
            const auto valueType = text(params["valueType"]);
            if (valueType == "expression") {
                value = evaluateExpression(text(value), vars, &why);
                if (!why.isEmpty()) { complete(false, {}, why); return; }
            } else if (valueType == "number") {
                bool ok = false;
                double n = text(value).toDouble(&ok);
                if (!ok || !std::isfinite(n)) { complete(false, {}, "Variable is not a finite number"); return; }
                value = n;
            } else if (valueType == "bool") {
                const auto t = text(value);
                if (t != "true" && t != "false") { complete(false, {}, "Variable must be true or false"); return; }
                value = (t == "true");
            } else if (valueType == "json") {
                QJsonParseError pe;
                const auto doc = QJsonDocument::fromJson(text(value).toUtf8(), &pe);
                if (pe.error != QJsonParseError::NoError) { complete(false, {}, "JSON request body is invalid"); return; }
                value = doc.isObject() ? QJsonValue(doc.object()) : QJsonValue(doc.array());
            }
            if (!storeVariable(key, value, &why)) { complete(false, {}, why); return; }
            complete(true, {{"variable", key}, {"value", value}}, "Variable updated");
            return;
        }
        if (type == "extract") {
            bool ok = false;
            auto inputValue = lookup(vars, text(params["source"]), &ok);
            if (!ok) { complete(false, {}, "Missing input field: " + text(params["source"])); return; }
            auto value = lookup(inputValue, text(params["path"]), &ok);
            if (!ok) { complete(false, {}, "Missing JSON field: " + text(params["path"])); return; }
            const auto key = text(params["variable"]);
            if (!storeVariable(key, value, &why)) { complete(false, {}, why); return; }
            complete(true, {{"variable", key}, {"value", value}}, "JSON field extracted");
            return;
        }
        if (type == "binaryUnpack") {
            bool ok = false;
            const auto srcVal = lookup(vars, text(params["source"]), &ok);
            if (!ok) { complete(false, {}, "Missing input field: " + text(params["source"])); return; }
            QByteArray rawBytes;
            if (!extractBytesFromValue(srcVal, &rawBytes, &why)) { complete(false, {}, why); return; }
            const QString ck = text(params.value("checksum", "none"));
            if (!ck.isEmpty() && ck != QStringLiteral("none")) {
                if (!verifyFrameChecksum(rawBytes, ck, nullptr, &why)) { complete(false, {}, why); return; }
            }
            QJsonObject unpacked;
            if (!unpackBinaryFields(rawBytes, params["fields"], &unpacked, &why)) { complete(false, {}, why); return; }
            const QString container = text(params.value("output")).trimmed();
            const bool flatten = params.value("flatten", true).toBool(true);
            if (!container.isEmpty()) {
                if (!storeVariable(container, unpacked, &why)) { complete(false, {}, why); return; }
            }
            if (flatten || container.isEmpty()) {
                for (auto it = unpacked.begin(); it != unpacked.end(); ++it) {
                    if (!storeVariable(it.key(), it.value(), &why)) { complete(false, {}, why); return; }
                }
            }
            complete(true, unpacked, "Binary fields unpacked");
            return;
        }
        if (type == "regexExtract") {
            bool ok = false;
            const auto srcVal = lookup(vars, text(params["source"]), &ok);
            if (!ok) { complete(false, {}, "Missing input field: " + text(params["source"])); return; }
            QJsonObject extracted;
            QJsonArray captures;
            if (!extractRegexVariables(text(srcVal), text(params["pattern"]), text(params["variables"]),
                                       text(params.value("valueType", "auto")), &extracted, &captures, &why)) {
                complete(false, {}, why);
                return;
            }
            for (auto it = extracted.begin(); it != extracted.end(); ++it) {
                if (!storeVariable(it.key(), it.value(), &why)) { complete(false, {}, why); return; }
            }
            QJsonObject out = extracted;
            out[QStringLiteral("_captures")] = captures;
            complete(true, out, "Regex variables extracted");
            return;
        }
        if (type == "assert" || type == "branch") {
            const auto relation = text(params.value("relation", params.value("operator", "equals")));
            if (relation == "expression") {
                const QString expr = text(params.value("expression", params.value("expected")));
                const QJsonValue eval = evaluateExpression(expr, vars, &why);
                if (!why.isEmpty()) { complete(false, {}, why); return; }
                const bool matched = isTruthValue(eval);
                QJsonObject output{{"expression", expr}, {"evaluated", eval}, {"matched", matched}};
                complete(type == "branch" || matched, output,
                         matched ? QStringLiteral("Condition passed") : QStringLiteral("Condition did not match"),
                         type == "branch" ? (matched ? QStringLiteral("true") : QStringLiteral("false")) : QString{});
                return;
            }
            const auto source = text(params.value("source", params.value("variable")));
            bool found = false;
            const auto actual = lookup(vars, source, &found);
            if (!found && relation != "exists") { complete(false, {}, "Missing input field: " + source); return; }
            bool valid = false;
            const bool matched = compare(actual, params["expected"], relation, &valid);
            if (!valid) { complete(false, {}, "Comparison requires valid relation and operand types"); return; }
            QJsonObject output{{"actual", actual}, {"expected", params["expected"]}, {"matched", matched}};
            complete(type == "branch" || matched, output,
                     matched ? QStringLiteral("Condition passed") : QStringLiteral("Condition did not match"),
                     type == "branch" ? (matched ? QStringLiteral("true") : QStringLiteral("false")) : QString{});
            return;
        }
        if (type == "log") {
            complete(true, {}, text(params["text"]).left(2048));
            return;
        }
        if (type == "raw") {
            const QString handle = normalizeHandle(params);
            if (rawPool.find(handle) != rawPool.end()) {
                complete(false, {}, "Close the current persistent resource before binding raw");
                return;
            }
            const auto ownership = text(params.value("ownership", "borrow"));
            const bool owned = (ownership == "owned" || ownership == "流程建立并释放");

            RawSlot slot;
            slot.ownsConnection = owned;

            if (!owned) {
                SessionController* target = nullptr;
                if (namedSessionProvider && handle != QStringLiteral("default"))
                    target = namedSessionProvider(handle);
                if (!target) target = provided;
                if (!target) { complete(false, {}, "No stable raw session was provided"); return; }
                if (target == provided && target->sessionEpoch() != providedEpoch) {
                    complete(false, {}, "Raw session was destroyed or manually replaced");
                    return;
                }
                if (!target->connected()) {
                    complete(false, {}, "Borrowing requires the provided session to be connected");
                    return;
                }
                if (params["config"].isObject()) {
                    ConnectionConfig expected;
                    if (!workflowConnectionConfigFromJson(params["config"].toObject(), &expected, &why) ||
                        workflowConnectionConfigToJson(expected) != workflowConnectionConfigToJson(target->config())) {
                        complete(false, {}, "Borrowed session differs from selected configuration snapshot");
                        return;
                    }
                }
                slot.session = target;
                slot.epoch = target->sessionEpoch();
                rawPool.emplace(handle, std::move(slot));
                lastBoundKind[handle] = QStringLiteral("raw");
                emit q->resourceChanged();
                if (live(token))
                    complete(true, {{"handle", handle}, {"ownership", "borrow"}}, "Raw session bound");
                return;
            } else {
                ConnectionConfig config;
                if (!workflowConnectionConfigFromJson(params["config"].toObject(), &config, &why)) {
                    complete(false, {}, why);
                    return;
                }
                // For the default handle, reuse `provided` when available and idle so main-window
                // display & profile tracking work identically; for secondary handles (or when
                // `provided` is absent), allocate a dedicated internal SessionController.
                SessionController* target = nullptr;
                if (handle == QStringLiteral("default") && provided && !sessionAlreadyUsedByPool(provided)) {
                    if (provided->connected() || provided->connecting()) {
                        complete(false, {}, "Existing session must be explicitly stopped before establishing an owned resource");
                        return;
                    }
                    target = provided;
                } else {
                    slot.internalOwned = std::make_unique<SessionController>();
                    target = slot.internalOwned.get();
                }
                slot.session = target;
                const auto expectedEpoch = target->sessionEpoch() + 1;
                slot.epoch = expectedEpoch;
                target->start(config);
                if (!live(token)) return;
                if (target->sessionEpoch() != expectedEpoch) {
                    complete(false, {}, "Raw session was destroyed or manually replaced");
                    return;
                }
                const bool alreadyConnected = target->connected();
                const int connTimeout = number(params.value("timeout", config.connectTimeoutMs), 5000);
                rawPool.emplace(handle, std::move(slot));
                lastBoundKind[handle] = QStringLiteral("raw");
                emit q->resourceChanged();
                if (!live(token)) return;
                if (alreadyConnected) {
                    complete(true, {{"handle", handle}, {"ownership", "owned"}}, "Raw session bound");
                } else {
                    activeHandle = handle;
                    waitingKind = QStringLiteral("rawConnect");
                    deadline = clock.elapsed() + connTimeout;
                }
                return;
            }
        }
        if (type == "serialLines") {
            const QString handle = normalizeHandle(params);
            auto it = rawPool.find(handle);
            if (it == rawPool.end() || !it->second.session || !it->second.session->connected()) {
                complete(false, {}, "Requested resource is not bound");
                return;
            }
            auto* sess = it->second.session.data();
            const bool curDtr = sess->serialDtr();
            const bool curRts = sess->serialRts();
            const QString dtrMode = text(params.value("dtr", "keep"));
            const QString rtsMode = text(params.value("rts", "keep"));
            const bool nextDtr = dtrMode == "high" ? true : dtrMode == "low" ? false : curDtr;
            const bool nextRts = rtsMode == "high" ? true : rtsMode == "low" ? false : curRts;
            const int pulseMs = std::clamp(number(params.value("pulseMs", 0), 0), 0, 10000);
            sess->setSerialLines(nextDtr, nextRts);
            if (pulseMs > 0) {
                pulseRestoreDtr = dtrMode == "keep" ? nextDtr : !nextDtr;
                pulseRestoreRts = rtsMode == "keep" ? nextRts : !nextRts;
                activeHandle = handle;
                waitingKind = QStringLiteral("serialPulse");
                delayEnd = clock.elapsed() + pulseMs;
            } else {
                complete(true, {{"handle", handle}, {"dtr", nextDtr}, {"rts", nextRts}}, "Serial control lines updated");
            }
            return;
        }
        if (type == "http") {
            // Stateless HTTP: never blocks or terminates concurrent Raw or WebSocket resources!
            auto* client = ensureHttpClient();
            waitingKind = QStringLiteral("http");
            params.insert("maxResponseBytes", std::min({plan.limits.maxMessageBytes, 8 * 1024 * 1024, number(params.value("maxResponseBytes", number(params.value("limit", 8), 8) * 1024 * 1024), plan.limits.maxMessageBytes)}));
            const auto totalTimeout = number(params.value("timeoutMs", params.value("timeout", 10000)), 10000);
            params.insert("timeoutMs", totalTimeout);
            params.insert("connectTimeoutMs", number(params.value("connectTimeoutMs", params.value("connectTimeout", std::min(5000, totalTimeout))), std::min(5000, totalTimeout)));
            deadline = clock.elapsed() + totalTimeout;
            client->httpRequest(operation, params);
            return;
        }
        if (type == "ws") {
            const QString handle = normalizeHandle(params);
            if (wsPool.contains(handle) && wsPool[handle] && wsPool[handle]->webSocketConnected()) {
                complete(false, {}, "Close the current persistent resource before WebSocket connection");
                return;
            }
            auto* client = ensureWsClient(handle);
            activeHandle = handle;
            waitingKind = QStringLiteral("wsConnect");
            params.insert("maxMessageBytes", std::min({plan.limits.maxMessageBytes, 8 * 1024 * 1024, number(params.value("maxMessageBytes", number(params.value("limit", 8), 8) * 1024 * 1024), plan.limits.maxMessageBytes)}));
            const auto totalTimeout = number(params.value("timeoutMs", params.value("timeout", 10000)), 10000);
            params.insert("timeoutMs", totalTimeout);
            params.insert("connectTimeoutMs", number(params.value("connectTimeoutMs", params.value("connectTimeout", std::min(5000, totalTimeout))), std::min(5000, totalTimeout)));
            deadline = clock.elapsed() + totalTimeout;
            client->connectWebSocket(operation, params);
            return;
        }
        if (type == "close") {
            const QString handle = normalizeHandle(params);
            const QString kind = resolveTargetKind(handle);
            if (kind == QStringLiteral("raw") && rawPool.find(handle) != rawPool.end()) {
                releaseRawHandle(handle);
                emit q->resourceChanged();
                if (live(token)) complete(true, {{"handle", handle}}, "Raw resource released; borrowed connection retained");
            } else if (kind == QStringLiteral("ws") && wsPool.contains(handle) && wsPool[handle]) {
                activeHandle = handle;
                waitingKind = QStringLiteral("wsClose");
                deadline = clock.elapsed() + 5000;
                wsPool[handle]->closeWebSocket(operation, number(params.value("code", 1000), 1000), text(params["reason"]));
            } else {
                complete(false, {}, "No persistent resource to close");
            }
            return;
        }
        if (type == "send" || type == "sendWait" || type == "wait") {
            const QString handle = normalizeHandle(params);
            const QString kind = resolveTargetKind(handle);
            if (kind.isEmpty() ||
                (kind == QStringLiteral("raw") && rawPool.find(handle) == rawPool.end()) ||
                (kind == QStringLiteral("ws") && (!wsPool.contains(handle) || !wsPool[handle] || !wsPool[handle]->webSocketConnected()))) {
                complete(false, {}, "Requested resource is not bound");
                return;
            }
            QByteArray bytes;
            if (type != "wait" && !payload(&bytes, &why)) { complete(false, {}, why); return; }
            if (type != "send" && !armWait(handle, kind, &why)) { complete(false, {}, why); return; }
            if (type == "wait") return;

            if (kind == QStringLiteral("raw")) {
                if (!sendRaw(handle, bytes, &why)) {
                    if (live(token)) complete(false, {}, why);
                    return;
                }
                if (!live(token)) return;
                if (type == "send") {
                    complete(true, {{"handle", handle}, {"admitted", true}, {"bytes", bytes.size()}, {"hex", formatUpperHex(bytes)}, {"localWriteCompleted", false}, {"peerAcknowledged", false}},
                             "Send admitted to bounded local queue");
                }
            } else if (kind == QStringLiteral("ws") && wsPool.contains(handle) && wsPool[handle]) {
                activeHandle = handle;
                waitingKind = (type == "sendWait") ? QStringLiteral("wsSendWait") : QStringLiteral("wsSend");
                deadline = clock.elapsed() + number(params.value("timeout", 5000), 5000);
                wsPool[handle]->sendWebSocket(operation, bytes, text(params.value("messageType", "text")) == "binary");
            } else {
                complete(false, {}, "No communication resource is bound");
            }
            return;
        }
        complete(false, {}, "Unsupported execution node type");
    }

    void message(const QByteArray& data, bool binary = false, bool fromWs = false) {
        if (!active() || !inOperation) return;
        if (data.size() > plan.limits.maxMessageBytes) { complete(false, {}, "Received message exceeds limit"); return; }
        if (fromWs && params.contains("messageType") && ((text(params["messageType"]) == "binary") != binary)) return;

        const auto mode = text(params.value("match", "any"));
        bool matched = (mode == "any" || mode == "任意完整消息");
        bool checksumVerified = false;
        QJsonArray regexCaptures;

        QJsonValue parsed(QJsonValue::Undefined);
        QJsonParseError error;
        const auto json = QJsonDocument::fromJson(data, &error);
        if (error.error == QJsonParseError::NoError) {
            parsed = json.isObject() ? QJsonValue(json.object()) : QJsonValue(json.array());
            if (!boundedJson(parsed, plan.limits.maxVariableBytes)) {
                complete(false, {}, "Received JSON exceeds depth/entry/variable limits");
                return;
            }
        }

        if (mode == "json" || mode == "JSON 字段") {
            if (parsed.isUndefined()) return;
            bool ok = false;
            const auto actual = lookup(parsed, text(params.value("path", "$")), &ok);
            if (!ok) return;
            bool valid = false;
            matched = compare(actual, params["expected"], text(params.value("operator", "equals")), &valid);
            if (!valid) { complete(false, {}, "Invalid message comparison"); return; }
        } else if (mode == "regex" || mode == "正则表达式") {
            const bool useGbk = text(params["expectedFormat"]) == "GBK";
            const QString decodedText = useGbk ? decodeGbkText(data) : QString::fromUtf8(data);
            QRegularExpression re(text(params["expected"]), QRegularExpression::MultilineOption);
            if (!re.isValid()) { complete(false, {}, "Invalid regular expression pattern"); return; }
            const auto m = re.match(decodedText);
            matched = m.hasMatch();
            if (matched) {
                for (int i = 0; i <= m.lastCapturedIndex() && i <= 32; ++i)
                    regexCaptures.append(m.captured(i));
            }
        } else if (mode == "checksum" || mode == "校验码通过") {
            QString ckKind = text(params.value("expected", params.value("checksum", "ModbusCRC16")));
            if (ckKind.isEmpty() || ckKind == "none") ckKind = QStringLiteral("ModbusCRC16");
            matched = verifyFrameChecksum(data, ckKind, nullptr, nullptr);
            checksumVerified = matched;
        } else if (!matched) {
            QString why;
            const QString expFmt = text(params["expectedFormat"]);
            const bool hex = expFmt == "HEX" || (params["expectedFormat"].isUndefined() && text(params["format"]) == "HEX");
            const QString textEnc = (expFmt == "GBK") ? QStringLiteral("GBK") : QStringLiteral("UTF-8");
            const auto expected = encodePayload(text(params["expected"]), hex, textEnc, "none", &why);
            if (!why.isEmpty()) { complete(false, {}, "Invalid expected bytes: " + why); return; }
            if (mode == "prefix" || mode == "字节前缀") matched = data.startsWith(expected);
            else if (mode == "contains" || mode == "字节包含") matched = data.contains(expected);
            else matched = (data == expected);
        }

        if (!matched) return;

        QJsonObject output = parsed.isObject() ? parsed.toObject() : QJsonObject{};
        output["length"] = data.size();
        output["bytesBase64"] = QString::fromLatin1(data.toBase64());
        output["hex"] = formatUpperHex(data);
        output["text"] = QString::fromUtf8(data);
        output["textGbk"] = decodeGbkText(data);
        output["binary"] = binary;
        if (checksumVerified) output["checksumValid"] = true;
        if (!regexCaptures.isEmpty()) output["captures"] = regexCaptures;
        if (parsed.isArray()) output["json"] = parsed;

        QString why;
        if (!storeVariable(text(params.value("output", "message")), output, &why)) {
            complete(false, {}, why);
            return;
        }
        complete(true, output, "Business response matched");
    }

    void consume(RawSlot& slot, const DataRecord& record) {
        if (!inOperation || waitingKind != QStringLiteral("rawWait")) return;
        const auto filter = params["sourceFilter"].toObject();
        if (filter.contains("address") && text(filter["address"]).toStdString() != record.peer.address) return;
        if (filter.contains("port") && number(filter["port"], -1) != record.peer.port) return;
        if (filter.contains("clientId") && text(filter["clientId"]) != QString::number(record.connectionId)) return;
        if (!record.payload) return;
        if (record.payload->size() > size_t(plan.limits.maxMessageBytes)) {
            complete(false, {}, "Raw read exceeds message assembly limit");
            return;
        }
        const QByteArray bytes(reinterpret_cast<const char*>(record.payload->data()), qsizetype(record.payload->size()));
        if (record.transport == TransportKind::Udp) {
            message(bytes);
            return;
        }
        // If no explicit framing was set on the node, SessionController's own framing already segmented records
        if (!params["framing"].isObject()) {
            message(bytes);
            return;
        }
        if (slot.assemblyClient && slot.assemblyClient != record.connectionId) {
            complete(false, {}, "Stream source changed while assembling frame");
            return;
        }
        slot.assemblyClient = record.connectionId;
        if (slot.assembly.size() + bytes.size() > plan.limits.maxMessageBytes) {
            complete(false, {}, "Stream assembly exceeds message limit");
            return;
        }
        slot.assembly += bytes;
        slot.lastAssemblyRxMs = clock.elapsed();

        const Parameters f = params["framing"].toObject();
        const auto mode = text(f["mode"]);
        if (mode == "timeout") {
            // Idle-gap framing flushes inside tick() once silence >= idleMs
            return;
        }
        for (int frames = 0; frames < 4096 && inOperation && waitingKind == QStringLiteral("rawWait"); ++frames) {
            int size = -1, strip = 0;
            QByteArray frame;
            if (mode == "fixed") {
                size = number(f["length"], -1);
            } else if (mode == "delimiter") {
                QString why;
                const auto delimiter = encodePayload(text(f["delimiter"]), text(f["delimiterFormat"]) == "HEX", "UTF-8", "none", &why);
                if (!why.isEmpty() || delimiter.isEmpty()) { complete(false, {}, "Invalid stream delimiter"); return; }
                const auto offset = slot.assembly.indexOf(delimiter);
                if (offset < 0) return;
                size = int(offset + delimiter.size());
                strip = f["includeDelimiter"].toBool(false) ? 0 : int(delimiter.size());
            } else if (mode == "lengthHeader") {
                const int offset = number(f.value("offset", 0), 0), header = number(f["headerBytes"], 0), headerEnd = offset + header;
                if (header < 1 || header > 4 || offset < 0 || offset > 64) { complete(false, {}, "Invalid length header"); return; }
                if (slot.assembly.size() < headerEnd) return;
                std::uint64_t length = 0;
                for (int i = 0; i < header; ++i) {
                    const int pos = text(f.value("byteOrder", "big")) == "little" ? header - i - 1 : i;
                    length = (length << 8) | static_cast<unsigned char>(slot.assembly[offset + pos]);
                }
                const auto total = f["includesHeader"].toBool(false) ? length : length + std::uint64_t(headerEnd);
                if (total < std::uint64_t(headerEnd) || total > std::uint64_t(plan.limits.maxMessageBytes)) {
                    complete(false, {}, "Length header exceeds message limit");
                    return;
                }
                size = int(total);
                strip = -headerEnd;
            } else {
                complete(false, {}, "Unsupported stream framing");
                return;
            }
            if (size < 1 || size > plan.limits.maxMessageBytes) { complete(false, {}, "Invalid frame length"); return; }
            if (slot.assembly.size() < size) return;
            frame = slot.assembly.left(size);
            slot.assembly.remove(0, size);
            if (strip > 0) frame.chop(strip);
            else if (strip < 0) frame.remove(0, -strip);
            message(frame);
        }
    }

    void tick() {
        if (!active()) return;
        const auto token = generation;
        if (clock.elapsed() >= plan.limits.maxDurationMs) {
            finish(WorkflowRunState::Failed, "Workflow deadline exceeded");
            return;
        }
        for (const auto& kv : rawPool) {
            const auto& h = kv.first;
            const auto& slot = kv.second;
            if (!slot.session || slot.session->sessionEpoch() != slot.epoch) {
                finish(WorkflowRunState::Failed, "Raw session was destroyed or manually replaced");
                return;
            }
            if (!slot.session->connected() && !(waitingKind == QStringLiteral("rawConnect") && activeHandle == h)) {
                if (inOperation) complete(false, {}, "Raw session disconnected");
                else finish(WorkflowRunState::Failed, "Raw session disconnected");
                return;
            }
        }
        if (!inOperation) {
            queueStep();
            return;
        }
        if (waitingKind == QStringLiteral("delay")) {
            if (clock.elapsed() >= delayEnd)
                complete(true, {{"duration", number(params.value("duration", 1000), 1000)}}, "Delay completed");
            return;
        }
        if (waitingKind == QStringLiteral("retryDelay")) {
            if (clock.elapsed() >= delayEnd) {
                inOperation = false;
                waitingKind.clear();
                queueStep();
            }
            return;
        }
        if (waitingKind == QStringLiteral("serialPulse")) {
            if (clock.elapsed() >= delayEnd) {
                auto it = rawPool.find(activeHandle);
                if (it != rawPool.end() && it->second.session && it->second.session->connected()) {
                    it->second.session->setSerialLines(pulseRestoreDtr, pulseRestoreRts);
                }
                complete(true, {{"handle", activeHandle}, {"dtr", pulseRestoreDtr}, {"rts", pulseRestoreRts}},
                         "Serial pulse completed");
            }
            return;
        }
        if (waitingKind == QStringLiteral("rawConnect")) {
            auto it = rawPool.find(activeHandle);
            if (it != rawPool.end() && it->second.session && it->second.session->connected()) {
                complete(true, {{"handle", activeHandle}, {"ownership", "owned"}}, "Raw connection established");
                return;
            }
        }
        if (waitingKind == QStringLiteral("rawWait")) {
            auto it = rawPool.find(activeHandle);
            if (it != rawPool.end() && it->second.observer && it->second.session) {
                auto& slot = it->second;
                auto batch = slot.session->takeRawObservation(slot.observer);
                if (!batch.error.isEmpty() || batch.epoch != slot.epoch) {
                    complete(false, {}, batch.error.isEmpty() ? QStringLiteral("Raw observer epoch changed") : batch.error);
                    return;
                }
                for (const auto& e : batch.events) {
                    const auto filter = params["sourceFilter"].toObject();
                    const bool selectedClient = !filter.contains("clientId") || text(filter["clientId"]) == QString::number(e.connectionId);
                    if (e.kind == EventKind::SendRejected || e.kind == EventKind::ReceiveTruncated ||
                        e.kind == EventKind::Disconnected || (e.kind == EventKind::ClientRemoved && selectedClient) ||
                        e.kind == EventKind::Error) {
                        complete(false, {}, QString::fromStdString(e.message));
                        return;
                    }
                }
                for (const auto& r : batch.records) {
                    consume(slot, r);
                    if (!live(token) || !inOperation || waitingKind != QStringLiteral("rawWait")) return;
                }
                // Check idle-timeout stream framing flush
                if (live(token) && inOperation && waitingKind == QStringLiteral("rawWait") && !slot.assembly.isEmpty()) {
                    const Parameters f = params["framing"].toObject();
                    if (text(f["mode"]) == QStringLiteral("timeout")) {
                        const int idleMs = std::clamp(number(f.value("idleMs", 20), 20), 5, 5000);
                        if (clock.elapsed() - slot.lastAssemblyRxMs >= idleMs) {
                            QByteArray frame = std::move(slot.assembly);
                            slot.assembly.clear();
                            message(frame);
                            if (!live(token) || !inOperation || waitingKind != QStringLiteral("rawWait")) return;
                        }
                    }
                }
            }
        }
        if (live(token) && inOperation && !waitingKind.isEmpty() && clock.elapsed() >= deadline) {
            if (waitingKind == QStringLiteral("http") && httpClient) httpClient->cancelAll();
            if (waitingKind.startsWith(QStringLiteral("ws")) && wsPool.contains(activeHandle) && wsPool[activeHandle])
                wsPool[activeHandle]->cancelAll();
            complete(false, {}, "Operation timed out");
        }
    }

    bool beginExecution(const WorkflowDocument& document, const QString& startNodeId,
                        const QJsonObject& seedVariables, bool singleNode, bool initialStepMode, QString* error) {
        if (error) error->clear();
        auto reject = [&](const QString& why) { if (error) *error = userMessage(why); return false; };
        if (active()) return reject("A workflow is already active");

        if (!singleNode) {
            const auto issues = document.validate();
            if (!issues.isEmpty()) return reject(issues.first().message);
        } else {
            bool foundTarget = false;
            for (const auto& n : document.nodes) if (n.id == startNodeId) foundTarget = true;
            if (!foundTarget) return reject("Execution node does not exist");
        }

        auto prov = sessionProvider ? sessionProvider() : nullptr;
        for (const auto& node : document.nodes) {
            if (singleNode && node.id != startNodeId) continue;
            if (node.type == "raw") {
                const QString handle = normalizeHandle(node.parameters);
                const QString ownership = text(Parameters(node.parameters).value("ownership", "borrow"));
                const bool owned = (ownership == "owned" || ownership == "流程建立并释放");
                SessionController* target = nullptr;
                if (!owned && namedSessionProvider && handle != QStringLiteral("default"))
                    target = namedSessionProvider(handle);
                if (!target) target = prov;
                if (!owned && !target) return reject("Workflow requires a provided stable raw session");
                if (target && target->periodicActive() && (!owned || handle == QStringLiteral("default")))
                    return reject("Stop periodic sending before running this workflow");
            }
        }

        plan = document;
        nodes.clear(); edges.clear(); results.clear(); loops.clear();
        forEachStates.clear(); retriesDone.clear(); traversedEdges.clear(); entries.clear();
        // Inject active Engineering Project shared variables as the lowest-precedence base layer,
        // overridden by workflow initialVariables and runtime seedVariables.
        vars = activeWorkspaceProject().projectVariables;
        for (auto it = document.initialVariables.begin(); it != document.initialVariables.end(); ++it)
            vars[it.key()] = it.value();
        for (auto it = seedVariables.begin(); it != seedVariables.end(); ++it)
            vars[it.key()] = it.value();

        const auto defs = workflowNodeDefinitions();
        QString resolvedStart = startNodeId;
        for (const auto& node : document.nodes) {
            auto snapshot = node;
            for (const auto& def : defs) {
                if (def.type == node.type) {
                    auto merged = def.defaults;
                    for (auto it = node.parameters.begin(); it != node.parameters.end(); ++it)
                        merged[it.key()] = it.value();
                    snapshot.parameters = merged;
                    break;
                }
            }
            nodes[node.id] = snapshot;
            results[node.id] = {};
            if (resolvedStart.isEmpty() && node.type == "start") resolvedStart = node.id;
        }
        if (resolvedStart.isEmpty() || !nodes.contains(resolvedStart))
            return reject("Execution node does not exist");

        for (const auto& edge : document.edges)
            edges[edge.from + "/" + edge.port] = edge.to;

        next = resolvedStart;
        provided = prov;
        providedEpoch = prov ? prov->sessionEpoch() : 0;
        current.clear();
        id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        steps = 0;
        operationSequence = 0;
        scheduled = inOperation = false;
        stepMode = initialStepMode;
        singleNodeRun = singleNode;
        justSteppedPastBreakpoint = (!startNodeId.isEmpty() || initialStepMode) ? resolvedStart : QString{};
        clock.restart();
        state = WorkflowRunState::Running;
        const auto token = ++generation;
        timer.start();
        emit q->logsChanged(); if (!live(token)) return true;
        emit q->variablesChanged(); if (!live(token)) return true;
        emit q->stateChanged(); if (live(token)) queueStep();
        return true;
    }
};

WorkflowRunner::WorkflowRunner(QObject* parent) : QObject(parent), d(std::make_unique<Impl>(this)) {}
WorkflowRunner::~WorkflowRunner() { blockSignals(true); if (d->active()) d->finish(WorkflowRunState::Stopped, "Runner destroyed"); }

void WorkflowRunner::setSessionProvider(std::function<SessionController*()> provider) { d->sessionProvider = std::move(provider); }
void WorkflowRunner::setNamedSessionProvider(std::function<SessionController*(const QString& handle)> provider) { d->namedSessionProvider = std::move(provider); }
void WorkflowRunner::setNamedSessionsListingProvider(std::function<QStringList()> provider) { d->namedSessionsListingProvider = std::move(provider); }
void WorkflowRunner::setProfilesProvider(std::function<QVector<ConnectionConfig>()> provider) { d->profilesProvider = std::move(provider); }
QStringList WorkflowRunner::availableNamedSessions() const { return d->namedSessionsListingProvider ? d->namedSessionsListingProvider() : QStringList{}; }

bool WorkflowRunner::start(const WorkflowDocument& document, QString* error) {
    return d->beginExecution(document, {}, {}, false, false, error);
}

bool WorkflowRunner::startFromNode(const WorkflowDocument& document, const QString& startNodeId,
                                   const QJsonObject& seedVariables, bool singleNodeOnly, QString* error) {
    return d->beginExecution(document, startNodeId, seedVariables, singleNodeOnly, false, error);
}

bool WorkflowRunner::stepOver(const WorkflowDocument& fallbackDoc, QString* error) {
    if (error) error->clear();
    if (!d->active()) {
        return d->beginExecution(fallbackDoc, {}, {}, false, true, error);
    }
    if (d->state == WorkflowRunState::Paused && !d->inOperation) {
        d->stepMode = true;
        d->justSteppedPastBreakpoint = d->next;
        d->state = WorkflowRunState::Running;
        const auto token = d->generation;
        emit stateChanged();
        if (d->live(token)) d->queueStep();
        return true;
    }
    if (d->state == WorkflowRunState::Running) {
        d->stepMode = true;
        return true;
    }
    return false;
}

void WorkflowRunner::stop() { d->finish(WorkflowRunState::Stopped, "Stopped by user; admitted writes cannot be recalled"); }
void WorkflowRunner::pause() {
    if (d->state == WorkflowRunState::Running) {
        d->stepMode = false;
        d->state = WorkflowRunState::Paused;
        emit stateChanged();
    }
}
void WorkflowRunner::resume() {
    if (d->state == WorkflowRunState::Paused) {
        d->stepMode = false;
        d->state = WorkflowRunState::Running;
        const auto token = d->generation;
        emit stateChanged();
        if (d->live(token)) d->queueStep();
    }
}

void WorkflowRunner::setBreakpoints(const QSet<QString>& nodeIds) { d->bpSet = nodeIds; }
QSet<QString> WorkflowRunner::breakpoints() const { return d->bpSet; }
void WorkflowRunner::toggleBreakpoint(const QString& nodeId) {
    if (d->bpSet.contains(nodeId)) d->bpSet.remove(nodeId);
    else if (!nodeId.isEmpty()) d->bpSet.insert(nodeId);
}

bool WorkflowRunner::setRuntimeVariable(const QString& key, const QJsonValue& value, QString* error) {
    QString why;
    if (!d->storeVariable(key, value, &why)) {
        if (error) *error = userMessage(why);
        return false;
    }
    emit variablesChanged();
    return true;
}

bool WorkflowRunner::active() const { return d->active(); }
WorkflowRunState WorkflowRunner::state() const { return d->state; }
QString WorkflowRunner::runId() const { return d->id; }
QString WorkflowRunner::activeNodeId() const { return d->current; }
QString WorkflowRunner::nextNodeId() const { return d->next; }

QString WorkflowRunner::resourceSummary() const {
    QStringList parts;
    for (const auto& kv : d->rawPool) {
        if (!kv.second.session) continue;
        const QString name = QString::fromStdString(kv.second.session->config().name);
        const QString prefix = kv.first == QStringLiteral("default") ? QString{} : (kv.first + QStringLiteral(": "));
        parts.append(QStringLiteral("%1%2 · %3").arg(prefix, name, kv.second.ownsConnection ? QStringLiteral("流程拥有") : QStringLiteral("借用")));
    }
    for (auto it = d->wsPool.cbegin(); it != d->wsPool.cend(); ++it) {
        if (!it.value()) continue;
        const QString prefix = it.key() == QStringLiteral("default") ? QString{} : (it.key() + QStringLiteral(": "));
        parts.append(prefix + it.value()->resourceSummary());
    }
    return parts.isEmpty() ? QStringLiteral("未绑定资源") : parts.join(QStringLiteral(" | "));
}

QStringList WorkflowRunner::activeResourceHandles() const {
    QStringList handles;
    for (const auto& kv : d->rawPool) handles.append(kv.first);
    for (auto it = d->wsPool.cbegin(); it != d->wsPool.cend(); ++it)
        if (!handles.contains(it.key())) handles.append(it.key());
    return handles;
}

QJsonObject WorkflowRunner::variables() const { return d->vars; }
QVector<WorkflowLogEntry> WorkflowRunner::logs() const { return d->entries; }
WorkflowNodeResult WorkflowRunner::result(const QString& id) const { return d->results.value(id); }
QSet<QString> WorkflowRunner::visitedEdges() const { return d->traversedEdges; }

bool WorkflowRunner::usesSession(const SessionController* session) const {
    if (!d->active() || !session) return false;
    for (const auto& kv : d->rawPool)
        if (kv.second.session == session) return true;
    if (d->provided == session) {
        return std::any_of(d->nodes.begin(), d->nodes.end(), [](const WorkflowNode& node) {
            return node.type == "raw" && Impl::normalizeHandle(node.parameters) == QStringLiteral("default");
        });
    }
    return false;
}

} // namespace portbridge
