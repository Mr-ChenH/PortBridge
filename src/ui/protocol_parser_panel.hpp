#pragma once

#include "portbridge/analysis_pipeline.hpp"
#include "portbridge/protocol_parser.hpp"
#include "ui/design_widgets.hpp"
#include <QCheckBox>
#include <QDateTime>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QMap>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QWidget>
#include <functional>

namespace portbridge::ui {

// Extracted right-hand Protocol Parser & Live Decoded Field Board widget.
// Consumes decoded frames produced by AnalysisPipeline (never reads UI widgets to decode).
class ProtocolParserPanel : public QWidget {
public:
    struct Callbacks {
        std::function<void(bool enabled)> onMasterToggled;
        std::function<void()> onLoadPresets;
        std::function<void()> onAddRule;
        std::function<void(int row)> onEditRule;
        std::function<void(int row)> onDeleteRule;
        std::function<void(int row, bool enabled)> onRuleEnabledToggled;
        std::function<void()> onClearLive;
    };

    explicit ProtocolParserPanel(QWidget* parent = nullptr) : QWidget(parent) {
        setObjectName(QStringLiteral("protocolParserPanel"));
        auto* ppl = new QVBoxLayout(this);
        ppl->setContentsMargins(10, 8, 10, 8);
        ppl->setSpacing(6);

        auto* ppHead = new QHBoxLayout;
        ppHead->setContentsMargins(0, 0, 0, 0);
        ppHead->setSpacing(7);

        masterEnabled_ = new QCheckBox(QStringLiteral("启用解析"));
        masterEnabled_->setObjectName(QStringLiteral("parserMasterEnabled"));
        masterEnabled_->setChecked(true);
        masterEnabled_->setToolTip(QStringLiteral("自动匹配收到的多命令帧并实时解码字段（支持二进制 HEX / 正则 / JSON）"));
        ppHead->addWidget(masterEnabled_);
        ppHead->addStretch();

        auto* ppPreset = new QPushButton(QStringLiteral("载入预设"));
        ppPreset->setObjectName(QStringLiteral("parserLoadPresetsButton"));
        ppPreset->setProperty("textAction", true);
        ppPreset->setCursor(Qt::PointingHandCursor);
        ppPreset->setToolTip(QStringLiteral("一键载入 Modbus RTU / AA55 二进制 / AT 文本 / JSON 4 款常用解析规则"));
        ppHead->addWidget(ppPreset);

        auto* ppAdd = new QPushButton(QStringLiteral("＋ 规则"));
        ppAdd->setObjectName(QStringLiteral("parserAddRuleButton"));
        ppAdd->setProperty("textAction", true);
        ppAdd->setCursor(Qt::PointingHandCursor);
        ppHead->addWidget(ppAdd);
        ppl->addLayout(ppHead);

        ruleList_ = new design::LibraryList(
            design::Icon::Terminal,
            QStringLiteral("暂无解析规则"),
            QStringLiteral("点「载入预设」或「＋ 规则」配置多命令解码"));
        ruleList_->setObjectName(QStringLiteral("parserRuleList"));
        ruleList_->setMaximumHeight(124);
        ruleList_->setMinimumHeight(72);
        ppl->addWidget(ruleList_);

        auto* liveHead = new QHBoxLayout;
        liveHead->setContentsMargins(0, 0, 0, 0);
        liveHead->setSpacing(7);
        auto* liveTitle = new QLabel(QStringLiteral("实时解码看板"));
        liveTitle->setFont(design::font(12, false, true));
        liveHead->addWidget(liveTitle);

        matchStatus_ = new QLabel(QStringLiteral("已匹配 0 帧"));
        matchStatus_->setObjectName(QStringLiteral("parserMatchStatus"));
        matchStatus_->setProperty("small", true);
        matchStatus_->setProperty("muted", true);
        liveHead->addWidget(matchStatus_, 1);

        auto* ppClear = new QPushButton(QStringLiteral("清空"));
        ppClear->setObjectName(QStringLiteral("parserClearLiveButton"));
        ppClear->setProperty("textAction", true);
        ppClear->setCursor(Qt::PointingHandCursor);
        liveHead->addWidget(ppClear);
        ppl->addLayout(liveHead);

        liveTable_ = new QTableWidget(0, 4);
        liveTable_->setObjectName(QStringLiteral("parserLiveTable"));
        liveTable_->setHorizontalHeaderLabels({QStringLiteral("规则"), QStringLiteral("字段"), QStringLiteral("解析值"), QStringLiteral("时间")});
        liveTable_->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
        liveTable_->horizontalHeader()->setStretchLastSection(true);
        liveTable_->setColumnWidth(0, 82);
        liveTable_->setColumnWidth(1, 66);
        liveTable_->setColumnWidth(2, 90);
        liveTable_->verticalHeader()->hide();
        liveTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        liveTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
        liveTable_->setShowGrid(false);
        ppl->addWidget(liveTable_, 1);

        selectedBreakdown_ = new QLabel(QStringLiteral("点击左侧任意接收记录可查看该帧解码详情"));
        selectedBreakdown_->setObjectName(QStringLiteral("parserSelectedBreakdown"));
        selectedBreakdown_->setProperty("small", true);
        selectedBreakdown_->setProperty("muted", true);
        selectedBreakdown_->setWordWrap(true);
        ppl->addWidget(selectedBreakdown_);

        QObject::connect(masterEnabled_, &QCheckBox::toggled, this, [this](bool on) {
            if (callbacks_.onMasterToggled) callbacks_.onMasterToggled(on);
        });
        QObject::connect(ppPreset, &QPushButton::clicked, this, [this] {
            if (callbacks_.onLoadPresets) callbacks_.onLoadPresets();
        });
        QObject::connect(ppAdd, &QPushButton::clicked, this, [this] {
            if (callbacks_.onAddRule) callbacks_.onAddRule();
        });
        QObject::connect(ppClear, &QPushButton::clicked, this, [this] {
            clearLiveBoard();
            if (callbacks_.onClearLive) callbacks_.onClearLive();
        });
    }

