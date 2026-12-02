#pragma once
#include "portbridge/session_controller.hpp"
#include <QObject>
#include <QString>
#include <cstdint>
#include <memory>
#include <vector>

namespace portbridge {

enum class BridgeDirection { Bidirectional, AToB, BToA };

struct BridgeStatistics {
    std::uint64_t aToBFrames = 0;
    std::uint64_t aToBBytes = 0;
    std::uint64_t bToAFrames = 0;
    std::uint64_t bToABytes = 0;
    std::uint64_t droppedFrames = 0;
};

struct BridgeLogRecord {
    std::uint64_t sequence = 0;
    std::uint64_t timestampUs = 0;
    bool aToB = true;
    bool delivered = true;
    QString routeSummary;
    SharedBytes payload;
};

class PortBridgeRouter final : public QObject {
    Q_OBJECT
public:
    explicit PortBridgeRouter(QObject* parent = nullptr);
    ~PortBridgeRouter() override;

    bool startOwned(const ConnectionConfig& configA, const ConnectionConfig& configB,
                    BridgeDirection direction = BridgeDirection::Bidirectional,
                    QString* error = nullptr);
    bool startAttached(SessionController* sideA, SessionController* sideB,
                       BridgeDirection direction = BridgeDirection::Bidirectional,
                       QString* error = nullptr);
    void stop();

    bool active() const;
    bool attachedMode() const;
    BridgeDirection direction() const;
    void setDirection(BridgeDirection direction);

    SessionController* sideA() const;
    SessionController* sideB() const;
    QString statusSummary() const;
    QString lastError() const;

    BridgeStatistics statistics() const;
    void resetStatistics();
    std::vector<BridgeLogRecord> takeLogRecords();
    void clearLog();

signals:
    void stateChanged();
    void trafficChanged();
    void errorOccurred(const QString& message);

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

} // namespace portbridge
