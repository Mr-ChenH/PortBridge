#pragma once
#include <QJsonObject>
#include <functional>
class QWidget;
namespace portbridge {
class HttpProjectStore;
bool confirmBackendApiMerge(QWidget *parent, HttpProjectStore *store,
                            const QJsonObject &document, QString *error,
                            const std::function<bool()> &idle = {});
} // namespace portbridge
