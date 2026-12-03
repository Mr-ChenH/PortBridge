#pragma once

#include "portbridge/analysis_pipeline.hpp"
#include "ui/design_widgets.hpp"
#include "ui/soft_ui.hpp"
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSaveFile>
#include <QSplitter>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QWidget>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <functional>

namespace portbridge::ui {

class WaveformPlotWidget : public QWidget {
public:
    struct PlotPoint {
        std::uint64_t timestampUs = 0;
        double value = 0.0;
        std::uint32_t segmentId = 0;
    };

    struct Channel {
        QString key;          // Stable key: ruleId/fieldId or firewater/ch0
        QString label;        // Display name: ruleName · fieldName
        QString unit;
        QColor color;
        bool visible = true;
        double lastValue = 0.0;
        std::uint64_t lastTimestampUs = 0;
        std::deque<PlotPoint> points;
    };

    static constexpr std::size_t kMaxPointsPerChannel = 24000;
    static constexpr std::size_t kMaxChannels = 32;
    static constexpr std::size_t kMemoryBudgetBytes = 16 * 1024 * 1024;

    explicit WaveformPlotWidget(QWidget* parent = nullptr) : QWidget(parent) {
        setObjectName(QStringLiteral("waveformPlotPage"));
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(10, 8, 10, 8);
        root->setSpacing(6);

        // Top toolbar
        auto* bar = new QHBoxLayout;
        bar->setSpacing(6);
        auto* srcLbl = new QLabel(QStringLiteral("数据源"));
        sourceCombo_ = new QComboBox;
        sourceCombo_->setObjectName(QStringLiteral("plotSourceMode"));
        sourceCombo_->addItem(QStringLiteral("协议解析字段"), int(AnalysisSourceMode::ParserRules));
        sourceCombo_->addItem(QStringLiteral("VOFA+ FireWater"), int(AnalysisSourceMode::FireWater));
        sourceCombo_->addItem(QStringLiteral("VOFA+ JustFloat"), int(AnalysisSourceMode::JustFloat));
        sourceCombo_->setFixedWidth(136);

        auto* winLbl = new QLabel(QStringLiteral("窗口"));
        windowCombo_ = new QComboBox;
        windowCombo_->setObjectName(QStringLiteral("plotWindowCombo"));
        windowCombo_->addItem(QStringLiteral("5 s"), 5);
        windowCombo_->addItem(QStringLiteral("15 s"), 15);
        windowCombo_->addItem(QStringLiteral("30 s"), 30);
        windowCombo_->addItem(QStringLiteral("60 s"), 60);
        windowCombo_->setCurrentIndex(2); // Default 30s
        windowCombo_->setFixedWidth(72);

        pauseBtn_ = new QPushButton(QStringLiteral("暂停绘图"));
        pauseBtn_->setObjectName(QStringLiteral("plotPauseButton"));
        pauseBtn_->setCheckable(true);

        autoYCheck_ = new QCheckBox(QStringLiteral("自动 Y 轴"));
        autoYCheck_->setObjectName(QStringLiteral("plotAutoYCheck"));
        autoYCheck_->setChecked(true);

        clearBtn_ = new QPushButton(QStringLiteral("清空"));
        clearBtn_->setObjectName(QStringLiteral("plotClearButton"));
        exportBtn_ = new QPushButton(QStringLiteral("导出 CSV"));
        exportBtn_->setObjectName(QStringLiteral("plotExportCsvButton"));

        statsLabel_ = new QLabel(QStringLiteral("0 通道 · 0 点"));
        statsLabel_->setObjectName(QStringLiteral("plotStatsLabel"));
        statsLabel_->setProperty("small", true);
        statsLabel_->setProperty("muted", true);

        bar->addWidget(srcLbl);
        bar->addWidget(sourceCombo_);
        bar->addWidget(winLbl);
        bar->addWidget(windowCombo_);
        bar->addWidget(pauseBtn_);
        bar->addWidget(autoYCheck_);
        bar->addWidget(clearBtn_);
        bar->addWidget(exportBtn_);
        bar->addStretch(1);
        bar->addWidget(statsLabel_);
        root->addLayout(bar);

        // Status / Gap / Replay banner
        bannerRow_ = new QWidget;
        bannerRow_->setObjectName(QStringLiteral("plotBannerBar"));
        auto* bl = new QHBoxLayout(bannerRow_);
        bl->setContentsMargins(8, 4, 8, 4);
        bl->setSpacing(8);
        bannerLabel_ = new QLabel;
        bannerLabel_->setObjectName(QStringLiteral("plotGapBanner"));
        bannerLabel_->setWordWrap(true);
        exitReplayBtn_ = new QPushButton(QStringLiteral("返回实时分析"));
        exitReplayBtn_->setObjectName(QStringLiteral("plotExitReplayButton"));
        exitReplayBtn_->hide();
        bl->addWidget(bannerLabel_, 1);
        bl->addWidget(exitReplayBtn_);
        bannerRow_->hide();
        root->addWidget(bannerRow_);

        // Main splitter: Canvas + Channel Legend
        auto* split = new QSplitter(Qt::Horizontal);
        split->setHandleWidth(1);
        canvas_ = new Canvas(this);
        canvas_->setObjectName(QStringLiteral("waveformCanvas"));
        canvas_->setMinimumHeight(180);

        channelList_ = new QListWidget;
        channelList_->setObjectName(QStringLiteral("plotChannelList"));
        channelList_->setMinimumWidth(160);
        channelList_->setMaximumWidth(260);

        split->addWidget(canvas_);
        split->addWidget(channelList_);
        split->setStretchFactor(0, 4);
        split->setStretchFactor(1, 1);
        split->setSizes({680, 190});
        root->addWidget(split, 1);

        QObject::connect(sourceCombo_, &QComboBox::currentIndexChanged, this, [this](int) {
            if (onSourceModeChanged_) onSourceModeChanged_(sourceMode());
        });
        QObject::connect(windowCombo_, &QComboBox::currentIndexChanged, this, [this](int) {
            windowSeconds_ = std::max(1, windowCombo_->currentData().toInt());
            canvas_->update();
        });
        QObject::connect(pauseBtn_, &QPushButton::toggled, this, [this](bool on) {
            paused_ = on;
            pauseBtn_->setText(on ? QStringLiteral("继续绘图") : QStringLiteral("暂停绘图"));
            if (!on) canvas_->update();
        });
        QObject::connect(autoYCheck_, &QCheckBox::toggled, this, [this](bool on) {
            autoY_ = on;
            canvas_->update();
        });
        QObject::connect(clearBtn_, &QPushButton::clicked, this, [this] { clearPlot(); });
        QObject::connect(exportBtn_, &QPushButton::clicked, this, [this] { exportCsvDialog(); });
        QObject::connect(exitReplayBtn_, &QPushButton::clicked, this, [this] {
            replayMode_ = false;
            exitReplayBtn_->hide();
            refreshBanner();
            if (onExitReplay_) onExitReplay_();
        });
        QObject::connect(channelList_, &QListWidget::itemChanged, this, [this](QListWidgetItem* item) {
            if (!item) return;
            const QString key = item->data(Qt::UserRole).toString();
            const int idx = channelIndex_.value(key, -1);
            if (idx >= 0 && idx < channels_.size()) {
                channels_[idx].visible = (item->checkState() == Qt::Checked);
                canvas_->update();
            }
        });
    }

