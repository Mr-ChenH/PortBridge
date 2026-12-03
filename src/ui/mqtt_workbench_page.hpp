#pragma once

#include "portbridge/mqtt_engine.hpp"
#include "portbridge/session_controller.hpp"
#include "ui/design_widgets.hpp"
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

namespace portbridge::ui {

// Standalone MQTT 3.1.1 (QoS 0/1) Client Workbench with independent SessionController.
// Credentials (username/password) are kept strictly in memory and never serialized to .pbproj.json.
class MqttWorkbenchPage : public QWidget {
public:
    explicit MqttWorkbenchPage(QWidget* parent = nullptr)
        : QWidget(parent),
          session_(new SessionController(this)),
          rxTimer_(new QTimer(this)),
          pingTimer_(new QTimer(this)) {
        setObjectName(QStringLiteral("mqttWorkbenchPage"));
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(18, 14, 18, 14);
        root->setSpacing(10);

        // Connection bar
        auto* connRow = new QHBoxLayout;
        connRow->setSpacing(6);
        auto* title = new QLabel(QStringLiteral("MQTT 3.1.1 客户端"));
        title->setFont(design::font(15, false, true));
        connRow->addWidget(title);

        hostEdit_ = new QLineEdit(QStringLiteral("127.0.0.1"));
        hostEdit_->setObjectName(QStringLiteral("mqttHostEdit"));
        hostEdit_->setPlaceholderText(QStringLiteral("Broker 主机"));
        hostEdit_->setFixedWidth(135);

        portSpin_ = new QSpinBox;
        portSpin_->setObjectName(QStringLiteral("mqttPortSpin"));
        portSpin_->setRange(1, 65535);
        portSpin_->setValue(1883);
        portSpin_->setFixedWidth(74);

        clientIdEdit_ = new QLineEdit(QStringLiteral("portbridge-%1").arg(QDateTime::currentMSecsSinceEpoch() % 100000));
        clientIdEdit_->setObjectName(QStringLiteral("mqttClientIdEdit"));
        clientIdEdit_->setPlaceholderText(QStringLiteral("Client ID"));
        clientIdEdit_->setFixedWidth(135);

        userEdit_ = new QLineEdit;
        userEdit_->setObjectName(QStringLiteral("mqttUsernameEdit"));
        userEdit_->setPlaceholderText(QStringLiteral("用户名（可选，仅内存）"));
        userEdit_->setFixedWidth(120);

        passEdit_ = new QLineEdit;
        passEdit_->setObjectName(QStringLiteral("mqttPasswordEdit"));
        passEdit_->setEchoMode(QLineEdit::Password);
        passEdit_->setPlaceholderText(QStringLiteral("密码（不入工程包）"));
        passEdit_->setFixedWidth(110);

        connectBtn_ = new QPushButton(QStringLiteral("连接 Broker"));
        connectBtn_->setObjectName(QStringLiteral("mqttConnectButton"));
        connectBtn_->setProperty("primary", true);

        statusLabel_ = new QLabel(QStringLiteral("独立会话 · 未连接"));
        statusLabel_->setObjectName(QStringLiteral("mqttStatusLabel"));
        statusLabel_->setProperty("small", true);
        statusLabel_->setProperty("muted", true);

        connRow->addWidget(hostEdit_);
        connRow->addWidget(portSpin_);
        connRow->addWidget(clientIdEdit_);
        connRow->addWidget(userEdit_);
        connRow->addWidget(passEdit_);
        connRow->addWidget(connectBtn_);
        connRow->addWidget(statusLabel_, 1);
        root->addLayout(connRow);

        auto* credNote = new QLabel(QStringLiteral("安全说明：MQTT 3.1.1 支持 QoS 0 / QoS 1；用户名与密码仅保存在当前会话内存，导出工程包 (.pbproj.json) 绝不包含凭据。"));
        credNote->setProperty("small", true);
        credNote->setProperty("muted", true);
        root->addWidget(credNote);

        // Main split: left subscriptions + publish, right message stream
        auto* split = new QSplitter(Qt::Horizontal);
        split->setChildrenCollapsible(false);

        auto* leftPanel = new QWidget;
        auto* leftLayout = new QVBoxLayout(leftPanel);
        leftLayout->setContentsMargins(0, 0, 8, 0);
        leftLayout->setSpacing(8);

        auto* subTitle = new QLabel(QStringLiteral("主题订阅 (Subscribe)"));
        subTitle->setFont(design::font(13, false, true));
        leftLayout->addWidget(subTitle);

        auto* subRow = new QHBoxLayout;
        subTopicEdit_ = new QLineEdit(QStringLiteral("sensors/#"));
        subTopicEdit_->setObjectName(QStringLiteral("mqttSubTopicEdit"));
        subTopicEdit_->setPlaceholderText(QStringLiteral("Topic Filter，如 sensors/#"));
        subQosCombo_ = new QComboBox;
        subQosCombo_->setObjectName(QStringLiteral("mqttSubQosCombo"));
        subQosCombo_->addItem(QStringLiteral("QoS 0"), 0);
        subQosCombo_->addItem(QStringLiteral("QoS 1"), 1);
        subQosCombo_->setFixedWidth(72);
        subBtn_ = new QPushButton(QStringLiteral("订阅"));
        subBtn_->setObjectName(QStringLiteral("mqttSubscribeButton"));
        subBtn_->setEnabled(false);
        subRow->addWidget(subTopicEdit_, 1);
        subRow->addWidget(subQosCombo_);
        subRow->addWidget(subBtn_);
        leftLayout->addLayout(subRow);

        subList_ = new QListWidget;
        subList_->setObjectName(QStringLiteral("mqttSubList"));
        subList_->setMaximumHeight(110);
        leftLayout->addWidget(subList_);

        auto* pubTitle = new QLabel(QStringLiteral("消息发布 (Publish)"));
        pubTitle->setFont(design::font(13, false, true));
        leftLayout->addWidget(pubTitle);

        auto* pubRow = new QHBoxLayout;
        pubTopicEdit_ = new QLineEdit(QStringLiteral("sensors/temp"));
        pubTopicEdit_->setObjectName(QStringLiteral("mqttPubTopicEdit"));
        pubTopicEdit_->setPlaceholderText(QStringLiteral("发布 Topic"));
        pubQosCombo_ = new QComboBox;
        pubQosCombo_->setObjectName(QStringLiteral("mqttPubQosCombo"));
        pubQosCombo_->addItem(QStringLiteral("QoS 0"), 0);
        pubQosCombo_->addItem(QStringLiteral("QoS 1"), 1);
        pubQosCombo_->setFixedWidth(72);
        pubRetainCheck_ = new QCheckBox(QStringLiteral("Retain"));
        pubRetainCheck_->setObjectName(QStringLiteral("mqttPubRetainCheck"));
        pubRow->addWidget(pubTopicEdit_, 1);
        pubRow->addWidget(pubQosCombo_);
        pubRow->addWidget(pubRetainCheck_);
        leftLayout->addLayout(pubRow);

        pubPayloadEdit_ = new QPlainTextEdit(QStringLiteral("{\"temp\":25.4}"));
        pubPayloadEdit_->setObjectName(QStringLiteral("mqttPubPayloadEdit"));
        pubPayloadEdit_->setFont(design::font(12, true));
        pubPayloadEdit_->setMinimumHeight(90);
        leftLayout->addWidget(pubPayloadEdit_, 1);

        auto* pubActionRow = new QHBoxLayout;
        pubActionRow->addStretch();
        pubBtn_ = new QPushButton(QStringLiteral("发布消息"));
        pubBtn_->setObjectName(QStringLiteral("mqttPublishButton"));
        pubBtn_->setProperty("primary", true);
        pubBtn_->setEnabled(false);
        pubActionRow->addWidget(pubBtn_);
        leftLayout->addLayout(pubActionRow);

        // Right message table
        auto* rightPanel = new QWidget;
        auto* rightLayout = new QVBoxLayout(rightPanel);
        rightLayout->setContentsMargins(8, 0, 0, 0);
        rightLayout->setSpacing(6);

        auto* msgHead = new QHBoxLayout;
        auto* msgTitle = new QLabel(QStringLiteral("实时消息流"));
        msgTitle->setFont(design::font(13, false, true));
        msgHead->addWidget(msgTitle);
        msgHead->addStretch();
        auto* clearBtn = new QPushButton(QStringLiteral("清空消息"));
        clearBtn->setObjectName(QStringLiteral("mqttClearMessagesButton"));
        clearBtn->setProperty("textAction", true);
        msgHead->addWidget(clearBtn);
        rightLayout->addLayout(msgHead);

        msgTable_ = new QTableWidget(0, 5);
        msgTable_->setObjectName(QStringLiteral("mqttMessageTable"));
        msgTable_->setHorizontalHeaderLabels({
            QStringLiteral("时间"), QStringLiteral("方向"), QStringLiteral("Topic"),
            QStringLiteral("QoS"), QStringLiteral("Payload")
        });
        msgTable_->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
        msgTable_->horizontalHeader()->setStretchLastSection(true);
        msgTable_->setColumnWidth(0, 88);
        msgTable_->setColumnWidth(1, 52);
        msgTable_->setColumnWidth(2, 160);
        msgTable_->setColumnWidth(3, 48);
        msgTable_->verticalHeader()->hide();
        msgTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        msgTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
        rightLayout->addWidget(msgTable_, 1);

        split->addWidget(leftPanel);
        split->addWidget(rightPanel);
        split->setSizes({360, 620});
        root->addWidget(split, 1);

        QObject::connect(connectBtn_, &QPushButton::clicked, this, [this] { toggleConnect(); });
        QObject::connect(subBtn_, &QPushButton::clicked, this, [this] { sendSubscribe(); });
        QObject::connect(pubBtn_, &QPushButton::clicked, this, [this] { sendPublish(); });
        QObject::connect(clearBtn, &QPushButton::clicked, this, [this] { msgTable_->setRowCount(0); });
        QObject::connect(session_, &SessionController::stateChanged, this, [this] { onSessionStateChanged(); });
        QObject::connect(rxTimer_, &QTimer::timeout, this, [this] { pollIncoming(); });
        QObject::connect(pingTimer_, &QTimer::timeout, this, [this] {
            if (mqttReady_ && session_->connected()) session_->send(buildMqttPingReq());
        });

        rxTimer_->start(20);
        pingTimer_->setInterval(20000);
    }