    void setCallbacks(Callbacks cb) { callbacks_ = std::move(cb); }
    bool masterEnabled() const { return !masterEnabled_ || masterEnabled_->isChecked(); }

    void setRules(const QVector<ProtocolParserRule>& rules) {
        for (int r = 0; r < ruleList_->count(); ++r) {
            if (auto* item = ruleList_->item(r)) {
                if (auto* w = ruleList_->itemWidget(item)) {
                    ruleList_->removeItemWidget(item);
                    w->hide();
                    w->setParent(nullptr);
                    w->deleteLater();
                }
            }
        }
        ruleList_->clear();

        for (int i = 0; i < rules.size(); ++i) {
            const auto& rule = rules[i];
            auto* item = new QListWidgetItem(ruleList_);
            item->setSizeHint({220, 44});
            auto* row = new QWidget;
            auto* rl = new QHBoxLayout(row);
            rl->setContentsMargins(6, 3, 6, 3);
            rl->setSpacing(5);

            auto* chk = new QCheckBox;
            chk->setObjectName(QStringLiteral("parserRuleCheck%1").arg(i));
            chk->setChecked(rule.enabled);
            QObject::connect(chk, &QCheckBox::toggled, this, [this, i](bool on) {
                if (callbacks_.onRuleEnabledToggled) callbacks_.onRuleEnabledToggled(i, on);
            });
            rl->addWidget(chk);

            auto* info = new QVBoxLayout;
            info->setSpacing(1);
            const QString modeTag = rule.mode == QStringLiteral("regex") ? QStringLiteral("REG")
                                  : rule.mode == QStringLiteral("json")  ? QStringLiteral("JSON")
                                                                         : QStringLiteral("HEX");
            auto* nameLbl = new QLabel(QStringLiteral("[%1] %2").arg(modeTag, rule.name));
            nameLbl->setFont(design::font(12, false, true));
            nameLbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            auto* subLbl = new QLabel(QStringLiteral("%1 · %2 字段")
                .arg(rule.matchPattern.isEmpty() ? QStringLiteral("匹配全部") : rule.matchPattern.left(28))
                .arg(rule.fields.size()));
            subLbl->setProperty("small", true);
            subLbl->setProperty("muted", true);
            subLbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            info->addWidget(nameLbl);
            info->addWidget(subLbl);
            rl->addLayout(info, 1);

            auto* editBtn = new QPushButton(QStringLiteral("编辑"));
            editBtn->setObjectName(QStringLiteral("parserRuleEdit%1").arg(i));
            editBtn->setProperty("textAction", true);
            editBtn->setCursor(Qt::PointingHandCursor);
            auto* delBtn = new QPushButton(QStringLiteral("删"));
            delBtn->setObjectName(QStringLiteral("parserRuleDelete%1").arg(i));
            delBtn->setProperty("textAction", true);
            delBtn->setCursor(Qt::PointingHandCursor);
            rl->addWidget(editBtn);
            rl->addWidget(delBtn);

            QObject::connect(editBtn, &QPushButton::clicked, this, [this, i] {
                if (callbacks_.onEditRule) callbacks_.onEditRule(i);
            });
            QObject::connect(delBtn, &QPushButton::clicked, this, [this, i] {
                if (callbacks_.onDeleteRule) callbacks_.onDeleteRule(i);
            });
            ruleList_->setItemWidget(item, row);
        }
    }

    void clearLiveBoard() {
        matchedFrames_ = 0;
        liveRowByKey_.clear();
        liveFieldValues_.clear();
        if (liveTable_) liveTable_->setRowCount(0);
        if (matchStatus_) matchStatus_->setText(QStringLiteral("已匹配 0 帧"));
    }

