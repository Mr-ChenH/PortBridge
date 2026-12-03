#pragma once

#include "ui/design_widgets.hpp"
#include "ui/soft_ui.hpp"
#include <QColor>
#include <QList>
#include <QPair>
#include <QString>

namespace portbridge::ui {

inline QString buildMainWindowStylesheet(bool dark, design::Assets& assets) {
    const auto theme = design::soft::colors(dark);
    const QString bg = theme.background.name(), surface = theme.surface.name(), side = theme.side.name(),
                  input = theme.well.name(), raised = theme.raised.name(), text = theme.ink.name(),
                  muted = theme.muted.name(), dim = theme.disabled.name(), line = theme.border.name(),
                  soft = theme.divider.name(), accent = theme.accent.name(), accentBg = theme.selection.name(),
                  selection = theme.selection.name(), error = theme.error.name();
    QString css = QStringLiteral(R"CSS(
QMainWindow {background:@bg;} QDialog, #workspacePage, #capturesPage, #commandsPage, #appHeader, #diagnosticsPanel {background:@surface;}
QProgressBar {border:0;background:@line;border-radius:2px;} QProgressBar::chunk {background:@accent;border-radius:2px;}
QWidget {color:@text;font-size:13px;} QLabel {background:transparent;} QLabel[muted=true] {color:@muted;}
QLabel[small=true], #profileCount, #headerScope {font-size:12px;color:@muted;}
QLabel[pageTitle=true] {font-size:20px;font-weight:600;} QLabel[diagnosticHeading=true] {font-size:15px;font-weight:600;}
#diagnosticStage {background:transparent;border:0;border-bottom:1px solid @line;}
QLabel[fieldCaption=true], QLabel[sectionHeading=true], #connectionSidebar QLabel {font-size:12px;}
QLabel[metricTag=true] {font-family:'Consolas';font-size:11px;color:@muted;border:1px solid @line;border-radius:2px;padding:0 3px;}
QLabel[sectionHeading=true] {color:@muted;font-weight:600;} QLabel[error=true] {color:@error;}
#appHeader {border-bottom:1px solid @line;} #brandLabel {font-size:16px;font-weight:600;}
#brandVersion {font-size:12px;color:@muted;} #activityRail, #connectionSidebar {background:@side;border-right:1px solid @line;}
#railAvatar {border:1px solid @line;border-radius:5px;font-size:12px;color:@muted;}
#sidebarDivider {background:@line;} #connectionSidebar QScrollArea, #connectionSidebar QScrollArea > QWidget, #connectionFields {background:@side;}
QPushButton, QToolButton {background:@raised;border:1px solid @line;border-radius:4px;padding:4px 9px;min-height:18px;}
QPushButton:hover, QToolButton:hover {border-color:@muted;} QPushButton:focus, QToolButton:focus {border-color:@accent;}
QPushButton[primary=true] {background:@accent;border-color:@accent;color:@primaryText;}
QPushButton:disabled {background:@raised;color:@dim;border-color:@line;}
QPushButton[navigation=true] {background:transparent;border:0;border-bottom:2px solid transparent;border-radius:0;padding:0;min-height:0;color:@muted;}
QPushButton[navigation=true]:checked {color:@text;border-bottom-color:@accent;}
QPushButton[iconOnly=true], QToolButton[iconOnly=true] {background:transparent;border:0;padding:0;min-height:0;}
QPushButton[iconOnly=true]:hover, QToolButton[iconOnly=true]:hover {background:@raised;}
QPushButton[iconOnly=true]:focus, QToolButton[iconOnly=true]:focus {background:@selection;}
QPushButton[rail=true] {background:transparent;border:0;border-radius:7px;padding:0;min-height:36px;max-height:36px;min-width:36px;max-width:36px;}
QPushButton[rail=true]:hover {background:@raised;} QPushButton[rail=true]:checked {background:@accentBg;}
QPushButton[textAction=true] {background:transparent;border:0;color:@muted;padding:2px 4px;min-height:0;font-size:12px;}
QPushButton[textAction=true]:hover {color:@accent;} QToolButton::menu-indicator {image:none;}
QPushButton[quickChip=true] {background:@raised;border:1px solid @line;border-radius:3px;padding:2px 7px;min-height:20px;font-size:12px;color:@muted;}
QPushButton[quickChip=true]:hover {color:@accent;border-color:@accent;}
QToolButton[quickMenu=true] {background:transparent;border:0;padding:2px 4px;min-height:20px;font-size:12px;color:@muted;}
#modeSwitch {background:@input;border:1px solid @line;border-radius:5px;}
QPushButton[segment=true] {background:transparent;border:0;min-height:0;padding:3px 8px;font-size:12px;color:@muted;}
QPushButton[segment=true]:checked {background:@raised;color:@text;}
#sessionTitle {font-size:18px;font-weight:600;} #sessionEyebrow {font-size:11px;color:@muted;}
#connectionState {font-size:12px;border:1px solid @line;border-radius:3px;padding:1px 6px;color:@muted;}
#connectionState[connected=true] {color:@accent;border-color:@accent;} #actualEndpoint {font-size:12px;color:@muted;}
#metricsStrip {border-top:1px solid @line;border-bottom:1px solid @line;} #metricDivider {background:@line;}
#rxRate, #packetRate {font-family:'Consolas';font-size:24px;font-weight:600;} #rxRate {color:@accent;} #sequenceMetric, #recordingMetric {font-size:17px;}
#queueHealth {border-left:1px solid @line;} #queueHealthTitle {font-size:12px;}
#queueFill {border:0;background:@line;border-radius:1px;} #queueFill::chunk {background:@accent;}
#dataToolbar {border-top:1px solid @line;border-bottom:1px solid @line;}
QPushButton[viewTab=true] {background:transparent;border:0;border-bottom:2px solid transparent;border-radius:0;padding:0 6px;font-size:13px;color:@muted;min-height:0;}
QPushButton[viewTab=true]:checked {color:@text;border-bottom-color:@accent;}
#displayNoticeBar {background:@input;border-bottom:1px solid @soft;}
#displayNoticeBar[highSpeed=true] {background:@accentBg;border-bottom:1px solid @accent;}
#displayNotice {background:transparent;color:@muted;font-size:12px;padding:0;}
#displayNoticeBar[highSpeed=true] #displayNotice {color:@text;font-weight:500;}
#runtimeBanner {background:@accentBg;color:@error;padding:6px 18px;border-bottom:1px solid @line;}
QLineEdit, QPlainTextEdit, QComboBox, QSpinBox {placeholder-text-color:@muted;}
QLineEdit, QComboBox, QSpinBox {background:@input;border:1px solid @line;border-radius:4px;padding:2px 7px;min-height:20px;}
QLineEdit:focus, QComboBox:focus, QSpinBox:focus {border-color:@accent;} QLineEdit:disabled, QComboBox:disabled, QSpinBox:disabled {color:@dim;}
QComboBox, QSpinBox {padding-right:3px;} QComboBox::drop-down {subcontrol-origin:border;subcontrol-position:top right;width:18px;border:0;background:transparent;}
QComboBox::down-arrow {image:url("@down");width:10px;height:10px;} QComboBox QAbstractItemView {background:@surface;selection-background-color:@selection;color:@text;border:1px solid @line;outline:0;}
QSpinBox::up-button {subcontrol-origin:border;subcontrol-position:top right;width:13px;border:0;background:transparent;}
QSpinBox::down-button {subcontrol-origin:border;subcontrol-position:bottom right;width:13px;border:0;background:transparent;}
QSpinBox::up-arrow {image:url("@up");width:8px;height:8px;} QSpinBox::down-arrow {image:url("@down");width:8px;height:8px;}
QPlainTextEdit {background:@input;border:1px solid @line;border-radius:4px;padding:6px 8px;selection-background-color:@selection;}
QPlainTextEdit:focus {border-color:@accent;} QListWidget, QTableView {background:@surface;border:0;outline:0;selection-background-color:@selection;selection-color:@text;}
#profileList {background:@side;} QListWidget::item {padding:10px;border-bottom:1px solid @line;} #profileList::item, #quickDrawerList::item, #autoReplyList::item {padding:0;border:0;}
QListWidget::item:selected {background:@selection;} QHeaderView::section {background:@surface;color:@muted;border:0;border-bottom:1px solid @line;font-size:12px;padding:4px 8px;}
QTabWidget::pane {border:0;} QTabBar::tab {background:@side;color:@muted;padding:7px 10px;border-bottom:2px solid transparent;font-size:12px;}
QTabBar::tab:selected {color:@text;border-bottom-color:@accent;}
#rawSessionTabStrip {background:@side;border-bottom:1px solid @line;}
#rawSessionTabBar::tab {padding:4px 12px;font-size:12px;}
QTabBar QToolButton {background:@raised;border:1px solid @line;padding:0;min-height:0;min-width:20px;}
#inspectorTabs {background:@side;border-left:1px solid @line;}
#inspectorTabs QScrollArea, #inspectorTabs QScrollArea > QWidget, #bytePanel, #capturePanel, #quickSendPanel, #quickDrawerList, #autoReplyPanel, #autoReplyList, #protocolParserPanel, #parserRuleList {background:@side;}
#parserRuleList::item {padding:0;border:0;}
#commandGroupBadge {background:@accentBg;color:@accent;border:1px solid @soft;border-radius:9px;padding:1px 8px;font-size:11px;font-weight:600;}
#quickGroupHeader {background:@input;border-bottom:1px solid @soft;border-radius:4px;}
#quickGroupHeader QPushButton[groupToggle=true] {background:transparent;border:0;text-align:left;font-weight:600;color:@text;padding:2px 4px;min-height:0;}
#byteInspector, #byteOffsets, #byteAscii, #byteUtf8, #byteGbk {border:0;background:@side;padding:0;}
#byteRange {font-size:12px;color:@muted;border-bottom:1px solid @line;padding-bottom:7px;}
#recordCapacityEstimate {background:@accentBg;color:@accent;padding:10px;border:1px solid @line;border-radius:4px;font-size:13px;font-weight:600;}
#recordFooter {border-top:1px solid @line;} #retainedSamples, #recordFooter QCheckBox {font-size:12px;color:@muted;}
#composer {border-top:1px solid @line;} #sendEditor {background:@input;border:1px solid @line;border-radius:4px;}
#sendInput {border:0;background:transparent;padding:6px 8px;} #sendValidation {border-top:1px solid @soft;font-size:12px;color:@muted;padding:2px 8px;}
#sendValidation[error=true] {color:@error;} #sendSettings QComboBox {min-height:20px;font-size:12px;}
#periodicInterval, #periodicCount {font-size:12px;min-height:20px;padding-left:4px;padding-right:2px;} #periodicEnabled {font-size:12px;spacing:4px;}
#sendButton {font-size:13px;min-height:22px;padding:4px 10px;} #quickCommands, #sendHistory {font-size:12px;min-height:20px;padding:2px 7px;}
#advancedSettings {background:transparent;border:0;border-top:1px solid @line;border-radius:0;padding:10px 0;color:@muted;font-size:12px;text-align:left;}
QCheckBox {spacing:6px;} QCheckBox::indicator {width:15px;height:15px;border:1px solid @dim;border-radius:2px;background:transparent;}
QCheckBox::indicator:checked {background:@accent;border-color:@accent;image:url("@check");} QCheckBox::indicator:disabled {border-color:@line;}
QScrollArea {border:0;background:@surface;} QScrollBar:vertical {background:transparent;width:6px;margin:0;}
QScrollBar::handle:vertical {background:@line;border-radius:3px;min-height:24px;} QScrollBar::handle:vertical:hover {background:@dim;}
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {height:0;} QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {background:transparent;}
QScrollBar:horizontal {background:transparent;height:6px;margin:0;} QScrollBar::handle:horizontal {background:@line;border-radius:3px;min-width:24px;}
QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal {width:0;} QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal {background:transparent;}
QSplitter::handle {background:@line;} #workspaceSplitter::handle:vertical {background:@soft;border-top:1px solid @line;border-bottom:1px solid @line;} #workspaceSplitter::handle:vertical:hover {background:@accentBg;} QStatusBar {background:@side;border-top:1px solid @line;padding:0 15px;} QStatusBar::item {border:0;}
#statusSummary {font-size:12px;color:@muted;} QMenu {background:@surface;border:1px solid @line;padding:5px;}
QMenu::item {padding:6px 16px;} QMenu::item:selected {background:@selection;} QToolTip {background:@raised;color:@text;border:1px solid @line;padding:5px;}
)CSS");
    const QList<QPair<QString, QString>> tokens = {
        {"@primaryText", theme.accentInk.name()},
        {"@accentBg", accentBg},
        {"@selection", selection},
        {"@surface", surface},
        {"@raised", raised},
        {"@accent", accent},
        {"@muted", muted},
        {"@input", input},
        {"@error", error},
        {"@text", text},
        {"@side", side},
        {"@soft", soft},
        {"@line", line},
        {"@dim", dim},
        {"@bg", bg},
        {"@down", assets.file(design::Icon::Down, QColor(muted), dark)},
        {"@up", assets.file(design::Icon::Up, QColor(muted), dark)},
        {"@check", assets.file(design::Icon::Check, theme.accentInk, dark)},
    };
    for (const auto& token : tokens) css.replace(token.first, token.second);
    return design::soft::restyle(css, dark) + design::soft::chrome(dark);
}

} // namespace portbridge::ui