    ~MqttWorkbenchPage() override { stopAll(); }

    bool connected() const { return mqttReady_ && session_->connected(); }
    int pubAckCount() const { return pubAckCount_; }
    int subAckCount() const { return subAckCount_; }

    void stopAll() {
        pingTimer_->stop();
        if (mqttReady_ && session_->connected()) {
            session_->send(buildMqttDisconnect());
        }
        mqttReady_ = false;
        connectSent_ = false;
        if (observerId_) { session_->removeRawObserver(observerId_); observerId_ = 0; }
        session_->stop();
        updateUi();
    }

private:
    void toggleConnect() {
        if (session_->connected() || session_->connecting()) {
            stopAll();
            return;
        }
        rxBuf_.clear();
        mqttReady_ = false;
        connectSent_ = false;
        subList_->clear();
        ConnectionConfig cfg;
        cfg.kind = TransportKind::TcpClient;
        cfg.name = "MQTT 3.1.1";
        cfg.localAddress = "0.0.0.0";
        cfg.localPort = 0;
        cfg.remoteAddress = hostEdit_->text().trimmed().toStdString();
        cfg.remotePort = std::uint16_t(portSpin_->value());
        cfg.framingMode = "none";
        session_->start(cfg);
        updateUi();
    }

    void onSessionStateChanged() {
        const bool tcpLive = session_->connected();
        if (tcpLive && !observerId_) {
            observerId_ = session_->observeRaw(512 * 1024);
        }
        if (tcpLive && !connectSent_) {
            connectSent_ = true;
            const QByteArray pkt = buildMqttConnect(
                clientIdEdit_->text().trimmed().isEmpty() ? QStringLiteral("portbridge") : clientIdEdit_->text().trimmed(),
                userEdit_->text(), passEdit_->text(), 30, true);
            session_->send(pkt);
            statusLabel_->setText(QStringLiteral("TCP 已连接，等待 CONNACK…"));
        } else if (!tcpLive) {
            mqttReady_ = false;
            connectSent_ = false;
            pingTimer_->stop();
            if (observerId_) { session_->removeRawObserver(observerId_); observerId_ = 0; }
        }
        updateUi();
    }

