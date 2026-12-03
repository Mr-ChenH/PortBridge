#pragma once

#include "portbridge/modbus_engine.hpp"
#include "portbridge/session_controller.hpp"
#include "ui/design_widgets.hpp"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSerialPortInfo>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <cmath>
#include <functional>

namespace portbridge::ui {

// Standalone Modbus RTU / TCP Register Workbench (independent SessionController).
// - First-class 01/02/03/04 read table with HEX, u16, i16, f32(ABCD/CDAB), and scaled values.
// - Explicit confirmation dialog required before writing any register/coil (never silent write on double-click).
class ModbusWorkbenchPage : public QWidget {
public:
    explicit ModbusWorkbenchPage(QWidget* parent = nullptr)
        : QWidget(parent),
          session_(new SessionController(this)),
          pollTimer_(new QTimer(this)),
          rxTimer_(new QTimer(this)) {
        setObjectName(QStringLiteral("modbusWorkbenchPage"));
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(18, 14, 18, 14);
        root->setSpacing(10);

        // Connection bar
        auto* connRow = new QHBoxLayout;
        connRow->setSpacing(8);
        auto* title = new QLabel(QStringLiteral("Modbus RTU / TCP 寄存器面板"));
        title->setFont(design::font(15, false, true));
        connRow->addWidget(title);

        modeCombo_ = new QComboBox;
        modeCombo_->setObjectName(QStringLiteral("modbusModeCombo"));
        modeCombo_->addItem(QStringLiteral("Modbus TCP"), int(ModbusTransportMode::Tcp));
        modeCombo_->addItem(QStringLiteral("Modbus RTU (串口)"), int(ModbusTransportMode::Rtu));

        hostEdit_ = new QLineEdit(QStringLiteral("127.0.0.1"));
        hostEdit_->setObjectName(QStringLiteral("modbusHostEdit"));
        hostEdit_->setFixedWidth(135);
        portSpin_ = new QSpinBox;
        portSpin_->setObjectName(QStringLiteral("modbusPortSpin"));
        portSpin_->setRange(1, 65535);
        portSpin_->setValue(502);
        portSpin_->setFixedWidth(78);

        serialCombo_ = new QComboBox;
        serialCombo_->setObjectName(QStringLiteral("modbusSerialCombo"));
        serialCombo_->setEditable(true);
        serialCombo_->setFixedWidth(140);
        baudCombo_ = new QComboBox;
        baudCombo_->setObjectName(QStringLiteral("modbusBaudCombo"));
        baudCombo_->addItems({QStringLiteral("9600"), QStringLiteral("19200"), QStringLiteral("38400"), QStringLiteral("57600"), QStringLiteral("115200")});
        baudCombo_->setCurrentText(QStringLiteral("9600"));
        baudCombo_->setFixedWidth(86);

        connectBtn_ = new QPushButton(QStringLiteral("连接"));
        connectBtn_->setObjectName(QStringLiteral("modbusConnectButton"));
        connectBtn_->setProperty("primary", true);

        statusLabel_ = new QLabel(QStringLiteral("独立会话 · 未连接"));
        statusLabel_->setObjectName(QStringLiteral("modbusStatusLabel"));
        statusLabel_->setProperty("small", true);
        statusLabel_->setProperty("muted", true);

        connRow->addWidget(modeCombo_);
        connRow->addWidget(hostEdit_);
        connRow->addWidget(portSpin_);
        connRow->addWidget(serialCombo_);
        connRow->addWidget(baudCombo_);
        connRow->addWidget(connectBtn_);
        connRow->addWidget(statusLabel_, 1);
        root->addLayout(connRow);

        // Query bar
        auto* queryRow = new QHBoxLayout;
        queryRow->setSpacing(6);
        slaveSpin_ = new QSpinBox;
        slaveSpin_->setObjectName(QStringLiteral("modbusSlaveId"));
        slaveSpin_->setRange(1, 247);
        slaveSpin_->setValue(1);
        slaveSpin_->setPrefix(QStringLiteral("从站 "));

        funcCombo_ = new QComboBox;
        funcCombo_->setObjectName(QStringLiteral("modbusFuncCode"));
        funcCombo_->addItem(QStringLiteral("03 读保持寄存器"), 0x03);
        funcCombo_->addItem(QStringLiteral("04 读输入寄存器"), 0x04);
        funcCombo_->addItem(QStringLiteral("01 读线圈"), 0x01);
        funcCombo_->addItem(QStringLiteral("02 读离散输入"), 0x02);

        startAddrSpin_ = new QSpinBox;
        startAddrSpin_->setObjectName(QStringLiteral("modbusStartAddr"));
        startAddrSpin_->setRange(0, 65535);
        startAddrSpin_->setValue(0);
        startAddrSpin_->setPrefix(QStringLiteral("起始 "));

        qtySpin_ = new QSpinBox;
        qtySpin_->setObjectName(QStringLiteral("modbusQuantity"));
        qtySpin_->setRange(1, 125);
        qtySpin_->setValue(10);
        qtySpin_->setPrefix(QStringLiteral("数量 "));

        scaleSpin_ = new QDoubleSpinBox;
        scaleSpin_->setObjectName(QStringLiteral("modbusScale"));
        scaleSpin_->setDecimals(4);
        scaleSpin_->setRange(-100000.0, 100000.0);
        scaleSpin_->setValue(1.0);
        scaleSpin_->setPrefix(QStringLiteral("倍率 "));

        readOnceBtn_ = new QPushButton(QStringLiteral("读取一次"));
        readOnceBtn_->setObjectName(QStringLiteral("modbusReadOnceButton"));
        readOnceBtn_->setProperty("primary", true);

        pollCheck_ = new QCheckBox(QStringLiteral("周期轮询"));
        pollCheck_->setObjectName(QStringLiteral("modbusPollCheck"));
        pollMsSpin_ = new QSpinBox;
        pollMsSpin_->setRange(100, 60000);
        pollMsSpin_->setValue(1000);
        pollMsSpin_->setSuffix(QStringLiteral(" ms"));

        saveCmdBtn_ = new QPushButton(QStringLiteral("存为快捷指令"));
        saveCmdBtn_->setObjectName(QStringLiteral("modbusSaveCommandButton"));

        queryRow->addWidget(slaveSpin_);
        queryRow->addWidget(funcCombo_);
        queryRow->addWidget(startAddrSpin_);
        queryRow->addWidget(qtySpin_);
        queryRow->addWidget(scaleSpin_);
        queryRow->addWidget(readOnceBtn_);
        queryRow->addWidget(pollCheck_);
        queryRow->addWidget(pollMsSpin_);
        queryRow->addWidget(saveCmdBtn_);
        queryRow->addStretch(1);
        root->addLayout(queryRow);

        auto* safetyHint = new QLabel(QStringLiteral("安全提示：此面板使用独立连接；双击表格行仅打开编辑确认弹窗，必须显式点击「确认写入设备」后才会发送写报文。"));
        safetyHint->setProperty("small", true);
        safetyHint->setProperty("muted", true);
        root->addWidget(safetyHint);

        // Register table
        table_ = new QTableWidget(0, 7);
        table_->setObjectName(QStringLiteral("modbusRegisterTable"));
        table_->setHorizontalHeaderLabels({
            QStringLiteral("地址"), QStringLiteral("HEX"), QStringLiteral("u16"),
            QStringLiteral("i16"), QStringLiteral("f32 (ABCD)"), QStringLiteral("f32 (CDAB)"),
            QStringLiteral("缩放值")
        });
        table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
        table_->horizontalHeader()->setStretchLastSection(true);
        table_->verticalHeader()->hide();
        table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table_->setSelectionBehavior(QAbstractItemView::SelectRows);
        root->addWidget(table_, 1);

        frameLogLabel_ = new QLabel(QStringLiteral("等待读取寄存器…"));
        frameLogLabel_->setObjectName(QStringLiteral("modbusFrameLog"));
        frameLogLabel_->setProperty("small", true);
        frameLogLabel_->setWordWrap(true);
        root->addWidget(frameLogLabel_);

        auto syncModeVis = [this] {
            const bool isTcp = (mode() == ModbusTransportMode::Tcp);
            hostEdit_->setVisible(isTcp);
            portSpin_->setVisible(isTcp);
            serialCombo_->setVisible(!isTcp);
            baudCombo_->setVisible(!isTcp);
            if (!isTcp) refreshSerialPorts();
        };
        syncModeVis();

        QObject::connect(modeCombo_, &QComboBox::currentIndexChanged, this, syncModeVis);
        QObject::connect(connectBtn_, &QPushButton::clicked, this, [this] { toggleConnect(); });
        QObject::connect(readOnceBtn_, &QPushButton::clicked, this, [this] { sendReadRequest(); });
        QObject::connect(pollCheck_, &QCheckBox::toggled, this, [this](bool on) {
            if (on && session_->connected()) pollTimer_->start(pollMsSpin_->value());
            else pollTimer_->stop();
        });
        QObject::connect(pollTimer_, &QTimer::timeout, this, [this] {
            if (session_->connected() && !awaitingReply_) sendReadRequest();
        });
        QObject::connect(rxTimer_, &QTimer::timeout, this, [this] { pollIncoming(); });
        QObject::connect(session_, &SessionController::stateChanged, this, [this] { updateConnectionUi(); });
        QObject::connect(table_, &QTableWidget::cellDoubleClicked, this, [this](int row, int) { promptExplicitWrite(row); });
        QObject::connect(saveCmdBtn_, &QPushButton::clicked, this, [this] {
            if (!onSaveCommand_) return;
            const auto frame = buildModbusReadRequest(mode(), 1, std::uint8_t(slaveSpin_->value()),
                                                      std::uint8_t(funcCombo_->currentData().toInt()),
                                                      std::uint16_t(startAddrSpin_->value()),
                                                      std::uint16_t(qtySpin_->value()));
            Command cmd;
            cmd.name = QStringLiteral("Modbus %1 从站%2 @%3×%4")
                .arg(mode() == ModbusTransportMode::Tcp ? QStringLiteral("TCP") : QStringLiteral("RTU"))
                .arg(slaveSpin_->value()).arg(startAddrSpin_->value()).arg(qtySpin_->value());
            cmd.group = QStringLiteral("Modbus");
            cmd.hex = true;
            cmd.input = QString::fromLatin1(frame.toHex(' ').toUpper());
            cmd.checksum = QStringLiteral("none"); // Already includes CRC16 for RTU
            onSaveCommand_(cmd);
            frameLogLabel_->setText(QStringLiteral("✓ 已保存到快捷指令（分组：Modbus）：%1").arg(cmd.input));
        });

        rxTimer_->start(25);
        updateConnectionUi();
    }