    void setDarkTheme(bool dark) {
        dark_ = dark;
        canvas_->update();
    }

    void setOnSourceModeChanged(std::function<void(AnalysisSourceMode)> cb) {
        onSourceModeChanged_ = std::move(cb);
    }

    void setOnExitReplay(std::function<void()> cb) {
        onExitReplay_ = std::move(cb);
    }

    AnalysisSourceMode sourceMode() const {
        return static_cast<AnalysisSourceMode>(sourceCombo_->currentData().toInt());
    }

    void setSourceMode(AnalysisSourceMode mode) {
        const int idx = sourceCombo_->findData(int(mode));
        if (idx >= 0) sourceCombo_->setCurrentIndex(idx);
    }

    void setWindowSeconds(int seconds) {
        windowSeconds_ = std::clamp(seconds, 1, 600);
        const int idx = windowCombo_->findData(windowSeconds_);
        if (idx >= 0) {
            const QSignalBlocker block(windowCombo_);
            windowCombo_->setCurrentIndex(idx);
        }
        canvas_->update();
    }

    bool replayMode() const { return replayMode_; }

    void enterReplayMode(const QString& summaryText) {
        replayMode_ = true;
        replayText_ = summaryText;
        clearPlot(true);
        exitReplayBtn_->show();
        refreshBanner();
    }

    void exitReplayMode() {
        replayMode_ = false;
        replayText_.clear();
        exitReplayBtn_->hide();
        refreshBanner();
    }