    void applyBatch(const AnalysisBatch& batch) {
        if (batch.slotFull && matchStatus_) {
            matchStatus_->setText(batch.statusMessage);
        }
        if (!liveTable_ || batch.decodedFrames.isEmpty()) return;
        for (const auto& frame : batch.decodedFrames) {
            ++matchedFrames_;
            const QString timeStr = QDateTime::fromMSecsSinceEpoch(qint64(frame.timestampUs / 1000)).toString("hh:mm:ss.zzz");
            for (const auto& res : frame.results) {
                for (const auto& f : res.fields) {
                    const QString key = f.stableChannelKey();
                    int rowIdx = liveRowByKey_.value(key, -1);
                    if (rowIdx < 0 || rowIdx >= liveTable_->rowCount()) {
                        rowIdx = liveTable_->rowCount();
                        liveTable_->insertRow(rowIdx);
                        liveRowByKey_.insert(key, rowIdx);
                        liveTable_->setItem(rowIdx, 0, new QTableWidgetItem(res.ruleName));
                        liveTable_->setItem(rowIdx, 1, new QTableWidgetItem(f.fieldName));
                        liveTable_->setItem(rowIdx, 2, new QTableWidgetItem);
                        liveTable_->setItem(rowIdx, 3, new QTableWidgetItem);
                    } else {
                        liveTable_->item(rowIdx, 0)->setText(res.ruleName);
                        liveTable_->item(rowIdx, 1)->setText(f.fieldName);
                    }
                    const QString valText = f.unit.isEmpty() ? f.valueText : QStringLiteral("%1 %2").arg(f.valueText, f.unit);
                    liveTable_->item(rowIdx, 2)->setText(valText);
                    liveTable_->item(rowIdx, 2)->setToolTip(f.rawText.isEmpty() ? valText : QStringLiteral("原始：%1 → %2").arg(f.rawText, valText));
                    liveTable_->item(rowIdx, 3)->setText(timeStr);

                    liveFieldValues_[key] = QJsonObject{
                        {"channelKey", key},
                        {"sessionId", frame.sessionId},
                        {"rule", res.ruleName},
                        {"field", f.fieldName},
                        {"value", valText},
                        {"updatedAt", timeStr},
                        {"timestampUs", QString::number(frame.timestampUs)}
                    };
                }
            }
        }
        if (matchStatus_) {
            matchStatus_->setText(QStringLiteral("已匹配 %1 帧 · %2 字段").arg(matchedFrames_).arg(liveTable_->rowCount()));
        }
    }

    QJsonArray snapshotParsedFields(const QString& filterSessionId = {}) const {
        QJsonArray arr;
        for (auto it = liveFieldValues_.constBegin(); it != liveFieldValues_.constEnd(); ++it) {
            if (!filterSessionId.isEmpty() && it.value().value("sessionId").toString() != filterSessionId)
                continue;
            arr.append(it.value());
        }
        return arr;
    }

    void updateSelectedRecordBreakdown(const QVector<ProtocolParserRule>& rules, const DataRecord* r) {
        if (!selectedBreakdown_) return;
        if (!r) {
            selectedBreakdown_->setText(QStringLiteral("点击左侧任意接收记录可查看该帧解码详情"));
            return;
        }
        if (rules.isEmpty()) {
            selectedBreakdown_->setText(QStringLiteral("当前未配置解析规则；点上方「载入预设」或「＋ 规则」开始自动解码"));
            return;
        }
        const QByteArray raw = r->payload
            ? QByteArray(reinterpret_cast<const char*>(r->payload->data()), qsizetype(r->payload->size()))
            : QByteArray();
        const auto results = parseFrameWithRules(rules, raw);
        if (results.isEmpty()) {
            selectedBreakdown_->setText(QStringLiteral("选中记录 #%1 未匹配任何已启用的解析规则").arg(r->sequence, 3, 10, QChar('0')));
            return;
        }
        QStringList lines;
        for (const auto& res : results) {
            QStringList fields;
            for (const auto& f : res.fields)
                fields << QStringLiteral("%1=%2%3").arg(f.fieldName, f.valueText, f.unit.isEmpty() ? QString() : QStringLiteral(" ") + f.unit);
            lines << QStringLiteral("[%1] %2").arg(res.ruleName, fields.join(QStringLiteral(" · ")));
        }
        selectedBreakdown_->setText(QStringLiteral("记录 #%1 解码：\n").arg(r->sequence, 3, 10, QChar('0')) + lines.join('\n'));
    }

private:
    Callbacks callbacks_;
    QCheckBox* masterEnabled_ = nullptr;
    QListWidget* ruleList_ = nullptr;
    QTableWidget* liveTable_ = nullptr;
    QLabel *matchStatus_ = nullptr, *selectedBreakdown_ = nullptr;
    std::uint64_t matchedFrames_ = 0;
    QMap<QString, int> liveRowByKey_;
    QMap<QString, QJsonObject> liveFieldValues_;
};

} // namespace portbridge::ui