    ~ModbusWorkbenchPage() override { stopAll(); }

    void setOnSaveCommand(std::function<void(const Command&)> cb) { onSaveCommand_ = std::move(cb); }
    void setReplyTimeoutMs(int ms) { replyTimeoutMs_ = std::clamp(ms, 100, 30000); }
    int timeoutCount() const { return timeoutCount_; }
    int writeMismatchCount() const { return writeMismatchCount_; }
    bool connected() const { return session_->connected(); }
    void stopAll() {
        pollTimer_->stop();
        if (observerId_) { session_->removeRawObserver(observerId_); observerId_ = 0; }
        session_->stop();
    }

    void refreshSerialPorts() {
        const QString cur = serialCombo_->currentData().toString().isEmpty() ? serialCombo_->currentText() : serialCombo_->currentData().toString();
        serialCombo_->clear();
        for (const auto& p : QSerialPortInfo::availablePorts()) {
            const QString label = p.description().isEmpty() ? p.portName() : QStringLiteral("%1 · %2").arg(p.portName(), p.description());
            serialCombo_->addItem(label, p.portName());
        }
        const int idx = serialCombo_->findData(cur);
        if (idx >= 0) serialCombo_->setCurrentIndex(idx);
        else if (!cur.isEmpty()) serialCombo_->setCurrentText(cur);
    }

private:
    ModbusTransportMode mode() const {
        return static_cast<ModbusTransportMode>(modeCombo_->currentData().toInt());
    }

