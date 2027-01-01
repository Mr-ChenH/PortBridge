#include "portbridge/session_controller.hpp"
#include "portbridge/network_engine.hpp"
#include "recorder.hpp"
#include "serial_engine.hpp"
#include <QElapsedTimer>
#include <QTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <chrono>
#include <condition_variable>
#include <thread>
#include <limits>

namespace portbridge {
struct SessionController::Impl {
    SessionController* owner;
    mutable std::mutex mutex;
    ConnectionConfig configuration;
    Statistics stats;
    bool isConnected = false, isConnecting = false, wanted = false, high = false, paused = false;
    QString status = QStringLiteral("Disconnected"), error;
    Endpoint local;
    std::map<std::uint64_t, ClientInfo> clientMap;
    bool stateDirty = false, clientsDirty = false, dataDirty = false;
    std::deque<QString> errors;
    std::deque<DataRecord> samples;
    size_t sampleBytes = 0, intervalSamples = 0;
    std::uint64_t ordinal = 0, udpSession = 0, generation = 0, nextTcpId = 1;
    std::map<std::uint64_t, std::uint64_t> tcpIds;
    struct Observer {
        std::uint64_t epoch = 0;
        size_t budget = 0, charged = 0;
        std::deque<DataRecord> records;
        std::deque<TransportEvent> events;
        QString error;
    };
    std::map<std::uint64_t, Observer> observers;
    std::uint64_t nextObserverId = 1;
    void fenceObservers(const QString& reason) {
        for (auto& item : observers) {
            auto& o = item.second;
            if (o.error.isEmpty()) o.error = reason;
            o.records.clear(); o.events.clear(); o.charged = 0;
        }
    }
    void observeRecord(const DataRecord& r) {
        if (r.direction != Direction::Receive) return;
        const auto charge = detail::retainedCost(r);
        for (auto& item : observers) {
            auto& o = item.second;
            if (!o.error.isEmpty() || o.epoch != generation) continue;
            if (charge > o.budget - o.charged || o.records.size() + o.events.size() >= 4096) {
                o.error = "Raw observer queue overflow: receive evidence is incomplete";
                o.records.clear(); o.events.clear(); o.charged = 0;
            } else { o.records.push_back(r); o.charged += charge; }
        }
    }
    void observeEvent(const TransportEvent& e) {
        const auto charge = sizeof(TransportEvent) + 128 + e.message.capacity() + e.peer.address.capacity() + e.local.address.capacity();
        for (auto& item : observers) {
            auto& o = item.second;
            if (!o.error.isEmpty() || o.epoch != generation) continue;
            if (charge > o.budget - o.charged || o.records.size() + o.events.size() >= 4096) {
                o.error = "Raw observer queue overflow: transport evidence is incomplete";
                o.records.clear(); o.events.clear(); o.charged = 0;
            } else { o.events.push_back(e); o.charged += charge; }
        }
    }
    struct SequenceState {
        bool initialized = false;
        std::uint64_t base = 0, highest = 0, baseEpoch = 0, highestEpoch = 0;
        std::set<std::pair<std::uint64_t, std::uint64_t>> seen;
    };
    std::map<std::string, SequenceState> sequences;
    size_t sequenceEntries = 0;
    void addMissing(std::uint64_t n) {
        const auto maximum = std::numeric_limits<std::uint64_t>::max();
        stats.sequenceMissing = n > maximum - stats.sequenceMissing ? maximum : stats.sequenceMissing + n;
    }
    void addExpected(std::uint64_t n) {
        const auto maximum = std::numeric_limits<std::uint64_t>::max();
        stats.sequenceExpected = n > maximum - stats.sequenceExpected ? maximum : stats.sequenceExpected + n;
    }
    void finishSequence(const SequenceState& s) {
        if (s.initialized) {
            const auto span = s.highest - s.base;
            addMissing(span - std::uint64_t(s.seen.size() - 1));
            addExpected(span + 1);
        }
    }
    void finishSequences() {
        for (const auto& stream : sequences) finishSequence(stream.second);
        sequences.clear(); sequenceEntries = 0;
    }
    detail::Recorder recorder;
    std::unique_ptr<NetworkEngine> network;
    std::unique_ptr<detail::SerialEngine> serial;
    struct StreamFrameBuffer {
        Bytes bytes;
        DataRecord prototype;
        std::uint64_t lastRxUs = 0;
    };
    std::map<std::uint64_t, StreamFrameBuffer> frameBuffers;
    QByteArray framingDelimiterBytes;
    QTimer frameTimer;
    struct CompiledAutoReply {
        AutoReplyRule source;
        QByteArray matchBytes;
        QByteArray responseBytes;
    };
    struct PendingAutoReply {
        QByteArray payload;
        std::uint64_t dueUs = 0;
        std::uint64_t publicClientId = 0;
        Endpoint peer;
        TransportKind transport = TransportKind::Udp;
        std::uint64_t token = 0;
    };
    bool autoReplyOn = false;
    bool leaseSavedAutoReply = false;
    bool leaseSuspendedAutoReply = false;
    std::uint64_t nextLeaseId = 1;
    SendLeaseToken activeLease;
    QVector<CompiledAutoReply> autoReplyCompiled;
    std::deque<PendingAutoReply> pendingAutoReplies;
    std::uint64_t autoRepliesSent = 0;
    bool reconnectScheduled = false;
    std::uint64_t reconnectDueUs = 0;
    struct Engines { std::unique_ptr<NetworkEngine> network; std::unique_ptr<detail::SerialEngine> serial; };
    struct CleanupState {
        std::mutex mutex;
        std::condition_variable wake;
        std::deque<Engines> retired;
        size_t count = 0;
        bool stopping = false, finished = false;
    };
    struct CallbackGate { std::mutex mutex; bool alive = true; };
    std::shared_ptr<CleanupState> cleanup = std::make_shared<CleanupState>();
    std::shared_ptr<CallbackGate> callbackGate = std::make_shared<CallbackGate>();
    std::thread reaper;
    QTimer pump, periodic;
    QByteArray periodicPayload;
    std::optional<Endpoint> periodicUdpTarget;
    int sent = 0, count = 0;
    std::uint64_t target = 0;
    bool broadcast = false, wasRecording = false;
    std::uint64_t previousRx = 0, previousTx = 0, previousDatagrams = 0, previousFailures = 0;
    QElapsedTimer rateTimer;
    explicit Impl(SessionController* q) : owner(q) {
        reaper = std::thread([state = cleanup] {
            for (;;) {
                Engines old;
                {
                    std::unique_lock<std::mutex> lock(state->mutex);
                    state->wake.wait(lock, [&] { return state->stopping || !state->retired.empty(); });
                    if (state->retired.empty() && state->stopping) { state->finished = true; state->wake.notify_all(); break; }
                    old = std::move(state->retired.front()); state->retired.pop_front();
                }
                old.network.reset(); old.serial.reset();
                { std::lock_guard<std::mutex> lock(state->mutex); --state->count; }
            }
        });
        createEngines();
        pump.setInterval(50); pump.setTimerType(Qt::PreciseTimer);
        QObject::connect(&pump, &QTimer::timeout, q, [this] { poll(); });
        frameTimer.setInterval(10); frameTimer.setTimerType(Qt::PreciseTimer);
        QObject::connect(&frameTimer, &QTimer::timeout, q, [this] { flushTimedOutFrames(); });
        periodic.setTimerType(Qt::PreciseTimer);
        QObject::connect(&periodic, &QTimer::timeout, q, [this] {
            if (!owner->connected() || !owner->send(periodicPayload, target, broadcast, periodicUdpTarget)) { owner->stopPeriodic(); return; }
            if (sent < std::numeric_limits<int>::max()) ++sent;
            emit owner->periodicChanged(); if (count && sent >= count) owner->stopPeriodic();
        });
        rateTimer.start(); pump.start(); frameTimer.start();
    }
    ~Impl() {
        pump.stop(); frameTimer.stop(); periodic.stop();
        { std::lock_guard<std::mutex> lock(callbackGate->mutex); callbackGate->alive = false; }
        retireEngines();
        bool finished;
        {
            std::unique_lock<std::mutex> lock(cleanup->mutex); cleanup->stopping = true; cleanup->wake.notify_all();
            finished = cleanup->wake.wait_for(lock, std::chrono::seconds(3), [&] { return cleanup->finished; });
        }
        if (finished) reaper.join(); else reaper.detach();
        // A detached cleanup worker owns its state/engines, while the closed gate prevents access to this object.
        recorder.stop();
    }
    bool canRetire() { std::lock_guard<std::mutex> lock(cleanup->mutex); return cleanup->count < 4; }
    void retireEngines() {
        std::lock_guard<std::mutex> lock(cleanup->mutex);
        cleanup->retired.push_back({std::move(network), std::move(serial)}); ++cleanup->count; cleanup->wake.notify_one();
    }
    void addError(const QString& message) {
        error = message.left(4096); if (errors.size() == 16) errors.pop_front(); errors.push_back(error); stateDirty = true;
    }
    void createEngines() {
        const auto token = generation;
        NetworkEngine::Callbacks callbacks;
        callbacks.onData = [this, token, gate = callbackGate](const DataRecord& record) {
            std::lock_guard<std::mutex> lock(gate->mutex); return !gate->alive || ingest(record, token);
        };
        callbacks.onEvent = [this, token, gate = callbackGate](const TransportEvent& event) {
            std::lock_guard<std::mutex> lock(gate->mutex); if (gate->alive) receiveEvent(event, token);
        };
        network = std::make_unique<NetworkEngine>(callbacks);
        serial = std::make_unique<detail::SerialEngine>(callbacks);
    }
    std::uint64_t tcpIdentity(std::uint64_t raw) {
        if (!tcpIds.count(raw)) tcpIds[raw] = nextTcpId++;
        return tcpIds[raw];
    }
    void recordEvent(const TransportEvent& source, std::uint64_t publicId) {
        // UDP socket lifecycle belongs to connection state, not the data log.
        // Keep actionable errors/rejections/truncation records and stream events.
        if (source.kind == EventKind::UdpTargetReady ||
            (configuration.kind == TransportKind::Udp &&
             (source.kind == EventKind::Bound || source.kind == EventKind::Disconnected))) return;
        const QStringList names{"Connecting", "Connected", "Bound", "Listening", "Disconnected", "ClientAdded", "ClientRemoved", "Error", "SendRejected", "ReceiveTruncated", "UdpTargetReady"};
        const auto message = QJsonDocument(QJsonObject{{"schemaVersion", 1}, {"event", names.value(int(source.kind), QStringLiteral("Unknown"))}, {"message", detail::text(source.message).left(4096)}, {"connectionId", QString::number(publicId)}, {"localAddress", detail::text(source.local.address)}, {"localPort", source.local.port}}).toJson(QJsonDocument::Compact);
        DataRecord r; r.timestampUs = detail::nowUs(); r.connectionId = source.connectionId; r.peer = source.peer; r.transport = configuration.kind; r.direction = Direction::System;
        r.payload = std::make_shared<const Bytes>(reinterpret_cast<const std::uint8_t*>(message.constData()), reinterpret_cast<const std::uint8_t*>(message.constData()) + message.size());
        const bool tcp = configuration.kind == TransportKind::TcpClient || configuration.kind == TransportKind::TcpServer;
        if (tcp) r.connectionId = publicId;
        store(std::move(r), tcp); // Control records never request TCP/serial retry and never affect RX/TX counters.
    }
    void receiveEvent(const TransportEvent& source, std::uint64_t token) {
        std::lock_guard<std::mutex> lock(mutex);
        if (token != generation) return;
        auto e = source;
        if (e.connectionId && (configuration.kind == TransportKind::TcpClient || configuration.kind == TransportKind::TcpServer)) e.connectionId = tcpIdentity(e.connectionId);
        const bool matching = wanted;
        if (!matching && e.kind != EventKind::SendRejected) return;
        switch (e.kind) {
        case EventKind::Connecting: isConnecting = true; isConnected = false; status = detail::text(e.message); break;
        case EventKind::Connected: case EventKind::Bound: case EventKind::Listening:
            reconnectScheduled = false;
            isConnecting = false; isConnected = true; local = e.local; status = detail::text(e.message); break;
        case EventKind::Disconnected:
            flushAllFrames();
            if (activeLease.valid()) {
                if (leaseSuspendedAutoReply) { autoReplyOn = leaseSavedAutoReply; leaseSuspendedAutoReply = false; }
                activeLease = {};
            }
            clientMap.clear(); tcpIds.clear(); finishSequences(); clientsDirty = true;
            if (wanted && configuration.kind == TransportKind::TcpClient && configuration.autoReconnect) {
                isConnected = false; isConnecting = true;
                reconnectScheduled = true;
                reconnectDueUs = detail::nowUs() + std::uint64_t(std::clamp(configuration.reconnectIntervalMs, 200, 60000)) * 1000ull;
                status = QStringLiteral("等待自动重连…");
            } else {
                isConnected = isConnecting = false; status = detail::text(e.message);
            }
            break;
        case EventKind::ClientAdded: clientMap[e.connectionId] = {e.connectionId, e.peer}; clientsDirty = true; break;
        case EventKind::ClientRemoved:
            flushConnectionFrame(source.connectionId);
            if (activeLease.valid() && activeLease.targetClientId != 0 && activeLease.targetClientId == e.connectionId) {
                if (leaseSuspendedAutoReply) { autoReplyOn = leaseSavedAutoReply; leaseSuspendedAutoReply = false; }
                activeLease = {};
            }
            clientMap.erase(e.connectionId); tcpIds.erase(source.connectionId); clientsDirty = true;
            break;
        case EventKind::Error:
            addError(detail::text(e.message));
            // Only terminal transport events change connection state; UDP may remain receive-only.
            break;
        case EventKind::ReceiveTruncated:
            if (stats.receiveTruncatedDatagrams != std::numeric_limits<std::uint64_t>::max()) ++stats.receiveTruncatedDatagrams;
            addError(detail::text(e.message)); break;
        case EventKind::UdpTargetReady: status = detail::text(e.message); break;
        case EventKind::SendRejected: addError(detail::text(e.message)); break;
        }
        observeEvent(e);
        recordEvent(source, e.connectionId);
        stateDirty = true;
    }
    void analyze(const DataRecord& r) {
        if (!configuration.sequenceAnalysis || r.transport != TransportKind::Udp || r.direction != Direction::Receive || !r.payload || r.payload->size() < configuration.sequenceOffset + 8) return;
        const auto key = std::to_string(r.connectionId) + ":" + r.peer.address + ":" + std::to_string(r.peer.port);
        if (!sequences.count(key) && sequences.size() >= 64) {
            finishSequence(sequences.begin()->second);
            sequenceEntries -= sequences.begin()->second.seen.size(); sequences.erase(sequences.begin());
            addError("Sequence peer limit reached; an old analysis window was discarded");
        }
        auto& state = sequences[key]; std::uint64_t value = 0;
        for (size_t i = 0; i < 8; ++i) { const auto byte = (*r.payload)[configuration.sequenceOffset + i]; if (configuration.sequenceBigEndian) value = (value << 8) | byte; else value |= std::uint64_t(byte) << (i * 8); }
        if (!state.initialized) { state.initialized = true; state.base = state.highest = value; state.seen.insert({0, value}); ++sequenceEntries; return; }
        const auto forward = value - state.highest; // modulo 2^64; the half range defines the forward epoch
        if (forward == (1ull << 63)) {
            finishSequence(state); sequenceEntries -= state.seen.size(); state = {};
            state.initialized = true; state.base = state.highest = value; state.seen.insert({0, value}); ++sequenceEntries;
            addError("Ambiguous half-range sequence jump; analysis epoch reset"); return;
        }
        const bool newer = forward < (1ull << 63);
        if (!newer && state.highest - value > state.highest - state.base) { ++stats.sequenceReordered; return; }
        const auto epoch = newer ? state.highestEpoch + (value < state.highest ? 1 : 0) : state.highestEpoch - (value > state.highest ? 1 : 0);
        const auto position = std::make_pair(epoch, value);
        if (state.seen.count(position)) { ++stats.sequenceDuplicates; return; }
        if (!newer) ++stats.sequenceReordered;
        if (newer) {
            const auto span = state.highest - state.base;
            const auto available = configuration.sequenceWindow - 1 - span;
            if (forward > available) {
                const auto advance = forward - available;
                const auto base = state.base + advance;
                const auto baseEpoch = state.baseEpoch + (base < state.base ? 1 : 0);
                const auto end = state.seen.lower_bound({baseEpoch, base});
                const auto present = std::uint64_t(std::distance(state.seen.begin(), end));
                addMissing(advance - present);
                addExpected(advance);
                state.seen.erase(state.seen.begin(), end); sequenceEntries -= size_t(present);
                state.base = base; state.baseEpoch = baseEpoch;
            }
            state.highest = value; state.highestEpoch = epoch;
        }
        if (sequenceEntries >= 1048576) {
            auto victim = sequences.begin(); if (victim->first == key) ++victim;
            if (victim != sequences.end()) {
                finishSequence(victim->second);
                sequenceEntries -= victim->second.seen.size(); sequences.erase(victim);
                addError("Sequence memory limit reached; an old analysis window was discarded");
            }
        }
        state.seen.insert(position); ++sequenceEntries;
    }
    void emitFrameSlice(const DataRecord& proto, const std::uint8_t* begin, std::size_t length) {
        if (!length) return;
        DataRecord framed = proto;
        framed.timestampUs = detail::nowUs();
        framed.payload = std::make_shared<const Bytes>(begin, begin + length);
        store(std::move(framed));
    }
    void flushConnectionFrame(std::uint64_t rawKey) {
        auto it = frameBuffers.find(rawKey);
        if (it == frameBuffers.end()) return;
        if (!it->second.bytes.empty())
            emitFrameSlice(it->second.prototype, it->second.bytes.data(), it->second.bytes.size());
        frameBuffers.erase(it);
    }
    void flushAllFrames() {
        for (auto& entry : frameBuffers) {
            if (!entry.second.bytes.empty())
                emitFrameSlice(entry.second.prototype, entry.second.bytes.data(), entry.second.bytes.size());
        }
        frameBuffers.clear();
    }
    void flushTimedOutFrames() {
        bool readyData = false;
        std::uint64_t token = 0;
        std::vector<PendingAutoReply> dueReplies;
        {
            std::lock_guard<std::mutex> lock(mutex);
            const auto now = detail::nowUs();
            if (wanted && configuration.framingMode == "timeout" && !frameBuffers.empty()) {
                const auto thresholdUs = std::uint64_t(std::clamp(configuration.framingTimeoutMs, 5, 5000)) * 1000ull;
                for (auto it = frameBuffers.begin(); it != frameBuffers.end();) {
                    if (!it->second.bytes.empty() && now >= it->second.lastRxUs && (now - it->second.lastRxUs) >= thresholdUs) {
                        emitFrameSlice(it->second.prototype, it->second.bytes.data(), it->second.bytes.size());
                        it = frameBuffers.erase(it);
                    } else {
                        ++it;
                    }
                }
            }
            if (wanted && isConnected && autoReplyOn && !pendingAutoReplies.empty()) {
                for (auto it = pendingAutoReplies.begin(); it != pendingAutoReplies.end();) {
                    if (it->token != generation) {
                        it = pendingAutoReplies.erase(it);
                    } else if (now >= it->dueUs) {
                        dueReplies.push_back(std::move(*it));
                        it = pendingAutoReplies.erase(it);
                    } else {
                        ++it;
                    }
                }
            }
            token = generation;
            if (dataDirty && !paused) { readyData = true; dataDirty = false; }
        }
        if (readyData) {
            bool stillCurrent = false;
            { std::lock_guard<std::mutex> lock(mutex); stillCurrent = (generation == token); }
            if (stillCurrent) emit owner->dataAvailable();
        }
        for (const auto& reply : dueReplies) {
            if (owner->sessionEpoch() != reply.token || !owner->connected()) continue;
            bool sentOk = false;
            if (reply.transport == TransportKind::Udp) {
                std::optional<Endpoint> udpDest;
                if (!reply.peer.address.empty() && reply.peer.port > 0) udpDest = reply.peer;
                sentOk = owner->send(reply.payload, 0, false, udpDest);
            } else if (reply.transport == TransportKind::TcpServer) {
                sentOk = owner->send(reply.payload, reply.publicClientId, reply.publicClientId == 0);
            } else {
                sentOk = owner->send(reply.payload);
            }
            if (sentOk) {
                std::lock_guard<std::mutex> lock(mutex);
                ++autoRepliesSent;
            }
        }
    }
    bool ingest(const DataRecord& source, std::uint64_t token) {
        std::lock_guard<std::mutex> lock(mutex);
        if (token != generation || !wanted) return true;
        const bool streamRx = source.direction == Direction::Receive && source.transport != TransportKind::Udp && source.payload && !source.payload->empty();
        if (!streamRx || configuration.framingMode.empty() || configuration.framingMode == "none")
            return store(source);
        constexpr std::size_t maxAssembledBytes = 65536;
        const std::uint64_t key = source.transport == TransportKind::Serial ? 0ull : source.connectionId;
        if (!frameBuffers.count(key) && frameBuffers.size() >= 256)
            flushConnectionFrame(frameBuffers.begin()->first);
        auto& buf = frameBuffers[key];
        buf.prototype = source;
        buf.lastRxUs = detail::nowUs();
        const auto& incoming = *source.payload;
        std::size_t offset = 0;
        while (offset < incoming.size()) {
            const std::size_t room = maxAssembledBytes - std::min(maxAssembledBytes, buf.bytes.size());
            const std::size_t take = std::min(room ? room : maxAssembledBytes, incoming.size() - offset);
            buf.bytes.insert(buf.bytes.end(), incoming.begin() + std::ptrdiff_t(offset), incoming.begin() + std::ptrdiff_t(offset + take));
            offset += take;
            if (configuration.framingMode == "delimiter" && !framingDelimiterBytes.isEmpty()) {
                const auto* delimBegin = reinterpret_cast<const std::uint8_t*>(framingDelimiterBytes.constData());
                const auto* delimEnd = delimBegin + framingDelimiterBytes.size();
                for (;;) {
                    auto found = std::search(buf.bytes.begin(), buf.bytes.end(), delimBegin, delimEnd);
                    if (found == buf.bytes.end()) break;
                    const auto frameLen = std::size_t(std::distance(buf.bytes.begin(), found)) + std::size_t(framingDelimiterBytes.size());
                    emitFrameSlice(buf.prototype, buf.bytes.data(), frameLen);
                    buf.bytes.erase(buf.bytes.begin(), buf.bytes.begin() + std::ptrdiff_t(frameLen));
                }
            }
            if (buf.bytes.size() >= maxAssembledBytes) {
                emitFrameSlice(buf.prototype, buf.bytes.data(), buf.bytes.size());
                buf.bytes.clear();
            }
        }
        if (buf.bytes.empty()) frameBuffers.erase(key);
        return true;
    }
    bool store(DataRecord r, bool normalizedIdentity = false) {
        if (!r.payload) r.payload = std::make_shared<const Bytes>();
        if (!r.timestampUs) r.timestampUs = detail::nowUs();
        // TCP IDs remain identical to clients(); disjoint namespaces prevent serial/UDP collisions.
        if (r.transport == TransportKind::Serial) r.connectionId = (1ull << 63) | generation;
        else if (r.transport == TransportKind::Udp) r.connectionId = (1ull << 62) | udpSession;
        else if (!normalizedIdentity && r.connectionId) r.connectionId = tcpIdentity(r.connectionId);
        r.sequence = ordinal + 1;
        const auto admission = recorder.enqueue(r);
        const bool overflow = admission == detail::Recorder::Admission::Full || admission == detail::Recorder::Admission::Invalid;
        const bool canRetry = r.direction == Direction::Receive && r.transport != TransportKind::Udp;
        if (overflow && canRetry && admission == detail::Recorder::Admission::Full) {
            // A block larger than the total queue cannot ever fit: fail recording instead of deadlocking TCP.
            // The recorder reports Invalid only for format limits; queue impossibility is detected below.
            const auto configuredBudget = recordingBudget;
            if (detail::retainedCost(r) <= configuredBudget) return false;
            recorder.markIncomplete("Record exceeds recording queue budget; capture stopped"); recorder.stop();
        } else if (overflow) {
            recorder.markIncomplete(admission == detail::Recorder::Admission::Invalid ? "Record exceeds capture format limit" : "Recording queue overflow; capture is incomplete");
            if (canRetry) recorder.stop();
        }
        ++ordinal;
        const auto size = r.payload->size();
        if (r.direction == Direction::Receive) { stats.rxBytes += size; if (r.transport == TransportKind::Udp) ++stats.rxDatagrams; }
        else if (r.direction == Direction::Transmit) stats.txBytes += size;
        analyze(r);
        // Publish only after recording admission/retry is resolved, before display
        // omission. Returning false above never exposes a retry block twice.
        observeRecord(r);
        if (autoReplyOn && r.direction == Direction::Receive && !r.payload->empty() && pendingAutoReplies.size() < 128) {
            for (const auto& rule : autoReplyCompiled) {
                if (!rule.source.enabled || rule.matchBytes.isEmpty() || rule.responseBytes.isEmpty()) continue;
                const auto* mBegin = reinterpret_cast<const std::uint8_t*>(rule.matchBytes.constData());
                const auto* mEnd = mBegin + rule.matchBytes.size();
                bool hit = false;
                if (rule.source.matchMode == QStringLiteral("hex_exact"))
                    hit = (r.payload->size() == std::size_t(rule.matchBytes.size())) && std::equal(r.payload->begin(), r.payload->end(), mBegin);
                else
                    hit = std::search(r.payload->begin(), r.payload->end(), mBegin, mEnd) != r.payload->end();
                if (hit) {
                    const auto delayUs = std::uint64_t(std::clamp(rule.source.delayMs, 0, 10000)) * 1000ull;
                    pendingAutoReplies.push_back({rule.responseBytes, detail::nowUs() + delayUs, r.transport == TransportKind::TcpServer ? r.connectionId : 0ull, r.peer, r.transport, generation});
                    break;
                }
            }
        }
        if (overflow && r.transport == TransportKind::Udp && r.direction == Direction::Receive) { ++stats.applicationDroppedRecords; stats.applicationDroppedBytes += size; }
        const size_t byteLimit = high ? 2 * 1024 * 1024 : 10 * 1024 * 1024;
        const size_t recordLimit = high ? 2000 : 50000;
        const auto charge = detail::retainedCost(r);
        if (paused || (high && intervalSamples >= 20) || charge > byteLimit) { ++stats.displayOmitted; return true; }
        ++intervalSamples;
        while (!samples.empty() && (samples.size() >= recordLimit || sampleBytes > byteLimit - charge)) { sampleBytes -= detail::retainedCost(samples.front()); samples.pop_front(); ++stats.displayOmitted; }
        samples.push_back(std::move(r)); sampleBytes += charge; dataDirty = true; return true;
    }
    size_t recordingBudget = 0;
    void poll() {
        bool state, clients, data, active, doReconnect = false;
        ConnectionConfig reconnectCfg;
        std::uint64_t token;
        std::deque<QString> messages;
        {
            std::lock_guard<std::mutex> lock(mutex);
            token = generation;
            if (wanted && reconnectScheduled && detail::nowUs() >= reconnectDueUs) {
                reconnectScheduled = false;
                doReconnect = true;
                reconnectCfg = configuration;
                status = QStringLiteral("正在自动重连…");
                stateDirty = true;
            }
            state = stateDirty; clients = clientsDirty; data = dataDirty && !paused; active = isConnected;
            stateDirty = clientsDirty = dataDirty = false; intervalSamples = 0; messages.swap(errors);
            const auto elapsed = rateTimer.restart();
            if (elapsed > 0) {
                stats.rxBytesPerSecond = double(stats.rxBytes - previousRx) * 1000 / double(elapsed);
                stats.txBytesPerSecond = double(stats.txBytes - previousTx) * 1000 / double(elapsed);
                stats.datagramsPerSecond = double(stats.rxDatagrams - previousDatagrams) * 1000 / double(elapsed);
            }
            previousRx = stats.rxBytes; previousTx = stats.txBytes; previousDatagrams = stats.rxDatagrams;
        }
        if (doReconnect) {
            bool stillCurrent = false;
            { std::lock_guard<std::mutex> lock(mutex); stillCurrent = (generation == token && wanted); }
            if (stillCurrent && network) network->start(reconnectCfg);
        }
        const auto recording = recorder.snapshot();
        if (!active) { if (periodic.isActive()) owner->stopPeriodic(); if (recording.active) recorder.stop(); }
        auto current = [&] { std::lock_guard<std::mutex> lock(mutex); return generation == token; };
        if (state) emit owner->stateChanged();
        if (!current()) return;
        if (clients) emit owner->clientsChanged();
        if (!current()) return;
        if (data) emit owner->dataAvailable();
        for (const auto& message : messages) { if (!current()) return; emit owner->errorOccurred(message); }
        if (!current()) return;
        if (recording.failures != previousFailures) { previousFailures = recording.failures; if (!recording.error.isEmpty()) { { std::lock_guard<std::mutex> lock(mutex); error = recording.error; } emit owner->errorOccurred(recording.error); } }
        if (recording.active != wasRecording) { wasRecording = recording.active; emit owner->recordingChanged(); }
        emit owner->statisticsChanged();
    }
};
SessionController::SessionController(QObject* parent) : QObject(parent), d(std::make_unique<Impl>(this)) {}
SessionController::~SessionController() { stop(); }
void SessionController::start(const ConnectionConfig& c) {
    stop(); const auto error = detail::validateConfig(c);
    if (!error.isEmpty() || (c.kind == TransportKind::Serial && c.serialPort.empty())) {
        const auto message = error.isEmpty() ? QStringLiteral("Serial port name is required") : error;
        { std::lock_guard<std::mutex> lock(d->mutex); d->error = message; d->status = message; } emit errorOccurred(message); emit stateChanged(); return;
    }
    if (!d->canRetire()) {
        const QString message = "Previous connections are still closing; retry after cleanup";
        { std::lock_guard<std::mutex> lock(d->mutex); d->error = message; d->status = message; }
        emit errorOccurred(message); emit stateChanged(); return;
    }
    std::uint64_t startGeneration;
    {
        std::lock_guard<std::mutex> lock(d->mutex); startGeneration = d->generation; d->configuration = c; d->isConnecting = d->wanted = true; d->isConnected = false; d->reconnectScheduled = false; d->pendingAutoReplies.clear(); d->local = {}; d->error.clear(); d->status = "Connecting"; d->sequences.clear(); d->sequenceEntries = 0; d->frameBuffers.clear(); d->framingDelimiterBytes = c.framingMode == "delimiter" ? encodePayload(detail::text(c.framingDelimiter), true, "UTF-8", "none") : QByteArray(); d->stats.sequenceEnabled = c.sequenceAnalysis; if (c.kind == TransportKind::Udp) ++d->udpSession;
    }
    // OS name resolution can finish slowly after cancellation; retire old engines outside the GUI.
    d->retireEngines(); d->createEngines();
    emit stateChanged();
    // Direct Qt subscribers can stop/select/start another configuration while
    // handling Connecting. Never start their replacement engine with old c.
    { std::lock_guard<std::mutex> lock(d->mutex); if (d->generation != startGeneration || !d->wanted) return; }
    if (c.kind == TransportKind::Serial) d->serial->start(c); else d->network->start(c);
}
void SessionController::selectConfiguration(const ConnectionConfig& c) {
    stop();
    {
        std::lock_guard<std::mutex> lock(d->mutex);
        d->configuration = c; d->stats = {}; d->stats.sequenceEnabled = c.sequenceAnalysis && c.kind == TransportKind::Udp;
        d->error.clear(); d->errors.clear(); d->samples.clear(); d->sampleBytes = d->intervalSamples = 0;
        d->dataDirty = d->stateDirty = d->clientsDirty = false;
        d->previousRx = d->previousTx = d->previousDatagrams = 0;
        d->rateTimer.restart();
    }
    d->recorder.resetStatistics(true); d->previousFailures = 0;
    d->sent = 0; d->periodicPayload.clear();
    emit stateChanged(); emit statisticsChanged(); emit dataAvailable(); emit periodicChanged();
}
void SessionController::stop() {
    stopPeriodic();
    { std::lock_guard<std::mutex> lock(d->mutex);
      d->flushAllFrames();
      d->reconnectScheduled = false;
      d->pendingAutoReplies.clear();
      if (d->activeLease.valid()) {
          if (d->leaseSuspendedAutoReply) { d->autoReplyOn = d->leaseSavedAutoReply; d->leaseSuspendedAutoReply = false; }
          d->activeLease = {};
      }
      if (d->wanted || d->isConnected || d->isConnecting) {
          TransportEvent stopped; stopped.kind = EventKind::Disconnected; stopped.message = "Stopped by user or profile switch"; stopped.local = d->local;
          d->recordEvent(stopped, 0);
      }
      d->fenceObservers("Raw session stopped or replaced");
      ++d->generation; d->tcpIds.clear(); d->wanted = d->isConnected = d->isConnecting = false; d->status = "Disconnected"; d->local = {}; d->clientMap.clear(); d->clientsDirty = true;
      d->finishSequences(); }
    stopRecording(); d->serial->stop(); d->network->stop(); emit stateChanged(); emit clientsChanged(); emit statisticsChanged();
}
bool SessionController::send(const QByteArray& payload, std::uint64_t clientId, bool broadcast, std::optional<Endpoint> udpTarget) {
    ConnectionConfig c;
    { std::lock_guard<std::mutex> lock(d->mutex);
      if (!d->isConnected) return false;
      if (d->activeLease.valid()) {
          d->error = QStringLiteral("当前存在独占发送租约（如文件/固件传输），禁止并发发送");
          return false;
      }
      c = d->configuration;
      if (clientId) { bool found = false; for (const auto& entry : d->tcpIds) if (entry.second == clientId) { clientId = entry.first; found = true; break; } if (!found) return false; } }
    if(c.kind==TransportKind::Udp&&!udpTarget)udpTarget=Endpoint{c.remoteAddress,c.remotePort};
    if (payload.isEmpty() && c.kind != TransportKind::Udp) { emit errorOccurred("Empty stream payload"); return false; }
    auto bytes = std::make_shared<const Bytes>(reinterpret_cast<const std::uint8_t*>(payload.constData()), reinterpret_cast<const std::uint8_t*>(payload.constData()) + payload.size());
    if(udpTarget&&c.kind!=TransportKind::Udp)return false;
    const bool accepted = c.kind == TransportKind::Serial ? d->serial->send(bytes) : d->network->send(bytes, clientId, broadcast, udpTarget);
    if (!accepted) { { std::lock_guard<std::mutex> lock(d->mutex); d->error = "Send rejected: disconnected, invalid target or bounded queue full"; } emit errorOccurred(lastError()); }
    return accepted;
}
SendLeaseToken SessionController::acquireExclusiveSendLease(SendOwnerKind kind, std::uint64_t targetClientId, QString* error) {
    if (error) error->clear();
    if (kind == SendOwnerKind::None) {
        if (error) *error = QStringLiteral("无效的发送所有权类型");
        return {};
    }
    if (periodicActive()) {
        if (error) *error = QStringLiteral("周期发送运行中，请先停止再申请独占发送租约");
        return {};
    }
    SendLeaseToken token;
    {
        std::lock_guard<std::mutex> lock(d->mutex);
        if (!d->isConnected) {
            if (error) *error = QStringLiteral("会话未连接，无法授予发送租约");
            return {};
        }
        if (d->activeLease.valid()) {
            if (error) *error = QStringLiteral("当前已有独占发送租约正在运行，请先结束原任务");
            return {};
        }
        if (!d->pendingAutoReplies.empty()) {
            if (error) *error = QStringLiteral("仍有待发自动应答未排空，请稍后重试");
            return {};
        }
        const std::uint64_t pendingBytes = d->configuration.kind == TransportKind::Serial
            ? (d->serial ? d->serial->pendingSendBytes() : 0)
            : (d->network ? d->network->pendingSendBytes() : 0);
        if (pendingBytes > 0) {
            if (error) *error = QStringLiteral("底层发送队列尚有 %1 B 未排空，请等待发送完成后再开始独占传输").arg(pendingBytes);
            return {};
        }
        if (d->configuration.kind == TransportKind::TcpServer && targetClientId != 0) {
            bool found = false;
            for (const auto& entry : d->tcpIds) if (entry.second == targetClientId) { found = true; break; }
            if (!found) {
                if (error) *error = QStringLiteral("目标 TCP 客户端不存在或已断开");
                return {};
            }
        }
        d->leaseSavedAutoReply = d->autoReplyOn;
        d->leaseSuspendedAutoReply = true;
        d->autoReplyOn = false;
        d->activeLease = SendLeaseToken{d->nextLeaseId++, d->generation, targetClientId, kind};
        token = d->activeLease;
    }
    emit stateChanged();
    return token;
}
void SessionController::releaseExclusiveSendLease(const SendLeaseToken& token) {
    if (!token.valid()) return;
    bool released = false;
    {
        std::lock_guard<std::mutex> lock(d->mutex);
        if (!d->activeLease.valid() || d->activeLease.id != token.id) return;
        if (d->leaseSuspendedAutoReply) {
            d->autoReplyOn = d->leaseSavedAutoReply;
            d->leaseSuspendedAutoReply = false;
        }
        d->activeLease = {};
        released = true;
    }
    if (released) emit stateChanged();
}
bool SessionController::isSendLeaseValid(const SendLeaseToken& token) const {
    if (!token.valid()) return false;
    std::lock_guard<std::mutex> lock(d->mutex);
    return d->isConnected && d->activeLease.valid() &&
           d->activeLease.id == token.id &&
           d->activeLease.sessionEpoch == d->generation;
}
bool SessionController::hasExclusiveSendLease() const {
    std::lock_guard<std::mutex> lock(d->mutex);
    return d->activeLease.valid();
}
SendOwnerKind SessionController::activeSendLeaseOwner() const {
    std::lock_guard<std::mutex> lock(d->mutex);
    return d->activeLease.valid() ? d->activeLease.kind : SendOwnerKind::None;
}
bool SessionController::sendWithLease(const SendLeaseToken& token, const QByteArray& payload, std::uint64_t clientId, bool broadcast, std::optional<Endpoint> udpTarget) {
    ConnectionConfig c;
    {
        std::lock_guard<std::mutex> lock(d->mutex);
        if (!d->isConnected || !token.valid() || !d->activeLease.valid() ||
            d->activeLease.id != token.id || d->activeLease.sessionEpoch != d->generation) {
            d->error = QStringLiteral("发送租约已失效（会话已断开、切换或任务已被替换）");
            return false;
        }
        c = d->configuration;
        if (c.kind == TransportKind::TcpServer && d->activeLease.targetClientId != 0 && clientId != d->activeLease.targetClientId) {
            d->error = QStringLiteral("发送目标与独占租约绑定的客户端不一致");
            return false;
        }
        if (clientId) {
            bool found = false;
            for (const auto& entry : d->tcpIds) if (entry.second == clientId) { clientId = entry.first; found = true; break; }
            if (!found) return false;
        }
    }
    if (c.kind == TransportKind::Udp && !udpTarget) udpTarget = Endpoint{c.remoteAddress, c.remotePort};
    if (payload.isEmpty() && c.kind != TransportKind::Udp) { emit errorOccurred("Empty stream payload"); return false; }
    auto bytes = std::make_shared<const Bytes>(reinterpret_cast<const std::uint8_t*>(payload.constData()), reinterpret_cast<const std::uint8_t*>(payload.constData()) + payload.size());
    if (udpTarget && c.kind != TransportKind::Udp) return false;
    const bool accepted = c.kind == TransportKind::Serial ? d->serial->send(bytes) : d->network->send(bytes, clientId, broadcast, udpTarget);
    if (!accepted) { { std::lock_guard<std::mutex> lock(d->mutex); d->error = "Send rejected: disconnected, invalid target or bounded queue full"; } emit errorOccurred(lastError()); }
    return accepted;
}
bool SessionController::startPeriodic(const QByteArray& payload, int intervalMs, int count, std::uint64_t clientId, bool broadcast, std::optional<Endpoint> udpTarget) {
    stopPeriodic();
    if (hasExclusiveSendLease()) { emit errorOccurred(QStringLiteral("当前存在独占发送租约，禁止启动周期发送")); return false; }
    if (!connected() || intervalMs < 1 || intervalMs > 86400000 || count < 0 || (payload.isEmpty() && config().kind != TransportKind::Udp)) { emit errorOccurred("Invalid periodic payload, interval, count or connection"); return false; }
    const auto configuration=config();if(configuration.kind==TransportKind::Udp&&!udpTarget)udpTarget=Endpoint{configuration.remoteAddress,configuration.remotePort};
    if(udpTarget&&(configuration.kind!=TransportKind::Udp||udpTarget->address.empty()||udpTarget->address.size()>253||udpTarget->address.find_first_of(" \t\r\n")!=std::string::npos||!udpTarget->port))return false;
    d->periodicUdpTarget=std::move(udpTarget);
    d->periodicPayload = payload; d->sent = 0; d->count = count; d->target = clientId; d->broadcast = broadcast; d->periodic.start(intervalMs); emit periodicChanged(); return true;
}
bool SessionController::setUdpTarget(const QString& address, int port, QString* error) {
    if (error) error->clear();
    auto reject = [error](const QString& reason) { if (error) *error = reason; return false; };
    if (periodicActive()) return reject(QStringLiteral("请先停止周期发送，再更改 UDP 发送目标。"));
    const auto host = address.trimmed();
    if (host.isEmpty() || host.size() > 253 || std::any_of(host.begin(), host.end(), [](QChar ch) { return ch.isSpace(); }) || port < 1 || port > 65535)
        return reject(QStringLiteral("UDP 发送目标需要有效 IP / 域名和 1–65535 端口。"));
    {
        std::lock_guard<std::mutex> lock(d->mutex);
        if (d->configuration.kind != TransportKind::Udp || !d->isConnected)
            return reject(QStringLiteral("请先绑定 UDP 本地端口。"));
        if (!d->network->setUdpTarget({detail::utf8(host), std::uint16_t(port)}))
            return reject(QStringLiteral("目标正在解析或仍有待发送数据，请稍后重试。"));
        d->configuration.remoteAddress = detail::utf8(host); d->configuration.remotePort = std::uint16_t(port);
    }
    emit stateChanged();
    return true;
}
bool SessionController::udpTargetReady() const { return connected() && config().kind == TransportKind::Udp && d->network->udpTargetReady(); }
void SessionController::stopPeriodic() { if (d->periodic.isActive()) { d->periodic.stop(); emit periodicChanged(); } }
bool SessionController::periodicActive() const { return d->periodic.isActive(); }
int SessionController::periodicSent() const { return d->sent; }
bool SessionController::connected() const { std::lock_guard<std::mutex> lock(d->mutex); return d->isConnected; }
bool SessionController::connecting() const { std::lock_guard<std::mutex> lock(d->mutex); return d->isConnecting; }
QString SessionController::statusText() const { std::lock_guard<std::mutex> lock(d->mutex); return d->status; }
QString SessionController::lastError() const { std::lock_guard<std::mutex> lock(d->mutex); return d->error; }
ConnectionConfig SessionController::config() const { std::lock_guard<std::mutex> lock(d->mutex); return d->configuration; }
Endpoint SessionController::localEndpoint() const { std::lock_guard<std::mutex> lock(d->mutex); return d->local; }
std::vector<ClientInfo> SessionController::clients() const { std::lock_guard<std::mutex> lock(d->mutex); std::vector<ClientInfo> out; for (const auto& item : d->clientMap) out.push_back(item.second); return out; }
void SessionController::disconnectClient(std::uint64_t id) {
    std::uint64_t raw = 0;
    { std::lock_guard<std::mutex> lock(d->mutex); for (const auto& entry : d->tcpIds) if (entry.second == id) raw = entry.first; }
    if (raw) d->network->disconnectClient(raw);
}
void SessionController::setSerialLines(bool dtr, bool rts) {
    { std::lock_guard<std::mutex> lock(d->mutex); d->configuration.dtr = dtr; d->configuration.rts = rts; }
    if (d->serial) d->serial->setLines(dtr, rts);
}
bool SessionController::serialDtr() const {
    std::lock_guard<std::mutex> lock(d->mutex);
    return d->serial && d->isConnected && d->configuration.kind == TransportKind::Serial ? d->serial->dtr() : d->configuration.dtr;
}
bool SessionController::serialRts() const {
    std::lock_guard<std::mutex> lock(d->mutex);
    return d->serial && d->isConnected && d->configuration.kind == TransportKind::Serial ? d->serial->rts() : d->configuration.rts;
}
ModemSignals SessionController::modemSignals() const {
    std::lock_guard<std::mutex> lock(d->mutex);
    if (!d->serial || !d->isConnected || d->configuration.kind != TransportKind::Serial) return {};
    return d->serial->modemSignals();
}
void SessionController::setAutoReplyEnabled(bool enabled) {
    {
        std::lock_guard<std::mutex> lock(d->mutex);
        d->autoReplyOn = enabled;
        if (!enabled) d->pendingAutoReplies.clear();
    }
    emit stateChanged();
}
bool SessionController::autoReplyEnabled() const {
    std::lock_guard<std::mutex> lock(d->mutex);
    return d->autoReplyOn;
}
void SessionController::setAutoReplyRules(const QVector<AutoReplyRule>& rules) {
    QVector<Impl::CompiledAutoReply> compiled;
    compiled.reserve(rules.size());
    for (const auto& r : rules) {
        Impl::CompiledAutoReply item;
        item.source = r;
        const bool matchHex = r.matchMode != QStringLiteral("text_contains");
        QString err;
        item.matchBytes = encodePayload(r.pattern, matchHex, QStringLiteral("UTF-8"), QStringLiteral("none"), &err);
        if (!err.isEmpty()) item.matchBytes.clear();
        item.responseBytes = encodePayload(r.response.input, r.response.hex, r.response.encoding, r.response.eol, &err);
        if (err.isEmpty()) item.responseBytes = appendChecksum(item.responseBytes, r.response.checksum, &err);
        if (!err.isEmpty()) item.responseBytes.clear();
        compiled.push_back(std::move(item));
    }
    {
        std::lock_guard<std::mutex> lock(d->mutex);
        d->autoReplyCompiled = std::move(compiled);
    }
}
QVector<AutoReplyRule> SessionController::autoReplyRules() const {
    std::lock_guard<std::mutex> lock(d->mutex);
    QVector<AutoReplyRule> out;
    out.reserve(d->autoReplyCompiled.size());
    for (const auto& item : d->autoReplyCompiled) out.push_back(item.source);
    return out;
}
std::uint64_t SessionController::autoReplyCount() const {
    std::lock_guard<std::mutex> lock(d->mutex);
    return d->autoRepliesSent;
}
std::uint64_t SessionController::sessionEpoch() const { std::lock_guard<std::mutex> lock(d->mutex); return d->generation; }
std::uint64_t SessionController::observeRaw(std::size_t queueBytes, QString* error) {
    if (error) error->clear();
    std::lock_guard<std::mutex> lock(d->mutex);
    if (!d->wanted || queueBytes < 256 || queueBytes > 64 * 1024 * 1024 || d->observers.size() >= 4) {
        if (error) *error = "Raw observer requires an active session, bounded capacity, and an available slot";
        return 0;
    }
    const auto id = d->nextObserverId++;
    Impl::Observer observer; observer.epoch = d->generation; observer.budget = queueBytes;
    d->observers.emplace(id, std::move(observer)); return id;
}
RawObservation SessionController::takeRawObservation(std::uint64_t observerId) {
    std::lock_guard<std::mutex> lock(d->mutex); RawObservation result;
    const auto it = d->observers.find(observerId);
    if (it == d->observers.end()) { result.error = "Raw observer is no longer registered"; return result; }
    auto& o = it->second; result.epoch = o.epoch; result.error = o.error;
    // One bounded batch; retained buffers release immediately after consumption.
    result.records.assign(std::make_move_iterator(o.records.begin()), std::make_move_iterator(o.records.end()));
    result.events.assign(std::make_move_iterator(o.events.begin()), std::make_move_iterator(o.events.end()));
    o.records.clear(); o.events.clear(); o.charged = 0; return result;
}
void SessionController::removeRawObserver(std::uint64_t observerId) { std::lock_guard<std::mutex> lock(d->mutex); d->observers.erase(observerId); }
void SessionController::setHighSpeed(bool enabled) {
    { std::lock_guard<std::mutex> lock(d->mutex); d->high = enabled; const size_t byteLimit = enabled ? 2 * 1024 * 1024 : 10 * 1024 * 1024; const size_t recordLimit = enabled ? 2000 : 50000; while (!d->samples.empty() && (d->samples.size() > recordLimit || d->sampleBytes > byteLimit)) { d->sampleBytes -= detail::retainedCost(d->samples.front()); d->samples.pop_front(); ++d->stats.displayOmitted; } }
    emit stateChanged();
}
bool SessionController::highSpeed() const { std::lock_guard<std::mutex> lock(d->mutex); return d->high; }
void SessionController::setDisplayPaused(bool paused) { { std::lock_guard<std::mutex> lock(d->mutex); d->paused = paused; if (!paused && !d->samples.empty()) d->dataDirty = true; } emit stateChanged(); }
bool SessionController::displayPaused() const { std::lock_guard<std::mutex> lock(d->mutex); return d->paused; }
void SessionController::clearDisplay() { { std::lock_guard<std::mutex> lock(d->mutex); d->samples.clear(); d->sampleBytes = 0; d->dataDirty = false; } emit dataAvailable(); }
void SessionController::resetStatistics() {
    { std::lock_guard<std::mutex> lock(d->mutex); d->stats = {}; d->stats.sequenceEnabled = d->configuration.sequenceAnalysis; d->sequences.clear(); d->sequenceEntries = 0; d->previousRx = d->previousTx = d->previousDatagrams = 0; d->autoRepliesSent = 0; }
    d->recorder.resetStatistics(); d->previousFailures = 0; emit statisticsChanged();
}
Statistics SessionController::statistics() const {
    Statistics result; bool serial;
    { std::lock_guard<std::mutex> lock(d->mutex); result = d->stats; result.sampleQueueBytes = d->sampleBytes; serial = d->configuration.kind == TransportKind::Serial; }
    const auto recording = d->recorder.snapshot(); result.recordedBytes = recording.bytes; result.recordedRecords = recording.records; result.recordingFailures = recording.failures; result.recordingQueueBytes = recording.queued; result.recordingQueueHighWater = recording.highWater;
    if (!connected() && !connecting()) return result;
    result.pendingSendBytes = serial ? d->serial->pendingSendBytes() : d->network->pendingSendBytes();
    if (!serial) { result.actualReceiveBufferBytes = d->network->actualReceiveBufferBytes(); result.actualSendBufferBytes = d->network->actualSendBufferBytes(); }
    return result;
}
std::vector<DataRecord> SessionController::takeDisplayRecords() {
    std::lock_guard<std::mutex> lock(d->mutex); std::vector<DataRecord> out; if (d->paused) return out;
    size_t bytes = 0;
    while (!d->samples.empty() && out.size() < 256 && bytes < 1024 * 1024) { bytes += d->samples.front().payload->size(); d->sampleBytes -= detail::retainedCost(d->samples.front()); out.push_back(std::move(d->samples.front())); d->samples.pop_front(); }
    if (!d->samples.empty()) d->dataDirty = true;
    return out;
}
bool SessionController::startRecording(const RecordingOptions& options, QString* error) {
    if (error) error->clear();
    if (!connected()) { if (error) *error = "An active connection is required for recording"; return false; }
    { std::lock_guard<std::mutex> lock(d->mutex); d->recordingBudget = options.queueBytes; }
    if (!d->recorder.start(options, error)) return false;
    d->wasRecording = true; emit recordingChanged(); return true;
}
void SessionController::stopRecording() { const bool was = d->recorder.snapshot().active; d->recorder.stop(); if (was) { d->wasRecording = false; emit recordingChanged(); } }
bool SessionController::recording() const { return d->recorder.snapshot().active; }
std::vector<CaptureInfo> SessionController::captures() const { return d->recorder.captures(); }
void SessionController::refreshCaptures(const QString& directory) { d->recorder.refresh(directory); }

std::uint64_t detailSessionTestAccess::generation(const SessionController& session) {
    std::lock_guard<std::mutex> lock(session.d->mutex); return session.d->generation;
}
void detailSessionTestAccess::event(SessionController& session, const TransportEvent& event, std::uint64_t token) { session.d->receiveEvent(event, token); }
bool detailSessionTestAccess::data(SessionController& session, const DataRecord& record, std::uint64_t token) { return session.d->ingest(record, token); }
}
