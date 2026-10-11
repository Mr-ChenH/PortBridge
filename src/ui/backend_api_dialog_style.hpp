#pragma once
#include "design_widgets.hpp"
#include <QDialog>
namespace portbridge {
inline void styleBackendDialog(QDialog *dialog, QWidget *parent) {
  const bool dark = dialog->property("darkTheme").isValid()
                        ? dialog->property("darkTheme").toBool()
                        : parent && parent->property("darkTheme").toBool();
  dialog->setFont(design::font(16));
  dialog->setPalette(design::textPalette(dialog->palette(), dark));
  const QString background = dark ? "#171c1f" : "#f6f8f8",
                input = dark ? "#101719" : "#ffffff",
                text = dark ? "#e7f0f2" : "#163039",
                border = dark ? "#39484e" : "#c5d0d4",
                muted = dark ? "#a9bac2" : "#536c77",
                accent = dark ? "#85dec4" : "#176e58",
                accentText = dark ? "#10221d" : "#ffffff",
                selection = dark ? "#28433b" : "#d5eee5";
  dialog->setStyleSheet(
      QString(
          "QDialog,QWidget{background:%1;color:%3;font-size:16px;} "
          "QLabel{background:transparent;} "
          "QLabel[auxiliary=true]{font-size:14px;color:%5;} "
          "QLabel[heading=true]{font-size:20px;font-weight:600;} "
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
               selection));
}
} // namespace portbridge