    void toggleConnect() {
        if (session_->connected() || session_->connecting()) {
            stopAll();
            updateConnectionUi();
            return;
        }
        ConnectionConfig cfg;
        if (mode() == ModbusTransportMode::Tcp) {
            cfg.kind = TransportKind::TcpClient;
            cfg.name = "Modbus TCP";
            cfg.localAddress = "0.0.0.0";
            cfg.localPort = 0;
            cfg.remoteAddress = hostEdit_->text().trimmed().toStdString();
            cfg.remotePort = std::uint16_t(portSpin_->value());
        } else {
            cfg.kind = TransportKind::Serial;
            cfg.name = "Modbus RTU";
            const QString realPort = serialCombo_->currentData().toString().isEmpty()
                ? serialCombo_->currentText().section(QStringLiteral(" · "), 0, 0).trimmed()
                : serialCombo_->currentData().toString();
            cfg.serialPort = realPort.toStdString();
            cfg.baudRate = baudCombo_->currentText().toInt();
            cfg.framingMode = "timeout";
            cfg.framingTimeoutMs = 30;
        }
        session_->start(cfg);
    }

    void updateConnectionUi() {
        const bool live = session_->connected();
        const bool busy = session_->connecting();
        connectBtn_->setText(busy ? QStringLiteral("取消") : live ? QStringLiteral("断开") : QStringLiteral("连接"));
        statusLabel_->setText(live ? QStringLiteral("已连接 · %1").arg(session_->statusText())
                                   : session_->lastError().isEmpty() ? QStringLiteral("独立会话 · 未连接") : session_->lastError());
        readOnceBtn_->setEnabled(live);
        modeCombo_->setEnabled(!live && !busy);
        if (live && !observerId_) {
            observerId_ = session_->observeRaw(256 * 1024);
        } else if (!live && observerId_) {
            session_->removeRawObserver(observerId_);
            observerId_ = 0;
            pollTimer_->stop();
            awaitingReply_ = false;
        }
    }

