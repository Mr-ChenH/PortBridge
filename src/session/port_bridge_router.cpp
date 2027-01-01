#include "portbridge/port_bridge_router.hpp"
#include "session_private.hpp"
#include <QPointer>
#include <QTimer>
#include <algorithm>
#include <deque>

namespace portbridge {
namespace {
QString endpointLabel(SessionController* s) {
    if (!s) return QStringLiteral("未绑定");
    const auto cfg = s->config();
    const auto name = detail::text(cfg.name);
    if (cfg.kind == TransportKind::Serial)
        return QStringLiteral("%1 (%2)").arg(name, cfg.serialPort.empty() ? QStringLiteral("串口") : detail::text(cfg.serialPort));
    if (s->connected() && cfg.kind != TransportKind::TcpClient) {
        const auto ep = s->localEndpoint();
        return QStringLiteral("%1 (%2:%3)").arg(name, detail::text(ep.address)).arg(ep.port);
    }
    if (cfg.kind == TransportKind::TcpClient)
        return QStringLiteral("%1 (%2:%3)").arg(name, detail::text(cfg.remoteAddress)).arg(cfg.remotePort);
    return QStringLiteral("%1 (%2:%3)").arg(name, detail::text(cfg.localAddress)).arg(cfg.localPort);
}
} // namespace

struct PortBridgeRouter::Impl {
    PortBridgeRouter* q = nullptr;
    std::unique_ptr<SessionController> ownedA;
    std::unique_ptr<SessionController> ownedB;
    QPointer<SessionController> a;
    QPointer<SessionController> b;
    std::uint64_t obsA = 0;
    std::uint64_t obsB = 0;
    SendLeaseToken leaseA;
    SendLeaseToken leaseB;
    std::optional<Endpoint> lastUdpPeerA;
    std::optional<Endpoint> lastUdpPeerB;
    bool running = false;
    bool attached = false;
    bool pumping = false;
    BridgeDirection dir = BridgeDirection::Bidirectional;
    BridgeStatistics stats;
    QString error;
    std::uint64_t nextSeq = 1;
    std::size_t logBytes = 0;
    std::deque<BridgeLogRecord> logQueue;
    QTimer pumpTimer;
    std::vector<QMetaObject::Connection> connections;

    explicit Impl(PortBridgeRouter* owner) : q(owner) {
        pumpTimer.setInterval(10);
        pumpTimer.setTimerType(Qt::PreciseTimer);
        QObject::connect(&pumpTimer, &QTimer::timeout, q, [this] { pump(); });
    }

    void disconnectSignals() {
        for (auto& conn : connections) QObject::disconnect(conn);
        connections.clear();
    }

    void detachObservers() {
        if (a && obsA) a->removeRawObserver(obsA);
        if (b && obsB) b->removeRawObserver(obsB);
        if (a && leaseA.valid()) a->releaseExclusiveSendLease(leaseA);
        if (b && leaseB.valid()) b->releaseExclusiveSendLease(leaseB);
        obsA = 0;
        obsB = 0;
        leaseA = {};
        leaseB = {};
    }

    bool sendBridgedPayload(SessionController* dst, const QByteArray& bytes,
                            std::uint64_t clientId = 0, bool broadcast = false,
                            const std::optional<Endpoint>& udpTarget = std::nullopt) {
        if (!dst) return false;
        if (!attached) return dst->send(bytes, clientId, broadcast, udpTarget);
        SendLeaseToken* leaseSlot = (dst == a.data()) ? &leaseA : (dst == b.data() ? &leaseB : nullptr);
        if (!leaseSlot) return false;
        if (!leaseSlot->valid() || !dst->isSendLeaseValid(*leaseSlot)) {
            QString leaseErr;
            *leaseSlot = dst->acquireExclusiveSendLease(SendOwnerKind::Bridge, 0, &leaseErr);
            if (!leaseSlot->valid()) return false;
        }
        return dst->sendWithLease(*leaseSlot, bytes, clientId, broadcast, udpTarget);
    }

