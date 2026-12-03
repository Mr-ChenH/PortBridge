#pragma once

#include "portbridge/protocol_parser.hpp"
#include "portbridge/session_controller.hpp"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

namespace portbridge::ui {

inline bool editProtocolParserRuleDialog(QWidget* parent, ProtocolParserRule* ruleOut, bool add) {
    if (!ruleOut) return false;
    ProtocolParserRule rule = *ruleOut;
    if (add && rule.fields.isEmpty()) {
        rule.mode = QStringLiteral("binary");
        rule.fields.push_back({QStringLiteral("数值1"), QStringLiteral("u16"), 2, 2, QStringLiteral("BE"), {}, 1.0, 0.0, {}});
    }

    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("protocolParserRuleDialog"));
    dlg.setWindowTitle(add ? QStringLiteral("新增协议解析规则") : QStringLiteral("编辑协议解析规则"));
    dlg.resize(760, 620);

    auto* root = new QVBoxLayout(&dlg);
    root->setContentsMargins(14, 12, 14, 12);
    root->setSpacing(8);

    // Quick preset bar
    auto* presetRow = new QHBoxLayout;
    auto* presetLabel = new QLabel(QStringLiteral("快捷预设："));
    auto* presetCombo = new QComboBox;
    presetCombo->setObjectName(QStringLiteral("parserPresetCombo"));
    const auto presets = builtinProtocolParserPresets();
    presetCombo->addItem(QStringLiteral("— 选择示例规则快速填入 —"));
    for (const auto& p : presets) presetCombo->addItem(p.name);
    auto* applyPresetBtn = new QPushButton(QStringLiteral("套用预设"));
    applyPresetBtn->setObjectName(QStringLiteral("applyParserPresetButton"));
    presetRow->addWidget(presetLabel);
    presetRow->addWidget(presetCombo, 1);
    presetRow->addWidget(applyPresetBtn);
    root->addLayout(presetRow);

    auto* form = new QFormLayout;
    form->setSpacing(6);
    auto* nameEdit = new QLineEdit(rule.name);
    nameEdit->setObjectName(QStringLiteral("parserRuleName"));
    nameEdit->setPlaceholderText(QStringLiteral("例如：温度传感器回复 / Modbus 03 读取"));

    auto* enabledCheck = new QCheckBox(QStringLiteral("启用此解析规则"));
    enabledCheck->setObjectName(QStringLiteral("parserRuleEnabled"));
    enabledCheck->setChecked(rule.enabled);

    auto* modeCombo = new QComboBox;
    modeCombo->setObjectName(QStringLiteral("parserRuleMode"));
    modeCombo->addItem(QStringLiteral("二进制帧 (HEX)"), QStringLiteral("binary"));
    modeCombo->addItem(QStringLiteral("文本正则 (Regex)"), QStringLiteral("regex"));
    modeCombo->addItem(QStringLiteral("JSON 报文 (JSON)"), QStringLiteral("json"));
    const int modeIdx = modeCombo->findData(rule.mode);
    modeCombo->setCurrentIndex(modeIdx >= 0 ? modeIdx : 0);

    auto* matchRow = new QHBoxLayout;
    auto* matchEdit = new QLineEdit(rule.matchPattern);
    matchEdit->setObjectName(QStringLiteral("parserRuleMatch"));
    auto* matchOffsetSpin = new QSpinBox;
    matchOffsetSpin->setObjectName(QStringLiteral("parserRuleMatchOffset"));
    matchOffsetSpin->setRange(0, 4096);
    matchOffsetSpin->setValue(rule.matchOffset);
    matchOffsetSpin->setPrefix(QStringLiteral("起始偏移 "));
    matchOffsetSpin->setSuffix(QStringLiteral(" B"));
    auto* encodingCombo = new QComboBox;
    encodingCombo->setObjectName(QStringLiteral("parserRuleEncoding"));
    encodingCombo->addItems({QStringLiteral("UTF-8"), QStringLiteral("GBK"), QStringLiteral("Latin-1")});
    encodingCombo->setCurrentText(rule.encoding);
    matchRow->addWidget(matchEdit, 1);
    matchRow->addWidget(matchOffsetSpin);
    matchRow->addWidget(encodingCombo);