    void sendReadRequest() {
        if (!session_->connected()) return;
        const std::uint16_t txId = ++nextTxId_;
        const std::uint8_t slave = std::uint8_t(slaveSpin_->value());
        const std::uint8_t fc = std::uint8_t(funcCombo_->currentData().toInt());
        const std::uint16_t start = std::uint16_t(startAddrSpin_->value());
        const std::uint16_t qty = std::uint16_t(qtySpin_->value());
        const QByteArray req = buildModbusReadRequest(mode(), txId, slave, fc, start, qty);
        rxAccum_.clear();
        expectedTxId_ = txId;
        expectedSlave_ = slave;
        expectedFunc_ = fc;
        expectedStart_ = start;
        expectedQty_ = qty;
        awaitingReply_ = true;
        replyClock_.restart();
        session_->send(req);
        frameLogLabel_->setText(QStringLiteral("TX → %1").arg(QString::fromLatin1(req.toHex(' ').toUpper())));
    }

    void pollIncoming() {
        if (!observerId_ || !session_->connected()) return;
        const auto obs = session_->takeRawObservation(observerId_);
        if (!obs.error.isEmpty()) {
            awaitingReply_ = false;
            frameLogLabel_->setText(QStringLiteral("⚠ 接收观察溢出，本次事务中止：%1").arg(obs.error));
            session_->removeRawObserver(observerId_);
            observerId_ = session_->observeRaw(256 * 1024);
            return;
        }
        for (const auto& rec : obs.records) {
            if (rec.direction == Direction::Receive && rec.payload && !rec.payload->empty()) {
                rxAccum_.append(reinterpret_cast<const char*>(rec.payload->data()), qsizetype(rec.payload->size()));
            }
        }
        if (!awaitingReply_) return;
        if (rxAccum_.isEmpty()) {
            if (replyClock_.isValid() && replyClock_.elapsed() >= replyTimeoutMs_) {
                awaitingReply_ = false;
                rxAccum_.clear();
                ++timeoutCount_;
                frameLogLabel_->setText(QStringLiteral("⚠ 请求超时（从站 %1 无响应，累计超时 %2 次；周期轮询将继续）")
                    .arg(expectedSlave_).arg(timeoutCount_));
            }
            return;
        }

        ModbusParsedResponse resp;
        if (!parseModbusResponse(mode(), rxAccum_, expectedTxId_, expectedSlave_, expectedFunc_, expectedQty_, &resp)) {
            if (resp.isException) {
                awaitingReply_ = false;
                frameLogLabel_->setText(QStringLiteral("RX ← %1 | %2")
                    .arg(QString::fromLatin1(rxAccum_.toHex(' ').toUpper()), resp.errorText));
                rxAccum_.clear();
            } else if (replyClock_.isValid() && replyClock_.elapsed() >= replyTimeoutMs_) {
                awaitingReply_ = false;
                ++timeoutCount_;
                frameLogLabel_->setText(QStringLiteral("⚠ 响应不完整超时（%1，累计超时 %2 次）")
                    .arg(resp.errorText).arg(timeoutCount_));
                rxAccum_.clear();
            }
            return;
        }
        awaitingReply_ = false;
        const QString hexStr = QString::fromLatin1(rxAccum_.toHex(' ').toUpper());
        rxAccum_.clear();

        if (expectedFunc_ == 0x05 || expectedFunc_ == 0x06) {
            if (resp.writeEchoAddr != expectedWriteAddr_ || resp.writeEchoValue != expectedWriteValue_) {
                ++writeMismatchCount_;
                frameLogLabel_->setText(QStringLiteral("✗ 写入回显不匹配（期望地址 %1=0x%2，收到地址 %3=0x%4）· RX ← %5")
                    .arg(expectedWriteAddr_)
                    .arg(QString::number(expectedWriteValue_, 16).rightJustified(4, QChar('0')).toUpper())
                    .arg(resp.writeEchoAddr)
                    .arg(QString::number(resp.writeEchoValue, 16).rightJustified(4, QChar('0')).toUpper())
                    .arg(hexStr));
                return;
            }
            frameLogLabel_->setText(QStringLiteral("✓ 写入已确认（地址 %1 = 0x%2）· RX ← %3")
                .arg(resp.writeEchoAddr)
                .arg(QString::number(resp.writeEchoValue, 16).rightJustified(4, QChar('0')).toUpper())
                .arg(hexStr));
            sendReadRequest(); // Refresh readback after verified write echo
            return;
        }

        const double scale = scaleSpin_->value();
        if (expectedFunc_ == 0x03 || expectedFunc_ == 0x04) {
            lastRegisters_ = resp.registers;
            lastStartAddr_ = expectedStart_;
            lastIsCoils_ = false;
            table_->setRowCount(resp.registers.size());
            for (int i = 0; i < resp.registers.size(); ++i) {
                const std::uint16_t u16 = resp.registers[i];
                const std::int16_t i16 = static_cast<std::int16_t>(u16);
                const QString fAbcd = (i + 1 < resp.registers.size()) ? QString::number(decodeModbusFloat32Abcd(u16, resp.registers[i + 1]), 'g', 6) : QStringLiteral("—");
                const QString fCdab = (i + 1 < resp.registers.size()) ? QString::number(decodeModbusFloat32Cdab(u16, resp.registers[i + 1]), 'g', 6) : QStringLiteral("—");
                table_->setItem(i, 0, new QTableWidgetItem(QString::number(expectedStart_ + i)));
                table_->setItem(i, 1, new QTableWidgetItem(QStringLiteral("0x%1").arg(QString::number(u16, 16).rightJustified(4, QChar('0')).toUpper())));
                table_->setItem(i, 2, new QTableWidgetItem(QString::number(u16)));
                table_->setItem(i, 3, new QTableWidgetItem(QString::number(i16)));
                table_->setItem(i, 4, new QTableWidgetItem(fAbcd));
                table_->setItem(i, 5, new QTableWidgetItem(fCdab));
                table_->setItem(i, 6, new QTableWidgetItem(QString::number(double(u16) * scale, 'g', 6)));
            }
            frameLogLabel_->setText(QStringLiteral("✓ 已读取 %1 个寄存器 · RX ← %2").arg(resp.registers.size()).arg(hexStr));
        } else if (expectedFunc_ == 0x01 || expectedFunc_ == 0x02) {
            lastCoils_ = resp.coils;
            lastStartAddr_ = expectedStart_;
            lastIsCoils_ = true;
            table_->setRowCount(resp.coils.size());
            for (int i = 0; i < resp.coils.size(); ++i) {
                table_->setItem(i, 0, new QTableWidgetItem(QString::number(expectedStart_ + i)));
                table_->setItem(i, 1, new QTableWidgetItem(resp.coils[i] ? QStringLiteral("ON (1)") : QStringLiteral("OFF (0)")));
                table_->setItem(i, 2, new QTableWidgetItem(resp.coils[i] ? QStringLiteral("1") : QStringLiteral("0")));
                for (int c = 3; c < 7; ++c) table_->setItem(i, c, new QTableWidgetItem(QStringLiteral("—")));
            }
            frameLogLabel_->setText(QStringLiteral("✓ 已读取 %1 个线圈/开关量 · RX ← %2").arg(resp.coils.size()).arg(hexStr));
        }
    }