    void setAnalysisSlotStatus(bool slotFull, const QString& msg) {
        slotFull_ = slotFull;
        slotMsg_ = msg;
        refreshBanner();
    }

    void markGap(const QString& reason) {
        ++currentSegmentId_;
        ++gapCount_;
        lastGapReason_ = reason.isEmpty() ? QStringLiteral("分析观察队列溢出，部分样本已丢失") : reason;
        refreshBanner();
        canvas_->update();
    }

    std::uint64_t gapCount() const { return gapCount_; }

    void appendSamples(const QVector<ParsedSample>& samples) {
        if (samples.isEmpty()) return;
        bool legendDirty = false;
        for (const auto& s : samples) {
            if (!std::isfinite(s.value)) continue;
            int idx = channelIndex_.value(s.channelKey, -1);
            if (idx < 0) {
                if (channels_.size() >= int(kMaxChannels)) continue;
                Channel ch;
                ch.key = s.channelKey;
                ch.label = s.ruleName.isEmpty() ? s.fieldName : QStringLiteral("%1 · %2").arg(s.ruleName, s.fieldName);
                ch.unit = s.unit;
                ch.color = paletteColor(channels_.size());
                ch.visible = true;
                idx = channels_.size();
                channelIndex_.insert(ch.key, idx);
                channels_.push_back(std::move(ch));
                legendDirty = true;
            }
            auto& ch = channels_[idx];
            const QString newLabel = s.ruleName.isEmpty() ? s.fieldName : QStringLiteral("%1 · %2").arg(s.ruleName, s.fieldName);
            if (ch.label != newLabel || ch.unit != s.unit) {
                ch.label = newLabel;
                ch.unit = s.unit;
                legendDirty = true;
            }
            ch.lastValue = s.value;
            ch.lastTimestampUs = s.timestampUs;
            if (ch.points.size() >= kMaxPointsPerChannel) {
                ch.points.pop_front();
            } else {
                ++totalPoints_;
            }
            ch.points.push_back({s.timestampUs, s.value, currentSegmentId_});
            if (s.timestampUs > latestTimestampUs_) latestTimestampUs_ = s.timestampUs;
        }
        enforceMemoryBudget();
        updateLegend(legendDirty);
        statsLabel_->setText(QStringLiteral("%1 通道 · %2 点 · %3 KiB")
                                 .arg(channels_.size())
                                 .arg(totalPoints_)
                                 .arg(estimatedMemoryBytes() / 1024));
        if (!paused_) canvas_->update();
    }

    void clearPlot(bool keepReplayFlag = false) {
        channels_.clear();
        channelIndex_.clear();
        channelList_->clear();
        totalPoints_ = 0;
        latestTimestampUs_ = 0;
        gapCount_ = 0;
        lastGapReason_.clear();
        currentSegmentId_ = 0;
        paintTimingsMs_.clear();
        if (!keepReplayFlag) {
            replayMode_ = false;
            replayText_.clear();
            exitReplayBtn_->hide();
        }
        statsLabel_->setText(QStringLiteral("0 通道 · 0 点"));
        refreshBanner();
        canvas_->update();
    }

    void updateReplayBanner(const QString& description) {
        if (!replayMode_) return;
        replayText_ = description;
        refreshBanner();
    }

    int channelCount() const { return channels_.size(); }
    bool hasChannel(const QString& channelKey) const { return channelIndex_.contains(channelKey); }
    const Channel* channelByKey(const QString& channelKey) const {
        const int idx = channelIndex_.value(channelKey, -1);
        return (idx >= 0 && idx < channels_.size()) ? &channels_[idx] : nullptr;
    }

    std::size_t estimatedMemoryBytes() const {
        std::size_t bytes = std::size_t(channels_.size()) * sizeof(Channel);
        for (const auto& ch : channels_) bytes += ch.points.size() * sizeof(PlotPoint);
        return bytes;
    }

    double paintP95Ms() const {
        if (paintTimingsMs_.isEmpty()) return 0.0;
        QVector<double> sorted = paintTimingsMs_;
        std::sort(sorted.begin(), sorted.end());
        const int idx = std::min(int(sorted.size()) - 1, int(std::ceil(sorted.size() * 0.95)) - 1);
        return sorted[std::max(0, idx)];
    }