    void sendSubscribe() {
        if (!mqttReady_ || !session_->connected()) return;
        const QString filter = subTopicEdit_->text().trimmed();
        if (filter.isEmpty()) return;
        const int qos = subQosCombo_->currentData().toInt();
        const std::uint16_t pid = ++nextPacketId_;
        session_->send(buildMqttSubscribe(pid, filter, qos));
        const QString itemText = QStringLiteral("%1 (QoS %2)").arg(filter).arg(qos);
        if (subList_->findItems(itemText, Qt::MatchExactly).isEmpty())
            subList_->addItem(itemText);
        statusLabel_->setText(QStringLiteral("已发送 SUBSCRIBE #%1：%2").arg(pid).arg(filter));
    }

    void sendPublish() {
        if (!mqttReady_ || !session_->connected()) return;
        const QString topic = pubTopicEdit_->text().trimmed();
        if (topic.isEmpty()) return;
        const int qos = pubQosCombo_->currentData().toInt();
        const bool retain = pubRetainCheck_->isChecked();
        const QByteArray payload = pubPayloadEdit_->toPlainText().toUtf8();
        const std::uint16_t pid = (qos == 1) ? ++nextPacketId_ : 0;
        session_->send(buildMqttPublish(topic, payload, qos, retain, pid));
        appendMessage(QStringLiteral("TX"), topic, qos, payload);
    }