    bool forwardOne(SessionController* dst, const DataRecord& rec, const std::optional<Endpoint>& learnedUdpPeer) {
        if (!dst || !dst->connected() || !rec.payload || rec.payload->empty()) return false;
        const QByteArray bytes(reinterpret_cast<const char*>(rec.payload->data()), qsizetype(rec.payload->size()));
        const auto cfg = dst->config();
        if (cfg.kind == TransportKind::TcpServer) {
            if (dst->clients().empty()) return false;
            return sendBridgedPayload(dst, bytes, 0, true);
        }
        if (cfg.kind == TransportKind::Udp) {
            if (cfg.remotePort > 0 && !cfg.remoteAddress.empty())
                return sendBridgedPayload(dst, bytes, 0, false, Endpoint{cfg.remoteAddress, cfg.remotePort});
            if (learnedUdpPeer && learnedUdpPeer->port > 0 && !learnedUdpPeer->address.empty())
                return sendBridgedPayload(dst, bytes, 0, false, *learnedUdpPeer);
            return false;
        }
        return sendBridgedPayload(dst, bytes);
    }

    void appendLog(bool aToB, bool delivered, const QString& route, const SharedBytes& payload) {
        const std::size_t cost = (payload ? payload->size() : 0) + 128;
        constexpr std::size_t maxBytes = 4 * 1024 * 1024;
        constexpr std::size_t maxRecords = 2000;
        while (!logQueue.empty() && (logQueue.size() >= maxRecords || logBytes + cost > maxBytes)) {
            const auto frontCost = (logQueue.front().payload ? logQueue.front().payload->size() : 0) + 128;
            logBytes = logBytes > frontCost ? (logBytes - frontCost) : 0;
            logQueue.pop_front();
        }
        logQueue.push_back({nextSeq++, detail::nowUs(), aToB, delivered, route, payload});
        logBytes += cost;
    }

    void pumpSide(SessionController* src, std::uint64_t& obsId, std::optional<Endpoint>& srcUdpPeer,
                  SessionController* dst, const std::optional<Endpoint>& dstUdpPeer,
                  bool allowForward, bool isAToB, bool& hadTraffic) {
        if (!src || !obsId) return;
        auto obs = src->takeRawObservation(obsId);
        if (!obs.error.isEmpty()) {
            // If attached session stopped or replaced, stop bridge cleanly.
            if (attached) {
                error = QStringLiteral("桥接端点会话已断开或切换，桥接已自动停止。");
                q->stop();
                emit q->errorOccurred(error);
                return;
            }
        }
        for (const auto& rec : obs.records) {
            if (rec.direction != Direction::Receive || !rec.payload || rec.payload->empty()) continue;
            if (rec.transport == TransportKind::Udp && rec.peer.port > 0 && !rec.peer.address.empty())
                srcUdpPeer = rec.peer;
            if (!allowForward) continue;
            const bool ok = forwardOne(dst, rec, dstUdpPeer);
            if (ok) {
                if (isAToB) { ++stats.aToBFrames; stats.aToBBytes += rec.payload->size(); }
                else { ++stats.bToAFrames; stats.bToABytes += rec.payload->size(); }
            } else {
                ++stats.droppedFrames;
            }
            const auto route = QStringLiteral("%1 → %2").arg(endpointLabel(src), endpointLabel(dst));
            appendLog(isAToB, ok, route, rec.payload);
            hadTraffic = true;
        }
    }

    void pump() {
        if (!running || pumping) return;
        if (!a || !b) {
            error = QStringLiteral("桥接端点已失效，桥接停止。");
            q->stop();
            emit q->errorOccurred(error);
            return;
        }
        pumping = true;
        bool hadTraffic = false;
        const bool forwardAB = (dir == BridgeDirection::Bidirectional || dir == BridgeDirection::AToB);
        const bool forwardBA = (dir == BridgeDirection::Bidirectional || dir == BridgeDirection::BToA);
        pumpSide(a, obsA, lastUdpPeerA, b, lastUdpPeerB, forwardAB, true, hadTraffic);
        if (running)
            pumpSide(b, obsB, lastUdpPeerB, a, lastUdpPeerA, forwardBA, false, hadTraffic);
        pumping = false;
        if (hadTraffic) emit q->trafficChanged();
    }

