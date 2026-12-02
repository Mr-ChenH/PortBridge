#pragma once
#include "design_widgets.hpp"
#include <QDialog>
namespace portbridge {
inline void styleBackendDialog(QDialog *dialog, QWidget *parent) {
  const bool dark = dialog->property("darkTheme").isValid()
                        ? dialog->property("darkTheme").toBool()
                        : parent && parent->property("darkTheme").toBool();
  dialog->setFont(design::font(13));
  dialog->setPalette(design::textPalette(dialog->palette(), dark));
  const auto theme=design::soft::colors(dark);
  const QString background=theme.background.name(),input=theme.well.name(),
                text=theme.ink.name(),border=theme.border.name(),muted=theme.muted.name(),
                accent=theme.accent.name(),accentText=theme.accentInk.name(),selection=theme.selection.name();
  design::soft::enable(dialog, dark);
  dialog->setStyleSheet(design::soft::restyle(
      QString(
          "QDialog,QWidget{background:%1;color:%3;font-size:13px;} "
          "QLabel{background:transparent;} "
          "QLabel[auxiliary=true]{font-size:12px;color:%5;} "
          "QLabel[heading=true]{font-size:18px;font-weight:600;} "
          "QLineEdit,QPlainTextEdit,QComboBox,QSpinBox,QTableView,QTreeView{"
          "background:%2;color:%3;border:1px solid %4;border-radius:4px;"
          "selection-background-color:%8;selection-color:%3;} "
          "QLineEdit,QComboBox,QSpinBox{padding:6px;} "
          "QPushButton{background:%2;border:1px solid %4;border-radius:4px;"
          "padding:6px 12px;min-height:24px;} "
          "QPushButton:disabled{color:%5;} "
          "QPushButton[primary=true]{background:%6;color:%7;border-color:%6;} "
          "QPushButton[currentStep=true]{background:%8;color:%3;"
          "border-color:%6;} "
          "QComboBox QAbstractItemView{background:%2;color:%3;} "
          "QCheckBox{spacing:8px;} "
          "QGroupBox{border:1px solid %4;border-radius:5px;"
          "margin-top:12px;padding:12px 10px 8px;} "
          "QGroupBox::title{subcontrol-origin:margin;subcontrol-position:top "
          "left;left:10px;padding:0 4px;} "
          "QHeaderView::section{background:%1;color:%5;font-size:14px;"
          "padding:8px;border:0;border-bottom:1px solid %4;} "
          "QTableView::item{padding:4px;} QTreeView::item{padding:5px;} "
          "QTabWidget::pane,QScrollArea{border:0;} "
          "QTabBar::tab{padding:8px 12px;} "
          "QTabBar::tab:selected{border-bottom:2px solid %6;}")
          .arg(background, input, text, border, muted, accent, accentText,
               selection), dark) + design::soft::chrome(dark));
}
} // namespace portbridge