    auto* nameRow = new QHBoxLayout;
    nameRow->addWidget(nameEdit, 1);
    nameRow->addWidget(enabledCheck);
    form->addRow(QStringLiteral("规则名称"), nameRow);
    form->addRow(QStringLiteral("协议类型"), modeCombo);
    form->addRow(QStringLiteral("帧匹配条件"), matchRow);
    root->addLayout(form);

    // Fields table
    auto* fieldHead = new QHBoxLayout;
    fieldHead->addWidget(new QLabel(QStringLiteral("字段解码定义")));
    fieldHead->addStretch();
    auto* addFieldBtn = new QPushButton(QStringLiteral("＋ 添加字段"));
    addFieldBtn->setObjectName(QStringLiteral("addParserFieldButton"));
    auto* delFieldBtn = new QPushButton(QStringLiteral("删除选中行"));
    delFieldBtn->setObjectName(QStringLiteral("removeParserFieldButton"));
    fieldHead->addWidget(addFieldBtn);
    fieldHead->addWidget(delFieldBtn);
    root->addLayout(fieldHead);

    auto* table = new QTableWidget(0, 8);
    table->setObjectName(QStringLiteral("parserRuleFieldsTable"));
    table->setHorizontalHeaderLabels({
        QStringLiteral("字段名"),
        QStringLiteral("类型"),
        QStringLiteral("偏移/组号"),
        QStringLiteral("长度/位"),
        QStringLiteral("字节序"),
        QStringLiteral("路径/命名组"),
        QStringLiteral("倍率"),
        QStringLiteral("单位"),
    });
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    table->horizontalHeader()->setStretchLastSection(true);
    table->setColumnWidth(0, 100);
    table->setColumnWidth(1, 88);
    table->setColumnWidth(2, 72);
    table->setColumnWidth(3, 64);
    table->setColumnWidth(4, 62);
    table->setColumnWidth(5, 110);
    table->setColumnWidth(6, 68);
    table->verticalHeader()->hide();
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    root->addWidget(table, 1);

    auto populateRow = [table](int row, const ProtocolParserField& f) {
        auto* nameItem = new QTableWidgetItem(f.name);
        nameItem->setData(Qt::UserRole, f.id);
        table->setItem(row, 0, nameItem);
        auto* typeBox = new QComboBox;
        typeBox->addItems({
            QStringLiteral("u8"), QStringLiteral("i8"),
            QStringLiteral("u16"), QStringLiteral("i16"),
            QStringLiteral("u32"), QStringLiteral("i32"),
            QStringLiteral("f32"), QStringLiteral("bit"),
            QStringLiteral("hex"), QStringLiteral("ascii"), QStringLiteral("utf8"),
            QStringLiteral("group"), QStringLiteral("path")
        });
        const int ti = typeBox->findText(f.type);
        typeBox->setCurrentIndex(ti >= 0 ? ti : 2);
        table->setCellWidget(row, 1, typeBox);

        auto* offSpin = new QSpinBox;
        offSpin->setRange(0, 65535);
        offSpin->setValue(f.offset);
        table->setCellWidget(row, 2, offSpin);

        auto* lenSpin = new QSpinBox;
        lenSpin->setRange(0, 4096);
        lenSpin->setValue(f.length);
        table->setCellWidget(row, 3, lenSpin);

        auto* endBox = new QComboBox;
        endBox->addItems({QStringLiteral("BE"), QStringLiteral("LE")});
        endBox->setCurrentText(f.endian == QStringLiteral("LE") ? QStringLiteral("LE") : QStringLiteral("BE"));
        table->setCellWidget(row, 4, endBox);

        table->setItem(row, 5, new QTableWidgetItem(f.path));

        auto* scaleSpin = new QDoubleSpinBox;
        scaleSpin->setDecimals(4);
        scaleSpin->setRange(-1e9, 1e9);
        scaleSpin->setValue(f.scale);
        table->setCellWidget(row, 6, scaleSpin);

        table->setItem(row, 7, new QTableWidgetItem(f.unit));
    };