    void renderToImageForBenchmark(int frames) {
        QImage img(std::max(640, canvas_->width()), std::max(320, canvas_->height()), QImage::Format_ARGB32_Premultiplied);
        for (int i = 0; i < frames; ++i) {
            img.fill(Qt::transparent);
            QPainter p(&img);
            paintPlot(p, img.rect());
        }
    }

private:
    class Canvas : public QWidget {
    public:
        explicit Canvas(WaveformPlotWidget* owner) : QWidget(owner), owner_(owner) {
            setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        }
    protected:
        void paintEvent(QPaintEvent*) override {
            QPainter p(this);
            owner_->paintPlot(p, rect());
        }
        void wheelEvent(QWheelEvent* e) override {
            const int delta = e->angleDelta().y();
            if (delta != 0) {
                const int next = delta > 0 ? std::max(1, owner_->windowSeconds_ / 2) : std::min(300, owner_->windowSeconds_ * 2);
                owner_->setWindowSeconds(next);
            }
            e->accept();
        }
    private:
        WaveformPlotWidget* owner_;
    };

    static QColor paletteColor(int idx) {
        static const QColor kColors[] = {
            QColor("#0a84ff"), QColor("#30d158"), QColor("#ff9f0a"), QColor("#ff453a"),
            QColor("#bf5af2"), QColor("#64d2ff"), QColor("#ffd60a"), QColor("#ff375f"),
            QColor("#5e5ce6"), QColor("#ac8e68"), QColor("#32d74b"), QColor("#00c7be")
        };
        return kColors[idx % int(sizeof(kColors) / sizeof(kColors[0]))];
    }

    void enforceMemoryBudget() {
        while (estimatedMemoryBytes() > kMemoryBudgetBytes) {
            int longest = -1;
            std::size_t maxSz = 0;
            for (int i = 0; i < channels_.size(); ++i) {
                if (channels_[i].points.size() > maxSz) {
                    maxSz = channels_[i].points.size();
                    longest = i;
                }
            }
            if (longest < 0 || maxSz == 0) break;
            const std::size_t drop = std::max<std::size_t>(1, maxSz / 10);
            for (std::size_t d = 0; d < drop && !channels_[longest].points.empty(); ++d) {
                channels_[longest].points.pop_front();
                if (totalPoints_ > 0) --totalPoints_;
            }
        }
    }

    void refreshBanner() {
        QStringList msgs;
        if (replayMode_ && !replayText_.isEmpty())
            msgs << QStringLiteral("⏮ 离线回放模式：%1").arg(replayText_);
        if (slotFull_ && !slotMsg_.isEmpty())
            msgs << QStringLiteral("⚠ %1").arg(slotMsg_);
        if (gapCount_ > 0)
            msgs << QStringLiteral("⚠ 实时分析出现 %1 次缺口（%2），曲线已分段，离线回放 .pbc 可补全").arg(gapCount_).arg(lastGapReason_);
        if (msgs.isEmpty()) {
            bannerRow_->hide();
        } else {
            bannerLabel_->setText(msgs.join(QStringLiteral("   |   ")));
            bannerRow_->show();
        }
    }

    void updateLegend(bool structureChanged) {
        const QSignalBlocker block(channelList_);
        if (structureChanged || channelList_->count() != channels_.size()) {
            channelList_->clear();
            for (const auto& ch : channels_) {
                auto* item = new QListWidgetItem;
                item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable | Qt::ItemIsSelectable);
                item->setCheckState(ch.visible ? Qt::Checked : Qt::Unchecked);
                item->setData(Qt::UserRole, ch.key);
                QPixmap swatch(10, 10);
                swatch.fill(ch.color);
                item->setIcon(QIcon(swatch));
                item->setText(formatLegendText(ch));
                channelList_->addItem(item);
            }
        } else {
            for (int i = 0; i < channels_.size(); ++i) {
                if (auto* item = channelList_->item(i))
                    item->setText(formatLegendText(channels_[i]));
            }
        }
    }

    static QString formatLegendText(const Channel& ch) {
        const QString val = protocolParserDetail::formatNumber(ch.lastValue);
        return ch.unit.isEmpty()
            ? QStringLiteral("%1: %2").arg(ch.label, val)
            : QStringLiteral("%1: %2 %3").arg(ch.label, val, ch.unit);
    }

