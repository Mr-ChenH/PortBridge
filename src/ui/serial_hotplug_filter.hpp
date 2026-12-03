#pragma once

#include <QAbstractNativeEventFilter>
#include <QByteArray>
#include <QTimer>
#include <functional>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dbt.h>
#endif

namespace portbridge::ui {

// Debounced Windows USB/Serial device arrival & removal native event filter.
class SerialHotplugEventFilter : public QAbstractNativeEventFilter {
public:
    SerialHotplugEventFilter(QObject* parent, std::function<void()> onPortsChanged, int debounceMs = 300)
        : timer_(new QTimer(parent)) {
        timer_->setSingleShot(true);
        timer_->setInterval(debounceMs);
        QObject::connect(timer_, &QTimer::timeout, parent, std::move(onPortsChanged));
    }

    void triggerNowForTest() {
        timer_->start(0);
    }

    bool nativeEventFilter(const QByteArray& eventType, void* message, qintptr*) override {
#ifdef _WIN32
        if (eventType == "windows_generic_MSG" || eventType == "windows_dispatcher_MSG") {
            const auto* msg = static_cast<const MSG*>(message);
            if (msg && msg->message == WM_DEVICECHANGE) {
                if (msg->wParam == DBT_DEVICEARRIVAL ||
                    msg->wParam == DBT_DEVICEREMOVECOMPLETE ||
                    msg->wParam == DBT_DEVNODES_CHANGED) {
                    timer_->start();
                }
            }
        }
#else
        Q_UNUSED(eventType);
        Q_UNUSED(message);
#endif
        return false;
    }

private:
    QTimer* timer_ = nullptr;
};

} // namespace portbridge::ui