    auto loadRuleIntoUi = [&](const ProtocolParserRule& r) {
        rule.id = r.id;
        nameEdit->setText(r.name);
        enabledCheck->setChecked(r.enabled);
        const int mi = modeCombo->findData(r.mode);
        modeCombo->setCurrentIndex(mi >= 0 ? mi : 0);
        matchEdit->setText(r.matchPattern);
        matchOffsetSpin->setValue(r.matchOffset);
        encodingCombo->setCurrentText(r.encoding);
        table->setRowCount(0);
        for (const auto& f : r.fields) {
            const int row = table->rowCount();
            table->insertRow(row);
            populateRow(row, f);
        }
    };

    auto collectRuleFromUi = [&]() -> ProtocolParserRule {
        ProtocolParserRule out;
        out.id = rule.id;
        out.name = nameEdit->text().trimmed();
        out.enabled = enabledCheck->isChecked();
        out.mode = modeCombo->currentData().toString();
        out.matchPattern = matchEdit->text();
        out.matchOffset = matchOffsetSpin->value();
        out.encoding = encodingCombo->currentText();
        for (int row = 0; row < table->rowCount(); ++row) {
            ProtocolParserField f;
            f.name = table->item(row, 0) ? table->item(row, 0)->text().trimmed() : QString();
            f.id = table->item(row, 0) ? table->item(row, 0)->data(Qt::UserRole).toString().trimmed() : QString();
            if (auto* cb = qobject_cast<QComboBox*>(table->cellWidget(row, 1))) f.type = cb->currentText();
            if (auto* sp = qobject_cast<QSpinBox*>(table->cellWidget(row, 2))) f.offset = sp->value();
            if (auto* sp = qobject_cast<QSpinBox*>(table->cellWidget(row, 3))) f.length = sp->value();
            if (auto* cb = qobject_cast<QComboBox*>(table->cellWidget(row, 4))) f.endian = cb->currentText();
            f.path = table->item(row, 5) ? table->item(row, 5)->text().trimmed() : QString();
            if (auto* sp = qobject_cast<QDoubleSpinBox*>(table->cellWidget(row, 6))) f.scale = sp->value();
            f.unit = table->item(row, 7) ? table->item(row, 7)->text().trimmed() : QString();
            if (!f.name.isEmpty()) out.fields.push_back(f);
        }
        return out;
    };

    auto updateModeHints = [&]() {
        const QString mode = modeCombo->currentData().toString();
        const bool isBinary = (mode == QStringLiteral("binary"));
        matchOffsetSpin->setVisible(isBinary);
        encodingCombo->setVisible(!isBinary);
        if (isBinary)
            matchEdit->setPlaceholderText(QStringLiteral("HEX 帧头/特征字节，支持 ?? 通配，如 AA 55 或 ?? 03（留空匹配所有帧）"));
        else if (mode == QStringLiteral("regex"))
            matchEdit->setPlaceholderText(QStringLiteral("正则表达式，如 \\+TEMP:(-?\\d+(?:\\.\\d+)?),HUM:(\\d+)"));
        else
            matchEdit->setPlaceholderText(QStringLiteral("可选 JSON 匹配条件，如 cmd=sensor（留空匹配所有 JSON 对象）"));
    };

    QObject::connect(modeCombo, &QComboBox::currentIndexChanged, &dlg, updateModeHints);
    QObject::connect(applyPresetBtn, &QPushButton::clicked, &dlg, [&]() {
        const int idx = presetCombo->currentIndex() - 1;
        if (idx >= 0 && idx < presets.size()) {
            loadRuleIntoUi(presets[idx]);
            updateModeHints();
        }
    });
    QObject::connect(addFieldBtn, &QPushButton::clicked, &dlg, [&]() {
        const int row = table->rowCount();
        table->insertRow(row);
        ProtocolParserField f;
        f.name = QStringLiteral("字段%1").arg(row + 1);
        const QString mode = modeCombo->currentData().toString();
        if (mode == QStringLiteral("regex")) { f.type = QStringLiteral("group"); f.offset = row + 1; f.length = 0; }
        else if (mode == QStringLiteral("json")) { f.type = QStringLiteral("path"); f.path = QStringLiteral("key%1").arg(row + 1); f.offset = 0; f.length = 0; }
        else { f.type = QStringLiteral("u16"); f.offset = row * 2; f.length = 2; }
        populateRow(row, f);
    });
    QObject::connect(delFieldBtn, &QPushButton::clicked, &dlg, [&]() {
        const int row = table->currentRow();
        if (row >= 0) table->removeRow(row);
    });

