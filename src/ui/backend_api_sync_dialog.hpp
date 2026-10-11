#pragma once
#include <QJsonObject>
#include <functional>
class QWidget;
namespace portbridge {
class HttpProjectStore;
class ProtocolDebugSession;
void showBackendApiSync(
    QWidget *parent, HttpProjectStore *store, ProtocolDebugSession *activity,
    const std::function<bool(const QJsonObject &, QString *)> &apply);
} // namespace portbridge
