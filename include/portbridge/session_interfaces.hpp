#pragma once

#include "portbridge/types.hpp"
#include <QByteArray>
#include <QString>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace portbridge {

// Independent receive observation: polled on the QObject thread, never coupled
// to display sampling. Payload storage is shared; queue charge includes capacity
// and metadata. A sticky error means evidence was lost and the observer is fenced.
struct RawObservation {
    std::uint64_t epoch = 0;
    std::vector<DataRecord> records;
    std::vector<TransportEvent> events;
    QString error;
};

enum class SendOwnerKind {
    None = 0,
    Manual,
    Periodic,
    Batch,
    Bridge,
    Workflow,
    FileTransfer,
    Modbus
};

struct SendLeaseToken {
    std::uint64_t id = 0;
    std::uint64_t sessionEpoch = 0;
    std::uint64_t targetClientId = 0;
    SendOwnerKind kind = SendOwnerKind::None;
    bool valid() const { return id != 0; }
};

// ISP narrow read-only interface for stream observers (AnalysisPipeline, replay/live monitors).
// Prevents read-only consumers from coupling to send, lifecycle, or UI sampling APIs.
class IRawStreamSource {
public:
    virtual ~IRawStreamSource() = default;
    virtual bool connected() const = 0;
    virtual std::uint64_t sessionEpoch() const = 0;
    virtual ConnectionConfig config() const = 0;
    virtual std::uint64_t observeRaw(std::size_t queueBytes, QString* error = nullptr) = 0;
    virtual RawObservation takeRawObservation(std::uint64_t observerId) = 0;
    virtual void removeRawObserver(std::uint64_t observerId) = 0;
};

// ISP narrow interface for stateful exclusive-lease senders (FileTransferEngine, BatchCommandRunner).
class ILeasedSender {
public:
    virtual ~ILeasedSender() = default;
    virtual SendLeaseToken acquireExclusiveSendLease(SendOwnerKind kind, std::uint64_t targetClientId = 0, QString* error = nullptr) = 0;
    virtual void releaseExclusiveSendLease(const SendLeaseToken& token) = 0;
    virtual bool isSendLeaseValid(const SendLeaseToken& token) const = 0;
    virtual bool hasExclusiveSendLease() const = 0;
    virtual SendOwnerKind activeSendLeaseOwner() const = 0;
    virtual bool sendWithLease(const SendLeaseToken& token, const QByteArray& payload,
                               std::uint64_t clientId = 0, bool broadcast = false,
                               std::optional<Endpoint> udpTarget = std::nullopt) = 0;
    virtual QString lastError() const = 0;
};

} // namespace portbridge