    void wireSignals() {
        disconnectSignals();
        for (SessionController* s : {a.data(), b.data()}) {
            if (!s) continue;
            connections.push_back(QObject::connect(s, &SessionController::dataAvailable, q, [this] { pump(); }));
            connections.push_back(QObject::connect(s, &SessionController::stateChanged, q, [this] { emit q->stateChanged(); }));
            connections.push_back(QObject::connect(s, &SessionController::clientsChanged, q, [this] { emit q->stateChanged(); }));
            connections.push_back(QObject::connect(s, &SessionController::errorOccurred, q, [this](const QString& msg) {
                error = msg;
                emit q->errorOccurred(msg);
                emit q->stateChanged();
            }));
        }
    }
};

PortBridgeRouter::PortBridgeRouter(QObject* parent) : QObject(parent), d(std::make_unique<Impl>(this)) {}
PortBridgeRouter::~PortBridgeRouter() { stop(); }

bool PortBridgeRouter::startOwned(const ConnectionConfig& configA, const ConnectionConfig& configB,
                                  BridgeDirection direction, QString* error) {
    if (error) error->clear();
    stop();
    const auto errA = detail::validateConfig(configA);
    const auto errB = detail::validateConfig(configB);
    if (!errA.isEmpty() || (configA.kind == TransportKind::Serial && configA.serialPort.empty())) {
        d->error = QStringLiteral("端点 A 配置无效：") + (errA.isEmpty() ? QStringLiteral("请选择串口设备") : errA);
        if (error) *error = d->error;
        return false;
    }
    if (!errB.isEmpty() || (configB.kind == TransportKind::Serial && configB.serialPort.empty())) {
        d->error = QStringLiteral("端点 B 配置无效：") + (errB.isEmpty() ? QStringLiteral("请选择串口设备") : errB);
        if (error) *error = d->error;
        return false;
    }
    if (configA.kind == TransportKind::Serial && configB.kind == TransportKind::Serial &&
        configA.serialPort == configB.serialPort) {
        d->error = QStringLiteral("端点 A 与端点 B 不能占用同一个串口（%1）。").arg(detail::text(configA.serialPort));
        if (error) *error = d->error;
        return false;
    }
    d->ownedA = std::make_unique<SessionController>();
    d->ownedB = std::make_unique<SessionController>();
    d->a = d->ownedA.get();
    d->b = d->ownedB.get();
    d->attached = false;
    d->dir = direction;
    d->error.clear();
    d->lastUdpPeerA.reset();
    d->lastUdpPeerB.reset();

    d->ownedA->start(configA);
    d->ownedB->start(configB);
    QString obsErrA, obsErrB;
    d->obsA = d->ownedA->observeRaw(8 * 1024 * 1024, &obsErrA);
    d->obsB = d->ownedB->observeRaw(8 * 1024 * 1024, &obsErrB);
    if (!d->obsA || !d->obsB) {
        const QString reason = !d->error.isEmpty() ? d->error : (!obsErrA.isEmpty() ? obsErrA : obsErrB);
        stop();
        d->error = reason.isEmpty() ? QStringLiteral("无法挂载桥接观察队列。") : reason;
        if (error) *error = d->error;
        return false;
    }
    d->running = true;
    d->wireSignals();
    d->pumpTimer.start();
    emit stateChanged();
    return true;
}

bool PortBridgeRouter::startAttached(SessionController* sideA, SessionController* sideB,
                                     BridgeDirection direction, QString* error) {
    if (error) error->clear();
    stop();
    if (!sideA || !sideB || sideA == sideB) {
        d->error = QStringLiteral("请选择两个不同的活动连接会话进行桥接。");
        if (error) *error = d->error;
        return false;
    }
    if ((!sideA->connected() && !sideA->connecting()) || (!sideB->connected() && !sideB->connecting())) {
        d->error = QStringLiteral("附着桥接要求两个会话均已处于连接或监听状态。");
        if (error) *error = d->error;
        return false;
    }
    QString leaseErrA, leaseErrB;
    SendLeaseToken tokA, tokB;
    if (sideA->connected()) {
        tokA = sideA->acquireExclusiveSendLease(SendOwnerKind::Bridge, 0, &leaseErrA);
        if (!tokA.valid()) {
            d->error = leaseErrA.isEmpty() ? QStringLiteral("端点 A 发送通道已被独占") : leaseErrA;
            if (error) *error = d->error;
            return false;
        }
    }
    if (sideB->connected()) {
        tokB = sideB->acquireExclusiveSendLease(SendOwnerKind::Bridge, 0, &leaseErrB);
        if (!tokB.valid()) {
            if (tokA.valid()) sideA->releaseExclusiveSendLease(tokA);
            d->error = leaseErrB.isEmpty() ? QStringLiteral("端点 B 发送通道已被独占") : leaseErrB;
            if (error) *error = d->error;
            return false;
        }
    }
    QString obsErrA, obsErrB;
    const auto idA = sideA->observeRaw(8 * 1024 * 1024, &obsErrA);
    const auto idB = sideB->observeRaw(8 * 1024 * 1024, &obsErrB);
    if (!idA || !idB) {
        if (idA) sideA->removeRawObserver(idA);
        if (idB) sideB->removeRawObserver(idB);
        if (tokA.valid()) sideA->releaseExclusiveSendLease(tokA);
        if (tokB.valid()) sideB->releaseExclusiveSendLease(tokB);
        d->error = !obsErrA.isEmpty() ? obsErrA : obsErrB;
        if (error) *error = d->error;
        return false;
    }
    d->a = sideA;
    d->b = sideB;
    d->obsA = idA;
    d->obsB = idB;
    d->leaseA = tokA;
    d->leaseB = tokB;
    d->attached = true;
    d->dir = direction;
    d->error.clear();
    d->lastUdpPeerA.reset();
    d->lastUdpPeerB.reset();
    d->running = true;
    d->wireSignals();
    d->pumpTimer.start();
    emit stateChanged();
    return true;
}

void PortBridgeRouter::stop() {
    const bool wasRunning = d->running;
    d->running = false;
    d->pumpTimer.stop();
    d->disconnectSignals();
    d->detachObservers();
    if (d->ownedA) { d->ownedA->stop(); d->ownedA.reset(); }
    if (d->ownedB) { d->ownedB->stop(); d->ownedB.reset(); }
    d->a = nullptr;
    d->b = nullptr;
    d->attached = false;
    if (wasRunning) emit stateChanged();
}

bool PortBridgeRouter::active() const { return d->running; }
bool PortBridgeRouter::attachedMode() const { return d->attached; }
BridgeDirection PortBridgeRouter::direction() const { return d->dir; }
void PortBridgeRouter::setDirection(BridgeDirection direction) {
    if (d->dir == direction) return;
    d->dir = direction;
    emit stateChanged();
}
SessionController* PortBridgeRouter::sideA() const { return d->a.data(); }
SessionController* PortBridgeRouter::sideB() const { return d->b.data(); }

QString PortBridgeRouter::statusSummary() const {
    if (!d->running || !d->a || !d->b) return QStringLiteral("未启动桥接");
    const QString arrow = d->dir == BridgeDirection::Bidirectional ? QStringLiteral("↔")
                        : d->dir == BridgeDirection::AToB ? QStringLiteral("→") : QStringLiteral("←");
    const bool readyA = d->a->connected();
    const bool readyB = d->b->connected();
    const QString stateTag = (readyA && readyB) ? QStringLiteral("运行中") : QStringLiteral("等待端点就绪");
    return QStringLiteral("%1 · %2 %3 %4").arg(stateTag, endpointLabel(d->a), arrow, endpointLabel(d->b));
}

QString PortBridgeRouter::lastError() const { return d->error; }
BridgeStatistics PortBridgeRouter::statistics() const { return d->stats; }
void PortBridgeRouter::resetStatistics() { d->stats = {}; emit trafficChanged(); }

std::vector<BridgeLogRecord> PortBridgeRouter::takeLogRecords() {
    std::vector<BridgeLogRecord> out;
    out.reserve(std::min<std::size_t>(d->logQueue.size(), 256));
    while (!d->logQueue.empty() && out.size() < 256) {
        const auto cost = (d->logQueue.front().payload ? d->logQueue.front().payload->size() : 0) + 128;
        d->logBytes = d->logBytes > cost ? (d->logBytes - cost) : 0;
        out.push_back(std::move(d->logQueue.front()));
        d->logQueue.pop_front();
    }
    return out;
}

void PortBridgeRouter::clearLog() {
    d->logQueue.clear();
    d->logBytes = 0;
    emit trafficChanged();
}

} // namespace portbridge