    void promptExplicitWrite(int row) {
        if (!session_->connected() || row < 0) return;
        const std::uint16_t addr = std::uint16_t(lastStartAddr_ + row);
        QDialog dlg(this);
        dlg.setObjectName(QStringLiteral("modbusWriteConfirmDialog"));
        dlg.setWindowTitle(QStringLiteral("确认写入 Modbus 设备"));
        auto* l = new QVBoxLayout(&dlg);
        auto* warn = new QLabel(QStringLiteral("⚠ 写入操作会直接修改从站 %1 地址 %2 的设备状态，请确认数值与报文后再发送：").arg(slaveSpin_->value()).arg(addr));
        warn->setWordWrap(true);
        l->addWidget(warn);

        auto* form = new QFormLayout;
        auto* valSpin = new QSpinBox;
        valSpin->setObjectName(QStringLiteral("modbusWriteValueSpin"));
        valSpin->setRange(0, lastIsCoils_ ? 1 : 65535);
        valSpin->setValue(lastIsCoils_ ? (row < lastCoils_.size() && lastCoils_[row] ? 1 : 0) : (row < lastRegisters_.size() ? int(lastRegisters_[row]) : 0));
        form->addRow(lastIsCoils_ ? QStringLiteral("新线圈值 (0/1)") : QStringLiteral("新寄存器值 (u16)"), valSpin);
        auto* previewLbl = new QLabel;
        previewLbl->setWordWrap(true);
        form->addRow(QStringLiteral("待发报文预览"), previewLbl);
        l->addLayout(form);

        auto updatePreview = [&] {
            const auto frame = lastIsCoils_
                ? buildModbusWriteSingleCoil(mode(), nextTxId_ + 1, std::uint8_t(slaveSpin_->value()), addr, valSpin->value() != 0)
                : buildModbusWriteSingleRegister(mode(), nextTxId_ + 1, std::uint8_t(slaveSpin_->value()), addr, std::uint16_t(valSpin->value()));
            previewLbl->setText(QString::fromLatin1(frame.toHex(' ').toUpper()));
        };
        updatePreview();
        QObject::connect(valSpin, &QSpinBox::valueChanged, &dlg, updatePreview);

        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("确认写入设备"));
        buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
        l->addWidget(buttons);
        QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
        QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
        if (dlg.exec() != QDialog::Accepted) return;

