#pragma once
#include "portbridge/port_bridge_router.hpp"
#include <QPair>
#include <QVector>
#include <QWidget>
#include <functional>
#include <memory>

namespace portbridge {

class PortBridgePage final : public QWidget {
    Q_OBJECT
public:
    using ProfilesProvider = std::function<QVector<ConnectionConfig>()>;
    using ActiveSessionsProvider = std::function<QVector<QPair<QString, SessionController*>>()>;

    explicit PortBridgePage(QWidget* parent = nullptr);
    ~PortBridgePage() override;

    void setProfilesProvider(ProfilesProvider provider);
    void setActiveSessionsProvider(ActiveSessionsProvider provider);
    void refreshEndpoints();
    void setDarkTheme(bool dark);

    PortBridgeRouter* router() const;
    bool active() const;
    void stopBridge();
    QString summary() const;

signals:
    void stateChanged();

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

} // namespace portbridge