    // Live test bar
    auto* testRow = new QHBoxLayout;
    auto* testInput = new QLineEdit;
    testInput->setObjectName(QStringLiteral("parserRuleTestInput"));
    testInput->setPlaceholderText(QStringLiteral("在此粘贴一帧样本（二进制填 HEX 如 AA 55 01 01 08 02 58 00；文本/JSON 填原文）"));
    auto* testBtn = new QPushButton(QStringLiteral("测试解析"));
    testBtn->setObjectName(QStringLiteral("parserRuleTestButton"));
    testRow->addWidget(testInput, 1);
    testRow->addWidget(testBtn);
    root->addLayout(testRow);

    auto* testResult = new QLabel(QStringLiteral("提示：可点击「测试解析」立即验证规则是否匹配并查看解码结果。"));
    testResult->setObjectName(QStringLiteral("parserRuleTestResult"));
    testResult->setWordWrap(true);
    root->addWidget(testResult);

    QObject::connect(testBtn, &QPushButton::clicked, &dlg, [&]() {
        const auto candidate = collectRuleFromUi();
        QByteArray raw;
        if (candidate.mode == QStringLiteral("binary")) {
            QString err;
            raw = encodePayload(testInput->text(), true, QStringLiteral("UTF-8"), QStringLiteral("none"), &err);
            if (!err.isEmpty()) { testResult->setText(QStringLiteral("测试 HEX 无效：%1").arg(err)); return; }
        } else {
            raw = testInput->text().toUtf8();
        }
        auto evalRule = candidate;
        evalRule.enabled = true;
        const auto res = evaluateProtocolParserRule(evalRule, raw);
        if (!res.matched) {
            testResult->setText(QStringLiteral("未匹配：当前样本不符合该规则的匹配条件。"));
            return;
        }
        QStringList parts;
        for (const auto& f : res.fields)
            parts << QStringLiteral("%1=%2%3").arg(f.fieldName, f.valueText, f.unit.isEmpty() ? QString() : QStringLiteral(" ") + f.unit);
        testResult->setText(QStringLiteral("✓ 匹配成功：") + (parts.isEmpty() ? QStringLiteral("（无字段定义）") : parts.join(QStringLiteral(" · "))));
    });

    auto* errLabel = new QLabel;
    errLabel->setObjectName(QStringLiteral("parserRuleError"));
    errLabel->setProperty("error", true);
    root->addWidget(errLabel);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("保存规则"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
    root->addWidget(buttons);

    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, [&]() {
        const auto candidate = collectRuleFromUi();
        if (candidate.name.isEmpty()) { errLabel->setText(QStringLiteral("规则名称不能为空。")); return; }
        if (candidate.mode == QStringLiteral("regex") && !QRegularExpression(candidate.matchPattern).isValid()) {
            errLabel->setText(QStringLiteral("正则表达式语法无效，请检查。"));
            return;
        }
        *ruleOut = candidate;
        dlg.accept();
    });

    loadRuleIntoUi(rule);
    updateModeHints();
    return dlg.exec() == QDialog::Accepted;
}

struct BatchScriptDialogResult {
    QString script;
    bool defaultHex = true;
    int defaultDelayMs = 200;
    bool loop = false;
    QString varsText;
};