        const std::uint16_t txId = ++nextTxId_;
        const std::uint8_t slave = std::uint8_t(slaveSpin_->value());
        const QByteArray req = lastIsCoils_
            ? buildModbusWriteSingleCoil(mode(), txId, slave, addr, valSpin->value() != 0)
            : buildModbusWriteSingleRegister(mode(), txId, slave, addr, std::uint16_t(valSpin->value()));
        rxAccum_.clear();
        expectedTxId_ = txId;
        expectedSlave_ = slave;
        expectedFunc_ = lastIsCoils_ ? 0x05 : 0x06;
        expectedQty_ = 1;
        expectedWriteAddr_ = addr;
        expectedWriteValue_ = lastIsCoils_ ? (valSpin->value() != 0 ? 0xFF00 : 0x0000) : std::uint16_t(valSpin->value());
        awaitingReply_ = true;
        replyClock_.restart();
        session_->send(req);
        frameLogLabel_->setText(QStringLiteral("WRITE TX → %1").arg(QString::fromLatin1(req.toHex(' ').toUpper())));
    }

    SessionController* session_ = nullptr;
    QTimer *pollTimer_ = nullptr, *rxTimer_ = nullptr;
    std::uint64_t observerId_ = 0;
    QComboBox *modeCombo_ = nullptr, *serialCombo_ = nullptr, *baudCombo_ = nullptr, *funcCombo_ = nullptr;
    QLineEdit* hostEdit_ = nullptr;
    QSpinBox *portSpin_ = nullptr, *slaveSpin_ = nullptr, *startAddrSpin_ = nullptr, *qtySpin_ = nullptr, *pollMsSpin_ = nullptr;
    QDoubleSpinBox* scaleSpin_ = nullptr;
    QPushButton *connectBtn_ = nullptr, *readOnceBtn_ = nullptr, *saveCmdBtn_ = nullptr;
    QCheckBox* pollCheck_ = nullptr;
    QLabel *statusLabel_ = nullptr, *frameLogLabel_ = nullptr;
    QTableWidget* table_ = nullptr;
    QByteArray rxAccum_;
    std::uint16_t nextTxId_ = 0, expectedTxId_ = 0, expectedStart_ = 0, expectedQty_ = 0, lastStartAddr_ = 0;
    std::uint16_t expectedWriteAddr_ = 0, expectedWriteValue_ = 0;
    std::uint8_t expectedSlave_ = 1, expectedFunc_ = 0x03;
    bool awaitingReply_ = false, lastIsCoils_ = false;
    QElapsedTimer replyClock_;
    int replyTimeoutMs_ = 1200;
    int timeoutCount_ = 0;
    int writeMismatchCount_ = 0;
    QVector<std::uint16_t> lastRegisters_;
    QVector<bool> lastCoils_;
    std::function<void(const Command&)> onSaveCommand_;
};

} // namespace portbridge::ui