    void paintPlot(QPainter& p, const QRect& bounds) {
        QElapsedTimer paintTimer;
        paintTimer.start();

        const auto colors = design::soft::colors(dark_);
        p.fillRect(bounds, colors.well);

        const QRect plotRect = bounds.adjusted(54, 14, -14, -26);
        if (plotRect.width() < 20 || plotRect.height() < 20) return;

        // Grid & frame
        p.setPen(QPen(colors.divider, 1));
        p.drawRect(plotRect);
        for (int g = 1; g < 4; ++g) {
            const int y = plotRect.top() + plotRect.height() * g / 4;
            p.drawLine(plotRect.left(), y, plotRect.right(), y);
            const int x = plotRect.left() + plotRect.width() * g / 4;
            p.drawLine(x, plotRect.top(), x, plotRect.bottom());
        }

        if (channels_.isEmpty() || latestTimestampUs_ == 0) {
            p.setPen(colors.muted);
            p.drawText(plotRect, Qt::AlignCenter,
                       QStringLiteral("等待数值样本…\n\n可在右侧「协议解析」配置规则，或切换顶部数据源为 VOFA+ FireWater / JustFloat"));
            recordPaintTime(paintTimer.nsecsElapsed() / 1e6);
            return;
        }

        const std::uint64_t windowUs = std::uint64_t(std::max(1, windowSeconds_)) * 1000000ull;
        const std::uint64_t tMax = latestTimestampUs_;
        const std::uint64_t tMin = (tMax > windowUs) ? (tMax - windowUs) : 0ull;
        const double tSpan = double(std::max<std::uint64_t>(1000ull, tMax - tMin));

        double yMin = 0.0, yMax = 0.0;
        bool hasY = false;
        for (const auto& ch : channels_) {
            if (!ch.visible || ch.points.empty()) continue;
            auto it = std::lower_bound(ch.points.begin(), ch.points.end(), tMin,
                                       [](const PlotPoint& pt, std::uint64_t t) { return pt.timestampUs < t; });
            if (it != ch.points.begin()) --it;
            for (; it != ch.points.end(); ++it) {
                if (!hasY) { yMin = yMax = it->value; hasY = true; }
                else { yMin = std::min(yMin, it->value); yMax = std::max(yMax, it->value); }
            }
        }
        if (!hasY) { yMin = -1.0; yMax = 1.0; }
        if (autoY_) {
            if (std::abs(yMax - yMin) < 1e-9) { yMin -= 1.0; yMax += 1.0; }
            else {
                const double pad = (yMax - yMin) * 0.08;
                yMin -= pad;
                yMax += pad;
            }
            lastYMin_ = yMin;
            lastYMax_ = yMax;
        } else {
            yMin = lastYMin_;
            yMax = lastYMax_;
        }
        const double ySpan = std::max(1e-9, yMax - yMin);

        // Y-axis ticks
        p.setPen(colors.muted);
        p.setFont(design::font(10, true));
        for (int g = 0; g <= 4; ++g) {
            const double val = yMax - (ySpan * g / 4.0);
            const int y = plotRect.top() + plotRect.height() * g / 4;
            p.drawText(QRect(2, y - 8, 48, 16), Qt::AlignRight | Qt::AlignVCenter, protocolParserDetail::formatNumber(val));
        }

        // X-axis labels
        p.drawText(QRect(plotRect.left(), plotRect.bottom() + 4, 90, 18), Qt::AlignLeft | Qt::AlignVCenter,
                   QStringLiteral("-%1 s").arg(windowSeconds_));
        p.drawText(QRect(plotRect.right() - 90, plotRect.bottom() + 4, 90, 18), Qt::AlignRight | Qt::AlignVCenter,
                   QStringLiteral("最新"));

        // Draw each visible channel with pixel-column decimation & segment gap breaking
        p.save();
        p.setClipRect(plotRect.adjusted(1, 1, -1, -1));
        const int maxBuckets = std::clamp(plotRect.width() / 2, 64, 512);
        QPolygonF poly;
        poly.reserve(maxBuckets * 2 + 4);

        for (const auto& ch : channels_) {
            if (!ch.visible || ch.points.empty()) continue;
            auto it = std::lower_bound(ch.points.begin(), ch.points.end(), tMin,
                                       [](const PlotPoint& pt, std::uint64_t t) { return pt.timestampUs < t; });
            if (it != ch.points.begin()) --it;
            const std::size_t visibleCount = std::size_t(std::distance(it, ch.points.end()));
            if (visibleCount == 0) continue;

            QPen pen(ch.color, 1.0);
            pen.setCosmetic(true);
            p.setPen(pen);

            const std::size_t stride = visibleCount > std::size_t(maxBuckets * 2) ? (visibleCount / std::size_t(maxBuckets)) : 1;

            auto mapPoint = [&](const PlotPoint& pt) -> QPointF {
                const double nx = (pt.timestampUs <= tMin) ? 0.0 : double(pt.timestampUs - tMin) / tSpan;
                const double ny = (pt.value - yMin) / ySpan;
                return QPointF(plotRect.left() + nx * plotRect.width(),
                               plotRect.bottom() - ny * plotRect.height());
            };

            auto flushPoly = [&]() {
                if (poly.size() >= 2) p.drawPolyline(poly);
                else if (poly.size() == 1) p.drawPoint(poly.first());
                poly.clear();
            };

            std::uint32_t prevSeg = it->segmentId;
            poly.clear();
            if (stride == 1) {
                for (; it != ch.points.end(); ++it) {
                    if (it->segmentId != prevSeg) {
                        flushPoly();
                        prevSeg = it->segmentId;
                    }
                    poly.append(mapPoint(*it));
                }
            } else {
                // Min/Max bucket decimation preserves peaks & segment gaps in O(N)
                while (it != ch.points.end()) {
                    const std::uint32_t seg = it->segmentId;
                    if (seg != prevSeg) {
                        flushPoly();
                        prevSeg = seg;
                    }
                    const PlotPoint* pMin = &(*it);
                    const PlotPoint* pMax = &(*it);
                    std::size_t taken = 0;
                    while (it != ch.points.end() && taken < stride && it->segmentId == seg) {
                        if (it->value < pMin->value) pMin = &(*it);
                        if (it->value > pMax->value) pMax = &(*it);
                        ++it;
                        ++taken;
                    }
                    const PlotPoint* first = (pMin->timestampUs <= pMax->timestampUs) ? pMin : pMax;
                    const PlotPoint* second = (first == pMin) ? pMax : pMin;
                    poly.append(mapPoint(*first));
                    if (second != first) poly.append(mapPoint(*second));
                }
            }
            flushPoly();
        }
        p.restore();
        recordPaintTime(paintTimer.nsecsElapsed() / 1e6);
    }