    void appendMessage(const QString& dir, const QString& topic, int qos, const QByteArray& payload) {
        if (msgTable_->rowCount() >= 2000) msgTable_->removeRow(0);
        const int r = msgTable_->rowCount();
        msgTable_->insertRow(r);
        msgTable_->setItem(r, 0, new QTableWidgetItem(QDateTime::currentDateTime().toString("hh:mm:ss.zzz")));
        msgTable_->setItem(r, 1, new QTableWidgetItem(dir));
        msgTable_->setItem(r, 2, new QTableWidgetItem(topic));
        msgTable_->setItem(r, 3, new QTableWidgetItem(QString::number(qos)));
        msgTable_->setItem(r, 4, new QTableWidgetItem(QString::fromUtf8(payload)));
        msgTable_->scrollToBottom();
    }

    void pollIncoming() {
        if (!observerId_ || !session_->connected()) return;
        const auto obs = session_->takeRawObservation(observerId_);
        if (!obs.error.isEmpty()) {
            statusLabel_->setText(QStringLiteral("接收观察溢出：%1").arg(obs.error));
            stopAll();
            return;
        }
        for (const auto& rec : obs.records) {
            if (rec.direction == Direction::Receive && rec.payload) {
                rxBuf_.append(reinterpret_cast<const char*>(rec.payload->data()), qsizetype(rec.payload->size()));
            }
        }
        while (!rxBuf_.isEmpty()) {
            const auto pkt = decodeMqttPacket(rxBuf_);
            if (pkt.consumedBytes <= 0) break;
            rxBuf_.remove(0, pkt.consumedBytes);
            if (!pkt.valid) continue;
            if (pkt.packetType == 2) { // CONNACK
                if (pkt.connackCode == 0) {
                    mqttReady_ = true;
                    pingTimer_->start();
                    statusLabel_->setText(QStringLiteral("✓ MQTT 3.1.1 已连接"));
                } else {
                    statusLabel_->setText(QStringLiteral("Broker 拒绝连接 (CONNACK=%1)").arg(pkt.connackCode));
                    stopAll();
                }
                updateUi();
            } else if (pkt.packetType == 3) { // PUBLISH
                if (pkt.publish.qos == 1) {
                    session_->send(buildMqttPubAck(pkt.publish.packetId));
                }
                appendMessage(QStringLiteral("RX"), pkt.publish.topic, pkt.publish.qos, pkt.publish.payload);
            } else if (pkt.packetType == 4) { // PUBACK
                ++pubAckCount_;
                statusLabel_->setText(QStringLiteral("✓ 收到 PUBACK #%1（累计确认 %2）").arg(pkt.packetId).arg(pubAckCount_));
            } else if (pkt.packetType == 9) { // SUBACK
                ++subAckCount_;
                statusLabel_->setText(QStringLiteral("✓ 订阅已确认 SUBACK #%1").arg(pkt.packetId));
            }
        }
    }

    void updateUi() {
        const bool tcpLive = session_->connected();
        const bool tcpBusy = session_->connecting();
        connectBtn_->setText(tcpBusy ? QStringLiteral("取消连接") : tcpLive ? QStringLiteral("断开 Broker") : QStringLiteral("连接 Broker"));
        subBtn_->setEnabled(mqttReady_ && tcpLive);
        pubBtn_->setEnabled(mqttReady_ && tcpLive);
        if (!tcpLive && !tcpBusy && !session_->lastError().isEmpty()) {
            statusLabel_->setText(session_->lastError());
        } else if (!tcpLive && !tcpBusy && statusLabel_->text().startsWith(QStringLiteral("✓"))) {
            statusLabel_->setText(QStringLiteral("独立会话 · 未连接"));
        }
    }

    SessionController* session_ = nullptr;
    QTimer *rxTimer_ = nullptr, *pingTimer_ = nullptr;
    std::uint64_t observerId_ = 0;
    QLineEdit *hostEdit_ = nullptr, *clientIdEdit_ = nullptr, *userEdit_ = nullptr, *passEdit_ = nullptr;
    QLineEdit *subTopicEdit_ = nullptr, *pubTopicEdit_ = nullptr;
    QSpinBox* portSpin_ = nullptr;
    QComboBox *subQosCombo_ = nullptr, *pubQosCombo_ = nullptr;
    QCheckBox* pubRetainCheck_ = nullptr;
    QPlainTextEdit* pubPayloadEdit_ = nullptr;
    QPushButton *connectBtn_ = nullptr, *subBtn_ = nullptr, *pubBtn_ = nullptr;
    QLabel* statusLabel_ = nullptr;
    QListWidget* subList_ = nullptr;
    QTableWidget* msgTable_ = nullptr;
    QByteArray rxBuf_;
    std::uint16_t nextPacketId_ = 0;
    bool mqttReady_ = false;
    bool connectSent_ = false;
    int pubAckCount_ = 0;
    int subAckCount_ = 0;
};

} // namespace portbridge::ui