inline bool openBatchScriptDialog(QWidget* parent, BatchScriptDialogResult* state) {
    if (!state) return false;
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("batchScriptDialog"));
    dlg.setWindowTitle(QStringLiteral("多行批量发送（脚本序列）"));
    dlg.resize(640, 500);

    auto* root = new QVBoxLayout(&dlg);
    root->setContentsMargins(14, 12, 14, 12);
    root->setSpacing(8);

    auto* tip = new QLabel(QStringLiteral("每行一条指令，支持 # / // 注释、@delay 200 延时、@hex / @text 行级格式覆盖，以及 {{变量}} 替换。"));
    tip->setWordWrap(true);
    root->addWidget(tip);

    auto* optRow = new QHBoxLayout;
    auto* fmtCombo = new QComboBox;
    fmtCombo->setObjectName(QStringLiteral("batchScriptFormat"));
    fmtCombo->addItems({QStringLiteral("默认 HEX"), QStringLiteral("默认文本")});
    fmtCombo->setCurrentIndex(state->defaultHex ? 0 : 1);
    auto* delaySpin = new QSpinBox;
    delaySpin->setObjectName(QStringLiteral("batchScriptDelay"));
    delaySpin->setRange(0, 60000);
    delaySpin->setValue(state->defaultDelayMs);
    delaySpin->setPrefix(QStringLiteral("行间隔 "));
    delaySpin->setSuffix(QStringLiteral(" ms"));
    auto* loopCheck = new QCheckBox(QStringLiteral("循环执行"));
    loopCheck->setObjectName(QStringLiteral("batchScriptLoop"));
    loopCheck->setChecked(state->loop);
    auto* exampleModbus = new QPushButton(QStringLiteral("示例：Modbus 轮询"));
    auto* exampleAt = new QPushButton(QStringLiteral("示例：AT 初始化"));
    optRow->addWidget(fmtCombo);
    optRow->addWidget(delaySpin);
    optRow->addWidget(loopCheck);
    optRow->addStretch();
    optRow->addWidget(exampleModbus);
    optRow->addWidget(exampleAt);
    root->addLayout(optRow);

    auto* varsRow = new QHBoxLayout;
    varsRow->addWidget(new QLabel(QStringLiteral("变量：")));
    auto* varsEdit = new QLineEdit(state->varsText);
    varsEdit->setObjectName(QStringLiteral("batchScriptVars"));
    varsEdit->setPlaceholderText(QStringLiteral("如 addr=01, reg=00 00（指令中用 {{addr}} 引用）"));
    varsRow->addWidget(varsEdit, 1);
    root->addLayout(varsRow);

    auto* editor = new QPlainTextEdit(state->script);
    editor->setObjectName(QStringLiteral("batchScriptEditor"));
    editor->setPlaceholderText(QStringLiteral("# 示例\n01 03 00 00 00 02\n@delay 300\n01 03 00 02 00 02"));
    root->addWidget(editor, 1);

    QObject::connect(exampleModbus, &QPushButton::clicked, &dlg, [&]() {
        fmtCombo->setCurrentIndex(0);
        varsEdit->setText(QStringLiteral("addr=01"));
        editor->setPlainText(QStringLiteral("# 读取多组寄存器（可在主界面勾选附加 Modbus CRC16）\n{{addr}} 03 00 00 00 02\n@delay 250\n{{addr}} 03 00 02 00 02\n@delay 250\n{{addr}} 04 00 00 00 04"));
    });
    QObject::connect(exampleAt, &QPushButton::clicked, &dlg, [&]() {
        fmtCombo->setCurrentIndex(1);
        editor->setPlainText(QStringLiteral("# AT 模组初始化序列（建议在发送区选附加换行 \\r\\n）\nAT\n@delay 200\nATE0\n@delay 200\nAT+GMR\n@delay 300\nAT+CSQ"));
    });

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("▶ 按序发送"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
    root->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, [&]() {
        state->script = editor->toPlainText();
        state->defaultHex = (fmtCombo->currentIndex() == 0);
        state->defaultDelayMs = delaySpin->value();
        state->loop = loopCheck->isChecked();
        state->varsText = varsEdit->text();
        dlg.accept();
    });

    return dlg.exec() == QDialog::Accepted;
}

} // namespace portbridge::ui