    void recordPaintTime(double ms) {
        if (paintTimingsMs_.size() >= 512) paintTimingsMs_.pop_front();
        paintTimingsMs_.push_back(ms);
    }

    void exportCsvDialog() {
        if (channels_.isEmpty()) return;
        const QString out = QFileDialog::getSaveFileName(this, QStringLiteral("导出波形 CSV"), QStringLiteral("waveform.csv"), QStringLiteral("CSV (*.csv)"));
        if (out.isEmpty()) return;
        QSaveFile f(out);
        if (!f.open(QIODevice::WriteOnly)) return;
        f.write("\xEF\xBB\xBF" "channelKey,label,timestampUs,value,unit,segmentId\n");
        for (const auto& ch : channels_) {
            for (const auto& pt : ch.points) {
                const QString line = QStringLiteral("\"%1\",\"%2\",%3,%4,\"%5\",%6\n")
                    .arg(ch.key, ch.label).arg(pt.timestampUs).arg(pt.value, 0, 'g', 10).arg(ch.unit).arg(pt.segmentId);
                f.write(line.toUtf8());
            }
        }
        f.commit();
    }

    QComboBox *sourceCombo_ = nullptr, *windowCombo_ = nullptr;
    QPushButton *pauseBtn_ = nullptr, *clearBtn_ = nullptr, *exportBtn_ = nullptr, *exitReplayBtn_ = nullptr;
    QCheckBox* autoYCheck_ = nullptr;
    QLabel *statsLabel_ = nullptr, *bannerLabel_ = nullptr;
    QWidget* bannerRow_ = nullptr;
    Canvas* canvas_ = nullptr;
    QListWidget* channelList_ = nullptr;

    QVector<Channel> channels_;
    QMap<QString, int> channelIndex_;
    std::size_t totalPoints_ = 0;
    std::uint64_t latestTimestampUs_ = 0;
    std::uint32_t currentSegmentId_ = 0;
    std::uint64_t gapCount_ = 0;
    QString lastGapReason_;
    bool dark_ = true;
    bool paused_ = false;
    bool autoY_ = true;
    double lastYMin_ = -1.0, lastYMax_ = 1.0;
    int windowSeconds_ = 30;
    bool slotFull_ = false;
    QString slotMsg_;
    bool replayMode_ = false;
    QString replayText_;
    QVector<double> paintTimingsMs_;
    std::function<void(AnalysisSourceMode)> onSourceModeChanged_;
    std::function<void()> onExitReplay_;
};

} // namespace portbridge::ui
