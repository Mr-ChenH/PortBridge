#include "ui/main_window.hpp"
#include "ui/port_bridge_page.hpp"
#include "ui/waveform_plot_widget.hpp"
#include "ui/ansi_sgr_parser.hpp"
#include "ui/modbus_workbench_page.hpp"
#include "ui/mqtt_workbench_page.hpp"
#include "portbridge/analysis_pipeline.hpp"
#include "portbridge/batch_command_runner.hpp"
#include "portbridge/file_transfer_engine.hpp"
#include "portbridge/session_interfaces.hpp"
#include "portbridge/modbus_engine.hpp"
#include "portbridge/mqtt_engine.hpp"
#include "portbridge/local_mcp_bridge.hpp"
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>
#include "ui/record_model.hpp"
#include "ui/byte_text_preview.hpp"
#include "ui/background_job.hpp"
#include "ui/background_worker.hpp"
#include "ui/design_widgets.hpp"
#include <QEnterEvent>
#include <QVBoxLayout>
#include <QFontInfo>
#include <cmath>
#include <future>
#include "portbridge/session_controller.hpp"
#include "portbridge/workspace_project.hpp"
#include "ui/workflow_page.hpp"
#include "session/session_private.hpp"
#include <QTextCursor>
#include <QTextCharFormat>
#include <QTextBlock>
#include <QtTest>
#include <QApplication>
#include <QScreen>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFontDatabase>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QLayout>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QMessageBox>
#include <QMenu>
#include <QPushButton>
#include <QScrollBar>
#include <QScrollArea>
#include <QSettings>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QToolButton>
#include <QStandardPaths>
#include <QTableView>
#include <QTableWidget>
#include <QTabBar>
#include <QTabWidget>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>
#include <QUdpSocket>
#include <memory>
using namespace portbridge;

class UiTest final : public QObject {
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> data;
    template<class T> T* get(MainWindow& window,const char* name) {
        auto* object=window.findChild<T*>(QString::fromLatin1(name));
        if(!object)qFatal("Missing UI control: %s",name);
        return object;
    }
    void loopbackConfig(MainWindow& w,int kind) {
        get<QListWidget>(w,"profileList")->setCurrentRow(kind);
        get<QComboBox>(w,"localAddress")->setCurrentText("127.0.0.1");
        get<QSpinBox>(w,"localPort")->setValue(0);
        get<QLineEdit>(w,"remoteAddress")->setText("127.0.0.1");
    }
    DataRecord record(const QByteArray& bytes,std::uint64_t connection=1,TransportKind kind=TransportKind::TcpClient) {
        DataRecord r;r.connectionId=connection;r.sequence=connection;r.transport=kind;r.timestampUs=1760000000123456;r.peer={"127.0.0.1",9001};r.payload=std::make_shared<const Bytes>(reinterpret_cast<const std::uint8_t*>(bytes.constData()),reinterpret_cast<const std::uint8_t*>(bytes.constData())+bytes.size());return r;
    }
    int receiveRow(QTableView* table,int length=-1) {
        for(int row=0;row<table->model()->rowCount();++row)
            if(table->model()->index(row,2).data().toString()=="RX" && (length<0||table->model()->index(row,4).data().toInt()==length))return row;
        return -1;
    }
    void chooseFile(const QString& path) {
        QTimer::singleShot(0,[path]{
            auto* dialog=qobject_cast<QFileDialog*>(QApplication::activeModalWidget());QVERIFY(dialog);
            dialog->setOption(QFileDialog::DontConfirmOverwrite,true);dialog->selectFile(path);static_cast<QDialog*>(dialog)->accept();
        });
    }
    void screenshot(QWidget& w,const QString& filename) {
        const auto path=qEnvironmentVariable("PORTBRIDGE_UI_SCREENSHOT_DIR");if(path.isEmpty())return;
        QCoreApplication::processEvents();QTest::qWait(25);
        QVERIFY(QDir().mkpath(path));QVERIFY(w.grab().save(QDir(path).filePath(filename)));
    }
private slots:
    void initTestCase() {
        QCoreApplication::setOrganizationName("PortBridgeUiTest");QCoreApplication::setApplicationName("PortBridgeUiTest");
        QSettings::setDefaultFormat(QSettings::IniFormat);QStandardPaths::setTestModeEnabled(true);
        data=std::make_unique<QTemporaryDir>();QVERIFY(data->isValid());QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,data->path());
    }
    void init() {QSettings settings;settings.clear();settings.setValue("storage/directory",data->path()+"/case-data");QDir dir(data->path()+"/case-data");if(dir.exists())QVERIFY(dir.removeRecursively());}
    void softUiButtonsKeepNativeInteractionAndFocus() {
        SessionController controller;
        MainWindow window(&controller);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto *button = get<QPushButton>(window,"capturesNavigation");
        QSignalSpy clicks(button,&QPushButton::clicked);
        for (bool dark : {true,false}) {
            if (window.property("darkTheme").toBool()!=dark)
                get<QPushButton>(window,"themeButton")->click();
            get<QPushButton>(window,"workspaceNavigation")->click();
            QTest::mouseMove(&window,QPoint(4,4));
            QEvent leave(QEvent::Leave);
            QCoreApplication::sendEvent(button,&leave);
            button->clearFocus();
            QTest::qWait(220);
            const auto normal=button->grab().toImage();
            const auto geometry=button->geometry();
            QTest::mouseMove(button,button->rect().center());
            const auto local=QPointF(button->rect().center());
            QEnterEvent enter(local,local,QPointF(button->mapToGlobal(button->rect().center())));
            QCoreApplication::sendEvent(button,&enter);
            QTest::qWait(220);
            QVERIFY(button->grab().toImage()!=normal);
            QTest::mousePress(button,Qt::LeftButton);
            QVERIFY(button->isDown());
            const auto pressed=button->grab().toImage();
            QCOMPARE(button->geometry(),geometry);
            const int count=clicks.count();
            QTest::mouseRelease(button,Qt::LeftButton);
            QCOMPARE(clicks.count(),count+1);
            QCOMPARE(get<QStackedWidget>(window,"mainPages")->currentIndex(),1);
            QVERIFY(button->isChecked());
            button->setFocus(Qt::TabFocusReason);
            QTRY_VERIFY(button->hasFocus());
            QTest::keyClick(button,Qt::Key_Space);
            QCOMPARE(clicks.count(),count+2);
            button->setEnabled(false);
            QTest::qWait(30);
            QVERIFY(button->grab().toImage()!=pressed);
            QTest::mouseClick(button,Qt::LeftButton);
            QCOMPARE(clicks.count(),count+2);
            button->setEnabled(true);
        }
        QVERIFY(!controller.connected());
        QCOMPARE(controller.statistics().txBytes,std::uint64_t(0));
    }
    void softUiThemeColorsReachNativeControlsAndPainting() {
        SessionController controller;
        MainWindow window(&controller);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto isMacAccent=[](QColor c){return c.blue()>c.red()+35 && c.blue()>c.green()+15;};
        auto countPixels=[&](const QImage& image,bool accent){
            int count=0;
            for(int y=0;y<image.height();++y)for(int x=0;x<image.width();++x){
                const auto c=image.pixelColor(x,y);
                if(accent?isMacAccent(c):(c.green()>c.red()+15&&c.green()>c.blue()+5))++count;
            }
            return count;
        };
        for(bool dark:{true,false,true}){
            if(window.property("darkTheme").toBool()!=dark)
                get<QPushButton>(window,"themeButton")->click();
            get<QPushButton>(window,"workspaceNavigation")->click();
            auto* connect=get<QPushButton>(window,"connectButton");
            auto* checkbox=get<QCheckBox>(window,"autoScroll");
            checkbox->setChecked(true);
            QTest::qWait(40);
            for(auto* widget:std::initializer_list<QWidget*>{connect,checkbox,get<QSpinBox>(window,"periodicInterval")}){
                QVERIFY2(isMacAccent(widget->palette().color(QPalette::Accent)),qPrintable(widget->objectName()+" Accent="+widget->palette().color(QPalette::Accent).name()+" dark="+QString::number(dark)));
                QVERIFY(isMacAccent(widget->palette().color(QPalette::Highlight)));
                QVERIFY(isMacAccent(widget->palette().color(QPalette::Link)));
            }
            const auto primary=connect->grab().toImage();
            QVERIFY(countPixels(primary,true)>primary.width()*primary.height()/5);
            QCOMPARE(countPixels(primary,false),0);
            const auto check=checkbox->grab().toImage();
            QVERIFY(countPixels(check,true)>20);
            QCOMPARE(countPixels(check,false),0);
            const auto brand=get<QLabel>(window,"brandMark")->pixmap().toImage();
            QVERIFY(countPixels(brand,true)>15);
            QCOMPARE(countPixels(brand,false),0);
            get<QPushButton>(window,"httpWorkspaceMode")->click();
            auto* send=get<QPushButton>(window,"protocolPrimary");
            QVERIFY(isMacAccent(send->palette().color(QPalette::Accent)));
            QVERIFY(countPixels(send->grab().toImage(),true)>40);
            screenshot(window,QString("theme-colors-%1.png").arg(dark?"dark":"light"));
        }
        QVERIFY(!controller.connected());
        QCOMPARE(controller.statistics().txBytes,std::uint64_t(0));
    }
    void styleAuditKeepsNavigationQuietAndCheckboxChecked() {
        SessionController controller;
        MainWindow window(&controller);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        for(bool dark:{true,false}) {
            if(window.property("darkTheme").toBool()!=dark)
                get<QPushButton>(window,"themeButton")->click();
            get<QPushButton>(window,"workspaceNavigation")->click();
            auto* navigation=get<QPushButton>(window,"capturesNavigation");
            QTest::mouseMove(&window,QPoint(4,4));
            navigation->clearFocus();
            QTest::qWait(220);
            QEvent leave(QEvent::Leave);
            QCoreApplication::sendEvent(navigation,&leave);
            // Explicitly reset the hover animation before the synchronous grab.
            // Offscreen Qt can retain the OS cursor's old underMouse state.
            navigation->setEnabled(false);
            navigation->setEnabled(true);
            const auto before=navigation->grab().toImage();
            const auto location=navigation->mapTo(navigation->parentWidget(),QPoint(4,20));
            const auto parent=navigation->parentWidget()->grab().toImage();
            const qreal ratio=before.devicePixelRatio();
            const auto edge=before.pixelColor(qRound(4*ratio),qRound(20*ratio));
            const auto backdrop=parent.pixelColor(qRound(location.x()*ratio),qRound(5*ratio));
            QVERIFY2(edge.alpha()<3||(std::abs(edge.red()-backdrop.red())<=2&&std::abs(edge.green()-backdrop.green())<=2&&std::abs(edge.blue()-backdrop.blue())<=2),
                     qPrintable(QString("Quiet navigation edge=%1 parent=%2 dark=%3").arg(edge.name(),backdrop.name()).arg(dark)));
            QDialog dialog(&window);
            dialog.setStyleSheet(design::soft::chrome(dark));
            design::soft::enable(&dialog,dark);
            auto* layout=new QVBoxLayout(&dialog);
            auto* checked=new QCheckBox(QStringLiteral("启用"));
            layout->addWidget(checked);
            dialog.show();
            QTest::qWait(25);
            auto whites=[](const QImage& image){int count=0;for(int y=0;y<image.height();++y)for(int x=0;x<image.width();++x){const auto c=image.pixelColor(x,y);if(c.red()>220&&c.green()>220&&c.blue()>220)++count;}return count;};
            const auto indicator=QRect(2,checked->height()/2-7,12,14);
            checked->setChecked(true);
            QTest::qWait(25);
            const auto marked=checked->grab(indicator).toImage();
            QVERIFY2(whites(marked)>5,"Standalone checked control needs a visible white check glyph.");
            checked->setChecked(false);
            const auto unmarked=checked->grab(indicator).toImage();
            QVERIFY(marked!=unmarked);
            dialog.hide();
        }
        QCOMPARE(controller.statistics().txBytes,std::uint64_t(0));
    }
    void startupAndAccessibility() {
        SessionController controller;MainWindow w(&controller);w.show();QTest::qWait(100);
        QVERIFY(!controller.connected());QVERIFY(!controller.connecting());QVERIFY(!controller.periodicActive());QVERIFY(!controller.recording());
        QCOMPARE(controller.statistics().rxBytes,std::uint64_t(0));QCOMPARE(controller.statistics().txBytes,std::uint64_t(0));
        QVERIFY(!get<QPushButton>(w,"sendButton")->isEnabled());QVERIFY(!get<QPushButton>(w,"recordButton")->isEnabled());
        QVERIFY(get<QLabel>(w,"connectionState")->text().contains(QStringLiteral("未连接")));
        QVERIFY(get<QLabel>(w,"sequenceMetric")->text().contains(QStringLiteral("未知")));
        QVERIFY(get<QLabel>(w,"diagnosticsSummary")->text().contains(QStringLiteral("网络丢失：无法直接判断")));
        QCOMPARE(get<QTableView>(w,"recordTable")->model()->rowCount(),0);
        QVERIFY(!w.findChild<QComboBox*>("transportKind"));
        const QString protocolTags[]={QStringLiteral("SERIAL"),QStringLiteral("TCP CLIENT"),QStringLiteral("TCP SERVER"),QStringLiteral("UDP")};
        for(int kind=0;kind<4;++kind){get<QListWidget>(w,"profileList")->setCurrentRow(kind);QCOMPARE(get<QLabel>(w,"connectionTransportTag")->text(),protocolTags[kind]);QCOMPARE(get<QComboBox>(w,"serialPort")->isVisible(),kind==0);QCOMPARE(get<QComboBox>(w,"localAddress")->isVisible(),kind!=0);QCOMPARE(get<QLineEdit>(w,"remoteAddress")->isVisible(),kind==1||kind==3);}
        get<QListWidget>(w,"profileList")->setCurrentRow(0);
        for(auto* caption:get<QWidget>(w,"connectionSidebar")->findChildren<QLabel*>())QVERIFY(caption->text()!=QStringLiteral("通信方式"));
        QCOMPARE(w.findChild<QTimer*>("uiSnapshotTimer")->interval(),50);
        QVERIFY(w.findChild<QSplitter*>("mainSplitter"));QVERIFY(w.findChild<QSplitter*>("dataSplitter"));
        QVERIFY(!get<QPushButton>(w,"connectButton")->accessibleName().isEmpty());
        QTest::keyClick(&w,Qt::Key_K,Qt::ControlModifier);QTRY_VERIFY(get<QLineEdit>(w,"recordFilter")->hasFocus());
        screenshot(w,"startup-dark.png");
        for(const auto& size:{QSize(1280,900),QSize(1100,760)}) {
            w.resize(size);QTest::qWait(20);
            for(const auto* name:{"connectButton","sendButton","recordFilter","recordButton","periodicInterval","periodicCount"}) {
                auto* control=get<QWidget>(w,name);const auto topLeft=control->mapTo(&w,QPoint());QVERIFY2(w.rect().contains(QRect(topLeft,control->size())),name);
            }
            screenshot(w,QStringLiteral("startup-dark-%1x%2.png").arg(size.width()).arg(size.height()));
        }
        w.resize(1440,960);get<QPushButton>(w,"themeButton")->click();QCOMPARE(w.property("darkTheme").toBool(),false);screenshot(w,"startup-light.png");
    }
    void sharedComposerSupportsMultilineResizeAndExpansion() {
        SessionController controller;MainWindow w(&controller);w.show();auto* input=get<QPlainTextEdit>(w,"sendInput");auto* split=get<QSplitter>(w,"workspaceSplitter");auto* expand=get<QToolButton>(w,"expandComposer");
        const QString content=QStringLiteral("{\n  \"device\": \"sensor\",\n  \"operation\": \"query\",\n  \"values\": [1, 2, 3],\n  \"enabled\": true\n}\n");
        QSize largeSize(1440,1000);if(QGuiApplication::platformName()=="windows"){const auto available=w.screen()->availableGeometry().size()-(w.frameGeometry().size()-w.size());QVERIFY(available.width()>=1100&&available.height()>=760);largeSize=largeSize.boundedTo(available);}
        for(const auto& size:{largeSize,QSize(1100,760)}){
            w.resize(size);QTest::qWait(40);QCOMPARE(w.size(),size);
            for(int kind=0;kind<4;++kind){get<QListWidget>(w,"profileList")->setCurrentRow(kind);get<QComboBox>(w,"sendFormat")->setCurrentIndex(1);input->setPlainText(content);QTest::qWait(30);
                QVERIFY(input->height()>=96);QVERIFY(input->width()>get<QWidget>(w,"composer")->width()*0.85);QVERIFY(get<QWidget>(w,"sendSettings")->mapTo(&w,QPoint()).y()>input->mapTo(&w,QPoint()).y()+input->height());
                for(QWidget* control:std::initializer_list<QWidget*>{input,get<QPushButton>(w,"sendButton"),get<QComboBox>(w,"sendFormat"),get<QComboBox>(w,"sendEncoding"),get<QSpinBox>(w,"periodicInterval"),get<QSpinBox>(w,"periodicCount"),expand})for(auto* parent=control->parentWidget();parent&&parent!=&w;parent=parent->parentWidget())QVERIFY2(parent->rect().contains(QRect(control->mapTo(parent,QPoint()),control->size())),qPrintable(control->objectName()+" clipped by "+parent->objectName()));
                const auto sizes=split->sizes();const int normalHeight=input->height();expand->click();QTest::qWait(30);qInfo("Composer protocol=%d window=%dx%d default=%dx%d expanded=%dx%d",kind,w.width(),w.height(),input->width(),normalHeight,input->width(),input->height());QVERIFY(input->height()>normalHeight+70);QCOMPARE(input->toPlainText(),content);QVERIFY(input->hasFocus());QVERIFY(!controller.connected());QCOMPARE(controller.statistics().txBytes,std::uint64_t(0));screenshot(w,QStringLiteral("composer-expanded-%1-%2x%3.png").arg(kind).arg(size.width()).arg(size.height()));expand->click();QTest::qWait(30);QVERIFY(std::abs(split->sizes()[0]-sizes[0])<=2);QCOMPARE(input->toPlainText(),content);
            }
            screenshot(w,QStringLiteral("composer-default-%1x%2.png").arg(size.width()).arg(size.height()));
        }
        w.resize(largeSize);QTest::qWait(30);const int before=input->height();const QPoint handleCenter=split->handle(1)->rect().center();QTest::mousePress(split->handle(1),Qt::LeftButton,Qt::NoModifier,handleCenter);QTest::mouseMove(split->handle(1),handleCenter-QPoint(0,60));QTest::mouseRelease(split->handle(1),Qt::LeftButton,Qt::NoModifier,handleCenter-QPoint(0,60));QTest::qWait(30);QVERIFY(input->height()>before+30);QCOMPARE(input->toPlainText(),content);
        QUdpSocket peer;QVERIFY(peer.bind(QHostAddress::LocalHost,0));loopbackConfig(w,3);get<QSpinBox>(w,"remotePort")->setValue(peer.localPort());get<QPushButton>(w,"connectButton")->click();QTRY_VERIFY(controller.connected());get<QComboBox>(w,"sendFormat")->setCurrentIndex(1);input->setPlainText(content);expand->click();QTest::qWait(100);QVERIFY(!peer.hasPendingDatagrams());get<QPushButton>(w,"sendButton")->click();QTRY_VERIFY(peer.hasPendingDatagrams());QByteArray received(content.toUtf8().size(),'\0');QCOMPARE(peer.readDatagram(received.data(),received.size()),qint64(received.size()));QCOMPARE(received,content.toUtf8());expand->click();QVERIFY(controller.connected());QCOMPARE(input->toPlainText(),content);
        get<QPushButton>(w,"themeButton")->click();screenshot(w,"composer-multiline-light.png");
    }
    void composerSizePreferenceRestoresWithoutExpandedStartup() {
        QList<int> saved;
        {SessionController controller;MainWindow w(&controller);w.show();QTest::qWait(30);w.resize(1100,760);QTest::qWait(30);auto* split=get<QSplitter>(w,"workspaceSplitter");split->setSizes({180,260});QTest::qWait(30);saved=split->sizes();get<QToolButton>(w,"expandComposer")->click();QTest::qWait(30);QVERIFY(get<QToolButton>(w,"expandComposer")->isChecked());}
        SessionController controller;MainWindow w(&controller);w.show();QTest::qWait(50);QCOMPARE(w.size(),QSize(1100,760));auto* split=get<QSplitter>(w,"workspaceSplitter");QVERIFY(!get<QToolButton>(w,"expandComposer")->isChecked());QVERIFY(split->sizes().front()>0);QVERIFY(std::abs(split->sizes()[0]-saved[0])<=2);QVERIFY(!controller.connected());QVERIFY(!controller.periodicActive());
    }
    void profilePickerSearchAndReturnPreserveRunningUdp() {
        QUdpSocket peer;QVERIFY(peer.bind(QHostAddress::LocalHost,0));SessionController controller;MainWindow w(&controller);w.show();w.resize(1100,760);auto* picker=get<QToolButton>(w,"profilePicker");auto* menu=get<QMenu>(w,"profilesPopup");auto* search=get<QLineEdit>(w,"profileSearch");auto* list=get<QListWidget>(w,"profileList");QVERIFY(!list->isVisible());QVERIFY(!menu->isVisible());QVERIFY(!get<QPushButton>(w,"returnActiveProfile")->isVisible());QVERIFY(picker->text().contains(QStringLiteral("串口")));
        auto choose=[&](const QString& query,int row){QTimer guard;guard.setSingleShot(true);QObject::connect(&guard,&QTimer::timeout,menu,&QMenu::close);guard.start(2000);QTimer::singleShot(60,[&,query,row]{QVERIFY(menu->isVisible());QVERIFY(search->hasFocus());const int fullHeight=menu->height();search->setText(query);QVERIFY(menu->height()<fullHeight);QVERIFY(!list->item(row)->isHidden());const auto rect=list->visualItemRect(list->item(row));QVERIFY(list->viewport()->rect().contains(rect.center()));screenshot(*menu,"profile-picker-search.png");QTest::mouseClick(list->viewport(),Qt::LeftButton,Qt::NoModifier,rect.center());});QTest::mouseClick(picker,Qt::LeftButton);QCOMPARE(list->currentRow(),row);QVERIFY(!menu->isVisible());};
        choose("UDP",3);QCOMPARE(get<QLabel>(w,"connectionTransportTag")->text(),QString("UDP"));QVERIFY(!controller.connected());loopbackConfig(w,3);get<QSpinBox>(w,"remotePort")->setValue(peer.localPort());get<QPushButton>(w,"connectButton")->click();QTRY_VERIFY(controller.udpTargetReady());const auto endpoint=controller.localEndpoint();const auto generation=detailSessionTestAccess::generation(controller);RecordingOptions options;options.directory=(data->path()+"/profile-picker").toStdString();QString error;QVERIFY(controller.startRecording(options,&error));QCOMPARE(peer.writeDatagram("before",6,QHostAddress::LocalHost,endpoint.port),qint64(6));QTRY_COMPARE(controller.statistics().rxBytes,std::uint64_t(6));
        QTimer guard;guard.setSingleShot(true);QObject::connect(&guard,&QTimer::timeout,menu,&QMenu::close);guard.start(2000);QTimer::singleShot(60,[&]{search->setText("not-a-profile");QVERIFY(get<QLabel>(w,"noProfileMatches")->isVisible());QCOMPARE(list->currentRow(),3);QVERIFY(controller.connected());QTest::keyClick(search,Qt::Key_Escape);});QTest::mouseClick(picker,Qt::LeftButton);guard.stop();QVERIFY(!menu->isVisible());QCOMPARE(list->currentRow(),3);QCOMPARE(controller.localEndpoint().port,endpoint.port);
        choose("TCP",1);QVERIFY(controller.connected());QVERIFY(controller.recording());QCOMPARE(detailSessionTestAccess::generation(controller),generation);QTRY_VERIFY(get<QPushButton>(w,"returnActiveProfile")->isVisible());QVERIFY(picker->text().contains(QStringLiteral("TCP 客户端")));QCOMPARE(get<QTableView>(w,"recordTable")->model()->rowCount(),0);QCOMPARE(peer.writeDatagram("away",4,QHostAddress::LocalHost,endpoint.port),qint64(4));QTRY_COMPARE(controller.statistics().rxBytes,std::uint64_t(10));QVERIFY(!peer.hasPendingDatagrams());screenshot(w,"profile-picker-background-session.png");
        get<QPushButton>(w,"returnActiveProfile")->click();QCOMPARE(list->currentRow(),3);QTRY_VERIFY(!get<QPushButton>(w,"returnActiveProfile")->isVisible());QTRY_VERIFY(receiveRow(get<QTableView>(w,"recordTable"),4)>=0);QVERIFY(controller.recording());QCOMPARE(detailSessionTestAccess::generation(controller),generation);QVERIFY(picker->text().contains(QString::number(endpoint.port)));QVERIFY(!list->isVisible());QVERIFY(!peer.hasPendingDatagrams());QCOMPARE(w.size(),QSize(1100,760));screenshot(w,"profile-picker-active-dark.png");get<QPushButton>(w,"themeButton")->click();QCOMPARE(menu->property("darkTheme").toBool(),false);screenshot(w,"profile-picker-active-light.png");guard.start(2000);QTimer::singleShot(60,[&]{screenshot(*menu,"profile-picker-search-light.png");QTest::keyClick(search,Qt::Key_Escape);});QTest::mouseClick(picker,Qt::LeftButton);QVERIFY(!menu->isVisible());
    }
    void profilePickerBoundsLongNamesAndKeyboardSearch() {
        QVector<ConnectionConfig> profiles;for(int i=0;i<30;++i){ConnectionConfig cfg;cfg.kind=TransportKind::Udp;cfg.name=(QStringLiteral("设备 %1 — 很长的连接方案名称").arg(i)+QString(80,'X')).toStdString();cfg.localAddress="127.0.0.1";cfg.localPort=0;cfg.remoteAddress="127.0.0.1";cfg.remotePort=std::uint16_t(10000+i);profiles.push_back(cfg);}QString error;QVERIFY(saveProfiles(profiles,&error));SessionController controller;MainWindow w(&controller);w.show();w.resize(1100,760);QTest::qWait(40);auto* picker=get<QToolButton>(w,"profilePicker");auto* menu=get<QMenu>(w,"profilesPopup");auto* search=get<QLineEdit>(w,"profileSearch");auto* list=get<QListWidget>(w,"profileList");QCOMPARE(list->count(),30);QCOMPARE(w.size(),QSize(1100,760));QVERIFY(picker->width()<300);QVERIFY(picker->toolTip().contains(QString::fromStdString(profiles[0].name)));
        QTimer guard;guard.setSingleShot(true);QObject::connect(&guard,&QTimer::timeout,menu,&QMenu::close);guard.start(2000);QTimer::singleShot(60,[&]{QVERIFY(menu->isVisible());QVERIFY(list->height()<=384);QVERIFY(list->verticalScrollBar()->maximum()>0);screenshot(*menu,"profile-picker-many.png");const int fullHeight=menu->height();search->setText(QStringLiteral("设备 29"));QVERIFY(menu->height()<fullHeight);int visible=0;for(int i=0;i<list->count();++i)visible+=!list->item(i)->isHidden();QCOMPARE(visible,1);QVERIFY(!list->item(29)->isHidden());QTest::keyClick(search,Qt::Key_Return);});QTest::mouseClick(picker,Qt::LeftButton);QCOMPARE(list->currentRow(),29);QVERIFY(!menu->isVisible());QVERIFY(!list->isVisible());QVERIFY(!controller.connected());QCOMPARE(controller.statistics().txBytes,std::uint64_t(0));QVERIFY(picker->toolTip().contains(QString::fromStdString(profiles[29].name)));screenshot(w,"profile-picker-long-name.png");
    }
    void navigationAndModeControlsStayInSync() {
        SessionController controller;MainWindow w(&controller);w.show();QTest::qWait(60);
        auto* pages=get<QStackedWidget>(w,"mainPages");auto* rail=get<QPushButton>(w,"railNavigation0");QVERIFY(!get<QWidget>(w,"activityRail")->isVisible());QVERIFY(get<QWidget>(w,"modeSwitch")->rect().contains(get<QPushButton>(w,"highSpeedModeButton")->geometry()));QVERIFY(get<QPushButton>(w,"highSpeedModeButton")->height()>=get<QPushButton>(w,"highSpeedModeButton")->fontMetrics().height());
        auto* fast=get<QPushButton>(w,"highSpeedModeButton");auto* ordinary=get<QPushButton>(w,"ordinaryModeButton");
        for(int repeat=0;repeat<2;++repeat){QTest::mouseClick(fast,Qt::LeftButton);QVERIFY(controller.highSpeed());QVERIFY(fast->isChecked());QVERIFY(!ordinary->isChecked());}
        for(int repeat=0;repeat<2;++repeat){QTest::mouseClick(ordinary,Qt::LeftButton);QVERIFY(!controller.highSpeed());QVERIFY(ordinary->isChecked());QVERIFY(!fast->isChecked());}
        QTest::mouseClick(get<QPushButton>(w,"capturesNavigation"),Qt::LeftButton);QCOMPARE(pages->currentIndex(),1);QVERIFY(get<QPushButton>(w,"capturesNavigation")->isChecked());screenshot(w,"captures-page.png");
        QTest::mouseClick(get<QPushButton>(w,"commandsNavigation"),Qt::LeftButton);QCOMPARE(pages->currentIndex(),2);QVERIFY(get<QPushButton>(w,"railNavigation2")->isChecked());screenshot(w,"commands-page.png");
        QTest::keyClick(&w,Qt::Key_K,Qt::ControlModifier);QCOMPARE(pages->currentIndex(),0);QVERIFY(rail->isChecked());QVERIFY(get<QPushButton>(w,"workspaceNavigation")->isChecked());
        QTest::mouseClick(get<QPushButton>(w,"dataViewTab2"),Qt::LeftButton);QCOMPARE(get<QTabWidget>(w,"dataTabs")->currentIndex(),2);QTest::mouseClick(get<QPushButton>(w,"dataViewTab2"),Qt::LeftButton);QVERIFY(get<QPushButton>(w,"dataViewTab2")->isChecked());screenshot(w,"diagnostics-page.png");
        auto* details=get<QToolButton>(w,"diagnosticDetails");QVERIFY(!get<QLabel>(w,"diagnosticsSummary")->isVisible());QTest::mouseClick(details,Qt::LeftButton);QVERIFY(get<QLabel>(w,"diagnosticsSummary")->isVisible());QTest::mouseClick(details,Qt::LeftButton);QVERIFY(!get<QLabel>(w,"diagnosticsSummary")->isVisible());
        QCOMPARE(controller.statistics().txBytes,std::uint64_t(0));QVERIFY(!controller.connected());
    }
    void profileBrowsingKeepsUdpBindingAndReceivesInBackground() {
        QUdpSocket peer;QVERIFY(peer.bind(QHostAddress::LocalHost,0));SessionController controller;
        auto window=std::make_unique<MainWindow>(&controller);auto& w=*window;w.show();w.resize(1440,1000);loopbackConfig(w,3);get<QSpinBox>(w,"remotePort")->setValue(peer.localPort());get<QPushButton>(w,"connectButton")->click();QTRY_VERIFY(controller.udpTargetReady());
        const auto local=controller.localEndpoint();const auto generation=detailSessionTestAccess::generation(controller);auto* table=get<QTableView>(w,"recordTable");
        QCOMPARE(peer.writeDatagram("before",6,QHostAddress::LocalHost,local.port),qint64(6));QTRY_VERIFY(receiveRow(table,6)>=0);
        RecordingOptions options;options.directory=(data->path()+"/browsing").toStdString();get<QLineEdit>(w,"recordDirectory")->setText(QString::fromStdString(options.directory));QString error;QVERIFY(controller.startRecording(options,&error));
        get<QListWidget>(w,"profileList")->setCurrentRow(1);QVERIFY(controller.connected());QVERIFY(controller.recording());QCOMPARE(controller.localEndpoint().port,local.port);QCOMPARE(table->model()->rowCount(),0);QVERIFY(get<QPlainTextEdit>(w,"normalStreamView")->toPlainText().isEmpty());QVERIFY(!get<QPushButton>(w,"sendButton")->isEnabled());
        QUdpSocket competing;QVERIFY(!competing.bind(QHostAddress::LocalHost,local.port,QUdpSocket::DontShareAddress));
        QCOMPARE(peer.writeDatagram("while-away",10,QHostAddress::LocalHost,local.port),qint64(10));QTRY_COMPARE(controller.statistics().rxBytes,std::uint64_t(16));QCOMPARE(table->model()->rowCount(),0);
        get<QPushButton>(w,"capturesNavigation")->click();QTRY_VERIFY(get<QListWidget>(w,"captureList")->count()>0);QVERIFY(!get<QPushButton>(w,"captureRowDelete0")->isEnabled());get<QPushButton>(w,"workspaceNavigation")->click();QVERIFY(controller.connected());get<QListWidget>(w,"profileList")->setCurrentRow(3);
        QTRY_VERIFY(receiveRow(table,10)>=0);QVERIFY(receiveRow(table,6)>=0);QCOMPARE(detailSessionTestAccess::generation(controller),generation);QCOMPARE(controller.localEndpoint().port,local.port);QVERIFY(controller.recording());
        QTRY_VERIFY(get<QPlainTextEdit>(w,"normalStreamView")->toPlainText().contains("while-away"));QVERIFY(get<QPlainTextEdit>(w,"normalStreamView")->toPlainText().contains("before"));
        get<QPushButton>(w,"dataViewTab1")->click();screenshot(w,"retained-udp-session.png");
        get<QListWidget>(w,"profileList")->setCurrentRow(1);window.reset();QVERIFY(!controller.connected());QVERIFY(!controller.recording());bool rebound=false;QTRY_VERIFY(rebound||(rebound=competing.bind(QHostAddress::LocalHost,local.port,QUdpSocket::DontShareAddress)));
    }
    void textPreviewColorsFormattingAndCompleteAsciiPages() {
        QUdpSocket peer;QVERIFY(peer.bind(QHostAddress::LocalHost,0));SessionController controller;MainWindow w(&controller);w.show();w.resize(1440,1000);loopbackConfig(w,3);get<QSpinBox>(w,"remotePort")->setValue(peer.localPort());get<QPushButton>(w,"connectButton")->click();QTRY_VERIFY(controller.udpTargetReady());
        const QByteArray incoming="{\"message\":\"hello <tag>\",\"n\":1}";QCOMPARE(peer.writeDatagram(incoming,QHostAddress::LocalHost,controller.localEndpoint().port),qint64(incoming.size()));QVERIFY(controller.send("outgoing"));QTRY_VERIFY(peer.hasPendingDatagrams());QByteArray sent(8,'\0');QCOMPARE(peer.readDatagram(sent.data(),sent.size()),qint64(8));QCOMPARE(sent,QByteArray("outgoing"));
        auto* text=get<QPlainTextEdit>(w,"normalStreamView");QTRY_VERIFY(text->toPlainText().contains("hello <tag>"));QTRY_VERIFY(text->toPlainText().contains("outgoing"));QVERIFY(text->toPlainText().contains("RX"));QVERIFY(text->toPlainText().contains("TX"));
        // Inspect rendered character formats, not only the legend or labels.
        auto incomingCursor=text->document()->find("hello <tag>");auto outgoingCursor=text->document()->find("outgoing");QCOMPARE(incomingCursor.charFormat().foreground().color(),QColor("#68ED9D"));QCOMPARE(outgoingCursor.charFormat().foreground().color(),QColor("#FFAD5C"));QCOMPARE(incomingCursor.charFormat().background().color(),QColor("#142C20"));QCOMPARE(outgoingCursor.charFormat().background().color(),QColor("#392817"));
        get<QPushButton>(w,"dataViewTab1")->click();get<QComboBox>(w,"textPreviewFormat")->setCurrentIndex(2);QVERIFY(text->toPlainText().contains("    \"n\": 1"));QVERIFY(text->toPlainText().contains("outgoing"));screenshot(w,"formatted-text-dark.png");
        get<QComboBox>(w,"textPreviewFormat")->setCurrentIndex(1);QVERIFY(text->toPlainText().contains("6F 75 74 67 6F 69 6E 67"));get<QComboBox>(w,"textPreviewFormat")->setCurrentIndex(2);get<QPushButton>(w,"themeButton")->click();QCOMPARE(text->document()->find("outgoing").charFormat().foreground().color(),QColor("#9A4300"));QCOMPARE(text->document()->find("hello <tag>").charFormat().foreground().color(),QColor("#116B35"));screenshot(w,"formatted-text-light.png");
        QByteArray large(6100,'A');large.replace(4090,12,"PAGEBOUNDARY");large.append("TAIL-visible");QCOMPARE(peer.writeDatagram(large,QHostAddress::LocalHost,controller.localEndpoint().port),qint64(large.size()));auto* table=get<QTableView>(w,"recordTable");QTRY_VERIFY(receiveRow(table,large.size())>=0);get<QPushButton>(w,"dataViewTab0")->click();table->setCurrentIndex(table->model()->index(receiveRow(table,large.size()),0));auto* ascii=get<QPlainTextEdit>(w,"byteAscii");auto* page=get<QSpinBox>(w,"bytePage");
        QCOMPARE(page->maximum(),2);QCOMPARE(ascii->toPlainText(),QString::fromLatin1(large.left(4096)));QVERIFY(ascii->verticalScrollBar()->maximum()>0);page->setValue(2);QCOMPARE(ascii->toPlainText(),QString::fromLatin1(large.mid(4096)));QVERIFY(ascii->toPlainText().endsWith("TAIL-visible"));QVERIFY(get<QLabel>(w,"byteRange")->text().contains("4096–6111"));QVERIFY(get<QPlainTextEdit>(w,"byteOffsets")->toPlainText().startsWith("1000"));QTest::qWait(50);ascii->moveCursor(QTextCursor::End);ascii->ensureCursorVisible();QVERIFY(ascii->viewport()->rect().contains(ascii->cursorRect()));screenshot(w,"complete-ascii-tail.png");
        get<QPushButton>(w,"copyInspectorBytes")->click();QCOMPARE(QApplication::clipboard()->text(),QString::fromLatin1(large.toHex(' ').toUpper()));
        table->setCurrentIndex(table->model()->index(receiveRow(table,incoming.size()),0));QCOMPARE(page->value(),1);QCOMPARE(page->maximum(),1);QCOMPARE(ascii->toPlainText(),QString::fromLatin1(incoming));get<QPushButton>(w,"clearDisplay")->click();QVERIFY(ascii->toPlainText().isEmpty());QVERIFY(!page->isEnabled());
    }
    void utf8InspectorShowsSentChineseAndCompletePagedCharacters() {
        QUdpSocket peer;QVERIFY(peer.bind(QHostAddress::LocalHost,0));SessionController controller;MainWindow w(&controller);w.show();w.resize(1440,1000);loopbackConfig(w,3);get<QSpinBox>(w,"remotePort")->setValue(peer.localPort());get<QPushButton>(w,"connectButton")->click();QTRY_VERIFY(controller.connected());const QString message=QString::fromUtf8("中文消息 Hello 😀\n第二行");const auto bytes=message.toUtf8();get<QComboBox>(w,"sendFormat")->setCurrentIndex(1);get<QComboBox>(w,"sendEncoding")->setCurrentText("UTF-8");get<QPlainTextEdit>(w,"sendInput")->setPlainText(message);get<QPushButton>(w,"sendButton")->click();QTRY_VERIFY(peer.hasPendingDatagrams());QByteArray sent(bytes.size(),'\0');QCOMPARE(peer.readDatagram(sent.data(),sent.size()),qint64(bytes.size()));QCOMPARE(sent,bytes);
        auto* table=get<QTableView>(w,"recordTable");QTRY_COMPARE(table->model()->rowCount(),1);table->setCurrentIndex(table->model()->index(0,0));auto* tabs=get<QTabWidget>(w,"byteFormatTabs");auto* text=get<QPlainTextEdit>(w,"byteUtf8");QCOMPARE(tabs->currentIndex(),2);QCOMPARE(text->toPlainText(),message);auto* scroll=get<QScrollArea>(w,"byteDetailsScroll");QTRY_VERIFY2(scroll->viewport()->rect().contains(QRect(text->mapTo(scroll->viewport(),QPoint()),text->size())),qPrintable(QString("UTF8 %1,%2 %3x%4 viewport %5x%6").arg(text->mapTo(scroll->viewport(),QPoint()).x()).arg(text->mapTo(scroll->viewport(),QPoint()).y()).arg(text->width()).arg(text->height()).arg(scroll->viewport()->width()).arg(scroll->viewport()->height())));QVERIFY(get<QPlainTextEdit>(w,"byteAscii")->toPlainText().startsWith("............"));get<QPushButton>(w,"copyInspectorBytes")->click();QCOMPARE(QApplication::clipboard()->text(),QString::fromLatin1(bytes.toHex(' ').toUpper()));screenshot(w,"utf8-sent-chinese.png");
        QByteArray large(4095,'A');large+=QString::fromUtf8("中文😀-末尾").toUtf8();QCOMPARE(peer.writeDatagram(large,QHostAddress::LocalHost,controller.localEndpoint().port),qint64(large.size()));QTRY_VERIFY(receiveRow(table,large.size())>=0);table->setCurrentIndex(table->model()->index(receiveRow(table,large.size()),0));QCOMPARE(text->toPlainText(),QString(4095,'A')+QString::fromUtf8("中"));get<QSpinBox>(w,"bytePage")->setValue(2);QCOMPARE(text->toPlainText(),QString::fromUtf8("文😀-末尾"));QVERIFY(!text->toPlainText().contains(QChar::ReplacementCharacter));QVERIFY(get<QLabel>(w,"byteRange")->text().startsWith("4096–"));get<QPushButton>(w,"copyInspectorBytes")->click();QTest::qWait(100);QTRY_COMPARE_WITH_TIMEOUT(QApplication::clipboard()->text(),QString::fromLatin1(large.toHex(' ').toUpper()),1000);screenshot(w,"utf8-page-boundary-tail.png");
        // Actual receive diagnostics work without protocol sequence analysis.
        get<QPushButton>(w,"dataViewTab2")->click();QVERIFY(!w.findChild<QLabel*>("diagnosticValue0"));QVERIFY(!w.findChild<QLabel*>("diagnosticValue1"));QTRY_VERIFY(get<QLabel>(w,"diagnosticsSummary")->text().contains(QStringLiteral("应用实际 RX：%1 B").arg(large.size())));QVERIFY(get<QPushButton>(w,"dataViewTab2")->text()==QStringLiteral("接收诊断"));screenshot(w,"receive-diagnostics-live.png");
        get<QPushButton>(w,"dataViewTab0")->click();const QByteArray invalid=QByteArray::fromHex("E4B8FF004142");QCOMPARE(peer.writeDatagram(invalid,QHostAddress::LocalHost,controller.localEndpoint().port),qint64(invalid.size()));QTRY_VERIFY(receiveRow(table,invalid.size())>=0);table->setCurrentIndex(table->model()->index(receiveRow(table,invalid.size()),0));tabs->setCurrentIndex(2);QVERIFY(get<QLabel>(w,"byteTextStatus")->text().contains(QStringLiteral("无效 UTF-8")));QVERIFY(text->toPlainText().contains(QChar::ReplacementCharacter));QVERIFY(text->toPlainText().contains("\\x00AB"));get<QPushButton>(w,"clearDisplay")->click();QVERIFY(text->toPlainText().isEmpty());QVERIFY(get<QLabel>(w,"byteTextStatus")->text().contains("ASCII"));
        // Four-byte scalars at each possible boundary are shown exactly once.
        for(int splitAt=1;splitAt<4;++splitAt){const auto raw=QByteArray(4096-splitAt,'B')+QString::fromUtf8("😀中文").toUtf8();const auto first=byteTextPage(QByteArrayView(raw),0,4096);const auto next=byteTextPage(QByteArrayView(raw),4096,raw.size()-4096);QVERIFY(!first.invalidUtf8);QVERIFY(!next.invalidUtf8);QCOMPARE(first.text+next.text,QString::fromUtf8(raw));}
        for(const auto& raw:{QByteArray::fromHex("C080"),QByteArray::fromHex("EDA080"),QByteArray::fromHex("F4908080"),QByteArray::fromHex("E4B8")})QVERIFY(byteTextPage(QByteArrayView(raw),0,raw.size()).invalidUtf8);
    }
    void udpBindAndCloseDoNotCreateMessagesOrDatagrams() {
        QUdpSocket peer;QVERIFY(peer.bind(QHostAddress::LocalHost,0));SessionController controller;MainWindow w(&controller);w.show();loopbackConfig(w,3);get<QSpinBox>(w,"remotePort")->setValue(peer.localPort());auto* connect=get<QPushButton>(w,"connectButton");auto* table=get<QTableView>(w,"recordTable");auto* text=get<QPlainTextEdit>(w,"normalStreamView");
        for(int cycle=0;cycle<2;++cycle){connect->click();QTRY_VERIFY(controller.udpTargetReady());QTest::qWait(100);QVERIFY(controller.localEndpoint().port>0);QCOMPARE(table->model()->rowCount(),0);QVERIFY(text->toPlainText().isEmpty());QVERIFY(!peer.hasPendingDatagrams());QCOMPARE(controller.statistics().txBytes,std::uint64_t(0));QCOMPARE(controller.statistics().rxBytes,std::uint64_t(0));const auto port=controller.localEndpoint().port;
            connect->click();QTRY_VERIFY(!controller.connected());QTest::qWait(100);QCOMPARE(table->model()->rowCount(),0);QVERIFY(text->toPlainText().isEmpty());QVERIFY(!peer.hasPendingDatagrams());QCOMPARE(controller.statistics().txBytes,std::uint64_t(0));QUdpSocket replacement;QVERIFY(replacement.bind(QHostAddress::LocalHost,port,QUdpSocket::DontShareAddress));}
        connect->click();QTRY_VERIFY(controller.udpTargetReady());RecordingOptions options;options.directory=(data->path()+"/udp-lifecycle").toStdString();QString error;QVERIFY(controller.startRecording(options,&error));get<QPlainTextEdit>(w,"sendInput")->setPlainText("AA 55 01");get<QPushButton>(w,"sendButton")->click();QTRY_VERIFY(peer.hasPendingDatagrams());QByteArray sent(3,'\0');QCOMPARE(peer.readDatagram(sent.data(),sent.size()),qint64(3));QCOMPARE(sent,QByteArray::fromHex("AA5501"));QTRY_COMPARE(controller.statistics().txBytes,std::uint64_t(3));QCOMPARE(peer.writeDatagram("reply",5,QHostAddress::LocalHost,controller.localEndpoint().port),qint64(5));QTRY_COMPARE(table->model()->rowCount(),2);connect->click();QTRY_VERIFY(!controller.connected());QTRY_VERIFY(!controller.captures().empty()&&controller.captures().back().complete);QCOMPARE(table->model()->rowCount(),2);QCOMPARE(controller.statistics().txBytes,std::uint64_t(3));QCOMPARE(controller.statistics().rxBytes,std::uint64_t(5));QVERIFY(!peer.hasPendingDatagrams());
        const auto capture=controller.captures().back();QCOMPARE(capture.records,std::uint64_t(2));const auto output=data->path()+"/udp-lifecycle.json";QVERIFY(exportCapture(QString::fromStdString(capture.path),output,&error));QFile file(output);QVERIFY(file.open(QIODevice::ReadOnly));const auto records=QJsonDocument::fromJson(file.readAll()).object()["records"].toArray();QCOMPARE(records.size(),2);QCOMPARE(records[0].toObject()["direction"].toString(),QString("TX"));QCOMPARE(QByteArray::fromBase64(records[0].toObject()["payloadBase64"].toString().toLatin1()),sent);QCOMPARE(records[1].toObject()["direction"].toString(),QString("RX"));QCOMPARE(QByteArray::fromBase64(records[1].toObject()["payloadBase64"].toString().toLatin1()),QByteArray("reply"));screenshot(w,"udp-closed-business-records-only.png");
    }
    void udpDirectSendUsesEditedTargetWithoutConfigurationTraffic() {
        QUdpSocket first,second;QVERIFY(first.bind(QHostAddress::LocalHost,0));QVERIFY(second.bind(QHostAddress::LocalHost,0));
        SessionController controller;MainWindow w(&controller);w.show();w.resize(1440,1000);loopbackConfig(w,3);
        auto* host=get<QLineEdit>(w,"remoteAddress");auto* port=get<QSpinBox>(w,"remotePort");auto* send=get<QPushButton>(w,"sendButton");
        host->setText("localhost");port->setValue(first.localPort());get<QToolButton>(w,"advancedSettings")->setChecked(true);
        QVERIFY(get<QWidget>(w,"udpSendFields")->isVisible());QVERIFY(get<QWidget>(w,"composer")->isAncestorOf(host));
        QVERIFY(!get<QSpinBox>(w,"connectTimeout")->isVisible());QVERIFY(!get<QComboBox>(w,"serverClientTarget")->isVisible());QVERIFY(!get<QCheckBox>(w,"serverBroadcast")->isVisible());QVERIFY(!get<QPushButton>(w,"disconnectClient")->isVisible());
        for(auto* caption:get<QWidget>(w,"connectionSidebar")->findChildren<QLabel*>())if(caption->isVisible())QVERIFY(!caption->text().contains(QStringLiteral("连接超时")));
        QVERIFY(!get<QLabel>(w,"displayNotice")->text().contains("TCP"));
        get<QPushButton>(w,"connectButton")->click();QTRY_VERIFY(controller.udpTargetReady());
        const auto local=controller.localEndpoint();const auto generation=detailSessionTestAccess::generation(controller);
        QTRY_VERIFY(host->isEnabled());QVERIFY(!w.findChild<QPushButton*>("applyUdpTarget"));QVERIFY(port->isEnabled());QVERIFY(!get<QSpinBox>(w,"localPort")->isEnabled());
        QTest::qWait(150);QVERIFY(!first.hasPendingDatagrams());QVERIFY(!second.hasPendingDatagrams());QCOMPARE(controller.statistics().txBytes,std::uint64_t(0));for(int row=0;row<get<QTableView>(w,"recordTable")->model()->rowCount();++row)QVERIFY(!get<QTableView>(w,"recordTable")->model()->index(row,5).data().toString().contains("UdpTargetReady"));
        RecordingOptions options;options.directory=(data->path()+"/live-target").toStdString();QString error;QVERIFY2(controller.startRecording(options,&error),qPrintable(error));
        get<QPlainTextEdit>(w,"sendInput")->setPlainText("AA 55 01");QTRY_VERIFY(send->isEnabled());send->click();
        QTRY_VERIFY(first.hasPendingDatagrams());QByteArray received(3,'\0');quint16 sourcePort=0;QCOMPARE(first.readDatagram(received.data(),received.size(),nullptr,&sourcePort),qint64(3));QCOMPARE(received,QByteArray::fromHex("AA5501"));QCOMPARE(sourcePort,local.port);
        QTRY_COMPARE(controller.statistics().txBytes,std::uint64_t(3));
        QVERIFY(!controller.setUdpTarget("127.0.0.1",0,&error));QVERIFY(!error.isEmpty());QCOMPARE(controller.config().remotePort,first.localPort());
        host->setText("127.0.0.1");port->setValue(second.localPort());QVERIFY(send->isEnabled());QTest::qWait(150);QVERIFY(!first.hasPendingDatagrams());QVERIFY(!second.hasPendingDatagrams());QCOMPARE(controller.statistics().txBytes,std::uint64_t(3));
        QCOMPARE(second.writeDatagram("reply",5,QHostAddress::LocalHost,local.port),qint64(5));QTRY_COMPARE(controller.statistics().rxBytes,std::uint64_t(5));
        QCOMPARE(controller.localEndpoint().port,local.port);QCOMPARE(detailSessionTestAccess::generation(controller),generation);QVERIFY(controller.recording());
        QTRY_VERIFY(send->isEnabled());send->click();QTRY_VERIFY(second.hasPendingDatagrams());QCOMPARE(second.readDatagram(received.data(),received.size(),nullptr,&sourcePort),qint64(3));QCOMPARE(received,QByteArray::fromHex("AA5501"));QCOMPARE(sourcePort,local.port);QVERIFY(!first.hasPendingDatagrams());QTRY_COMPARE(controller.statistics().txBytes,std::uint64_t(6));
        get<QPushButton>(w,"saveProfiles")->click();QTest::qWait(100);QVERIFY(!first.hasPendingDatagrams());QVERIFY(!second.hasPendingDatagrams());QCOMPARE(controller.statistics().txBytes,std::uint64_t(6));QCOMPARE(loadProfiles()[3].remotePort,second.localPort());screenshot(w,"udp-target-dark.png");get<QPushButton>(w,"themeButton")->click();screenshot(w,"udp-target-light.png");
        get<QCheckBox>(w,"periodicEnabled")->setChecked(true);get<QSpinBox>(w,"periodicCount")->setValue(0);get<QSpinBox>(w,"periodicInterval")->setValue(10);send->click();QTRY_VERIFY(controller.periodicActive());QTRY_VERIFY(!host->isEnabled());QVERIFY(!controller.setUdpTarget("localhost",first.localPort(),&error));send->click();QVERIFY(!controller.periodicActive());QTRY_VERIFY(host->isEnabled());
        w.resize(1100,760);QTest::qWait(50);QVERIFY(w.rect().contains(QRect(host->mapTo(&w,QPoint()),host->size())));QVERIFY(w.rect().contains(QRect(port->mapTo(&w,QPoint()),port->size())));QVERIFY(w.rect().contains(QRect(send->mapTo(&w,QPoint()),send->size())));for(QWidget* field:std::initializer_list<QWidget*>{host,port,send,get<QPlainTextEdit>(w,"sendInput"),get<QSpinBox>(w,"periodicInterval")}){QVERIFY(field->height()>=field->minimumHeight());for(auto* parent=field->parentWidget();parent&&parent!=&w;parent=parent->parentWidget())QVERIFY2(parent->rect().contains(QRect(field->mapTo(parent,QPoint()),field->size())),qPrintable(field->objectName()+" clipped by "+parent->objectName()+QString(" field=%1,%2 %3x%4 parent=%5x%6").arg(field->mapTo(parent,QPoint()).x()).arg(field->mapTo(parent,QPoint()).y()).arg(field->width()).arg(field->height()).arg(parent->width()).arg(parent->height())));}screenshot(w,"udp-target-small.png");QVERIFY(!QRect(send->mapTo(&w,QPoint()),send->size()).intersects(QRect(get<QToolButton>(w,"quickCommandOverflow")->mapTo(&w,QPoint()),get<QToolButton>(w,"quickCommandOverflow")->size())));
        get<QListWidget>(w,"profileList")->setCurrentRow(1);QVERIFY(!get<QWidget>(w,"udpSendFields")->isVisible());QVERIFY(get<QWidget>(w,"connectionSidebar")->isAncestorOf(host));QVERIFY(get<QSpinBox>(w,"connectTimeout")->isVisible());QVERIFY(controller.connected());get<QListWidget>(w,"profileList")->setCurrentRow(3);QCOMPARE(controller.localEndpoint().port,local.port);
    }
    void udpRecordInspectorFitsDesignedWidth() {
        QUdpSocket peer;QVERIFY(peer.bind(QHostAddress::LocalHost,0));SessionController controller;MainWindow w(&controller);w.resize(1440,1000);w.show();loopbackConfig(w,3);get<QSpinBox>(w,"remotePort")->setValue(peer.localPort());get<QPushButton>(w,"connectButton")->click();QTRY_VERIFY(controller.connected());
        for(int packet=0;packet<24;++packet){QByteArray payload(1472,'\0');payload[0]=char(0xAA);payload[1]=char(0x55);payload[2]=char(packet);QCOMPARE(peer.writeDatagram(payload,QHostAddress::LocalHost,controller.localEndpoint().port),qint64(1472));}
        QTRY_COMPARE(controller.statistics().rxBytes,std::uint64_t(24*1472));auto* table=get<QTableView>(w,"recordTable");QTRY_VERIFY(receiveRow(table,1472)>=0);table->setCurrentIndex(table->model()->index(receiveRow(table,1472),0));QTest::qWait(60);
        auto* inspector=get<QPlainTextEdit>(w,"byteInspector");QVERIFY(get<QLabel>(w,"selectedByteSummary")->text().contains(QStringLiteral("实际长度 1472 B")));QVERIFY(inspector->toPlainText().contains("AA 55"));get<QTabWidget>(w,"byteFormatTabs")->setCurrentIndex(0);QTest::qWait(20);QCOMPARE(inspector->horizontalScrollBar()->maximum(),0);QVERIFY(get<QLabel>(w,"byteRange")->text().contains(QStringLiteral("0–1471 / 1472 B")));QCOMPARE(get<QPlainTextEdit>(w,"byteOffsets")->toPlainText().trimmed().split('\n').size(),184);QCOMPARE(get<QPlainTextEdit>(w,"byteAscii")->toPlainText().size(),1472);get<QPushButton>(w,"copyInspectorBytes")->click();QCOMPARE(QApplication::clipboard()->text().split(' ').size(),1472);
        get<QPlainTextEdit>(w,"sendInput")->setPlainText("AA 55 01 00 00 00 01 FE");get<QPushButton>(w,"sendButton")->click();QTRY_VERIFY(peer.hasPendingDatagrams());QByteArray sent(8,'\0');QCOMPARE(peer.readDatagram(sent.data(),sent.size()),qint64(8));QCOMPARE(sent,QByteArray::fromHex("AA550100000001FE"));QTRY_COMPARE(controller.statistics().txBytes,std::uint64_t(8));
        screenshot(w,"udp-data-dark.png");get<QPushButton>(w,"themeButton")->click();screenshot(w,"udp-data-light.png");QVERIFY(controller.connected());
    }
    void strictHexAndBytePreview() {
        QUdpSocket sink;QVERIFY(sink.bind(QHostAddress::LocalHost,0));SessionController controller;MainWindow w(&controller);w.show();loopbackConfig(w,3);get<QSpinBox>(w,"remotePort")->setValue(sink.localPort());get<QPushButton>(w,"connectButton")->click();QTRY_VERIFY(controller.connected());
        auto* input=get<QPlainTextEdit>(w,"sendInput");input->setPlainText("AA G1");QVERIFY(!get<QPushButton>(w,"sendButton")->isEnabled());input->setPlainText("AAB");QVERIFY(!get<QPushButton>(w,"sendButton")->isEnabled());
        input->setPlainText("00 01 7F 80 FF");get<QComboBox>(w,"sendEol")->setCurrentText("CRLF");QVERIFY(get<QLabel>(w,"sendValidation")->text().startsWith(QStringLiteral("7 字节")));get<QPushButton>(w,"sendButton")->click();QTRY_VERIFY(sink.hasPendingDatagrams());QByteArray bytes;bytes.resize(int(sink.pendingDatagramSize()));sink.readDatagram(bytes.data(),bytes.size());QCOMPARE(bytes,QByteArray::fromHex("00017f80ff0d0a"));
        get<QComboBox>(w,"sendFormat")->setCurrentIndex(1);get<QComboBox>(w,"sendEncoding")->setCurrentText("ASCII");input->setPlainText(QStringLiteral("中"));QVERIFY(!get<QPushButton>(w,"sendButton")->isEnabled());get<QComboBox>(w,"sendEncoding")->setCurrentText("UTF-8");QVERIFY(get<QLabel>(w,"sendValidation")->text().startsWith(QStringLiteral("5 字节")));
        get<QPushButton>(w,"connectButton")->click();QTRY_VERIFY(!controller.connected());QVERIFY(!get<QPushButton>(w,"sendButton")->isEnabled());
    }
    void modesPauseClearResetAndActualBytes() {
        SessionController controller;MainWindow w(&controller);w.show();loopbackConfig(w,3);get<QPushButton>(w,"connectButton")->click();QTRY_VERIFY(controller.connected());
        QUdpSocket peer;QVERIFY(peer.bind(QHostAddress::LocalHost,0));const auto port=controller.localEndpoint().port;const auto bytes=QByteArray::fromHex("004142437fff");QCOMPARE(peer.writeDatagram(bytes,QHostAddress::LocalHost,port),qint64(bytes.size()));
        auto* table=get<QTableView>(w,"recordTable");QTRY_VERIFY(receiveRow(table,6)>=0);table->setCurrentIndex(table->model()->index(receiveRow(table,6),0));QTRY_VERIFY(get<QLabel>(w,"selectedByteSummary")->text().contains(QStringLiteral("实际长度 6 B")));QVERIFY(get<QPlainTextEdit>(w,"byteOffsets")->toPlainText().contains("0000"));QVERIFY(get<QPlainTextEdit>(w,"byteAscii")->toPlainText().contains(".ABC.."));QCOMPARE(get<QPlainTextEdit>(w,"byteInspector")->toPlainText().trimmed(),QStringLiteral("00 41 42 43 7F FF"));
        get<QPushButton>(w,"copyRecord")->click();QCOMPARE(QApplication::clipboard()->text(),QStringLiteral("00 41 42 43 7F FF"));
        get<QCheckBox>(w,"pauseDisplay")->setChecked(true);QVERIFY(controller.displayPaused());const int rows=table->model()->rowCount();QCOMPARE(peer.writeDatagram("next",4,QHostAddress::LocalHost,port),qint64(4));QTRY_COMPARE(controller.statistics().rxBytes,std::uint64_t(10));QTest::qWait(100);QCOMPARE(table->model()->rowCount(),rows);
        get<QCheckBox>(w,"pauseDisplay")->setChecked(false);
        get<QPushButton>(w,"dataViewTab1")->click();QCOMPARE(get<QTabWidget>(w,"dataTabs")->currentIndex(),1);
        get<QCheckBox>(w,"highSpeedMode")->setChecked(true);QVERIFY(controller.highSpeed());
        QCOMPARE(get<QTabWidget>(w,"dataTabs")->currentIndex(),0);
        QVERIFY(get<QLabel>(w,"displayNotice")->text().contains(QStringLiteral("不能重建完整流")));
        QVERIFY(get<QPushButton>(w,"highSpeedRecordAction")->isVisible());
        QVERIFY(get<QPushButton>(w,"exitHighSpeedAction")->isVisible());
        QVERIFY(get<QPushButton>(w,"dataViewTab1")->text().contains(QStringLiteral("已暂停")));
        QVERIFY(get<QLabel>(w,"retainedSamples")->text().contains(QStringLiteral("高速抽样")));
        get<QPushButton>(w,"exitHighSpeedAction")->click();QVERIFY(!controller.highSpeed());
        QVERIFY(!get<QPushButton>(w,"dataViewTab1")->text().contains(QStringLiteral("已暂停")));
        QVERIFY(get<QLabel>(w,"retainedSamples")->text().contains(QStringLiteral("普通全量")));
        get<QCheckBox>(w,"highSpeedMode")->setChecked(true);QVERIFY(controller.highSpeed());
        get<QPushButton>(w,"clearDisplay")->click();QCOMPARE(table->model()->rowCount(),0);QCOMPARE(controller.statistics().rxBytes,std::uint64_t(10));QVERIFY(controller.connected());
        get<QPushButton>(w,"resetStatistics")->click();QCOMPARE(controller.statistics().rxBytes,std::uint64_t(0));QVERIFY(controller.connected());
    }
    void finitePeriodicFreezesConfigurationAndStops() {
        QUdpSocket sink;QVERIFY(sink.bind(QHostAddress::LocalHost,0));SessionController controller;MainWindow w(&controller);w.show();loopbackConfig(w,3);get<QSpinBox>(w,"remotePort")->setValue(sink.localPort());get<QPushButton>(w,"connectButton")->click();QTRY_VERIFY(controller.connected());
        get<QPlainTextEdit>(w,"sendInput")->setPlainText("AA55");QVERIFY(get<QLabel>(w,"sendValidation")->text().contains(QStringLiteral("预览 AA 55 ·")));get<QCheckBox>(w,"periodicEnabled")->setChecked(true);get<QSpinBox>(w,"periodicInterval")->setValue(40);get<QSpinBox>(w,"periodicCount")->setValue(3);get<QPushButton>(w,"sendButton")->click();QVERIFY(controller.periodicActive());QVERIFY(!get<QPlainTextEdit>(w,"sendInput")->isEnabled());QVERIFY(!get<QSpinBox>(w,"periodicCount")->isEnabled());
        QTRY_VERIFY(!controller.periodicActive());QCOMPARE(controller.periodicSent(),3);QTRY_COMPARE(controller.statistics().txBytes,std::uint64_t(6));QTRY_VERIFY(get<QPlainTextEdit>(w,"sendInput")->isEnabled());QCOMPARE(get<QComboBox>(w,"sendHistory")->count(),1);
        get<QSpinBox>(w,"periodicCount")->setValue(100);get<QPushButton>(w,"sendButton")->click();QVERIFY(controller.periodicActive());QTest::keyClick(&w,Qt::Key_Escape);QVERIFY(!controller.periodicActive());
        get<QPushButton>(w,"sendButton")->click();QVERIFY(controller.periodicActive());get<QPushButton>(w,"connectButton")->click();QVERIFY(!controller.periodicActive());QVERIFY(!controller.connected());
    }
    void commandsAddEditLoadDeleteAndPersist() {
        SessionController controller;MainWindow w(&controller);w.show();get<QPushButton>(w,"commandsNavigation")->click();
        auto completeDialog=[this](const QString& name,const QString& input){QTimer::singleShot(0,[name,input]{auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());QVERIFY(dialog);dialog->findChild<QLineEdit*>("commandName")->setText(name);dialog->findChild<QPlainTextEdit*>("commandInput")->setPlainText(input);dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();});};
        completeDialog(QStringLiteral("读取设备"),"AA 55");get<QPushButton>(w,"addCommand")->click();QCOMPARE(get<QListWidget>(w,"commandList")->count(),1);QCOMPARE(loadCommands().size(),1);
        completeDialog(QStringLiteral("读取状态"),"AA 56");get<QPushButton>(w,"editCommand")->click();QCOMPARE(loadCommands().first().input,QStringLiteral("AA 56"));get<QPushButton>(w,"loadCommand")->click();QCOMPARE(get<QPlainTextEdit>(w,"sendInput")->toPlainText(),QStringLiteral("AA 56"));QVERIFY(!controller.connected());QCOMPARE(controller.statistics().txBytes,std::uint64_t(0));
        get<QPushButton>(w,"commandsNavigation")->click();const auto commandFile=data->path()+QStringLiteral("/命令.json");chooseFile(commandFile);get<QPushButton>(w,"exportCommands")->click();QVERIFY(QFile::exists(commandFile));get<QPushButton>(w,"removeCommand")->click();QCOMPARE(get<QListWidget>(w,"commandList")->count(),0);QVERIFY(loadCommands().isEmpty());chooseFile(commandFile);get<QPushButton>(w,"importCommands")->click();QCOMPARE(get<QListWidget>(w,"commandList")->count(),1);QCOMPARE(loadCommands().first().input,QStringLiteral("AA 56"));
    }
    void serverTargetsBroadcastAndStatefulText() {
        SessionController controller;MainWindow w(&controller);w.show();loopbackConfig(w,2);get<QPushButton>(w,"connectButton")->click();QTRY_VERIFY(controller.connected());
        QTcpSocket first,second;first.connectToHost(QHostAddress::LocalHost,controller.localEndpoint().port);second.connectToHost(QHostAddress::LocalHost,controller.localEndpoint().port);QTRY_COMPARE(first.state(),QAbstractSocket::ConnectedState);QTRY_COMPARE(second.state(),QAbstractSocket::ConnectedState);QTRY_COMPARE(controller.clients().size(),std::size_t(2));
        auto* targets=get<QComboBox>(w,"serverClientTarget");QTRY_COMPARE(targets->count(),3);QVERIFY(targets->isVisible());QVERIFY(!get<QPushButton>(w,"sendButton")->isEnabled());
        const auto firstPort=first.localPort();const auto clients=controller.clients();std::uint64_t firstId=0;for(const auto& client:clients)if(client.peer.port==firstPort)firstId=client.id;QVERIFY(firstId);targets->setCurrentIndex(targets->findData(QVariant::fromValue(qulonglong(firstId))));get<QPlainTextEdit>(w,"sendInput")->setPlainText("1122");get<QPushButton>(w,"sendButton")->click();QTRY_COMPARE(first.bytesAvailable(),qint64(2));QCOMPARE(first.readAll(),QByteArray::fromHex("1122"));QTest::qWait(80);QCOMPARE(second.bytesAvailable(),qint64(0));
        get<QCheckBox>(w,"serverBroadcast")->setChecked(true);get<QPushButton>(w,"sendButton")->click();QTRY_COMPARE(first.bytesAvailable(),qint64(2));QTRY_COMPARE(second.bytesAvailable(),qint64(2));first.readAll();second.readAll();
        get<QPushButton>(w,"clearDisplay")->click();const auto chinese=QStringLiteral("中文").toUtf8();QCOMPARE(first.write(chinese.first(2)),qint64(2));first.flush();QTest::qWait(120);QCOMPARE(second.write("peer",4),qint64(4));second.flush();QTest::qWait(100);QCOMPARE(first.write(chinese.mid(2)),qint64(chinese.size()-2));first.flush();QTRY_VERIFY(get<QPlainTextEdit>(w,"normalStreamView")->toPlainText().contains(QStringLiteral("中文")));QVERIFY(!get<QPlainTextEdit>(w,"normalStreamView")->toPlainText().contains(QChar::ReplacementCharacter));
        auto* table=get<QTableView>(w,"recordTable");QTRY_VERIFY(table->model()->rowCount()>=3);table->setCurrentIndex(table->model()->index(2,0));
        screenshot(w,"loopback-server-dark.png");get<QPushButton>(w,"themeButton")->click();screenshot(w,"loopback-server-light.png");
        get<QCheckBox>(w,"serverBroadcast")->setChecked(false);targets->setCurrentIndex(targets->findData(QVariant::fromValue(qulonglong(firstId))));get<QPushButton>(w,"disconnectClient")->click();QTRY_COMPARE(controller.clients().size(),std::size_t(1));QTRY_COMPARE(first.state(),QAbstractSocket::UnconnectedState);QCOMPARE(second.state(),QAbstractSocket::ConnectedState);
    }
    void recordingUsesActualStorageAndFiles() {
        SessionController controller;MainWindow w(&controller);w.show();loopbackConfig(w,3);get<QPushButton>(w,"connectButton")->click();QTRY_VERIFY(controller.connected());
        const auto directory=data->path()+QStringLiteral("/实际采集");get<QLineEdit>(w,"recordDirectory")->setText(directory);get<QSpinBox>(w,"recordRotationMiB")->setValue(1);QTRY_VERIFY(get<QPushButton>(w,"recordButton")->isEnabled());get<QPushButton>(w,"recordButton")->click();QVERIFY2(controller.recording(),qPrintable(get<QLabel>(w,"runtimeBanner")->text()));QVERIFY(!get<QLineEdit>(w,"recordDirectory")->isEnabled());
        QUdpSocket peer;QVERIFY(peer.bind(QHostAddress::LocalHost,0));QCOMPARE(peer.writeDatagram("actual",6,QHostAddress::LocalHost,controller.localEndpoint().port),qint64(6));QTRY_COMPARE(controller.statistics().rxBytes,std::uint64_t(6));QTRY_VERIFY(controller.statistics().recordedRecords>0);get<QPushButton>(w,"recordButton")->click();QVERIFY(!controller.recording());QVERIFY(get<QLineEdit>(w,"recordDirectory")->isEnabled());QVERIFY(!controller.captures().empty());
        QTRY_VERIFY(!controller.captures().empty() && controller.captures().back().complete);
        const auto capture=controller.captures().back();QVERIFY(QFile::exists(QString::fromUtf8(capture.path)));QVERIFY(capture.complete);QVERIFY(capture.records>=1);QString error;const auto output=data->path()+QStringLiteral("/导出.json");QVERIFY2(exportCapture(QString::fromUtf8(capture.path),output,&error),qPrintable(error));QFile file(output);QVERIFY(file.open(QIODevice::ReadOnly));
        const auto exported=QJsonDocument::fromJson(file.readAll()).object();QVERIFY(exported.value("complete").toBool());bool actualRx=false;for(const auto& value:exported.value("records").toArray()){const auto row=value.toObject();if(row.value("direction").toString()=="RX"){QCOMPARE(QByteArray::fromBase64(row.value("payloadBase64").toString().toLatin1()),QByteArray("actual"));actualRx=true;}}QVERIFY(actualRx);
        get<QPushButton>(w,"capturesNavigation")->click();QCOMPARE(get<QListWidget>(w,"captureList")->count(),int(controller.captures().size()));QVERIFY(get<QLabel>(w,"storageFacts")->text().contains(QStringLiteral("实际可用空间")));
    }
    void captureExportRunsInBackgroundAndCancelsAtomically() {
        SessionController controller;MainWindow w(&controller);w.show();loopbackConfig(w,3);get<QPushButton>(w,"connectButton")->click();QTRY_VERIFY(controller.connected());
        get<QLineEdit>(w,"recordDirectory")->setText(data->path()+"/export-source");QTRY_VERIFY(get<QPushButton>(w,"recordButton")->isEnabled());get<QPushButton>(w,"recordButton")->click();QVERIFY(controller.recording());
        QUdpSocket source;QVERIFY(source.bind(QHostAddress::LocalHost,0));const QByteArray packet(60000,'x');
        for(int i=0;i<128;++i) {QCOMPARE(source.writeDatagram(packet,QHostAddress::LocalHost,controller.localEndpoint().port),qint64(packet.size()));QTRY_VERIFY(controller.statistics().rxBytes>=std::uint64_t(i+1)*std::uint64_t(packet.size()));}
        get<QPushButton>(w,"recordButton")->click();QTRY_VERIFY(!controller.captures().empty()&&controller.captures().back().complete);
        get<QPushButton>(w,"capturesNavigation")->click();get<QListWidget>(w,"captureList")->setCurrentRow(0);
        const auto output=data->path()+"/preserved-output.json";QFile old(output);QVERIFY(old.open(QIODevice::WriteOnly));old.write("KEEP-ORIGINAL");old.close();
        chooseFile(output);get<QPushButton>(w,"exportCapture")->click();QVERIFY(w.property("captureExportActive").toBool());QVERIFY(!get<QPushButton>(w,"exportCapture")->isEnabled());QVERIFY(get<QPushButton>(w,"cancelCaptureExport")->isEnabled());
        get<QPushButton>(w,"workspaceNavigation")->click();get<QPushButton>(w,"cancelCaptureExport")->click();w.activateWindow();QTRY_VERIFY(w.isActiveWindow());QTest::keyClick(&w,Qt::Key_K,Qt::ControlModifier);QTRY_VERIFY(get<QLineEdit>(w,"recordFilter")->hasFocus());
        QTRY_VERIFY(!w.property("captureExportActive").toBool());QVERIFY(get<QLabel>(w,"captureExportStatus")->text().contains(QStringLiteral("已取消")));QVERIFY(old.open(QIODevice::ReadOnly));QCOMPARE(old.readAll(),QByteArray("KEEP-ORIGINAL"));old.close();
        // The same actual file can then finish a second bounded job.
        get<QPushButton>(w,"capturesNavigation")->click();const auto finished=data->path()+"/completed-export.json";chooseFile(finished);get<QPushButton>(w,"exportCapture")->click();QTRY_VERIFY(!w.property("captureExportActive").toBool());QFile exported(finished);QVERIFY(exported.open(QIODevice::ReadOnly));const auto root=QJsonDocument::fromJson(exported.readAll()).object();QVERIFY(root.value("complete").toBool());int rxRecords=0;for(const auto& value:root.value("records").toArray())if(value.toObject().value("direction").toString()=="RX")++rxRecords;QCOMPARE(rxRecords,128);
        const auto closeOutput=data->path()+"/closed-export.json";QFile preserve(closeOutput);QVERIFY(preserve.open(QIODevice::WriteOnly));preserve.write("KEEP-ON-CLOSE");preserve.close();
        {auto closing=std::make_unique<MainWindow>(&controller);closing->show();get<QLineEdit>(*closing,"recordDirectory")->setText(get<QLineEdit>(w,"recordDirectory")->text());get<QPushButton>(*closing,"capturesNavigation")->click();auto* closingCaptures=get<QListWidget>(*closing,"captureList");QVERIFY(closingCaptures->count()>0);closingCaptures->setCurrentRow(0);QVERIFY(QFile::exists(closingCaptures->currentItem()->data(Qt::UserRole).toString()));chooseFile(closeOutput);get<QPushButton>(*closing,"exportCapture")->click();QVERIFY(closing->property("captureExportActive").toBool());closing.reset();}
        QVERIFY(preserve.open(QIODevice::ReadOnly));QCOMPARE(preserve.readAll(),QByteArray("KEEP-ON-CLOSE"));
    }
    void backgroundCompletionHasBoundedSafeTeardown() {
        auto state=std::make_shared<detail::BackgroundCompletion>();std::promise<void> release;const auto ready=release.get_future().share();
        auto worker=std::make_unique<detail::BackgroundWorker>();
        auto entered=std::make_shared<std::atomic<bool>>(false);
        QVERIFY(worker->submit([state,ready,entered]{*entered=true;ready.wait();state->complete();}));
        QTRY_VERIFY_WITH_TIMEOUT(entered->load(),3000);
        QElapsedTimer timer;timer.start();const auto stopped=worker->stop(std::chrono::milliseconds(25));
        worker.reset();const auto waited=timer.elapsed();
        // The detached loop owns state after the GUI owner disappears.
        release.set_value();const auto completed=state->waitFor(std::chrono::seconds(3));
        QVERIFY(!stopped);QVERIFY(waited<500);QVERIFY(completed);
        auto fast=std::make_shared<detail::BackgroundCompletion>();detail::BackgroundWorker normal;
        QVERIFY(normal.submit([fast]{fast->complete();}));QVERIFY(fast->waitFor(std::chrono::seconds(3)));
        QVERIFY(normal.stop(std::chrono::seconds(3)));
    }
    void rawModelBoundsDecoderAndFilters() {
        RecordModel model(nullptr,10000,3);model.append({record(QByteArray::fromHex("e4b8")),record("other",2),record(QByteArray::fromHex("ad"))},false);QCOMPARE(model.textPreview(2),QStringLiteral("中"));QVERIFY(!model.takeStreamText().contains(QChar::ReplacementCharacter));
        model.append({record("a",3),record("b",4)},false);QVERIFY(model.rowCount()<=3);QVERIFY(model.retainedBytes()<=model.byteLimit());QVERIFY(model.omitted()>=2);QVERIFY(model.record(0));
        const auto before=model.omitted();model.append({record(QByteArray(12000,'x'))},false);QCOMPARE(model.omitted(),before+1);QVERIFY(model.retainedBytes()<=10000);
        auto oversizedAllocation=std::make_shared<Bytes>(65536,0);oversizedAllocation->resize(1);auto capacityRecord=record("x");capacityRecord.payload=oversizedAllocation;const auto capacityBefore=model.omitted();model.append({capacityRecord},false);QCOMPARE(model.omitted(),capacityBefore+1);
        RecordModel sampled;sampled.append({record("ok",1,TransportKind::Udp)},true);QCOMPARE(sampled.textPreview(0),QStringLiteral("ok"));
        RecordFilter filter;filter.setSourceModel(&model);filter.setQuery("61",1);QCOMPARE(filter.rowCount(),1);filter.setQuery("6G",1);QCOMPARE(filter.rowCount(),0);filter.setQuery("127.0.0.1",0);QCOMPARE(filter.rowCount(),model.rowCount());filter.setQuery("b",2);QCOMPARE(filter.rowCount(),1);
        RecordModel rowLimited(nullptr,100000,2);rowLimited.append({record("a"),record("b"),record("c"),record("d")},false);QCOMPARE(rowLimited.rowCount(),2);QCOMPARE(rowLimited.omitted(),std::uint64_t(2));
        model.clear();QCOMPARE(model.rowCount(),0);QCOMPARE(model.retainedBytes(),std::size_t(0));
    }
    void profilesCrudAndVersionedUiFiles() {
        SessionController controller;MainWindow w(&controller);w.show();const int original=get<QListWidget>(w,"profileList")->count();
        auto completeProfile=[](const QString& name,int kind){QTimer::singleShot(0,[name,kind]{auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());QVERIFY(dialog);dialog->findChild<QLineEdit*>("profileName")->setText(name);dialog->findChild<QComboBox*>("profileKind")->setCurrentIndex(kind);dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();});};
        completeProfile(QStringLiteral("回环方案"),3);get<QPushButton>(w,"addProfile")->click();QCOMPARE(get<QListWidget>(w,"profileList")->count(),original+1);QVERIFY(!controller.connected());QCOMPARE(get<QLabel>(w,"connectionTransportTag")->text(),QStringLiteral("UDP"));QCOMPARE(get<QComboBox>(w,"localAddress")->currentText(),QStringLiteral("127.0.0.1"));
        completeProfile(QStringLiteral("回环方案编辑"),2);get<QPushButton>(w,"editProfile")->click();QCOMPARE(get<QLabel>(w,"connectionTransportTag")->text(),QStringLiteral("TCP SERVER"));QVERIFY(get<QLabel>(w,"sessionTitle")->text().contains(QStringLiteral("编辑")));QVERIFY(!get<QCheckBox>(w,"sequenceEnabled")->isEnabled());
        const auto output=data->path()+QStringLiteral("/连接方案.json");chooseFile(output);get<QPushButton>(w,"exportProfiles")->click();QVERIFY(QFile::exists(output));QVector<ConnectionConfig> imported;QString error;QVERIFY2(importProfiles(output,&imported,&error),qPrintable(error));QCOMPARE(imported.size(),original+1);
        get<QPushButton>(w,"removeProfile")->click();QCOMPARE(get<QListWidget>(w,"profileList")->count(),original);
        chooseFile(output);get<QPushButton>(w,"importProfiles")->click();QCOMPARE(get<QListWidget>(w,"profileList")->count(),original+1);QVERIFY(!controller.connected());
        const auto bad=data->path()+"/bad-profiles.json";QFile f(bad);QVERIFY(f.open(QIODevice::WriteOnly));f.write("{\"schemaVersion\":999,\"profiles\":[]}");f.close();chooseFile(bad);get<QPushButton>(w,"importProfiles")->click();QCOMPARE(get<QListWidget>(w,"profileList")->count(),original+1);QVERIFY(!get<QLabel>(w,"runtimeBanner")->text().isEmpty());
    }
    void displayedSampleExportReadsOriginalBytes() {
        SessionController controller;MainWindow w(&controller);w.show();loopbackConfig(w,3);get<QPushButton>(w,"connectButton")->click();QTRY_VERIFY(controller.connected());QUdpSocket peer;const auto bytes=QByteArray::fromHex("00e4b8adff");QCOMPARE(peer.writeDatagram(bytes,QHostAddress::LocalHost,controller.localEndpoint().port),qint64(bytes.size()));
        auto* table=get<QTableView>(w,"recordTable");QTRY_VERIFY(receiveRow(table,5)>=0);get<QComboBox>(w,"filterKind")->setCurrentIndex(1);get<QLineEdit>(w,"recordFilter")->setText("00 E4 B8 AD FF");QCOMPARE(table->model()->rowCount(),1);get<QComboBox>(w,"displayFormat")->setCurrentIndex(1);const auto output=data->path()+QStringLiteral("/实际样本.json");chooseFile(output);get<QPushButton>(w,"exportSamples")->click();QVERIFY(w.property("sampleExportActive").toBool());QTRY_VERIFY(!w.property("sampleExportActive").toBool());QFile f(output);QVERIFY(f.open(QIODevice::ReadOnly));const auto root=QJsonDocument::fromJson(f.readAll()).object();QCOMPARE(root.value("scope").toString(),QStringLiteral("retained-filtered-display-samples"));const auto samples=root.value("records").toArray();QCOMPARE(samples.size(),1);QCOMPARE(samples.first().toObject().value("hex").toString(),QStringLiteral("00 E4 B8 AD FF"));QVERIFY(samples.first().toObject().value("text").toString().contains(QStringLiteral("中")));QCOMPARE(samples.first().toObject().value("length").toInt(),5);f.close();
        // Verify TXT / LOG / CSV exports produce decoded text (including GBK)
        get<QLineEdit>(w,"recordFilter")->clear();
        get<QComboBox>(w,"receiveEncoding")->setCurrentText(QStringLiteral("GBK"));
        const QByteArray gbkMsg=QByteArray::fromHex("B4AEBFDAD6D0CEC4"); // "串口中文"
        QCOMPARE(peer.writeDatagram(gbkMsg,QHostAddress::LocalHost,controller.localEndpoint().port),qint64(gbkMsg.size()));
        QTRY_VERIFY(receiveRow(table,gbkMsg.size())>=0);
        const auto txtOut=data->path()+QStringLiteral("/样本日志.txt");
        chooseFile(txtOut);get<QPushButton>(w,"exportSamples")->click();QTRY_VERIFY(!w.property("sampleExportActive").toBool());
        QFile tf(txtOut);QVERIFY(tf.open(QIODevice::ReadOnly));const QString txtContent=QString::fromUtf8(tf.readAll());tf.close();
        QVERIFY(txtContent.contains(QStringLiteral("串口中文")));
        QVERIFY(txtContent.contains(QStringLiteral("[RX]")));
        const auto logOut=data->path()+QStringLiteral("/纯文本流.log");
        chooseFile(logOut);get<QPushButton>(w,"exportSamples")->click();QTRY_VERIFY(!w.property("sampleExportActive").toBool());
        QFile lf(logOut);QVERIFY(lf.open(QIODevice::ReadOnly));const QString logContent=QString::fromUtf8(lf.readAll());lf.close();
        QVERIFY(logContent.contains(QStringLiteral("串口中文")));
        QVERIFY(!logContent.contains(QStringLiteral("[RX]")));
        const auto csvOut=data->path()+QStringLiteral("/样本表格.csv");
        chooseFile(csvOut);get<QPushButton>(w,"exportSamples")->click();QTRY_VERIFY(!w.property("sampleExportActive").toBool());
        QFile cf(csvOut);QVERIFY(cf.open(QIODevice::ReadOnly));const QString csvContent=QString::fromUtf8(cf.readAll());cf.close();
        QVERIFY(csvContent.contains(QStringLiteral("串口中文")));
        QVERIFY(csvContent.contains(QStringLiteral("B4 AE BF DA D6 D0 CE C4")));
    }
    void exactImportedProfileValuesSurviveCloseAndExplicitEdits() {
        ConnectionConfig precise;precise.name="Precise imported budgets";precise.localAddress="127.0.0.1";precise.localPort=0;precise.remotePort=9;
        precise.receiveBufferBytes=12345;precise.sendBufferBytes=23456;precise.sendQueueBytes=512ull*1024*1024;precise.connectTimeoutMs=50;precise.sequenceOffset=100000;
        auto minimum=precise;minimum.name="Schema minimum";minimum.kind=TransportKind::TcpServer;minimum.remotePort=0;minimum.receiveBufferBytes=minimum.sendBufferBytes=minimum.sendQueueBytes=1;minimum.connectTimeoutMs=1;minimum.sequenceOffset=0;
        auto maximum=precise;maximum.name="Schema maximum";maximum.receiveBufferBytes=maximum.sendBufferBytes=maximum.sendQueueBytes=1073741824;maximum.connectTimeoutMs=600000;maximum.sequenceOffset=67108856;
        const QVector<ConnectionConfig> expected{precise,minimum,maximum};const auto imported=data->path()+"/precise-import.json";QString error;QVERIFY2(exportProfiles(imported,expected,&error),qPrintable(error));
        {
            SessionController controller;MainWindow window(&controller);window.show();chooseFile(imported);get<QPushButton>(window,"importProfiles")->click();QCOMPARE(get<QListWidget>(window,"profileList")->count(),3);
            for(int i=0;i<expected.size();++i){
                get<QListWidget>(window,"profileList")->setCurrentRow(i);
                QCOMPARE(std::size_t(get<QSpinBox>(window,"receiveBufferMiB")->value()),expected[i].receiveBufferBytes);QCOMPARE(std::size_t(get<QSpinBox>(window,"sendBufferMiB")->value()),expected[i].sendBufferBytes);QCOMPARE(std::size_t(get<QSpinBox>(window,"sendQueueMiB")->value()),expected[i].sendQueueBytes);QCOMPARE(get<QSpinBox>(window,"connectTimeout")->value(),expected[i].connectTimeoutMs);QCOMPARE(std::size_t(get<QSpinBox>(window,"sequenceOffset")->value()),expected[i].sequenceOffset);QCOMPARE(get<QSpinBox>(window,"remotePort")->value(),int(expected[i].remotePort));
            }
            QCOMPARE(get<QSpinBox>(window,"receiveBufferMiB")->suffix(),QStringLiteral(" B"));QVERIFY(!controller.connected());
        }
        const auto restored=loadProfiles(&error);QVERIFY2(error.isEmpty(),qPrintable(error));QCOMPARE(restored.size(),expected.size());const auto actual=data->path()+"/precise-restored.json";QVERIFY(exportProfiles(actual,restored,&error));QFile before(imported),after(actual);QVERIFY(before.open(QIODevice::ReadOnly));QVERIFY(after.open(QIODevice::ReadOnly));const auto expectedJson=QJsonDocument::fromJson(before.readAll()).object();QCOMPARE(QJsonDocument::fromJson(after.readAll()).object(),expectedJson);before.close();after.close();
        // Restore the saved nonzero selection before opening the form. Its
        // initialization must not apply default editor values to that profile.
        {SessionController controller;MainWindow window(&controller);QCOMPARE(get<QListWidget>(window,"profileList")->currentRow(),2);QCOMPARE(get<QSpinBox>(window,"receiveBufferMiB")->value(),1073741824);}
        QVERIFY(exportProfiles(actual,loadProfiles(&error),&error));QVERIFY(after.open(QIODevice::ReadOnly));QCOMPARE(QJsonDocument::fromJson(after.readAll()).object(),expectedJson);after.close();
        {
            SessionController controller;MainWindow window(&controller);get<QListWidget>(window,"profileList")->setCurrentRow(0);get<QSpinBox>(window,"receiveBufferMiB")->setValue(13579);get<QSpinBox>(window,"sendBufferMiB")->setValue(24681);get<QSpinBox>(window,"sendQueueMiB")->setValue(600*1024*1024+3);get<QSpinBox>(window,"connectTimeout")->setValue(599999);get<QPushButton>(window,"saveProfiles")->click();
            const auto saved=loadProfiles(&error);QVERIFY(error.isEmpty());QCOMPARE(saved[0].receiveBufferBytes,std::size_t(13579));QCOMPARE(saved[0].sendBufferBytes,std::size_t(24681));QCOMPARE(saved[0].sendQueueBytes,std::size_t(600*1024*1024+3));QCOMPARE(saved[0].connectTimeoutMs,599999);QCOMPARE(saved[0].sequenceOffset,precise.sequenceOffset);
        }
        SessionController controller;MainWindow window(&controller);QCOMPARE(get<QSpinBox>(window,"receiveBufferMiB")->value(),13579);QCOMPARE(get<QSpinBox>(window,"connectTimeout")->value(),599999);
    }
    void statisticsResetPreservesDecoderButRealRecordGapResetsIt() {
        SessionController controller;MainWindow window(&controller);window.show();loopbackConfig(window,2);get<QPushButton>(window,"connectButton")->click();QTRY_VERIFY(controller.connected());QTcpSocket peer;peer.connectToHost(QHostAddress::LocalHost,controller.localEndpoint().port);QTRY_COMPARE(peer.state(),QAbstractSocket::ConnectedState);QTRY_COMPARE(controller.clients().size(),std::size_t(1));
        get<QCheckBox>(window,"pauseDisplay")->setChecked(true);QCOMPARE(peer.write("omitted",7),qint64(7));peer.flush();QTRY_COMPARE(controller.statistics().rxBytes,std::uint64_t(7));QTRY_VERIFY(controller.statistics().displayOmitted>0);QTest::qWait(100);get<QCheckBox>(window,"pauseDisplay")->setChecked(false);
        QCOMPARE(peer.write(QByteArray::fromHex("e4b8")),qint64(2));peer.flush();auto* table=get<QTableView>(window,"recordTable");QTRY_VERIFY(receiveRow(table,2)>=0);auto* stream=get<QPlainTextEdit>(window,"normalStreamView");QVERIFY(!stream->toPlainText().contains(QChar::ReplacementCharacter));const int rows=table->model()->rowCount();const auto text=stream->toPlainText();get<QPushButton>(window,"resetStatistics")->click();QCOMPARE(controller.statistics().rxBytes,std::uint64_t(0));QCOMPARE(table->model()->rowCount(),rows);QCOMPARE(stream->toPlainText(),text);
        QCOMPARE(peer.write(QByteArray::fromHex("ad")),qint64(1));peer.flush();QTRY_VERIFY(stream->toPlainText().contains(QStringLiteral("中")));QVERIFY(!stream->toPlainText().contains(QChar::ReplacementCharacter));
        get<QPushButton>(window,"clearDisplay")->click();QCOMPARE(peer.write(QByteArray::fromHex("e4b8")),qint64(2));peer.flush();QTRY_VERIFY(receiveRow(table,2)>=0);
        // Use the controller operation directly: no UI resume handler can hide
        // a missing-record bug by independently resetting decoder state.
        controller.setDisplayPaused(true);const auto rx=controller.statistics().rxBytes;QCOMPARE(peer.write("gap",3),qint64(3));peer.flush();QTRY_COMPARE(controller.statistics().rxBytes,rx+3);QTRY_VERIFY(controller.statistics().displayOmitted>0);controller.resetStatistics();QCOMPARE(controller.statistics().displayOmitted,std::uint64_t(0));controller.setDisplayPaused(false);
        QCOMPARE(peer.write(QByteArray::fromHex("ad")),qint64(1));peer.flush();QTRY_VERIFY(stream->toPlainText().contains(QChar::ReplacementCharacter));QVERIFY(!stream->toPlainText().contains(QStringLiteral("中")));QVERIFY(stream->toPlainText().contains(QStringLiteral("显示记录不连续")));
        QCOMPARE(peer.write(QStringLiteral("中").toUtf8()),qint64(3));peer.flush();QTRY_VERIFY(stream->toPlainText().contains(QStringLiteral("中")));
    }
    void selectingLiveServerClientRefreshesDisconnectImmediately() {
        SessionController controller;MainWindow window(&controller);window.show();loopbackConfig(window,2);get<QPushButton>(window,"connectButton")->click();QTRY_VERIFY(controller.connected());QTcpSocket first,second;first.connectToHost(QHostAddress::LocalHost,controller.localEndpoint().port);second.connectToHost(QHostAddress::LocalHost,controller.localEndpoint().port);QTRY_COMPARE(first.state(),QAbstractSocket::ConnectedState);QTRY_COMPARE(second.state(),QAbstractSocket::ConnectedState);QTRY_COMPARE(controller.clients().size(),std::size_t(2));auto* targets=get<QComboBox>(window,"serverClientTarget");QTRY_COMPARE(targets->count(),3);auto* disconnect=get<QPushButton>(window,"disconnectClient");QVERIFY(!disconnect->isEnabled());std::uint64_t firstId=0,secondId=0;for(const auto& client:controller.clients()){if(client.peer.port==first.localPort())firstId=client.id;if(client.peer.port==second.localPort())secondId=client.id;}QVERIFY(firstId&&secondId);
        targets->setCurrentIndex(targets->findData(QVariant::fromValue(qulonglong(firstId))));QVERIFY(disconnect->isEnabled());disconnect->click();QTRY_COMPARE(first.state(),QAbstractSocket::UnconnectedState);QTRY_COMPARE(controller.clients().size(),std::size_t(1));QCOMPARE(second.state(),QAbstractSocket::ConnectedState);QTRY_COMPARE(targets->currentData().toULongLong(),qulonglong(0));QVERIFY(!disconnect->isEnabled());
        targets->setCurrentIndex(targets->findData(QVariant::fromValue(qulonglong(secondId))));QVERIFY(disconnect->isEnabled());second.disconnectFromHost();QTRY_COMPARE(controller.clients().size(),std::size_t(0));QTRY_COMPARE(targets->currentData().toULongLong(),qulonglong(0));QVERIFY(!disconnect->isEnabled());
    }
    void sequenceUdpProfileTransportEditPersistsAndRestarts() {
        ConnectionConfig original;original.name="UDP sequence profile";original.localAddress="127.0.0.1";original.localPort=0;original.remotePort=9;original.sequenceAnalysis=true;original.sequenceOffset=100000;original.sequenceWindow=4096;original.sequenceBigEndian=false;original.receiveBufferBytes=12345;original.sendBufferBytes=23456;original.sendQueueBytes=512ull*1024*1024;original.connectTimeoutMs=50;QString error;QVERIFY(saveProfiles({original},&error));
        {
            SessionController controller;MainWindow window(&controller);window.show();QVERIFY(get<QCheckBox>(window,"sequenceEnabled")->isChecked());QTimer::singleShot(0,[]{auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());QVERIFY(dialog);dialog->findChild<QComboBox*>("profileKind")->setCurrentIndex(int(TransportKind::TcpServer));dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();});get<QPushButton>(window,"editProfile")->click();
            const auto saved=loadProfiles(&error);QVERIFY2(error.isEmpty(),qPrintable(error));QCOMPARE(saved.size(),1);QCOMPARE(saved[0].kind,TransportKind::TcpServer);QVERIFY(!saved[0].sequenceAnalysis);QCOMPARE(saved[0].receiveBufferBytes,original.receiveBufferBytes);QCOMPARE(saved[0].sendBufferBytes,original.sendBufferBytes);QCOMPARE(saved[0].sendQueueBytes,original.sendQueueBytes);QCOMPARE(saved[0].connectTimeoutMs,original.connectTimeoutMs);QCOMPARE(saved[0].sequenceOffset,original.sequenceOffset);QCOMPARE(saved[0].sequenceWindow,original.sequenceWindow);QCOMPARE(saved[0].sequenceBigEndian,original.sequenceBigEndian);QVERIFY(get<QLabel>(window,"runtimeBanner")->text().isEmpty());
        }
        SessionController controller;MainWindow window(&controller);QCOMPARE(get<QLabel>(window,"connectionTransportTag")->text(),QStringLiteral("TCP SERVER"));QVERIFY(!get<QCheckBox>(window,"sequenceEnabled")->isChecked());QVERIFY(!get<QCheckBox>(window,"sequenceEnabled")->isEnabled());QCOMPARE(get<QSpinBox>(window,"receiveBufferMiB")->value(),12345);QVERIFY(!controller.connected());
    }
    void profileActivationClearsAllScopedStateAcrossCrud() {
        ConnectionConfig first;first.name="UDP sequence";first.localAddress="127.0.0.1";first.localPort=0;first.remotePort=9;first.sequenceAnalysis=true;first.sequenceWindow=1;
        auto second=first;second.name="UDP other";second.sequenceAnalysis=false;QString error;QVERIFY(saveProfiles({first,second},&error));const auto imported=data->path()+"/activation-import.json";QVERIFY(exportProfiles(imported,{first,second},&error));
        SessionController controller;MainWindow w(&controller);w.show();QUdpSocket peer;QVERIFY(peer.bind(QHostAddress::LocalHost,0));
        auto seed=[&]{get<QPushButton>(w,"connectButton")->click();QTRY_VERIFY(controller.connected());const auto port=controller.localEndpoint().port;const auto a=QByteArray::fromHex("0000000000000064"),b=QByteArray::fromHex("0000000000000066");QCOMPARE(peer.writeDatagram(a,QHostAddress::LocalHost,port),qint64(8));QCOMPARE(peer.writeDatagram(b,QHostAddress::LocalHost,port),qint64(8));QTRY_COMPARE(controller.statistics().rxBytes,std::uint64_t(16));auto* table=get<QTableView>(w,"recordTable");QTRY_VERIFY(receiveRow(table,8)>=0);table->setCurrentIndex(table->model()->index(receiveRow(table,8),0));QVERIFY(get<QPushButton>(w,"copyInspectorBytes")->isEnabled());QVERIFY(!controller.send(QByteArray(65508,'x')));QVERIFY(!get<QLabel>(w,"runtimeBanner")->text().isEmpty());};
        auto scoped=[&](TransportKind kind,bool analysis){QVERIFY(!controller.connected());QVERIFY(!controller.connecting());QVERIFY(!controller.periodicActive());QVERIFY(!controller.recording());QCOMPARE(controller.config().kind,kind);QCOMPARE(controller.statistics().sequenceEnabled,analysis);QCOMPARE(controller.statistics().rxBytes,std::uint64_t(0));QCOMPARE(controller.statistics().sequenceMissing,std::uint64_t(0));QVERIFY(controller.lastError().isEmpty());QVERIFY(get<QLabel>(w,"runtimeBanner")->text().isEmpty());QVERIFY(!get<QLabel>(w,"runtimeBanner")->isVisible());QCOMPARE(get<QTableView>(w,"recordTable")->model()->rowCount(),0);QVERIFY(get<QPlainTextEdit>(w,"byteInspector")->toPlainText().isEmpty());QVERIFY(get<QPlainTextEdit>(w,"byteAscii")->toPlainText().isEmpty());QVERIFY(!get<QPushButton>(w,"copyInspectorBytes")->isEnabled());QVERIFY(!get<QPushButton>(w,"copyRecord")->isEnabled());};
        seed();QTRY_COMPARE(controller.statistics().sequenceMissing,std::uint64_t(1));QCOMPARE(controller.statistics().sequenceExpected,std::uint64_t(2));QTRY_VERIFY(get<QLabel>(w,"diagnosticsSummary")->text().contains("50.0000%"));QTRY_VERIFY(get<QLabel>(w,"sequenceMetric")->toolTip().contains(QStringLiteral("分母")));QVERIFY(get<QLabel>(w,"diagnosticsSummary")->text().contains(QStringLiteral("序号缺失率")));
        get<QListWidget>(w,"profileList")->setCurrentRow(1);QVERIFY(controller.connected());QCOMPARE(controller.statistics().rxBytes,std::uint64_t(16));QCOMPARE(get<QTableView>(w,"recordTable")->model()->rowCount(),0);QVERIFY(get<QPlainTextEdit>(w,"byteAscii")->toPlainText().isEmpty());QVERIFY(!get<QLabel>(w,"runtimeBanner")->isVisible());
        seed();QTimer::singleShot(0,[]{auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());QVERIFY(dialog);dialog->findChild<QComboBox*>("profileKind")->setCurrentIndex(2);dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();});get<QPushButton>(w,"editProfile")->click();scoped(TransportKind::TcpServer,false);
        get<QListWidget>(w,"profileList")->setCurrentRow(0);seed();get<QPushButton>(w,"removeProfile")->click();scoped(TransportKind::TcpServer,false);
        chooseFile(imported);get<QPushButton>(w,"importProfiles")->click();scoped(TransportKind::Udp,true);
        seed();get<QSpinBox>(w,"remotePort")->setValue(34567);QTimer::singleShot(0,[]{auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());QVERIFY(dialog);dialog->findChild<QLineEdit*>("profileName")->setText(QStringLiteral("新 UDP"));dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();});get<QPushButton>(w,"addProfile")->click();QVERIFY(controller.connected());QCOMPARE(get<QTableView>(w,"recordTable")->model()->rowCount(),0);get<QListWidget>(w,"profileList")->setCurrentRow(0);QCOMPARE(get<QSpinBox>(w,"remotePort")->value(),34567);QCOMPARE(loadProfiles()[0].remotePort,std::uint16_t(34567));
        chooseFile(imported);get<QPushButton>(w,"importProfiles")->click();scoped(TransportKind::Udp,true);
    }
    void inspectorClearsOnFilterResetRemovalAndDeselection() {
        SessionController controller;MainWindow w(&controller);w.show();auto* table=get<QTableView>(w,"recordTable");auto* proxy=dynamic_cast<RecordFilter*>(table->model());QVERIFY(proxy);auto* model=dynamic_cast<RecordModel*>(proxy->sourceModel());QVERIFY(model);
        auto select=[&]{table->setCurrentIndex(proxy->index(0,0));QVERIFY(get<QPushButton>(w,"copyRecord")->isEnabled());QVERIFY(!get<QPlainTextEdit>(w,"byteInspector")->toPlainText().isEmpty());};
        auto empty=[&]{QVERIFY(get<QPlainTextEdit>(w,"byteInspector")->toPlainText().isEmpty());QVERIFY(get<QPlainTextEdit>(w,"byteOffsets")->toPlainText().isEmpty());QVERIFY(get<QPlainTextEdit>(w,"byteAscii")->toPlainText().isEmpty());QVERIFY(!get<QPushButton>(w,"copyRecord")->isEnabled());QVERIFY(!get<QPushButton>(w,"copyInspectorBytes")->isEnabled());};
        model->append({record("actual")},false);select();get<QLineEdit>(w,"recordFilter")->setText("no-such-peer");QCOMPARE(proxy->rowCount(),0);empty();get<QLineEdit>(w,"recordFilter")->clear();select();table->clearSelection();empty();select();model->clear();empty();
        model->append({record("old")},false);select();std::vector<DataRecord> incoming;for(int i=0;i<5200;++i)incoming.push_back(record("new",std::uint64_t(i+2)));model->append(incoming,false);QVERIFY(model->omitted()>0);empty();table->setCurrentIndex(proxy->index(0,0));QVERIFY(get<QPushButton>(w,"copyRecord")->isEnabled());get<QPushButton>(w,"clearDisplay")->click();empty();
    }
    void continuousPeriodicSurvivesBrowsingAndStopsOnReplacement() {
        QUdpSocket sink;QVERIFY(sink.bind(QHostAddress::LocalHost,0));SessionController controller;MainWindow w(&controller);w.show();loopbackConfig(w,3);get<QSpinBox>(w,"remotePort")->setValue(sink.localPort());get<QPushButton>(w,"connectButton")->click();QTRY_VERIFY(controller.connected());get<QPlainTextEdit>(w,"sendInput")->setPlainText("AA55");get<QCheckBox>(w,"periodicEnabled")->setChecked(true);get<QSpinBox>(w,"periodicInterval")->setValue(10);auto* count=get<QSpinBox>(w,"periodicCount");count->setValue(0);QCOMPARE(count->text(),QStringLiteral("持续"));QVERIFY(count->width()>=count->fontMetrics().horizontalAdvance(QStringLiteral("1000000 次"))+18);
        auto start=[&]{QTRY_VERIFY(get<QPushButton>(w,"sendButton")->isEnabled());get<QPushButton>(w,"sendButton")->click();QVERIFY(controller.periodicActive());QTRY_VERIFY(controller.periodicSent()>=3);QVERIFY(!count->isEnabled());};start();get<QPushButton>(w,"sendButton")->click();QVERIFY(!controller.periodicActive());QTest::qWait(50);const auto stopped=controller.statistics().txBytes;QTest::qWait(70);QCOMPARE(controller.statistics().txBytes,stopped);
        start();get<QPushButton>(w,"connectButton")->click();QVERIFY(!controller.periodicActive());QVERIFY(!controller.connected());get<QPushButton>(w,"connectButton")->click();QTRY_VERIFY(controller.connected());start();get<QListWidget>(w,"profileList")->setCurrentRow(1);QVERIFY(controller.periodicActive());QVERIFY(controller.connected());const auto sent=controller.periodicSent();QTRY_VERIFY(controller.periodicSent()>sent);get<QPushButton>(w,"connectButton")->click();QVERIFY(!controller.periodicActive());QVERIFY(!controller.connected());QCOMPARE(controller.statistics().txBytes,std::uint64_t(0));
    }
    void allPreferencesRestoreWithoutStartingWork() {
        {SessionController controller;MainWindow w(&controller);w.show();loopbackConfig(w,3);get<QCheckBox>(w,"autoScroll")->setChecked(false);get<QComboBox>(w,"displayFormat")->setCurrentIndex(1);get<QCheckBox>(w,"highSpeedMode")->setChecked(true);get<QSpinBox>(w,"recordQueueMiB")->setValue(77);get<QSpinBox>(w,"periodicInterval")->setValue(333);get<QSpinBox>(w,"periodicCount")->setValue(17);get<QCheckBox>(w,"periodicEnabled")->setChecked(true);get<QLineEdit>(w,"recordDirectory")->setText(data->path()+"/preferences-capture");get<QPushButton>(w,"connectButton")->click();QTRY_VERIFY(controller.connected());QTRY_VERIFY(get<QPushButton>(w,"recordButton")->isEnabled());get<QPushButton>(w,"recordButton")->click();QVERIFY(controller.recording());get<QPlainTextEdit>(w,"sendInput")->setPlainText("AA");get<QPushButton>(w,"sendButton")->click();QVERIFY(controller.periodicActive());}
        SessionController restored;MainWindow w(&restored);QVERIFY(!restored.connected());QVERIFY(!restored.connecting());QVERIFY(!restored.periodicActive());QVERIFY(!restored.recording());QVERIFY(!get<QCheckBox>(w,"periodicEnabled")->isChecked());QVERIFY(!get<QCheckBox>(w,"autoScroll")->isChecked());QCOMPARE(get<QComboBox>(w,"displayFormat")->currentIndex(),1);QVERIFY(restored.highSpeed());QCOMPARE(get<QSpinBox>(w,"recordQueueMiB")->value(),77);QCOMPARE(get<QSpinBox>(w,"periodicInterval")->value(),333);QCOMPARE(get<QSpinBox>(w,"periodicCount")->value(),17);
    }
    void captureRefreshSeesExternalFilesPreservesSelectionAndDeletes() {
        SessionController controller;MainWindow w(&controller);w.show();loopbackConfig(w,3);const auto directory=data->path()+"/refresh-captures";get<QLineEdit>(w,"recordDirectory")->setText(directory);get<QPushButton>(w,"connectButton")->click();QTRY_VERIFY(controller.connected());QTRY_VERIFY(get<QPushButton>(w,"recordButton")->isEnabled());get<QPushButton>(w,"recordButton")->click();QVERIFY(controller.recording());QUdpSocket peer;QCOMPARE(peer.writeDatagram("data",4,QHostAddress::LocalHost,controller.localEndpoint().port),qint64(4));QTRY_COMPARE(controller.statistics().rxBytes,std::uint64_t(4));get<QPushButton>(w,"recordButton")->click();QTRY_VERIFY(!controller.captures().empty()&&controller.captures().back().complete);const auto original=QString::fromUtf8(controller.captures().back().path);const auto extra=directory+"/external.pbc";QVERIFY(QFile::copy(original,extra));QVERIFY(QFile::copy(original+".meta.json",extra+".meta.json"));
        get<QPushButton>(w,"capturesNavigation")->click();auto* list=get<QListWidget>(w,"captureList");QTRY_COMPARE(list->count(),2);int originalRow=-1;for(int i=0;i<list->count();++i)if(list->item(i)->data(Qt::UserRole).toString()==original)originalRow=i;QVERIFY(originalRow>=0);list->setCurrentRow(originalRow);QVERIFY(list->currentItem()->text().contains("UDP"));QVERIFY(list->currentItem()->text().contains(QStringLiteral("记录 / 索引")));QVERIFY(list->currentItem()->text().contains(QDateTime::currentDateTime().toString("yyyy-MM-dd")));get<QPushButton>(w,"refreshCaptures")->click();QTest::qWait(100);QCOMPARE(list->currentItem()->data(Qt::UserRole).toString(),original);
        QFile invalidMetadata(extra+".meta.json");QVERIFY(invalidMetadata.open(QIODevice::WriteOnly));invalidMetadata.write("{\"schemaVersion\":1,\"complete\":true,\"startedUs\":\"1\",\"durationUs\":\"99000000\",\"bytes\":\"999\",\"records\":\"999\",\"error\":\"\",\"transportSummary\":123}");invalidMetadata.close();get<QPushButton>(w,"refreshCaptures")->click();QTRY_VERIFY([&]{for(int i=0;i<list->count();++i)if(list->item(i)->data(Qt::UserRole).toString()==extra)return list->item(i)->text().contains(QStringLiteral("时长未知"))&&list->item(i)->text().contains(QStringLiteral("通信类型未知"));return false;}());QCOMPARE(list->currentItem()->data(Qt::UserRole).toString(),original);
        QVERIFY(QFile::remove(extra));QVERIFY(QFile::remove(extra+".meta.json"));get<QPushButton>(w,"refreshCaptures")->click();QTRY_COMPARE(list->count(),1);QCOMPARE(list->currentItem()->data(Qt::UserRole).toString(),original);
        const auto output=data->path()+"/row-capture.json";chooseFile(output);get<QPushButton>(w,"captureRowExport0")->click();QVERIFY(w.property("captureExportActive").toBool());QTRY_VERIFY(!w.property("captureExportActive").toBool());QVERIFY(QFile::exists(output));
        QTimer::singleShot(0,[]{auto* dialog=qobject_cast<QMessageBox*>(QApplication::activeModalWidget());QVERIFY(dialog);for(auto* b:dialog->buttons())if(b->text()==QStringLiteral("删除")){b->click();return;}QFAIL("Missing Chinese delete action");});get<QPushButton>(w,"captureRowDelete0")->click();QVERIFY(w.property("captureDeleteActive").toBool());QTRY_VERIFY(!w.property("captureDeleteActive").toBool());QTRY_COMPARE(list->count(),0);QVERIFY(!QFile::exists(original));QVERIFY(!QFile::exists(original+".meta.json"));
    }
    void commandPeriodicCrudRowsChipsAndLocalizedDialogs() {
        SessionController controller;MainWindow w(&controller);w.show();get<QPushButton>(w,"commandsNavigation")->click();
        QTimer::singleShot(0,[]{auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());QVERIFY(dialog);dialog->findChild<QLineEdit*>("commandName")->setText(QStringLiteral("周期状态"));dialog->findChild<QPlainTextEdit*>("commandInput")->setPlainText("AA55");QVERIFY(!dialog->findChild<QComboBox*>("commandEncoding")->isVisible());QCOMPARE(dialog->findChild<QComboBox*>("commandEol")->currentText(),QStringLiteral("无"));dialog->findChild<QCheckBox*>("commandPeriodic")->setChecked(true);dialog->findChild<QSpinBox*>("commandInterval")->setValue(333);dialog->findChild<QSpinBox*>("commandCount")->setValue(0);auto* buttons=dialog->findChild<QDialogButtonBox*>();QCOMPARE(buttons->button(QDialogButtonBox::Save)->text(),QStringLiteral("保存命令"));QCOMPARE(buttons->button(QDialogButtonBox::Cancel)->text(),QStringLiteral("取消"));buttons->button(QDialogButtonBox::Save)->click();});get<QPushButton>(w,"addCommand")->click();const auto saved=loadCommands();QCOMPARE(saved.size(),1);QVERIFY(saved[0].periodic);QCOMPARE(saved[0].intervalMs,333);QCOMPARE(saved[0].count,0);QCOMPARE(saved[0].eol,QStringLiteral("none"));
        get<QPushButton>(w,"commandRowLoad0")->click();QVERIFY(get<QCheckBox>(w,"periodicEnabled")->isChecked());QCOMPARE(get<QSpinBox>(w,"periodicInterval")->value(),333);QCOMPARE(get<QSpinBox>(w,"periodicCount")->value(),0);QVERIFY(!controller.periodicActive());QVERIFY(!controller.connected());get<QSpinBox>(w,"periodicCount")->setValue(5);get<QPushButton>(w,"quickCommandChip0")->click();QCOMPARE(get<QSpinBox>(w,"periodicCount")->value(),0);
        get<QPushButton>(w,"commandsNavigation")->click();const auto output=data->path()+"/one-command.json";chooseFile(output);get<QPushButton>(w,"commandRowExport0")->click();QVector<Command> imported;QString error;QVERIFY(importCommands(output,&imported,&error));QVERIFY(imported[0].periodic);QCOMPARE(imported[0].count,0);get<QPushButton>(w,"commandRowDelete0")->click();QVERIFY(loadCommands().isEmpty());QVERIFY(!w.findChild<QPushButton*>("quickCommandChip0"));chooseFile(output);get<QPushButton>(w,"importCommands")->click();QCOMPARE(loadCommands().first().intervalMs,333);
        QTimer::singleShot(0,[]{auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());QVERIFY(dialog);dialog->findChild<QSpinBox*>("commandCount")->setValue(17);dialog->findChild<QComboBox*>("commandFormat")->setCurrentIndex(1);QVERIFY(dialog->findChild<QComboBox*>("commandEncoding")->isVisible());dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();});get<QPushButton>(w,"commandRowEdit0")->click();QCOMPARE(loadCommands().first().count,17);QVERIFY(!loadCommands().first().hex);QVERIFY(get<QLabel>(w,"txRate")->text().startsWith("TX "));QVERIFY(get<QLabel>(w,"diagnosticsSummary")->text().contains(QStringLiteral("UDP 接收截断：0")));
    }
    void txRateAndIndependentTruncationMetricFollowRealStatistics() {
        QUdpSocket sink;QVERIFY(sink.bind(QHostAddress::LocalHost,0));SessionController controller;MainWindow w(&controller);w.show();loopbackConfig(w,3);get<QSpinBox>(w,"remotePort")->setValue(sink.localPort());get<QPushButton>(w,"connectButton")->click();QTRY_VERIFY(controller.connected());QTRY_VERIFY(get<QPushButton>(w,"sendButton")->isEnabled());const QByteArray payload(50000,'x');bool accepted=false;QTRY_VERIFY2(accepted||(accepted=controller.send(payload)),qPrintable(controller.lastError()));QTRY_VERIFY(sink.hasPendingDatagrams());QByteArray received(int(sink.pendingDatagramSize()),'\0');QCOMPARE(sink.readDatagram(received.data(),received.size()),qint64(payload.size()));QCOMPARE(received,payload);QTRY_COMPARE(controller.statistics().txBytes,std::uint64_t(50000));QVERIFY(controller.startPeriodic(payload,10,0));QTRY_VERIFY(!get<QLabel>(w,"txRate")->text().contains("TX 0.000 MB/s"));controller.stopPeriodic();
        // Inject at the existing production callback seam: this validates UI
        // observability, without claiming a physically truncated UDP receive.
        TransportEvent truncated;truncated.kind=EventKind::ReceiveTruncated;truncated.message="Controlled UI test receive truncation";truncated.peer={"127.0.0.1",sink.localPort()};detailSessionTestAccess::event(controller,truncated,detailSessionTestAccess::generation(controller));QCOMPARE(controller.statistics().receiveTruncatedDatagrams,std::uint64_t(1));QCOMPARE(controller.statistics().applicationDroppedRecords,std::uint64_t(0));QTRY_COMPARE(get<QLabel>(w,"diagnosticValue3")->text(),QStringLiteral("1 数据报"));QVERIFY(get<QLabel>(w,"diagnosticValue4")->text().startsWith(QStringLiteral("0 条")));QVERIFY(get<QLabel>(w,"diagnosticsSummary")->text().contains(QStringLiteral("UDP 接收截断：1")));get<QListWidget>(w,"profileList")->setCurrentRow(1);QCOMPARE(controller.statistics().receiveTruncatedDatagrams,std::uint64_t(1));QTRY_COMPARE(get<QLabel>(w,"diagnosticValue3")->text(),QStringLiteral("0 数据报"));get<QListWidget>(w,"profileList")->setCurrentRow(3);QTRY_COMPARE(get<QLabel>(w,"diagnosticValue3")->text(),QStringLiteral("1 数据报"));
    }
    void importedCommandPeriodicValuesPreserveFullSchemaRange() {
        Command minimum;minimum.name="minimum";minimum.input="AA";minimum.periodic=true;minimum.intervalMs=1;minimum.count=0;auto maximum=minimum;maximum.name="maximum";maximum.intervalMs=86400000;maximum.count=1000000;const QVector<Command> expected{minimum,maximum};QString error;const auto input=data->path()+"/command-range-import.json";QVERIFY(exportCommands(input,expected,&error));
        SessionController controller;MainWindow w(&controller);w.show();get<QPushButton>(w,"commandsNavigation")->click();chooseFile(input);get<QPushButton>(w,"importCommands")->click();
        for(int i=0;i<expected.size();++i){get<QPushButton>(w,("commandRowLoad"+QByteArray::number(i)).constData())->click();QCOMPARE(get<QSpinBox>(w,"periodicInterval")->value(),expected[i].intervalMs);QCOMPARE(get<QSpinBox>(w,"periodicCount")->value(),expected[i].count);QVERIFY(get<QSpinBox>(w,"periodicInterval")->toolTip().contains(QString::number(expected[i].intervalMs)));QVERIFY(get<QSpinBox>(w,"periodicInterval")->width()>=get<QSpinBox>(w,"periodicInterval")->fontMetrics().horizontalAdvance(get<QSpinBox>(w,"periodicInterval")->text())+18);QVERIFY(!controller.periodicActive());get<QPushButton>(w,"commandsNavigation")->click();
            QTimer::singleShot(0,[&,i]{auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());QVERIFY(dialog);QCOMPARE(dialog->findChild<QSpinBox*>("commandInterval")->value(),expected[i].intervalMs);QCOMPARE(dialog->findChild<QSpinBox*>("commandCount")->value(),expected[i].count);dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();});get<QPushButton>(w,("commandRowEdit"+QByteArray::number(i)).constData())->click();QCOMPARE(loadCommands()[i].intervalMs,expected[i].intervalMs);QCOMPARE(loadCommands()[i].count,expected[i].count);
        }
        const auto output=data->path()+"/command-range-output.json";chooseFile(output);get<QPushButton>(w,"exportCommands")->click();QFile before(input),after(output);QVERIFY(before.open(QIODevice::ReadOnly));QVERIFY(after.open(QIODevice::ReadOnly));QCOMPARE(QJsonDocument::fromJson(after.readAll()),QJsonDocument::fromJson(before.readAll()));
    }
    void sampleExportCancellationImmutableSnapshotAndClose() {
        SessionController controller;MainWindow w(&controller);w.show();auto* table=get<QTableView>(w,"recordTable");auto* proxy=dynamic_cast<RecordFilter*>(table->model());auto* model=dynamic_cast<RecordModel*>(proxy->sourceModel());const QByteArray bytes(4*1024*1024,'A');model->append({record(bytes)},false);
        const auto output=data->path()+"/sample-cancel.json";QFile file(output);QVERIFY(file.open(QIODevice::WriteOnly));file.write("KEEP");file.close();chooseFile(output);get<QPushButton>(w,"exportSamples")->click();QVERIFY(w.property("sampleExportActive").toBool());QVERIFY(!get<QPushButton>(w,"exportSamples")->isEnabled());get<QPushButton>(w,"cancelSampleExport")->click();QTRY_VERIFY(!w.property("sampleExportActive").toBool());QVERIFY(file.open(QIODevice::ReadOnly));QCOMPARE(file.readAll(),QByteArray("KEEP"));file.close();
        chooseFile(output);get<QPushButton>(w,"exportSamples")->click();model->clear();QCOMPARE(proxy->rowCount(),0);QTRY_VERIFY(!w.property("sampleExportActive").toBool());QVERIFY(file.open(QIODevice::ReadOnly));const auto root=QJsonDocument::fromJson(file.readAll()).object();QCOMPARE(root["records"].toArray().size(),1);QCOMPARE(root["records"].toArray()[0].toObject()["length"].toInt(),bytes.size());QVERIFY(root["records"].toArray()[0].toObject()["hex"].toString().startsWith("41 41"));file.close();
        QVERIFY(file.open(QIODevice::WriteOnly));file.write("KEEP-ON-CLOSE");file.close();{auto closing=std::make_unique<MainWindow>(&controller);auto* p=dynamic_cast<RecordFilter*>(get<QTableView>(*closing,"recordTable")->model());dynamic_cast<RecordModel*>(p->sourceModel())->append({record(bytes)},false);chooseFile(output);get<QPushButton>(*closing,"exportSamples")->click();QElapsedTimer elapsed;elapsed.start();closing.reset();QVERIFY(elapsed.elapsed()<3500);}QVERIFY(file.open(QIODevice::ReadOnly));QCOMPARE(file.readAll(),QByteArray("KEEP-ON-CLOSE"));
        get<QLineEdit>(w,"recordDirectory")->setText(data->path()+"/first/nested");get<QLineEdit>(w,"recordDirectory")->setText(data->path()+"/latest/nested");QTRY_VERIFY(!w.property("storageQueryActive").toBool());QVERIFY(get<QLabel>(w,"storageFacts")->text().contains(QStringLiteral("实际可用空间")));
    }
    void backgroundWorkerBoundsQueueAndNeverWaitsForPublishedTask() {
        struct Shared {
            std::promise<void> release;
            std::atomic<bool> published{false};
            std::atomic<int> queuedRan{0};
        };
        auto state=std::make_shared<Shared>();
        auto gate=state->release.get_future().share();
        detail::BackgroundWorker worker;
        QVERIFY(worker.submit([state,gate]{state->published=true;gate.wait();}));
        QTRY_VERIFY_WITH_TIMEOUT(state->published.load(),3000);
        // Result publication is deliberately followed by a stalled task. A GUI
        // consumer may accept one next query, but must neither join nor grow a queue.
        bool second=worker.submit([state]{++state->queuedRan;});
        bool third=worker.submit([]{});
        QElapsedTimer shutdown;shutdown.start();
        const bool exited=worker.stop(std::chrono::milliseconds(20));
        const auto waited=shutdown.elapsed();
        state->release.set_value(); // Release before assertions so failures cannot leave a task blocked.
        QVERIFY(second);QVERIFY(!third);QVERIFY(!exited);QVERIFY(waited<250);
        QVERIFY(worker.stop(std::chrono::seconds(3)));QCOMPARE(state->queuedRan.load(),0);
        QVERIFY(!worker.submit([]{}));
    }
    void unselectedInspectorDoesNotRebuildEmptyDocumentsOnEveryEviction() {
        SessionController controller;MainWindow w(&controller);w.show();
        auto* table=get<QTableView>(w,"recordTable");
        auto* proxy=dynamic_cast<RecordFilter*>(table->model());
        auto* model=dynamic_cast<RecordModel*>(proxy->sourceModel());
        auto* hex=get<QPlainTextEdit>(w,"byteInspector");
        auto* text=get<QPlainTextEdit>(w,"byteUtf8");
        QSignalSpy hexChanges(hex->document(),&QTextDocument::contentsChanged);
        QSignalSpy textChanges(text->document(),&QTextDocument::contentsChanged);
        std::vector<DataRecord> incoming;
        for(int i=0;i<6000;++i)incoming.push_back(record(QByteArray(1024,'a'),i+1));
        model->append(incoming,true);
        for(int i=0;i<10;++i)model->append({record(QByteArray(1024,'b'),i+7000)},true);
        QVERIFY(model->omitted()>0);QCOMPARE(hexChanges.count(),0);QCOMPARE(textChanges.count(),0);
        table->setCurrentIndex(proxy->index(proxy->rowCount()-1,0));QVERIFY(!hex->toPlainText().isEmpty());
        const auto selectedHex=hex->toPlainText();const auto selectedText=text->toPlainText();
        hexChanges.clear();textChanges.clear();
        for(int i=0;i<10;++i)model->append({record(QByteArray(1024,'c'),i+9000)},true);
        QCOMPARE(hex->toPlainText(),selectedHex);QCOMPARE(text->toPlainText(),selectedText);
        QCOMPARE(hexChanges.count(),0);QCOMPARE(textChanges.count(),0);
        table->clearSelection();QVERIFY(hex->toPlainText().isEmpty());QVERIFY(text->toPlainText().isEmpty());
    }
    void nativeAuditScreenshotsAndLayout() {
        if(qEnvironmentVariable("PORTBRIDGE_UI_SCREENSHOT_DIR").isEmpty())return;
        Command command;command.name=QStringLiteral("读取状态");command.input="AA 55 01";command.periodic=true;command.intervalMs=333;command.count=0;QString error;QVERIFY(saveCommands({command},&error));
        QUdpSocket peer;QVERIFY(peer.bind(QHostAddress::LocalHost,0));SessionController controller;MainWindow w(&controller);w.show();QTest::qWait(25);w.resize(1440,1000);QTest::qWait(25);QCOMPARE(w.size(),QSize(1440,1000));loopbackConfig(w,3);get<QSpinBox>(w,"remotePort")->setValue(peer.localPort());get<QPushButton>(w,"connectButton")->click();QTRY_VERIFY(controller.connected());const QByteArray bytes=QByteArray::fromHex("AA550102000005C06F7C8996A3B0BDCAD7E4F1FE0B1825323F4C596673808D9AA7B4")+QByteArray(1440,'A');QCOMPARE(peer.writeDatagram(bytes,QHostAddress::LocalHost,controller.localEndpoint().port),qint64(bytes.size()));auto* table=get<QTableView>(w,"recordTable");QTRY_VERIFY(receiveRow(table,bytes.size())>=0);table->setCurrentIndex(table->model()->index(receiveRow(table,bytes.size()),0));get<QPlainTextEdit>(w,"sendInput")->setPlainText("AA 55 01 00 00 00 01 FE");get<QSpinBox>(w,"periodicCount")->setValue(0);screenshot(w,"audit-native-udp.png");
        get<QTabWidget>(w,"inspectorTabs")->setCurrentIndex(1);get<QLineEdit>(w,"recordDirectory")->setText(data->path()+"/native-capture");QTRY_VERIFY(!w.property("storageQueryActive").toBool());screenshot(w,"audit-native-capture-settings.png");get<QPushButton>(w,"recordButton")->click();QVERIFY(controller.recording());QCOMPARE(peer.writeDatagram("recorded",8,QHostAddress::LocalHost,controller.localEndpoint().port),qint64(8));QTRY_VERIFY(controller.statistics().recordedBytes>=8);screenshot(w,"audit-native-recording.png");get<QPushButton>(w,"recordButton")->click();QTRY_VERIFY(!controller.captures().empty()&&controller.captures().back().complete);
        get<QPushButton>(w,"dataViewTab2")->click();screenshot(w,"audit-native-diagnostics.png");get<QPushButton>(w,"capturesNavigation")->click();QTRY_COMPARE(get<QListWidget>(w,"captureList")->count(),1);screenshot(w,"audit-native-captures.png");get<QPushButton>(w,"commandsNavigation")->click();screenshot(w,"audit-native-commands.png");
        auto dialogScreenshot=[&](const QString& name){QTimer::singleShot(0,[&,name]{auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());QVERIFY(dialog);QTest::qWait(30);QVERIFY(dialog->grab().save(QDir(qEnvironmentVariable("PORTBRIDGE_UI_SCREENSHOT_DIR")).filePath(name)));dialog->reject();});};
        dialogScreenshot("audit-native-command-dialog.png");get<QPushButton>(w,"commandRowEdit0")->click();get<QPushButton>(w,"workspaceNavigation")->click();dialogScreenshot("audit-native-profile-dialog.png");get<QPushButton>(w,"addProfile")->click();
        get<QPushButton>(w,"dataViewTab0")->click();get<QTabWidget>(w,"inspectorTabs")->setCurrentIndex(0);get<QListWidget>(w,"profileList")->setCurrentRow(1);screenshot(w,"audit-native-tcp-client.png");
        const auto remote=get<QLineEdit>(w,"remoteAddress")->mapTo(&w,QPoint());const auto local=get<QComboBox>(w,"localAddress")->mapTo(&w,QPoint());const auto connect=get<QPushButton>(w,"connectButton")->mapTo(&w,QPoint());const auto advanced=get<QToolButton>(w,"advancedSettings")->mapTo(&w,QPoint());QVERIFY(remote.y()<local.y());QVERIFY(local.y()<connect.y());QVERIFY(connect.y()<advanced.y());QVERIFY(!get<QSpinBox>(w,"localPort")->isVisible());
        w.resize(1100,760);screenshot(w,"audit-native-1100x760.png");for(const auto* name:{"connectButton","sendButton","recordFilter","recordButton","periodicInterval","periodicCount"}){auto* control=get<QWidget>(w,name);QVERIFY2(w.rect().contains(QRect(control->mapTo(&w,QPoint()),control->size())),name);for(auto* parent=control->parentWidget();parent;parent=parent->parentWidget())if(auto* scroll=qobject_cast<QScrollArea*>(parent)){QVERIFY2(scroll->viewport()->rect().contains(QRect(control->mapTo(scroll->viewport(),QPoint()),control->size())),name);break;}}get<QPushButton>(w,"commandsNavigation")->click();screenshot(w,"audit-native-commands-1100x760.png");
    }
    void wholeUiReadabilityAcrossThemes() {
        auto contrast = [](QColor a, QColor b) {
            auto luminance = [](QColor c) {
                auto linear = [](double v) { return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); };
                return .2126 * linear(c.redF()) + .7152 * linear(c.greenF()) + .0722 * linear(c.blueF());
            };
            double x = luminance(a), y = luminance(b);
            return (std::max(x, y) + .05) / (std::min(x, y) + .05);
        };
        SessionController controller;
        MainWindow w(&controller);
        w.show();
        const QList<QPair<const char*, const char*>> pages{
            {"rawWorkspaceMode", "workspace"}, {"httpWorkspaceMode", "http"},
            {"webSocketWorkspaceMode", "websocket"}, {"workflowNavigation", "workflow"},
            {"commandsNavigation", "commands"}, {"capturesNavigation", "captures"}};
        for (bool dark : {true, false}) {
            if (w.property("darkTheme").toBool() != dark)
                get<QPushButton>(w, "themeButton")->click();
            for (const auto& page : pages) {
                get<QPushButton>(w, page.first)->click();
                const bool protocol = QByteArray(page.second) == "http" || QByteArray(page.second) == "websocket";
                for (const auto& size : {QSize(1440,1000), protocol || QByteArray(page.second) == "workflow" ? QSize(1024,768) : QSize(1100,760)}) {
                    w.resize(size);
                    QTest::qWait(40);
                    const auto rendered = w.grab().toImage();
                    for (auto* widget : w.findChildren<QWidget*>()) {
                        if (!widget->isVisible()) continue;
                        bool text = false;
                        if (auto* label = qobject_cast<QLabel*>(widget)) text = !label->text().isEmpty();
                        if (auto* button = qobject_cast<QAbstractButton*>(widget)) text = !button->text().isEmpty();
                        text |= qobject_cast<QLineEdit*>(widget) || qobject_cast<QComboBox*>(widget) || qobject_cast<QPlainTextEdit*>(widget);
                        if (text) QVERIFY2(QFontInfo(widget->font()).pixelSize() >= 11,
                            qPrintable(QString::fromLatin1(widget->metaObject()->className())+"/"+widget->objectName()+QString(" font=%1 page=%2").arg(QFontInfo(widget->font()).pixelSize()).arg(page.second)));
                        if (qobject_cast<QLineEdit*>(widget) || qobject_cast<QPlainTextEdit*>(widget)) {
                            const auto palette = widget->palette();
                            // Read the painted background: QSS transparent editors may expose a
                            // NoBrush Base whose QColor is opaque black, independent of the theme.
                            auto* surface = widget;
                            if (auto* editor = qobject_cast<QPlainTextEdit*>(widget)) surface = editor->viewport();
                            const auto sample = surface->mapTo(&w, QPoint(surface->width()-6, surface->height()-4));
                            if(!w.rect().contains(sample)) {
                                auto* workspace=w.findChild<QWidget*>("workspacePage");
                                for(int item=0;item<workspace->layout()->count();++item){auto* entry=workspace->layout()->itemAt(item);qWarning()<<"LAYOUT"<<item<<(entry->widget()?entry->widget()->objectName():QString())<<entry->geometry()<<entry->minimumSize()<<entry->isEmpty();}
                                qWarning()<<"Outside field on page"<<page.second<<"dark"<<dark;
                                for(auto* parent=widget;parent;parent=parent->parentWidget())
                                    qWarning()<<parent->objectName()<<parent->geometry()<<"minimum"<<parent->minimumSize()<<"hint"<<parent->minimumSizeHint();
                                const auto directory=qEnvironmentVariable("PORTBRIDGE_UI_SCREENSHOT_DIR");
                                if(!directory.isEmpty())rendered.save(directory+"/failed-outside-field.png");
                            }
                            QVERIFY2(w.rect().contains(sample),qPrintable(widget->objectName()+QString(" sample=%1,%2 window=%3x%4 field=%5x%6").arg(sample.x()).arg(sample.y()).arg(w.width()).arg(w.height()).arg(widget->width()).arg(widget->height())));
                            const auto paper = rendered.pixelColor(qRound(sample.x()*rendered.devicePixelRatio()),
                                qRound(sample.y()*rendered.devicePixelRatio()));
                            for (auto role : {QPalette::Text, QPalette::PlaceholderText}) {
                                const auto ink = palette.color(role);
                                QVERIFY2(contrast(ink, paper) >= 4.5,
                                    qPrintable(widget->objectName()+QString(" contrast=%1 foreground=%2 background=%3").arg(contrast(ink,paper)).arg(ink.name(),paper.name())));
                            }
                        }
                    }
                    for (auto* label : w.findChildren<QLabel*>()) {
                        if (label->isVisible()) QVERIFY(QFontInfo(label->font()).pixelSize() >= 11);
                    }
                    if (QByteArray(page.second) == "workspace") {
                        auto* table = get<QTableView>(w, "recordTable");
                        QVERIFY2(table->viewport()->height() >= 160, "Compact layout must leave ample room to read received data.");
                    }
                    qInfo("Readability theme=%s page=%s requested=%dx%d actual=%dx%d dpr=%.3f", dark ? "dark" : "light", page.second, size.width(), size.height(), w.width(), w.height(), w.devicePixelRatioF());
                    screenshot(w, QString("%1-%2-%3x%4.png").arg(page.second, dark ? "dark" : "light").arg(w.width()).arg(w.height()));
                }
            }
        }
        QVERIFY(!controller.connected());
        QCOMPARE(controller.statistics().txBytes, std::uint64_t(0));
    }
    void preferencesRestoreWithoutAutoConnect() {
        {SessionController controller;MainWindow w(&controller);w.show();loopbackConfig(w,3);get<QSpinBox>(w,"remotePort")->setValue(12456);get<QPushButton>(w,"saveProfiles")->click();get<QPushButton>(w,"themeButton")->click();w.resize(1280,820);}
        SessionController next;MainWindow restored(&next);QVERIFY(!next.connected());QVERIFY(!next.periodicActive());QCOMPARE(restored.property("darkTheme").toBool(),false);QCOMPARE(get<QSpinBox>(restored,"remotePort")->value(),12456);QCOMPARE(restored.size(),QSize(1280,820));
    }
    void gbkCrcQuickDrawerAndFramingUi() {
        QCOMPARE(endpointText({"COM3", 0}), QStringLiteral("COM3"));
        QCOMPARE(endpointText({"127.0.0.1", 0}), QStringLiteral("127.0.0.1:0"));
        Command cmd; cmd.name = QStringLiteral("Modbus读保持寄存器"); cmd.input = "01 03 00 00 00 02"; cmd.hex = true; cmd.checksum = QStringLiteral("ModbusCRC16");
        QString err; QVERIFY(saveCommands({cmd}, &err));
        QUdpSocket peer; QVERIFY(peer.bind(QHostAddress::LocalHost, 0));
        SessionController controller; MainWindow w(&controller); w.resize(1440, 960); w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QCOMPARE(get<QLabel>(w, "headerScope")->text(), QStringLiteral("空闲 · 本地就绪"));
        QVERIFY(!get<QWidget>(w, "metricsContainer")->isVisible());
        get<QToolButton>(w, "toggleMetricsButton")->click();
        QTRY_VERIFY(get<QWidget>(w, "metricsContainer")->isVisible());
        get<QToolButton>(w, "toggleMetricsButton")->click();
        QTRY_VERIFY(!get<QWidget>(w, "metricsContainer")->isVisible());

        loopbackConfig(w, 3);
        get<QSpinBox>(w, "remotePort")->setValue(peer.localPort());
        get<QPushButton>(w, "connectButton")->click();
        QTRY_VERIFY(controller.connected());
        QVERIFY(get<QLabel>(w, "headerScope")->text().contains(QStringLiteral("活动会话")));

        // One-click quick drawer send with Modbus CRC16 appended automatically
        get<QTabWidget>(w, "inspectorTabs")->setCurrentIndex(2);
        get<QPushButton>(w, "quickDrawerSend0")->click();
        QTRY_VERIFY(peer.hasPendingDatagrams());
        QByteArray datagram(int(peer.pendingDatagramSize()), '\0');
        peer.readDatagram(datagram.data(), datagram.size());
        QCOMPARE(datagram, QByteArray::fromHex("010300000002c40b"));

        // GBK send & receive auto-detection in inspector + stream decoding
        get<QTabWidget>(w, "inspectorTabs")->setCurrentIndex(0);
        get<QComboBox>(w, "receiveEncoding")->setCurrentText("GBK");
        get<QCheckBox>(w, "pureStreamMode")->setChecked(true);
        const QByteArray gbkBytes = QByteArray::fromHex("B4AEBFDAD6D0CEC4"); // "串口中文" in GBK
        QCOMPARE(peer.writeDatagram(gbkBytes, QHostAddress::LocalHost, controller.localEndpoint().port), qint64(gbkBytes.size()));
        auto* table = get<QTableView>(w, "recordTable");
        QTRY_VERIFY(receiveRow(table, gbkBytes.size()) >= 0);
        table->setCurrentIndex(table->model()->index(receiveRow(table, gbkBytes.size()), 0));
        QCOMPARE(get<QTabWidget>(w, "byteFormatTabs")->currentIndex(), 3);
        QCOMPARE(get<QPlainTextEdit>(w, "byteGbk")->toPlainText(), QString::fromUtf8("串口中文"));
        QTRY_VERIFY(get<QPlainTextEdit>(w, "normalStreamView")->toPlainText().contains(QString::fromUtf8("串口中文")));
        QVERIFY(!get<QPlainTextEdit>(w, "normalStreamView")->toPlainText().contains(QStringLiteral("▼ RX")));
    }
    void phase3MultiSessionTabsConcurrencyAndBridgeWorkbench() {
        QUdpSocket peer0, peer1;
        QVERIFY(peer0.bind(QHostAddress::LocalHost, 0));
        QVERIFY(peer1.bind(QHostAddress::LocalHost, 0));

        SessionController controller;
        MainWindow w(&controller);
        w.resize(1440, 960);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));

        // Tab 0: connect UDP session #1
        loopbackConfig(w, 3);
        get<QSpinBox>(w, "remotePort")->setValue(peer0.localPort());
        get<QPushButton>(w, "connectButton")->click();
        QTRY_VERIFY(controller.connected());
        const auto tab0Port = controller.localEndpoint().port;

        // Open Tab 1 via "+ 新建会话" and connect UDP session #2 concurrently
        auto* tabBar = get<QTabBar>(w, "rawSessionTabBar");
        QCOMPARE(tabBar->count(), 1);
        get<QToolButton>(w, "addSessionTabButton")->click();
        QCOMPARE(tabBar->count(), 2);
        QCOMPARE(tabBar->currentIndex(), 1);
        QVERIFY(controller.connected()); // Tab 0 remains connected!

        loopbackConfig(w, 3);
        get<QSpinBox>(w, "remotePort")->setValue(peer1.localPort());
        get<QPushButton>(w, "connectButton")->click();
        QTRY_VERIFY(get<QLabel>(w, "connectionState")->text() == QStringLiteral("已绑定"));
        QTRY_VERIFY(get<QLabel>(w, "headerScope")->text().contains(QStringLiteral("2 个活动会话")));

        // Send datagram to background Tab 0 while viewing Tab 1, then switch back and verify Tab 0 received it!
        QCOMPARE(peer0.writeDatagram("BG_PKT", 6, QHostAddress::LocalHost, tab0Port), qint64(6));
        QTest::qWait(120);
        tabBar->setCurrentIndex(0);
        QTRY_VERIFY(receiveRow(get<QTableView>(w, "recordTable"), 6) >= 0);

        // Switch to PortBridge Workbench, attach Tab 0 <-> Tab 1, and verify live packet forwarding!
        get<QPushButton>(w, "bridgeWorkspaceMode")->click();
        auto* bridge = get<PortBridgePage>(w, "portBridgePage");
        get<QComboBox>(w, "bridgeSourceMode")->setCurrentIndex(1); // Attached sessions mode
        QCOMPARE(get<QComboBox>(w, "bridgeSideACombo")->count(), 2);
        get<QComboBox>(w, "bridgeSideACombo")->setCurrentIndex(0);
        get<QComboBox>(w, "bridgeSideBCombo")->setCurrentIndex(1);
        get<QPushButton>(w, "bridgeToggleButton")->click();
        QVERIFY(bridge->active());

        // peer0 -> Tab 0 -> Bridge -> Tab 1 -> peer1!
        QCOMPARE(peer0.writeDatagram("BRIDGED_DATA", 12, QHostAddress::LocalHost, tab0Port), qint64(12));
        QTRY_VERIFY(peer1.hasPendingDatagrams());
        QByteArray forwarded(int(peer1.pendingDatagramSize()), '\0');
        peer1.readDatagram(forwarded.data(), forwarded.size());
        QCOMPARE(forwarded, QByteArray("BRIDGED_DATA"));
        QTRY_VERIFY(get<QTableWidget>(w, "bridgeTrafficTable")->rowCount() >= 1);

        // Stop bridge: both session tabs remain connected cleanly
        get<QPushButton>(w, "bridgeToggleButton")->click();
        QVERIFY(!bridge->active());
        QVERIFY(controller.connected());
    }
    void multiProjectDebugWorkbenchSwitchAndRestore() {
        QString err;
        ProjectBlueprintParams modbusParams;
        modbusParams.serialPort = "COM5";
        modbusParams.baudRate = 9600;
        modbusParams.remoteHost = "10.0.0.50";
        modbusParams.remotePort = 502;
        modbusParams.slaveId = 2;
        WorkspaceProjectInfo projA;
        QVERIFY2(createWorkspaceProject("产线RS485联调", "Modbus传感器测试", "modbus_rtu_suite", modbusParams, &projA, &err), qPrintable(err));

        ProjectBlueprintParams mcuParams;
        mcuParams.serialPort = "COM8";
        mcuParams.baudRate = 115200;
        mcuParams.remoteHost = "127.0.0.1";
        mcuParams.remotePort = 8080;
        WorkspaceProjectInfo projB;
        QVERIFY2(createWorkspaceProject("STM32飞控固件", "GBK日志与HIL自检", "mcu_hil_suite", mcuParams, &projB, &err), qPrintable(err));

        SessionController controller;
        MainWindow w(&controller);
        w.resize(1440, 960);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));

        auto* selector = get<QComboBox>(w, "projectSelector");
        const int idxA = selector->findData(projA.id);
        const int idxB = selector->findData(projB.id);
        QVERIFY(idxA >= 0 && idxB >= 0);

        // 1) Switch to Project A (Modbus): verify blueprint preconfigured COM5 9600, CRC16, 3 workflows; customize 2 tabs + autoReply ON
        selector->setCurrentIndex(idxA);
        QCOMPARE(activeWorkspaceProjectId(), projA.id);
        QCOMPARE(get<QTabBar>(w, "rawSessionTabBar")->count(), 1);
        QCOMPARE(get<QComboBox>(w, "serialPort")->currentText(), QString("COM5"));
        QCOMPARE(get<QComboBox>(w, "baudRate")->currentText(), QString("9600"));
        QCOMPARE(get<QComboBox>(w, "sendChecksum")->currentData().toString(), QString("ModbusCRC16"));
        QCOMPARE(get<QPlainTextEdit>(w, "sendInput")->toPlainText(), QString("02 03 00 00 00 02"));
        // Customize Tab 0 payload + enable autoReply + open Tab 1 (Modbus TCP) in Project A
        get<QPlainTextEdit>(w, "sendInput")->setPlainText("02 06 00 10 00 FF");
        get<QCheckBox>(w, "autoReplyEnabled")->setChecked(true);
        get<QToolButton>(w, "addSessionTabButton")->click();
        QCOMPARE(get<QTabBar>(w, "rawSessionTabBar")->count(), 2);
        get<QTabBar>(w, "rawSessionTabBar")->setCurrentIndex(0);

        // 2) Switch to Project B (MCU HIL): verify instant switch to COM8 115200, pureStream + CRLF text mode, 3 HIL workflows
        selector->setCurrentIndex(idxB);
        QCOMPARE(activeWorkspaceProjectId(), projB.id);
        QCOMPARE(get<QTabBar>(w, "rawSessionTabBar")->count(), 1);
        QCOMPARE(get<QComboBox>(w, "serialPort")->currentText(), QString("COM8"));
        QCOMPARE(get<QComboBox>(w, "baudRate")->currentText(), QString("115200"));
        QVERIFY(get<QCheckBox>(w, "pureStreamMode")->isChecked());
        QCOMPARE(get<QComboBox>(w, "sendEol")->currentData().toString(), QString("CRLF"));
        get<QComboBox>(w, "receiveEncoding")->setCurrentText("GBK");
        get<QPlainTextEdit>(w, "sendInput")->setPlainText("sys_diag --all");

        // Verify WorkflowPage simultaneously switched to Project B's HIL workflows
        auto* wfPage = get<WorkflowPage>(w, "workflowPage");
        QCOMPARE(listSavedWorkflows().size(), 3);
        QVERIFY(wfPage->document().name.contains(QStringLiteral("复位")) || wfPage->document().name.contains(QStringLiteral("GBK")));

        // 3) Switch back to Project A: verify Project A's 2 tabs, COM5 9600, ModbusCRC16, autoReply ON, and customized "02 06 00 10 00 FF" are restored!
        selector->setCurrentIndex(idxA);
        QCOMPARE(activeWorkspaceProjectId(), projA.id);
        QCOMPARE(get<QTabBar>(w, "rawSessionTabBar")->count(), 2);
        QCOMPARE(get<QComboBox>(w, "serialPort")->currentText(), QString("COM5"));
        QCOMPARE(get<QComboBox>(w, "baudRate")->currentText(), QString("9600"));
        QCOMPARE(get<QComboBox>(w, "sendChecksum")->currentData().toString(), QString("ModbusCRC16"));
        QVERIFY(get<QCheckBox>(w, "autoReplyEnabled")->isChecked());
        QCOMPARE(get<QPlainTextEdit>(w, "sendInput")->toPlainText(), QString("02 06 00 10 00 FF"));

        // 4) Switch to Project B again: verify "sys_diag --all" & GBK receive encoding were preserved automatically!
        selector->setCurrentIndex(idxB);
        QCOMPARE(get<QComboBox>(w, "receiveEncoding")->currentText(), QString("GBK"));
        QCOMPARE(get<QPlainTextEdit>(w, "sendInput")->toPlainText(), QString("sys_diag --all"));

        // 5) Test interactive New Project Studio Wizard: Mode 0 (Custom Multi-Channel) via "+ 新建工程"
        QTimer::singleShot(40, &w, [&w] {
            auto* dlg = w.findChild<QDialog*>("newWorkspaceProjectDialog");
            QVERIFY(dlg);
            auto* nameEd = dlg->findChild<QLineEdit*>("newProjectName");
            QVERIFY(nameEd);
            nameEd->setText(QStringLiteral("双通道定制板工程"));
            auto* addTcp = dlg->findChild<QPushButton*>("addCustomTcpClientBtn");
            QVERIFY(addTcp);
            addTcp->click();
            const QString shotDir = qEnvironmentVariable("PORTBRIDGE_UI_SCREENSHOT_DIR");
            if (!shotDir.isEmpty()) {
                QDir().mkpath(shotDir);
                QCoreApplication::processEvents();
                dlg->grab().save(shotDir + "/new-project-custom-dark.png");
                if (auto* bpCard = dlg->findChild<QPushButton*>("projectModeBlueprint")) {
                    bpCard->click();
                    QCoreApplication::processEvents();
                    dlg->grab().save(shotDir + "/new-project-blueprint-dark.png");
                }
                if (auto* customCard = dlg->findChild<QPushButton*>("projectModeCustom")) {
                    customCard->click();
                    nameEd->setText(QStringLiteral("双通道定制板工程"));
                    QCoreApplication::processEvents();
                }
            }
            auto* createBtn = dlg->findChild<QPushButton*>("newProjectCreateBtn");
            QVERIFY(createBtn);
            createBtn->click();
        });
        get<QPushButton>(w, "newProjectButton")->click();
        QCOMPARE(activeWorkspaceProject().name, QStringLiteral("双通道定制板工程"));
        QCOMPARE(get<QTabBar>(w, "rawSessionTabBar")->count(), 2);

        // 6) Test Mode 2 ("沉淀当前工作台现场") via "saveLiveAsNewProjectAction"
        get<QPlainTextEdit>(w, "sendInput")->setPlainText("SNAPSHOT_LIVE_CMD");
        QTimer::singleShot(30, &w, [&w] {
            auto* dlg = w.findChild<QDialog*>("newWorkspaceProjectDialog");
            QVERIFY(dlg);
            QCOMPARE(dlg->findChild<QStackedWidget*>("newProjectModeStack")->currentIndex(), 2);
            dlg->findChild<QLineEdit*>("newProjectName")->setText(QStringLiteral("现场一键归档工程"));
            dlg->findChild<QPushButton*>("newProjectCreateBtn")->click();
        });
        get<QAction>(w, "saveLiveAsNewProjectAction")->trigger();
        QCOMPARE(activeWorkspaceProject().name, QStringLiteral("现场一键归档工程"));
        QCOMPARE(get<QTabBar>(w, "rawSessionTabBar")->count(), 2);
        QCOMPARE(get<QPlainTextEdit>(w, "sendInput")->toPlainText(), QString("SNAPSHOT_LIVE_CMD"));

        // Restore default project for clean teardown
        const int idxDefault = selector->findData(QStringLiteral("default"));
        if (idxDefault >= 0) selector->setCurrentIndex(idxDefault);
    }

    void batchSendAndMultiCommandProtocolParser() {
        // 1) Pure helper verification: quick vars & multi-line batch script
        const auto vars = parseQuickVars(QStringLiteral("addr=01, reg=00 02"));
        QCOMPARE(substituteCommandVars(QStringLiteral("{{addr}} 03 {{reg}} 00 02"), vars), QStringLiteral("01 03 00 02 00 02"));
        const auto scriptSteps = parseBatchScript(QStringLiteral("# comment\n01 03 00 00 00 02\n@delay 150\n@text AT+CSQ\n"), true, 50);
        QCOMPARE(scriptSteps.size(), 3);
        QVERIFY(!scriptSteps[0].isDelay && scriptSteps[0].hex && scriptSteps[0].payload == QStringLiteral("01 03 00 00 00 02"));
        QVERIFY(scriptSteps[1].isDelay && scriptSteps[1].delayMs == 150);
        QVERIFY(!scriptSteps[2].isDelay && !scriptSteps[2].hex && scriptSteps[2].payload == QStringLiteral("AT+CSQ"));

        // 2) Live UI test: load presets, receive binary + regex + JSON frames, verify live board & breakdown
        QVector<Command> batchCmds;
        {
            Command c1; c1.name = QStringLiteral("查询1"); c1.group = QStringLiteral("传感器"); c1.input = QStringLiteral("{{addr}} 03 00 00"); c1.hex = true; c1.batchChecked = true; c1.batchDelayMs = 20;
            Command c2; c2.name = QStringLiteral("查询2"); c2.group = QStringLiteral("传感器"); c2.input = QStringLiteral("{{addr}} 03 00 02"); c2.hex = true; c2.batchChecked = true; c2.batchDelayMs = 20;
            Command c3; c3.name = QStringLiteral("复位"); c3.group = QStringLiteral("控制"); c3.input = QStringLiteral("AA 55 FF"); c3.hex = true; c3.batchChecked = false; c3.batchDelayMs = 20;
            batchCmds << c1 << c2 << c3;
            QString saveErr;
            QVERIFY2(saveCommands(batchCmds, &saveErr), qPrintable(saveErr));
        }

        QUdpSocket sink;
        QVERIFY(sink.bind(QHostAddress::LocalHost, 0));
        QList<QByteArray> receivedByDevice;
        QObject::connect(&sink, &QUdpSocket::readyRead, [&] {
            while (sink.hasPendingDatagrams()) {
                QByteArray datagram(int(sink.pendingDatagramSize()), Qt::Uninitialized);
                sink.readDatagram(datagram.data(), datagram.size());
                receivedByDevice.push_back(datagram);
            }
        });

        SessionController controller;
        MainWindow w(&controller);
        w.show();
        loopbackConfig(w, 3);
        get<QSpinBox>(w, "remotePort")->setValue(sink.localPort());
        get<QPushButton>(w, "connectButton")->click();
        QTRY_VERIFY(controller.connected());

        // Verify collapsible group headers in Quick Send drawer & group filtering in Commands page
        get<QTabWidget>(w, "inspectorTabs")->setCurrentIndex(2);
        QVERIFY(w.findChild<QPushButton*>("quickGroupToggle0") != nullptr);
        QCOMPARE(get<QListWidget>(w, "quickDrawerList")->count(), 5); // 2 group headers + 3 commands
        get<QPushButton>(w, "quickGroupToggle0")->click();
        QCOMPARE(get<QListWidget>(w, "quickDrawerList")->count(), 3); // first group (2 cmds) collapsed
        get<QPushButton>(w, "quickGroupToggle0")->click();
        QCOMPARE(get<QListWidget>(w, "quickDrawerList")->count(), 5); // expanded again

        // Verify Commands page group filter & badge
        auto* cmdGroupFilter = get<QComboBox>(w, "commandGroupFilter");
        const int sensorGroupIdx = cmdGroupFilter->findData(QStringLiteral("传感器"));
        QVERIFY(sensorGroupIdx > 0);
        cmdGroupFilter->setCurrentIndex(sensorGroupIdx);
        QCOMPARE(get<QListWidget>(w, "commandList")->count(), 2);
        cmdGroupFilter->setCurrentIndex(0);
        QCOMPARE(get<QListWidget>(w, "commandList")->count(), 3);

        // Set quick variable & run checked batch sequence
        get<QLineEdit>(w, "quickVarsInput")->setText(QStringLiteral("addr=AA"));
        QTRY_VERIFY(get<QPushButton>(w, "quickBatchRunButton")->isEnabled());
        get<QPushButton>(w, "quickBatchRunButton")->click();
        QTRY_COMPARE(receivedByDevice.size(), 2);
        QCOMPARE(receivedByDevice[0], QByteArray::fromHex("AA030000"));
        QCOMPARE(receivedByDevice[1], QByteArray::fromHex("AA030002"));

        // Verify one-click group run ("▶ 连发" on group 1 = 控制)
        QTRY_VERIFY(get<QPushButton>(w, "quickGroupRun1") != nullptr);
        get<QPushButton>(w, "quickGroupRun1")->click();
        QTRY_COMPARE(receivedByDevice.size(), 3);
        QCOMPARE(receivedByDevice[2], QByteArray::fromHex("AA55FF"));

        // Switch to Protocol Parser tab & load built-in presets
        get<QTabWidget>(w, "inspectorTabs")->setCurrentIndex(4);
        get<QPushButton>(w, "parserLoadPresetsButton")->click();
        QCOMPARE(get<QListWidget>(w, "parserRuleList")->count(), 4);

        // Send 3 different device response frames (binary AA 55, AT regex, JSON)
        const auto localPort = controller.localEndpoint().port;
        QCOMPARE(sink.writeDatagram(QByteArray::fromHex("AA55010108025800"), QHostAddress::LocalHost, localPort), qint64(8));
        QCOMPARE(sink.writeDatagram("+TEMP:23.5,HUM:61", 17, QHostAddress::LocalHost, localPort), qint64(17));
        const QByteArray jsonFrame = R"({"cmd":"sensor","temp":28.2,"volt":12.18,"status":"OK"})";
        QCOMPARE(sink.writeDatagram(jsonFrame, QHostAddress::LocalHost, localPort), qint64(jsonFrame.size()));

        auto* liveTable = get<QTableWidget>(w, "parserLiveTable");
        QTRY_VERIFY(liveTable->rowCount() >= 8);
        QVERIFY(get<QLabel>(w, "parserMatchStatus")->text().contains(QStringLiteral("已匹配 3 帧")));

        // Verify binary decoded temperature (0x0108 = 264 * 0.1 = 26.4 ℃) appears in live table
        bool foundTemp264 = false;
        bool foundVolt1218 = false;
        for (int r = 0; r < liveTable->rowCount(); ++r) {
            const QString val = liveTable->item(r, 2) ? liveTable->item(r, 2)->text() : QString();
            if (val.contains(QStringLiteral("26.4"))) foundTemp264 = true;
            if (val.contains(QStringLiteral("12.18"))) foundVolt1218 = true;
        }
        QVERIFY(foundTemp264);
        QVERIFY(foundVolt1218);

        // Selecting a received row shows its decoded breakdown
        auto* table = get<QTableView>(w, "recordTable");
        const int binRow = receiveRow(table, 8);
        QVERIFY(binRow >= 0);
        table->setCurrentIndex(table->model()->index(binRow, 0));
        QTRY_VERIFY(get<QLabel>(w, "parserSelectedBreakdown")->text().contains(QStringLiteral("26.4 ℃")));

        // Persistence roundtrip check
        const auto reloadedRules = loadProtocolParserRules();
        QCOMPARE(reloadedRules.size(), 4);
    }

    void projectAssetIntegrityAndSafeSwitchPreservesBridge() {
        // 1) Legacy project without parser-rules.json imports cleanly
        const QString legacyBundlePath = data->path() + "/legacy-no-parser.pbproj.json";
        {
            QJsonObject legacy{
                {"bundleFormat", "portbridge-project-v1"},
                {"project", QJsonObject{{"id", "proj-legacy"}, {"name", "旧版工程"}, {"description", "无解析规则"}}},
                {"profilesDoc", QJsonObject{{"schemaVersion", 1}, {"profiles", QJsonArray{}}}},
                {"workbench", WorkbenchStateSnapshot{}.toJson()},
                {"workflows", QJsonArray{}}
            };
            QFile f(legacyBundlePath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(QJsonDocument(legacy).toJson());
        }
        WorkspaceProjectInfo legacyImported;
        QString err;
        QVERIFY2(importWorkspaceProjectBundle(legacyBundlePath, &legacyImported, &err), qPrintable(err));
        QVERIFY(!QFile::exists(QDir(workspaceProjectDirectory(legacyImported.id)).filePath("parser-rules.json")));

        // 2) Add parser rules -> Live State Create -> Clone -> Export -> Import roundtrip
        LiveWorkspaceStateInput live;
        ConnectionConfig udpCfg;
        udpCfg.kind = TransportKind::Udp;
        udpCfg.name = "UDP 传感器";
        udpCfg.localAddress = "127.0.0.1";
        udpCfg.localPort = 0;
        udpCfg.remoteAddress = "127.0.0.1";
        udpCfg.remotePort = 9001;
        live.profiles.push_back(udpCfg);
        live.parserRules = builtinProtocolParserPresets();
        WorkspaceProjectInfo liveProj;
        QVERIFY2(createWorkspaceProjectFromLiveState(QStringLiteral("现场含解析工程"), QStringLiteral("带规则"), live, &liveProj, &err), qPrintable(err));
        QCOMPARE(inspectWorkspaceProjectStats(liveProj.id).parserRuleCount, 4);

        WorkspaceProjectInfo clonedProj;
        QVERIFY2(cloneWorkspaceProject(liveProj.id, QStringLiteral("克隆工程"), &clonedProj, &err), qPrintable(err));
        QCOMPARE(inspectWorkspaceProjectStats(clonedProj.id).parserRuleCount, 4);

        const QString bundlePath = data->path() + "/roundtrip.pbproj.json";
        QVERIFY2(exportWorkspaceProjectBundle(clonedProj.id, bundlePath, &err), qPrintable(err));
        WorkspaceProjectInfo reimportedProj;
        QVERIFY2(importWorkspaceProjectBundle(bundlePath, &reimportedProj, &err), qPrintable(err));
        QCOMPARE(inspectWorkspaceProjectStats(reimportedProj.id).parserRuleCount, 4);

        // 3) Corrupted existing parser-rules.json must fail naming exact asset and register no half-created project
        const int countBeforeCorrupt = listWorkspaceProjects().size();
        {
            QFile corrupt(QDir(workspaceProjectDirectory(clonedProj.id)).filePath("parser-rules.json"));
            QVERIFY(corrupt.open(QIODevice::WriteOnly | QIODevice::Truncate));
            corrupt.write("{invalid json");
        }
        WorkspaceProjectInfo badClone;
        QVERIFY(!cloneWorkspaceProject(clonedProj.id, QStringLiteral("损坏克隆"), &badClone, &err));
        QVERIFY2(err.contains(QStringLiteral("parser-rules.json")), qPrintable(err));
        QCOMPARE(listWorkspaceProjects().size(), countBeforeCorrupt);

        QVERIFY(!exportWorkspaceProjectBundle(clonedProj.id, data->path() + "/bad-export.pbproj.json", &err));
        QVERIFY2(err.contains(QStringLiteral("parser-rules.json")), qPrintable(err));

        // Corrupted bundle asset type must fail naming parser-rules.json and register no half-created project
        const QString badBundlePath = data->path() + "/corrupt-bundle.pbproj.json";
        {
            QJsonObject bad{
                {"bundleFormat", "portbridge-project-v1"},
                {"project", QJsonObject{{"id", "proj-bad"}, {"name", "损坏包"}}},
                {"parserRulesDoc", QStringLiteral("not-an-object")}
            };
            QFile f(badBundlePath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(QJsonDocument(bad).toJson());
        }
        WorkspaceProjectInfo badImport;
        QVERIFY(!importWorkspaceProjectBundle(badBundlePath, &badImport, &err));
        QVERIFY2(err.contains(QStringLiteral("parser-rules.json")), qPrintable(err));
        QCOMPARE(listWorkspaceProjects().size(), countBeforeCorrupt);

        // 4) Switch project save-failure preserves active project ID, running Port Bridge forwarding, and retryable edits
        QUdpSocket peer0, peer1;
        QVERIFY(peer0.bind(QHostAddress::LocalHost, 0));
        QVERIFY(peer1.bind(QHostAddress::LocalHost, 0));
        {
            ConnectionConfig udpB = udpCfg;
            udpB.name = "UDP 终端B";
            udpB.remotePort = peer1.localPort();
            live.profiles[0].remotePort = peer0.localPort();
            live.profiles.push_back(udpB);
            QVERIFY2(createWorkspaceProjectFromLiveState(QStringLiteral("桥接现场工程"), QStringLiteral("双路桥接"), live, &liveProj, &err), qPrintable(err));
        }
        QVERIFY(setActiveWorkspaceProject(liveProj.id, &err));
        SessionController controller;
        MainWindow w(&controller);
        w.show();
        QCOMPARE(activeWorkspaceProjectId(), liveProj.id);

        // Connect Tab 0 (profile 0 -> peer0) and Tab 1 (profile 1 -> peer1)
        get<QPushButton>(w, "connectButton")->click();
        QTRY_VERIFY(controller.connected());
        const auto tab0Port = controller.localEndpoint().port;
        get<QToolButton>(w, "addSessionTabButton")->click();
        QCOMPARE(get<QTabBar>(w, "rawSessionTabBar")->count(), 2);
        get<QListWidget>(w, "profileList")->setCurrentRow(1);
        get<QPushButton>(w, "connectButton")->click();
        QTRY_VERIFY(get<QPushButton>(w, "connectButton")->text().contains(QStringLiteral("解除")));

        // Start attached Port Bridge (Tab 0 <-> Tab 1)
        get<QPushButton>(w, "bridgeWorkspaceMode")->click();
        auto* bridge = get<PortBridgePage>(w, "portBridgePage");
        get<QComboBox>(w, "bridgeSourceMode")->setCurrentIndex(1);
        QCOMPARE(get<QComboBox>(w, "bridgeSideACombo")->count(), 2);
        get<QComboBox>(w, "bridgeSideACombo")->setCurrentIndex(0);
        get<QComboBox>(w, "bridgeSideBCombo")->setCurrentIndex(1);
        get<QPushButton>(w, "bridgeToggleButton")->click();
        QVERIFY(bridge->active());

        // Make an unsaved edit in sendInput and block parser-rules.json by turning it into a directory
        get<QPushButton>(w, "rawWorkspaceMode")->click();
        get<QPlainTextEdit>(w, "sendInput")->setPlainText("RETRYABLE_EDIT_PAYLOAD");
        const QString parserPath = QDir(workspaceProjectDirectory(liveProj.id)).filePath("parser-rules.json");
        QVERIFY(QFile::remove(parserPath));
        QVERIFY(QDir().mkpath(parserPath));

        auto* selector = get<QComboBox>(w, "projectSelector");
        const int targetIdx = selector->findData(reimportedProj.id);
        QVERIFY(targetIdx >= 0);

        // Confirm active-session switch prompt; switch MUST abort on save failure
        QTimer::singleShot(30, &w, [] {
            if (auto* dlg = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                for (auto* btn : dlg->buttons()) {
                    if (btn->text().contains(QStringLiteral("保存并切换"))) { btn->click(); break; }
                }
            }
        });
        selector->setCurrentIndex(targetIdx);

        QTRY_VERIFY(get<QLabel>(w, "runtimeBanner")->text().contains(QStringLiteral("parser-rules.json")));
        QCOMPARE(activeWorkspaceProjectId(), liveProj.id);
        QCOMPARE(selector->currentData().toString(), liveProj.id);
        QVERIFY(bridge->active()); // Bridge is STILL running!
        QCOMPARE(get<QPlainTextEdit>(w, "sendInput")->toPlainText(), QStringLiteral("RETRYABLE_EDIT_PAYLOAD"));

        // Verify live bridge STILL forwards packets after failed switch!
        QCOMPARE(peer0.writeDatagram("STILL_BRIDGED", 13, QHostAddress::LocalHost, tab0Port), qint64(13));
        QTRY_VERIFY(peer1.hasPendingDatagrams());
        QByteArray forwarded(int(peer1.pendingDatagramSize()), '\0');
        peer1.readDatagram(forwarded.data(), forwarded.size());
        QCOMPARE(forwarded, QByteArray("STILL_BRIDGED"));

        // Unblock parser-rules.json and verify retryable switch succeeds cleanly
        QVERIFY(QDir().rmdir(parserPath));
        QTimer::singleShot(30, &w, [] {
            if (auto* dlg = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                for (auto* btn : dlg->buttons()) {
                    if (btn->text().contains(QStringLiteral("保存并切换"))) { btn->click(); break; }
                }
            }
        });
        selector->setCurrentIndex(targetIdx);
        QTRY_COMPARE(activeWorkspaceProjectId(), reimportedProj.id);

        // Restore default project for clean teardown
        const int idxDefault = selector->findData(QStringLiteral("default"));
        if (idxDefault >= 0) selector->setCurrentIndex(idxDefault);
    }

    void analysisPipelineWaveformAndCaptureReplayAcceptance() {
        // 1) Stable ID backfill, rename, field reorder & JSON roundtrip
        ProtocolParserRule legacyRule;
        legacyRule.name = QStringLiteral("旧温度规则");
        legacyRule.mode = QStringLiteral("binary");
        legacyRule.matchPattern = QStringLiteral("AA 55");
        legacyRule.fields = {
            {QStringLiteral("温度"), QStringLiteral("i16"), 3, 2, QStringLiteral("BE"), {}, 0.1, 0.0, QStringLiteral("℃")},
            {QStringLiteral("湿度"), QStringLiteral("u16"), 5, 2, QStringLiteral("BE"), {}, 0.1, 0.0, QStringLiteral("%RH")},
        };
        legacyRule.ensureStableIds();
        const QString origRuleId = legacyRule.id;
        const QString origTempId = legacyRule.fields[0].id;
        const QString origHumId = legacyRule.fields[1].id;
        QVERIFY(!origRuleId.isEmpty() && !origTempId.isEmpty() && !origHumId.isEmpty());

        // Rename rule & reorder fields -> stable IDs & channelKey MUST remain identical!
        ProtocolParserRule edited = ProtocolParserRule::fromJson(legacyRule.toJson());
        edited.name = QStringLiteral("改名后的温度规则");
        std::swap(edited.fields[0], edited.fields[1]);
        const ProtocolParserRule roundtripped = ProtocolParserRule::fromJson(edited.toJson());
        QCOMPARE(roundtripped.id, origRuleId);
        QCOMPARE(roundtripped.fields[0].id, origHumId);
        QCOMPARE(roundtripped.fields[1].id, origTempId);

        // 2) VOFA+ FireWater & JustFloat decoders (cross-chunk split tail + bad-frame resync)
        FireWaterDecoder fw;
        QVERIFY(fw.feed("pid:12.5,", 1000, 1, 1).isEmpty());
        const auto fwSamples = fw.feed("34.25\r\n", 2000, 1, 2);
        QCOMPARE(fwSamples.size(), 2);
        QCOMPARE(fwSamples[0].value, 12.5);
        QCOMPARE(fwSamples[1].value, 34.25);

        JustFloatDecoder jf;
        auto packFloat = [](float f) {
            QByteArray b(4, '\0');
            std::memcpy(b.data(), &f, 4);
            return b;
        };
        // Inject 3 garbage bytes + tail (non-multiple of 4 => resync drop) followed by a valid split-tail frame
        QByteArray badAndGood;
        badAndGood.append("\x01\x02\x03", 3);
        badAndGood.append("\x00\x00\x80\x7f", 4);
        badAndGood.append(packFloat(1.5f));
        badAndGood.append(packFloat(-2.25f));
        badAndGood.append("\x00\x00", 2); // split tail across chunks
        QVERIFY(jf.feed(badAndGood, 1000, 1, 1).isEmpty());
        QCOMPARE(jf.resyncDrops(), std::uint64_t(1));
        const auto jfSamples = jf.feed(QByteArray("\x80\x7f", 2), 2000, 1, 2);
        QCOMPARE(jfSamples.size(), 2);
        QVERIFY(std::abs(jfSamples[0].value - 1.5) < 1e-5);
        QVERIFY(std::abs(jfSamples[1].value - (-2.25)) < 1e-5);

        // 3) Live UI + Paused Table Display + RX->TX->RX negative test + Live vs .pbc Replay exact match
        QUdpSocket peer;
        QVERIFY(peer.bind(QHostAddress::LocalHost, 0));
        SessionController controller;
        MainWindow w(&controller);
        w.show();
        loopbackConfig(w, 3);
        get<QSpinBox>(w, "remotePort")->setValue(peer.localPort());
        get<QLineEdit>(w, "recordDirectory")->setText(data->path() + "/replay-captures");
        get<QPushButton>(w, "connectButton")->click();
        QTRY_VERIFY(controller.connected());
        const auto port = controller.localEndpoint().port;

        // Load presets & start lossless .pbc recording
        get<QTabWidget>(w, "inspectorTabs")->setCurrentIndex(4);
        get<QPushButton>(w, "parserLoadPresetsButton")->click();
        QTRY_VERIFY(get<QPushButton>(w, "recordButton")->isEnabled());
        get<QPushButton>(w, "recordButton")->click();
        QTRY_VERIFY(controller.recording());

        // Attach a parallel pure AnalysisPipeline to capture exact live samples for comparison
        AnalysisPipeline liveVerifyPipe;
        liveVerifyPipe.setRules(loadProtocolParserRules());
        liveVerifyPipe.attach(&controller);

        // Pause the display table FIRST, then interleave RX -> TX -> RX
        get<QCheckBox>(w, "pauseDisplay")->setChecked(true);
        auto* table = get<QTableView>(w, "recordTable");
        const int frozenRows = table->model()->rowCount();

        const QByteArray frame1 = QByteArray::fromHex("AA55010104025800"); // temp=26.0, hum=60.0
        const QByteArray frame2 = QByteArray::fromHex("AA55010118026200"); // temp=28.0, hum=61.0
        QCOMPARE(peer.writeDatagram(frame1, QHostAddress::LocalHost, port), qint64(8));
        QTRY_VERIFY(controller.statistics().rxBytes >= 8);
        // Interleave TX between two RX frames -> non-adjacent RX sequence MUST NOT produce any false gap!
        QVERIFY(controller.send(QByteArray("PING"), 0, false, Endpoint{"127.0.0.1", peer.localPort()}));
        QTRY_VERIFY(controller.statistics().txBytes >= 4);
        QCOMPARE(peer.writeDatagram(frame2, QHostAddress::LocalHost, port), qint64(8));
        QTRY_VERIFY(controller.statistics().rxBytes >= 16);

        // Table display stayed frozen, while live WaveformPlotWidget & Parser received BOTH frames!
        QCOMPARE(table->model()->rowCount(), frozenRows);
        auto* plot = dynamic_cast<ui::WaveformPlotWidget*>(w.findChild<QWidget*>("waveformPlotPage"));
        QVERIFY(plot);
        QTRY_VERIFY(plot->hasChannel(QStringLiteral("preset-aa55-bin/temp")));
        QTRY_COMPARE(plot->channelByKey(QStringLiteral("preset-aa55-bin/temp"))->points.size(), std::size_t(2));
        QCOMPARE(plot->gapCount(), std::uint64_t(0)); // RX->TX->RX caused ZERO false gaps!

        const auto liveBatch = liveVerifyPipe.poll();
        QVERIFY(!liveBatch.gapOccurred);
        QCOMPARE(liveBatch.samples.size(), 8); // 2 frames * 4 numeric fields in preset-aa55-bin
        liveVerifyPipe.detach();

        // Stop recording and verify .pbc sequential replay matches live samples 100%
        get<QPushButton>(w, "recordButton")->click();
        QTRY_VERIFY(!controller.recording());
        QTRY_VERIFY(!controller.captures().empty() && controller.captures().back().complete);
        const QString capPath = QString::fromUtf8(controller.captures().back().path);

        AnalysisPipeline replayPipe;
        replayPipe.setRules(loadProtocolParserRules());
        AnalysisBatch replayBatch;
        CaptureReadSummary capSummary;
        QString replayErr;
        QVERIFY2(replayPipe.replayCaptureFile(capPath, &replayBatch, &capSummary, &replayErr), qPrintable(replayErr));
        QVERIFY(capSummary.complete);
        QCOMPARE(replayBatch.samples.size(), liveBatch.samples.size());
        for (int i = 0; i < liveBatch.samples.size(); ++i) {
            QCOMPARE(replayBatch.samples[i].channelKey, liveBatch.samples[i].channelKey);
            QCOMPARE(replayBatch.samples[i].value, liveBatch.samples[i].value);
            QCOMPARE(replayBatch.samples[i].timestampUs, liveBatch.samples[i].timestampUs);
            QCOMPARE(replayBatch.samples[i].sequence, liveBatch.samples[i].sequence);
        }

        // 4) Case ②: Induced live observer overflow -> explicit gap + recovery + offline .pbc fills missing data!
        QTRY_VERIFY(get<QPushButton>(w, "recordButton")->isEnabled());
        get<QPushButton>(w, "recordButton")->click();
        QTRY_VERIFY(controller.recording());
        AnalysisPipeline tinyPipe(6 * 1024); // small 6 KiB observer queue (~2 records) to trigger controlled overflow on burst
        tinyPipe.setRules(loadProtocolParserRules());
        tinyPipe.attach(&controller);
        QVERIFY(tinyPipe.isSubscribed());

        // Burst 30 frames before polling tinyPipe so observer overflows while .pbc recording succeeds losslessly
        const auto recBeforeBurst = controller.statistics().recordedRecords;
        for (int k = 0; k < 30; ++k) {
            QCOMPARE(peer.writeDatagram(frame1, QHostAddress::LocalHost, port), qint64(8));
        }
        QTRY_VERIFY(controller.statistics().recordedRecords >= recBeforeBurst + 30);
        const auto overflowBatch = tinyPipe.poll();
        QVERIFY(overflowBatch.gapOccurred);
        QVERIFY(!overflowBatch.gapReason.isEmpty());
        QVERIFY(tinyPipe.isSubscribed()); // Recovered by re-subscribing on the active session!

        // Send 1 more frame after recovery -> tinyPipe receives it cleanly!
        const auto recBeforePost = controller.statistics().recordedRecords;
        QCOMPARE(peer.writeDatagram(frame2, QHostAddress::LocalHost, port), qint64(8));
        QTRY_VERIFY(controller.statistics().recordedRecords >= recBeforePost + 1);
        const auto postRecoveryBatch = tinyPipe.poll();
        QVERIFY(!postRecoveryBatch.samples.isEmpty());
        tinyPipe.detach();

        get<QPushButton>(w, "recordButton")->click();
        QTRY_VERIFY(!controller.recording());
        QTRY_VERIFY(controller.captures().size() >= 2 && controller.captures().back().complete);
        const QString capPath2 = QString::fromUtf8(controller.captures().back().path);
        AnalysisBatch fullReplayBatch;
        QVERIFY2(replayPipe.replayCaptureFile(capPath2, &fullReplayBatch, &capSummary, &replayErr), qPrintable(replayErr));
        QCOMPARE(fullReplayBatch.decodedFrames.size(), 31); // Offline .pbc recovered ALL 31 frames!

        // 5) 4-slot full test: fill remaining observer slots and verify explicit "分析未启动" status
        QVector<std::uint64_t> extraObs;
        for (int s = 0; s < 4; ++s) {
            QString obsErr;
            const auto id = controller.observeRaw(65536, &obsErr);
            if (id) extraObs.push_back(id);
        }
        AnalysisPipeline blockedPipe;
        blockedPipe.attach(&controller);
        QVERIFY(blockedPipe.isSlotFull());
        QVERIFY(blockedPipe.statusMessage().contains(QStringLiteral("分析未启动")));
        blockedPipe.detach();
        for (auto id : extraObs) controller.removeRawObserver(id);

        // 6) Quantified waveform performance benchmark: 8 channels x 200 Hz x 30 s window
        ui::WaveformPlotWidget benchPlot;
        benchPlot.resize(900, 380);
        benchPlot.setWindowSeconds(30);
        QVector<ParsedSample> benchSamples;
        benchSamples.reserve(8 * 6000);
        const std::uint64_t t0 = 1'000'000'000ull;
        for (int tick = 0; tick < 6000; ++tick) { // 200 Hz * 30 s = 6000 ticks/ch
            const std::uint64_t ts = t0 + std::uint64_t(tick) * 5000ull;
            for (int ch = 0; ch < 8; ++ch) {
                ParsedSample s;
                s.channelKey = QStringLiteral("bench/ch%1").arg(ch);
                s.ruleName = QStringLiteral("Bench");
                s.fieldName = QStringLiteral("CH%1").arg(ch);
                s.value = std::sin(double(tick) * 0.05 + double(ch)) * 50.0 + double(ch) * 10.0;
                s.timestampUs = ts;
                benchSamples.push_back(s);
            }
        }
        benchPlot.appendSamples(benchSamples);
        QCOMPARE(benchPlot.channelCount(), 8);
        QVERIFY2(benchPlot.estimatedMemoryBytes() <= 16ull * 1024 * 1024,
                 qPrintable(QStringLiteral("Memory %1 B exceeds 16 MiB").arg(benchPlot.estimatedMemoryBytes())));
        benchPlot.renderToImageForBenchmark(30);
        const double p95 = benchPlot.paintP95Ms();
        qInfo() << "Waveform benchmark (8ch x 200Hz x 30s): memory=" << benchPlot.estimatedMemoryBytes() << "B paintP95=" << p95 << "ms";
        QVERIFY2(p95 <= 12.0, qPrintable(QStringLiteral("Paint P95 %1 ms exceeds 12 ms").arg(p95)));
    }

    void batch3AnsiInteractiveTerminalAndFriendlySerialPorts() {
        // 1) Streaming ANSI SGR parser across split chunks + 256-color + UTF-8 Chinese + keyword highlight
        ui::AnsiSgrParser ansi;
        const auto s1 = ansi.feed(QStringLiteral("前导\x1b[3"), true);
        QCOMPARE(s1.size(), 1);
        QCOMPARE(s1[0].text, QStringLiteral("前导"));
        QVERIFY(!s1[0].hasFg);
        const auto s2 = ansi.feed(QStringLiteral("1m告警中文\x1b[0m \x1b[38;5;46mOK\x1b[0m"), true);
        QCOMPARE(s2.size(), 3);
        QCOMPARE(s2[0].text, QStringLiteral("告警中文"));
        QVERIFY(s2[0].hasFg);
        QCOMPARE(s2[1].text, QStringLiteral(" "));
        QVERIFY(!s2[1].hasFg);
        QCOMPARE(s2[2].text, QStringLiteral("OK"));
        QVERIFY(s2[2].hasFg);
        QCOMPARE(s2[2].fg, QColor(0, 255, 0));
        QVERIFY(ui::AnsiSgrParser::keywordHighlightColor(QStringLiteral("[ERROR] timeout"), true).isValid());
        QVERIFY(ui::AnsiSgrParser::keywordHighlightColor(QStringLiteral("[WARN] low volt"), false).isValid());
        QVERIFY(!ui::AnsiSgrParser::keywordHighlightColor(QStringLiteral("[INFO] normal"), true).isValid());

        // 2) Interactive terminal mode + friendly serial port name roundtrip
        QTcpServer srv;
        QVERIFY(srv.listen(QHostAddress::LocalHost, 0));
        QByteArray receivedOnServer;
        QObject::connect(&srv, &QTcpServer::newConnection, &srv, [&] {
            auto* sock = srv.nextPendingConnection();
            QObject::connect(sock, &QTcpSocket::readyRead, sock, [sock, &receivedOnServer] {
                receivedOnServer.append(sock->readAll());
            });
        });

        SessionController controller;
        MainWindow w(&controller);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));

        auto* interactive = get<QCheckBox>(w, "interactiveShellMode");
        auto* streamView = get<QPlainTextEdit>(w, "normalStreamView");
        QVERIFY(!interactive->isChecked()); // Default OFF

        // Connect profile 2 (TCP Client) to local server
        auto* profileList = get<QListWidget>(w, "profileList");
        int tcpClientIdx = -1;
        for (int i = 0; i < profileList->count(); ++i) {
            if (profileList->item(i)->text().contains(QStringLiteral("TCP 客户端"))) { tcpClientIdx = i; break; }
        }
        QVERIFY(tcpClientIdx >= 0);
        profileList->setCurrentRow(tcpClientIdx);
        get<QLineEdit>(w, "remoteAddress")->setText(QStringLiteral("127.0.0.1"));
        get<QSpinBox>(w, "remotePort")->setValue(srv.serverPort());
        get<QPushButton>(w, "connectButton")->click();
        QTRY_VERIFY(controller.connected());

        // Enable interactive shell, type 'A', Enter, Ctrl+C (no selection)
        interactive->setChecked(true);
        QTest::keyPress(streamView, Qt::Key_A, Qt::NoModifier, 0);
        QTest::keyPress(streamView, Qt::Key_Return, Qt::NoModifier, 0);
        QTest::keyPress(streamView, Qt::Key_C, Qt::ControlModifier, 0);
        QTRY_VERIFY(receivedOnServer.contains("a") || receivedOnServer.contains("A"));
        QTRY_VERIFY(receivedOnServer.contains('\r'));
        QTRY_VERIFY(receivedOnServer.contains('\x03'));

        // With text selected in streamView, Ctrl+C copies instead of sending 0x03
        const int beforeCopyCount = receivedOnServer.count('\x03');
        streamView->setPlainText(QStringLiteral("COPY_ME_TEXT"));
        streamView->selectAll();
        QTest::keyPress(streamView, Qt::Key_C, Qt::ControlModifier, 0);
        QTest::qWait(80);
        QCOMPARE(receivedOnServer.count('\x03'), beforeCopyCount);

        get<QPushButton>(w, "connectButton")->click();
        QTRY_VERIFY(!controller.connected());

        // 3) Friendly serial port name saves real port name ("COM5") in ConnectionConfig
        int serialIdx = -1;
        for (int i = 0; i < profileList->count(); ++i) {
            if (profileList->item(i)->text().contains(QStringLiteral("串口"))) { serialIdx = i; break; }
        }
        QVERIFY(serialIdx >= 0);
        profileList->setCurrentRow(serialIdx);
        auto* spCombo = get<QComboBox>(w, "serialPort");
        spCombo->clear();
        spCombo->addItem(QStringLiteral("COM5 · USB-SERIAL CH340"), QStringLiteral("COM5"));
        spCombo->setCurrentIndex(0);
        get<QPushButton>(w, "saveProfiles")->click();
        QString loadErr;
        const auto savedProfiles = loadProfiles(&loadErr);
        QVERIFY2(loadErr.isEmpty(), qPrintable(loadErr));
        QCOMPARE(QString::fromStdString(savedProfiles[serialIdx].serialPort), QStringLiteral("COM5"));
    }

    void batch3SendLeaseAndFileTransferXmodemAcceptance() {
        QTcpServer srv;
        QVERIFY(srv.listen(QHostAddress::LocalHost, 0));
        QTcpSocket* peerSock = nullptr;
        QByteArray serverRx;
        QObject::connect(&srv, &QTcpServer::newConnection, &srv, [&] {
            peerSock = srv.nextPendingConnection();
            QObject::connect(peerSock, &QTcpSocket::readyRead, peerSock, [&] {
                if (peerSock) serverRx.append(peerSock->readAll());
            });
        });

        SessionController controller;
        ConnectionConfig cfg;
        cfg.kind = TransportKind::TcpClient;
        cfg.name = "LeaseXmodemTest";
        cfg.localAddress = "0.0.0.0";
        cfg.localPort = 0;
        cfg.remoteAddress = "127.0.0.1";
        cfg.remotePort = srv.serverPort();
        cfg.framingMode = "none";

        // Configure an auto-reply rule to verify lease suspends it while held
        AutoReplyRule ar;
        ar.enabled = true;
        ar.name = QStringLiteral("PingReply");
        ar.matchMode = QStringLiteral("text_contains");
        ar.pattern = QStringLiteral("PING");
        ar.response.hex = false;
        ar.response.input = QStringLiteral("PONG");
        controller.setAutoReplyRules({ar});
        controller.setAutoReplyEnabled(true);

        controller.start(cfg);
        QTRY_VERIFY(controller.connected() && peerSock != nullptr);

        // 1) P0-4 SendLease exclusivity, auto-reply suspension, and auto-invalidation on stop
        QString leaseErr;
        const auto lease = controller.acquireExclusiveSendLease(SendOwnerKind::FileTransfer, 0, &leaseErr);
        QVERIFY2(lease.valid(), qPrintable(leaseErr));
        QVERIFY(controller.hasExclusiveSendLease());
        QCOMPARE(controller.activeSendLeaseOwner(), SendOwnerKind::FileTransfer);

        // Second lease & concurrent normal send / periodic send must be rejected
        QString secondErr;
        QVERIFY(!controller.acquireExclusiveSendLease(SendOwnerKind::Workflow, 0, &secondErr).valid());
        QVERIFY(!secondErr.isEmpty());
        QVERIFY(!controller.send(QByteArray("BLOCKED")));
        QVERIFY(!controller.startPeriodic(QByteArray("BLOCKED"), 100, 3));

        // Auto-reply must be suspended while lease is active
        const auto arBefore = controller.autoReplyCount();
        peerSock->write("PING");
        peerSock->flush();
        QTest::qWait(80);
        QCOMPARE(controller.autoReplyCount(), arBefore);

        // Lease holder CAN send via sendWithLease
        QVERIFY(controller.sendWithLease(lease, QByteArray("LEASE_OK")));
        QTRY_VERIFY(serverRx.contains("LEASE_OK"));

        // Releasing lease restores normal send & auto-reply
        controller.releaseExclusiveSendLease(lease);
        QVERIFY(!controller.hasExclusiveSendLease());
        peerSock->write("PING");
        peerSock->flush();
        QTRY_VERIFY(controller.autoReplyCount() == arBefore + 1);
        QTRY_VERIFY(serverRx.contains("PONG"));

        // 2) RawChunked file transfer + mid-transfer cancel dual byte reporting
        QTemporaryDir tmpDir;
        QVERIFY(tmpDir.isValid());
        const QString rawFilePath = tmpDir.filePath(QStringLiteral("payload.bin"));
        QByteArray rawData(1024, '\0');
        for (int i = 0; i < rawData.size(); ++i) rawData[i] = char(i & 0xFF);
        {
            QFile f(rawFilePath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            QCOMPARE(f.write(rawData), qint64(rawData.size()));
        }

        serverRx.clear();
        FileTransferEngine ft;
        FileTransferProgress lastProg;
        ft.setOnProgress([&](const FileTransferProgress& p) { lastProg = p; });
        FileTransferOptions rawOpts;
        rawOpts.filePath = rawFilePath;
        rawOpts.mode = FileTransferMode::RawChunked;
        rawOpts.chunkBytes = 128;
        rawOpts.intervalMs = 40;
        QString ftErr;
        QVERIFY2(ft.start(&controller, rawOpts, &ftErr), qPrintable(ftErr));
        QTRY_VERIFY(lastProg.queuedBytes >= 128);
        ft.cancel();
        QVERIFY(!ft.active());
        QVERIFY(lastProg.canceled);
        QCOMPARE(lastProg.queuedBytes + lastProg.unsubmittedBytes, std::uint64_t(1024));
        QVERIFY(lastProg.unsubmittedBytes > 0);
        QVERIFY(!controller.hasExclusiveSendLease());

        // Drain the chunk already handed to the transport before cancel, then run a full transfer
        QTRY_VERIFY(serverRx.size() >= int(lastProg.queuedBytes));
        QTest::qWait(40);
        serverRx.clear();
        rawOpts.intervalMs = 5;
        QVERIFY2(ft.start(&controller, rawOpts, &ftErr), qPrintable(ftErr));
        QTRY_VERIFY_WITH_TIMEOUT(!ft.active(), 5000);
        QVERIFY2(lastProg.succeeded, qPrintable(lastProg.errorText));
        QTRY_COMPARE(serverRx, rawData);

        // 3) XMODEM-128 CRC16 loopback with 1 injected NAK retry + framing rejection + local overflow abort
        const QString xmFilePath = tmpDir.filePath(QStringLiteral("fw.bin"));
        QByteArray xmData(200, '\0'); // 2 XMODEM-128 blocks
        for (int i = 0; i < xmData.size(); ++i) xmData[i] = char((i * 7 + 3) & 0xFF);
        {
            QFile f(xmFilePath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            QCOMPARE(f.write(xmData), qint64(xmData.size()));
        }

        // Mock XMODEM-CRC receiver attached to peerSock
        serverRx.clear();
        QByteArray assembledXmodem;
        bool injectedNak = false;
        QMetaObject::Connection xmConn = QObject::connect(peerSock, &QTcpSocket::readyRead, peerSock, [&] {
            while (!serverRx.isEmpty()) {
                const unsigned char hdr = static_cast<unsigned char>(serverRx[0]);
                if (hdr == 0x04) { // EOT
                    serverRx.remove(0, 1);
                    peerSock->write("\x06", 1);
                    peerSock->flush();
                    continue;
                }
                if (hdr == 0x01 && serverRx.size() >= 133) {
                    const QByteArray pkt = serverRx.left(133);
                    serverRx.remove(0, 133);
                    const QByteArray payload = pkt.mid(3, 128);
                    const std::uint16_t rxCrc = (std::uint16_t(static_cast<unsigned char>(pkt[131])) << 8) |
                                                std::uint16_t(static_cast<unsigned char>(pkt[132]));
                    if (rxCrc != crc16Xmodem(payload)) {
                        peerSock->write("\x15", 1);
                        peerSock->flush();
                        continue;
                    }
                    if (!injectedNak) {
                        injectedNak = true;
                        peerSock->write("\x15", 1); // Force 1 NAK retry on block 1!
                        peerSock->flush();
                        continue;
                    }
                    assembledXmodem.append(payload);
                    peerSock->write("\x06", 1);
                    peerSock->flush();
                    continue;
                }
                break;
            }
        });

        FileTransferOptions xmOpts;
        xmOpts.filePath = xmFilePath;
        xmOpts.mode = FileTransferMode::Xmodem128;
        xmOpts.timeoutMs = 1500;
        xmOpts.maxRetries = 4;
        QVERIFY2(ft.start(&controller, xmOpts, &ftErr), qPrintable(ftErr));
        peerSock->write("C", 1); // Initiate XMODEM-CRC
        peerSock->flush();
        QTRY_VERIFY_WITH_TIMEOUT(!ft.active(), 5000);
        QObject::disconnect(xmConn);
        QVERIFY2(lastProg.succeeded, qPrintable(lastProg.errorText));
        QCOMPARE(lastProg.confirmedBytes, std::uint64_t(xmData.size()));
        QCOMPARE(lastProg.retries, 1);
        QCOMPARE(assembledXmodem.left(xmData.size()), xmData);

        // Local observer overflow MUST immediately abort XMODEM without retrying
        FileTransferOptions ovfOpts = xmOpts;
        ovfOpts.observerBudgetBytes = 4096; // ~2 records budget
        QVERIFY2(ft.start(&controller, ovfOpts, &ftErr), qPrintable(ftErr));
        // Flood peer -> client so tiny observer overflows immediately
        for (int k = 0; k < 25; ++k) {
            peerSock->write(QByteArray(512, 'Z'));
            peerSock->flush();
            QTest::qWait(2);
        }
        QTRY_VERIFY_WITH_TIMEOUT(!ft.active(), 3000);
        QVERIFY(!lastProg.succeeded);
        QVERIFY(!lastProg.canceled);
        QVERIFY(lastProg.errorText.contains(QStringLiteral("溢出")));
        QCOMPARE(lastProg.retries, 0);

        // Framing-mode rejection: reconnect with framingMode = "timeout" -> XMODEM must reject start
        controller.stop();
        QTRY_VERIFY(!controller.connected());
        cfg.framingMode = "timeout";
        cfg.framingTimeoutMs = 20;
        controller.start(cfg);
        QTRY_VERIFY(controller.connected());
        QString frameRejectErr;
        QVERIFY(!ft.start(&controller, xmOpts, &frameRejectErr));
        QVERIFY(frameRejectErr.contains(QStringLiteral("无分帧")));
        controller.stop();
    }

    void batch3ModbusWorkbenchExplicitWriteAndQuickCommand() {
        // Mock Modbus TCP slave with 4 holding registers:
        // [0]=0x4228, [1]=0x0000 -> IEEE754 float32 ABCD = 42.0
        // [2]=0xFFFE (-2 as i16), [3]=0x000A (10)
        QVector<std::uint16_t> slaveRegs{0x4228, 0x0000, 0xFFFE, 0x000A};
        int writeCount = 0;

        QTcpServer mockSlave;
        QVERIFY(mockSlave.listen(QHostAddress::LocalHost, 0));
        QObject::connect(&mockSlave, &QTcpServer::newConnection, &mockSlave, [&] {
            auto* sock = mockSlave.nextPendingConnection();
            QObject::connect(sock, &QTcpSocket::readyRead, sock, [sock, &slaveRegs, &writeCount] {
                const QByteArray req = sock->readAll();
                if (req.size() < 12) return;
                const std::uint8_t func = static_cast<std::uint8_t>(req[7]);
                const std::uint16_t addr = (std::uint16_t(static_cast<unsigned char>(req[8])) << 8) |
                                           std::uint16_t(static_cast<unsigned char>(req[9]));
                const std::uint16_t valOrQty = (std::uint16_t(static_cast<unsigned char>(req[10])) << 8) |
                                               std::uint16_t(static_cast<unsigned char>(req[11]));
                if (func == 0x03) {
                    QByteArray pdu;
                    pdu.append(char(0x03));
                    pdu.append(char(valOrQty * 2));
                    for (int i = 0; i < valOrQty; ++i) {
                        const std::uint16_t v = (addr + i < slaveRegs.size()) ? slaveRegs[addr + i] : 0;
                        pdu.append(char((v >> 8) & 0xFF));
                        pdu.append(char(v & 0xFF));
                    }
                    QByteArray resp;
                    resp.append(req[0]); resp.append(req[1]); // txId
                    resp.append('\0'); resp.append('\0');     // protoId
                    const std::uint16_t len = std::uint16_t(1 + pdu.size());
                    resp.append(char((len >> 8) & 0xFF));
                    resp.append(char(len & 0xFF));
                    resp.append(req[6]); // unitId
                    resp.append(pdu);
                    sock->write(resp);
                    sock->flush();
                } else if (func == 0x06) {
                    ++writeCount;
                    if (addr < slaveRegs.size()) slaveRegs[addr] = valOrQty;
                    sock->write(req); // Echo write single register response
                    sock->flush();
                }
            });
        });

        SessionController controller;
        MainWindow w(&controller);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));

        get<QPushButton>(w, "modbusWorkspaceMode")->click();
        get<QLineEdit>(w, "modbusHostEdit")->setText(QStringLiteral("127.0.0.1"));
        get<QSpinBox>(w, "modbusPortSpin")->setValue(mockSlave.serverPort());
        get<QSpinBox>(w, "modbusStartAddr")->setValue(0);
        get<QSpinBox>(w, "modbusQuantity")->setValue(4);
        get<QPushButton>(w, "modbusConnectButton")->click();
        QTRY_VERIFY(get<QPushButton>(w, "modbusReadOnceButton")->isEnabled());

        // 1) Read Holding Registers (03) -> verify HEX, u16, i16, f32(ABCD)
        get<QPushButton>(w, "modbusReadOnceButton")->click();
        auto* tbl = get<QTableWidget>(w, "modbusRegisterTable");
        QTRY_COMPARE(tbl->rowCount(), 4);
        QCOMPARE(tbl->item(0, 1)->text(), QStringLiteral("0x4228"));
        QCOMPARE(tbl->item(0, 4)->text().toDouble(), 42.0);
        QCOMPARE(tbl->item(2, 3)->text(), QStringLiteral("-2"));

        // 2) Double-click row 0 -> cancel explicit write confirmation -> ZERO writes sent!
        QTimer::singleShot(40, &w, [] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                QCOMPARE(dlg->objectName(), QStringLiteral("modbusWriteConfirmDialog"));
                dlg->reject();
            }
        });
        QMetaObject::invokeMethod(tbl, "cellDoubleClicked", Q_ARG(int, 0), Q_ARG(int, 1));
        QTest::qWait(120);
        QCOMPARE(writeCount, 0);
        QCOMPARE(slaveRegs[0], std::uint16_t(0x4228));

        // 3) Double-click row 0 -> confirm write with 1234 -> 0x06 sent & mock slave updated!
        QTimer::singleShot(40, &w, [] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                QCOMPARE(dlg->objectName(), QStringLiteral("modbusWriteConfirmDialog"));
                if (auto* sp = dlg->findChild<QSpinBox*>(QStringLiteral("modbusWriteValueSpin")))
                    sp->setValue(1234);
                dlg->accept();
            }
        });
        QMetaObject::invokeMethod(tbl, "cellDoubleClicked", Q_ARG(int, 0), Q_ARG(int, 1));
        QTRY_COMPARE(writeCount, 1);
        QCOMPARE(slaveRegs[0], std::uint16_t(1234));

        // 4) Save to Quick Commands
        const int cmdCountBefore = loadCommands().size();
        get<QPushButton>(w, "modbusSaveCommandButton")->click();
        const auto cmdsAfter = loadCommands();
        QCOMPARE(cmdsAfter.size(), cmdCountBefore + 1);
        QCOMPARE(cmdsAfter.last().group, QStringLiteral("Modbus"));

        get<QPushButton>(w, "modbusConnectButton")->click();
    }

    void batch4MqttWorkbenchAndCredentialIsolation() {
        QTcpServer mockBroker;
        QVERIFY(mockBroker.listen(QHostAddress::LocalHost, 0));
        bool sawConnectWithCreds = false;
        bool sawSubscribe = false;
        bool sawPublishQos1 = false;

        QObject::connect(&mockBroker, &QTcpServer::newConnection, &mockBroker, [&] {
            auto* sock = mockBroker.nextPendingConnection();
            auto buf = std::make_shared<QByteArray>();
            QObject::connect(sock, &QTcpSocket::readyRead, sock, [sock, buf, &sawConnectWithCreds, &sawSubscribe, &sawPublishQos1] {
                buf->append(sock->readAll());
                while (buf->size() >= 2) {
                    const unsigned char b0 = static_cast<unsigned char>((*buf)[0]);
                    const std::uint8_t type = (b0 >> 4) & 0x0F;
                    std::uint32_t rem = 0, mult = 1;
                    int pos = 1;
                    bool complete = false;
                    while (pos < buf->size()) {
                        const unsigned char enc = static_cast<unsigned char>((*buf)[pos++]);
                        rem += std::uint32_t(enc & 0x7F) * mult;
                        if ((enc & 0x80) == 0) { complete = true; break; }
                        mult *= 128;
                    }
                    if (!complete || buf->size() < pos + int(rem)) break;
                    const QByteArray pkt = buf->left(pos + int(rem));
                    buf->remove(0, pos + int(rem));
                    const QByteArray body = pkt.mid(pos);
                    if (type == 1) { // CONNECT
                        sawConnectWithCreds = body.contains("mqtt_user") && body.contains("SUPER_SECRET_MQTT_PW");
                        sock->write(QByteArray("\x20\x02\x00\x00", 4)); // CONNACK OK
                        sock->flush();
                    } else if (type == 8) { // SUBSCRIBE
                        sawSubscribe = true;
                        QByteArray suback;
                        suback.append(char(0x90)); suback.append(char(0x03));
                        suback.append(body[0]); suback.append(body[1]); suback.append(char(0x01));
                        sock->write(suback);
                        // Also push an inbound PUBLISH from broker
                        sock->write(buildMqttPublish(QStringLiteral("sensors/hum"), QByteArray("55%"), 0, false, 0));
                        sock->flush();
                    } else if (type == 3) { // PUBLISH
                        const int qos = (b0 >> 1) & 0x03;
                        const int tlen = (int(static_cast<unsigned char>(body[0])) << 8) | int(static_cast<unsigned char>(body[1]));
                        if (qos == 1 && body.size() >= 2 + tlen + 2) {
                            sawPublishQos1 = true;
                            const std::uint16_t pid = (std::uint16_t(static_cast<unsigned char>(body[2 + tlen])) << 8) |
                                                      std::uint16_t(static_cast<unsigned char>(body[3 + tlen]));
                            sock->write(buildMqttPubAck(pid));
                            sock->flush();
                        }
                    }
                }
            });
        });

        SessionController controller;
        MainWindow w(&controller);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));

        get<QPushButton>(w, "mqttWorkspaceMode")->click();
        get<QLineEdit>(w, "mqttHostEdit")->setText(QStringLiteral("127.0.0.1"));
        get<QSpinBox>(w, "mqttPortSpin")->setValue(mockBroker.serverPort());
        get<QLineEdit>(w, "mqttUsernameEdit")->setText(QStringLiteral("mqtt_user"));
        get<QLineEdit>(w, "mqttPasswordEdit")->setText(QStringLiteral("SUPER_SECRET_MQTT_PW"));
        get<QPushButton>(w, "mqttConnectButton")->click();
        QTRY_VERIFY(get<QPushButton>(w, "mqttSubscribeButton")->isEnabled());
        QVERIFY(sawConnectWithCreds);

        // Subscribe and receive inbound PUBLISH
        get<QPushButton>(w, "mqttSubscribeButton")->click();
        auto* tbl = get<QTableWidget>(w, "mqttMessageTable");
        QTRY_VERIFY(sawSubscribe && tbl->rowCount() >= 1);
        QCOMPARE(tbl->item(0, 1)->text(), QStringLiteral("RX"));
        QCOMPARE(tbl->item(0, 2)->text(), QStringLiteral("sensors/hum"));
        QCOMPARE(tbl->item(0, 4)->text(), QStringLiteral("55%"));

        // Publish QoS 1 message and verify PUBACK
        get<QComboBox>(w, "mqttPubQosCombo")->setCurrentIndex(1);
        get<QPushButton>(w, "mqttPublishButton")->click();
        QTRY_VERIFY(sawPublishQos1);
        auto* mqttPage = static_cast<ui::MqttWorkbenchPage*>(w.findChild<QWidget*>(QStringLiteral("mqttWorkbenchPage")));
        QVERIFY(mqttPage != nullptr);
        QTRY_VERIFY(mqttPage->pubAckCount() >= 1);

        // Credential isolation: exported .pbproj.json MUST NEVER contain MQTT credentials
        QTemporaryDir expDir;
        QVERIFY(expDir.isValid());
        const QString bundlePath = expDir.filePath(QStringLiteral("mqtt_check.pbproj.json"));
        QString expErr;
        QVERIFY2(exportWorkspaceProjectBundle(activeWorkspaceProjectId(), bundlePath, &expErr), qPrintable(expErr));
        QFile bf(bundlePath);
        QVERIFY(bf.open(QIODevice::ReadOnly));
        const QByteArray bundleRaw = bf.readAll();
        QVERIFY(!bundleRaw.contains("SUPER_SECRET_MQTT_PW"));
        QVERIFY(!bundleRaw.contains("mqtt_user"));

        get<QPushButton>(w, "mqttConnectButton")->click();
    }

    void batch4LocalMcpBridgeReadOnlyAuthAndWriteGuard() {
        LocalMcpBridge bridge;
        int sendCalls = 0;
        QString lastReadSid;
        LocalMcpBridge::Handlers h;
        h.listSessions = [] {
            return QJsonArray{
                QJsonObject{{"sessionId", "tab-1"}, {"tabIndex", 1}, {"name", "DeviceA"}, {"connected", true}},
                QJsonObject{{"sessionId", "tab-2"}, {"tabIndex", 2}, {"name", "DeviceB"}, {"connected", true}}
            };
        };
        h.sessionExists = [](const QString& sid) {
            return sid == QStringLiteral("tab-1") || sid == QStringLiteral("tab-2");
        };
        h.readRecentRecords = [&](const QString& sid, int limit, bool redactSensitive) {
            lastReadSid = sid;
            const QString raw = (sid == QStringLiteral("tab-1"))
                ? QStringLiteral("Authorization: Bearer SECRET_XYZ_999\r\n")
                : QStringLiteral("SENSOR_B_OK");
            QString outUtf8 = raw;
            QString outHex = QString::fromLatin1(raw.toUtf8().toHex(' ').toUpper());
            bool redacted = false;
            if (redactSensitive) {
                const auto rd = redactSensitiveTextForMcp(raw);
                if (rd.redacted) { outUtf8 = rd.utf8; outHex = QStringLiteral("[REDACTED_SENSITIVE_HEX]"); redacted = true; }
            }
            return QJsonArray{QJsonObject{{"sessionId", sid}, {"sequence", "1"}, {"limitEcho", limit}, {"hex", outHex}, {"utf8", outUtf8}, {"redacted", redacted}}};
        };
        h.getParsedFields = [](const QString& sid) {
            return QJsonArray{QJsonObject{{"sessionId", sid}, {"rule", "Sensor"}, {"field", "Temp"}, {"value", "24.5 C"}}};
        };
        h.sendPayload = [&](const QString& sid, const QString& payload, bool hex) {
            ++sendCalls;
            return QJsonObject{{"ok", true}, {"sessionId", sid}, {"payload", payload}, {"hex", hex}};
        };
        bridge.setHandlers(std::move(h));
        QVERIFY(!bridge.isListening());     // Default OFF
        QVERIFY(!bridge.allowWriteTools()); // Default Read-Only
        QVERIFY(bridge.redactSensitive());  // Default Redaction ON

        QString err;
        QVERIFY2(bridge.start(0, &err), qPrintable(err));
        const auto port = bridge.serverPort();
        const QString token = bridge.bearerToken();
        QVERIFY(port > 0 && token.size() >= 32);

        auto httpReq = [&](const QByteArray& rawReq) -> QByteArray {
            QTcpSocket sock;
            sock.connectToHost(QHostAddress::LocalHost, port);
            if (!sock.waitForConnected(2000)) return {};
            sock.write(rawReq);
            sock.flush();
            QByteArray resp;
            QElapsedTimer t; t.start();
            while (t.elapsed() < 2000) {
                QCoreApplication::processEvents();
                if (sock.waitForReadyRead(50)) resp.append(sock.readAll());
                if (sock.state() == QAbstractSocket::UnconnectedState) break;
            }
            resp.append(sock.readAll());
            return resp;
        };

        auto postRpc = [&](const QJsonObject& rpc, const QString& auth) -> QPair<int, QJsonObject> {
            const QByteArray body = QJsonDocument(rpc).toJson(QJsonDocument::Compact);
            QByteArray req = "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\n";
            if (!auth.isEmpty()) req += "Authorization: " + auth.toUtf8() + "\r\n";
            req += "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body;
            const QByteArray raw = httpReq(req);
            const int sep = raw.indexOf("\r\n\r\n");
            if (sep < 0) return {0, {}};
            const int code = raw.left(sep).split(' ').value(1).toInt();
            return {code, QJsonDocument::fromJson(raw.mid(sep + 4)).object()};
        };

        // 1) Missing or wrong Bearer token -> 401 Unauthorized
        const auto unauth = postRpc(QJsonObject{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/list"}}, {});
        QCOMPARE(unauth.first, 401);
        const auto badAuth = postRpc(QJsonObject{{"jsonrpc", "2.0"}, {"id", 2}, {"method", "tools/list"}}, QStringLiteral("Bearer wrong"));
        QCOMPARE(badAuth.first, 401);

        // 2) Valid Bearer token -> tools/list hides send_payload in read-only mode
        const auto listRes = postRpc(QJsonObject{{"jsonrpc", "2.0"}, {"id", 3}, {"method", "tools/list"}}, QStringLiteral("Bearer ") + token);
        QCOMPARE(listRes.first, 200);
        const auto tools = listRes.second.value("result").toObject().value("tools").toArray();
        QCOMPARE(tools.size(), 3);

        // 3) Read-only tool calls + sensitive redaction on both UTF-8 and HEX
        const auto sessRes = postRpc(QJsonObject{{"jsonrpc", "2.0"}, {"id", 4}, {"method", "tools/call"},
            {"params", QJsonObject{{"name", "list_sessions"}, {"arguments", QJsonObject{}}}}}, QStringLiteral("Bearer ") + token);
        QCOMPARE(sessRes.first, 200);
        QCOMPARE(sessRes.second.value("result").toObject().value("structuredContent").toArray().size(), 2);

        const auto rec1Res = postRpc(QJsonObject{{"jsonrpc", "2.0"}, {"id", 5}, {"method", "tools/call"},
            {"params", QJsonObject{{"name", "read_recent_records"}, {"arguments", QJsonObject{{"sessionId", "tab-1"}}}}}}, QStringLiteral("Bearer ") + token);
        QCOMPARE(rec1Res.first, 200);
        const auto rec1Obj = rec1Res.second.value("result").toObject().value("structuredContent").toArray()[0].toObject();
        QCOMPARE(rec1Obj.value("sessionId").toString(), QStringLiteral("tab-1"));
        QVERIFY(rec1Obj.value("redacted").toBool());
        QVERIFY(!rec1Obj.value("utf8").toString().contains(QStringLiteral("SECRET_XYZ_999")));
        QCOMPARE(rec1Obj.value("hex").toString(), QStringLiteral("[REDACTED_SENSITIVE_HEX]"));

        // Explicit sessionId="tab-2" reads ONLY tab-2, and unknown sessionId -> -32602
        const auto rec2Res = postRpc(QJsonObject{{"jsonrpc", "2.0"}, {"id", 6}, {"method", "tools/call"},
            {"params", QJsonObject{{"name", "read_recent_records"}, {"arguments", QJsonObject{{"sessionId", "tab-2"}}}}}}, QStringLiteral("Bearer ") + token);
        QCOMPARE(rec2Res.first, 200);
        QCOMPARE(rec2Res.second.value("result").toObject().value("structuredContent").toArray()[0].toObject().value("utf8").toString(), QStringLiteral("SENSOR_B_OK"));

        const auto badSidRes = postRpc(QJsonObject{{"jsonrpc", "2.0"}, {"id", 7}, {"method", "tools/call"},
            {"params", QJsonObject{{"name", "read_recent_records"}, {"arguments", QJsonObject{{"sessionId", "tab-99"}}}}}}, QStringLiteral("Bearer ") + token);
        QCOMPARE(badSidRes.second.value("error").toObject().value("code").toInt(), -32602);

        // Pinned session rejects cross-session requests with -32002
        bridge.setPinnedSessionId(QStringLiteral("tab-1"));
        const auto crossRes = postRpc(QJsonObject{{"jsonrpc", "2.0"}, {"id", 8}, {"method", "tools/call"},
            {"params", QJsonObject{{"name", "read_recent_records"}, {"arguments", QJsonObject{{"sessionId", "tab-2"}}}}}}, QStringLiteral("Bearer ") + token);
        QCOMPARE(crossRes.second.value("error").toObject().value("code").toInt(), -32002);
        bridge.setPinnedSessionId({});

        // 4) send_payload MUST be rejected with -32001 when read-only
        const auto deniedRes = postRpc(QJsonObject{{"jsonrpc", "2.0"}, {"id", 9}, {"method", "tools/call"},
            {"params", QJsonObject{{"name", "send_payload"}, {"arguments", QJsonObject{{"sessionId", "tab-2"}, {"payload", "AA 55"}, {"hex", true}}}}}}, QStringLiteral("Bearer ") + token);
        QCOMPARE(deniedRes.first, 200);
        QCOMPARE(deniedRes.second.value("error").toObject().value("code").toInt(), -32001);
        QCOMPARE(sendCalls, 0);

        // 5) Explicit opt-in enables send_payload on target sessionId
        bridge.setAllowWriteTools(true);
        const auto allowedRes = postRpc(QJsonObject{{"jsonrpc", "2.0"}, {"id", 10}, {"method", "tools/call"},
            {"params", QJsonObject{{"name", "send_payload"}, {"arguments", QJsonObject{{"sessionId", "tab-2"}, {"payload", "AA 55"}, {"hex", true}}}}}}, QStringLiteral("Bearer ") + token);
        QCOMPARE(allowedRes.first, 200);
        QCOMPARE(sendCalls, 1);
        QCOMPARE(allowedRes.second.value("result").toObject().value("structuredContent").toObject().value("sessionId").toString(), QStringLiteral("tab-2"));
        bridge.stop();
    }

    void gapClosureTargetCorruptionStreamingReplayPeerXmodemYmodemModbus() {
        // 1) Gap 1: Corrupted target project's parser-rules.json blocks switch & preserves file on disk!
        WorkspaceProjectInfo targetProj;
        QString projErr;
        QVERIFY2(createWorkspaceProject(QStringLiteral("CorruptTarget"), {}, QStringLiteral("blank"), {}, &targetProj, &projErr), qPrintable(projErr));
        const QString corruptRulePath = QDir(workspaceProjectDirectory(targetProj.id)).filePath(QStringLiteral("parser-rules.json"));
        const QByteArray brokenBytes("{BROKEN_JSON_DO_NOT_OVERWRITE");
        {
            QFile f(corruptRulePath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            QCOMPARE(f.write(brokenBytes), qint64(brokenBytes.size()));
        }
        QString valErr;
        QVERIFY(!validateWorkspaceProjectAssets(targetProj.id, &valErr));
        QVERIFY(valErr.contains(QStringLiteral("parser-rules.json")));

        {
            SessionController controller;
            MainWindow w(&controller);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            const QString origId = activeWorkspaceProjectId();
            auto* selector = get<QComboBox>(w, "projectSelector");
            const int targetIdx = selector->findData(targetProj.id);
            QVERIFY(targetIdx >= 0);
            selector->setCurrentIndex(targetIdx);
            QTest::qWait(80);
            QCOMPARE(activeWorkspaceProjectId(), origId); // Switch blocked!
            QFile check(corruptRulePath);
            QVERIFY(check.open(QIODevice::ReadOnly));
            QCOMPARE(check.readAll(), brokenBytes); // Corrupted file untouched on disk!
        }

        // 2) Gap 2: ParsedSample::sessionId & streaming chunked replay consistency
        {
            AnalysisPipeline pipe;
            pipe.setSessionId(QStringLiteral("session:TestRig#7"));
            pipe.setPlotMode(AnalysisSourceMode::FireWater);
            DataRecord rec;
            rec.direction = Direction::Receive;
            rec.timestampUs = 1234567;
            rec.connectionId = 42;
            rec.sequence = 1;
            const QByteArray fw("1.25,2.50\n");
            rec.payload = std::make_shared<const Bytes>(reinterpret_cast<const std::uint8_t*>(fw.constData()),
                                                        reinterpret_cast<const std::uint8_t*>(fw.constData()) + fw.size());
            AnalysisBatch b;
            pipe.processRecord(rec, &b);
            QCOMPARE(b.samples.size(), 2);
            QCOMPARE(b.samples[0].sessionId, QStringLiteral("session:TestRig#7"));
            QCOMPARE(b.samples[1].sessionId, QStringLiteral("session:TestRig#7"));
        }

        // 3) Gap 3a: XMODEM multi-peer isolation on TcpServer (Client B CAN/ACK noise ignored!)
        {
            SessionController serverCtrl;
            ConnectionConfig srvCfg;
            srvCfg.kind = TransportKind::TcpServer;
            srvCfg.name = "XmodemPeerIso";
            srvCfg.localAddress = "127.0.0.1";
            srvCfg.localPort = 0;
            srvCfg.framingMode = "none";
            serverCtrl.start(srvCfg);
            QTRY_VERIFY(serverCtrl.connected());
            const auto srvPort = serverCtrl.localEndpoint().port;

            QTcpSocket clientA, clientB;
            clientA.connectToHost(QHostAddress::LocalHost, srvPort);
            QVERIFY(clientA.waitForConnected(2000));
            QTRY_COMPARE(serverCtrl.clients().size(), std::size_t(1));
            const auto idA = serverCtrl.clients().front().id;

            clientB.connectToHost(QHostAddress::LocalHost, srvPort);
            QVERIFY(clientB.waitForConnected(2000));
            QTRY_COMPARE(serverCtrl.clients().size(), std::size_t(2));

            QTemporaryDir td;
            QVERIFY(td.isValid());
            const QString filePath = td.filePath(QStringLiteral("iso.bin"));
            QByteArray payload(180, '\0');
            for (int i = 0; i < payload.size(); ++i) payload[i] = char((i * 11 + 5) & 0xFF);
            { QFile f(filePath); QVERIFY(f.open(QIODevice::WriteOnly)); f.write(payload); }

            // Broadcast XMODEM on TcpServer MUST be rejected
            FileTransferEngine ft;
            FileTransferOptions badOpts;
            badOpts.filePath = filePath;
            badOpts.mode = FileTransferMode::Xmodem128;
            badOpts.broadcast = true;
            QString rejectErr;
            QVERIFY(!ft.start(&serverCtrl, badOpts, &rejectErr));

            QByteArray rxA, assembledA;
            QObject::connect(&clientA, &QTcpSocket::readyRead, &clientA, [&] {
                rxA.append(clientA.readAll());
                while (!rxA.isEmpty()) {
                    const unsigned char h = static_cast<unsigned char>(rxA[0]);
                    if (h == 0x04) { rxA.remove(0, 1); clientA.write("\x06", 1); clientA.flush(); continue; }
                    if (h == 0x01 && rxA.size() >= 133) {
                        assembledA.append(rxA.mid(3, 128));
                        rxA.remove(0, 133);
                        clientA.write("\x06", 1);
                        clientA.flush();
                        continue;
                    }
                    break;
                }
            });

            FileTransferProgress lastProg;
            ft.setOnProgress([&](const FileTransferProgress& p) { lastProg = p; });
            FileTransferOptions goodOpts;
            goodOpts.filePath = filePath;
            goodOpts.mode = FileTransferMode::Xmodem128;
            goodOpts.targetClientId = idA;
            goodOpts.broadcast = false;
            QString err;
            QVERIFY2(ft.start(&serverCtrl, goodOpts, &err), qPrintable(err));

            // Client B spams CAN/NAK/ACK noise BEFORE and DURING Client A's transfer!
            clientB.write("\x18\x18\x06\x15", 4);
            clientB.flush();
            QTest::qWait(40);
            QVERIFY(ft.active()); // MUST NOT be canceled by Client B!

            clientA.write("C", 1);
            clientA.flush();
            clientB.write("\x18\x18", 2); // More CAN noise from Client B mid-transfer!
            clientB.flush();

            QTRY_VERIFY_WITH_TIMEOUT(!ft.active(), 4000);
            QVERIFY2(lastProg.succeeded, qPrintable(lastProg.errorText));
            QCOMPARE(assembledA.left(payload.size()), payload);
            serverCtrl.stop();
        }

        // 4) Gap 3b: YMODEM-1K batch protocol loopback (Block 0 metadata + data + EOT NAK/ACK + empty Block 0)
        {
            QTcpServer srv;
            QVERIFY(srv.listen(QHostAddress::LocalHost, 0));
            QTcpSocket* peer = nullptr;
            QByteArray peerRx, assembledData;
            QString receivedFileName;
            qint64 receivedFileSize = -1;
            int eotCount = 0;
            bool sawEmptyBlock0 = false;
            QObject::connect(&srv, &QTcpServer::newConnection, &srv, [&] {
                peer = srv.nextPendingConnection();
                QObject::connect(peer, &QTcpSocket::readyRead, peer, [&] {
                    peerRx.append(peer->readAll());
                    while (!peerRx.isEmpty()) {
                        const unsigned char h = static_cast<unsigned char>(peerRx[0]);
                        if (h == 0x04) { // EOT
                            peerRx.remove(0, 1);
                            ++eotCount;
                            if (eotCount == 1) { peer->write("\x15", 1); } // YMODEM first EOT -> NAK
                            else { peer->write("\x06""C", 2); }            // Second EOT -> ACK + 'C'
                            peer->flush();
                            continue;
                        }
                        const int blkLen = (h == 0x02) ? 1024 : (h == 0x01 ? 128 : 0);
                        if (blkLen == 0) break;
                        if (peerRx.size() < 3 + blkLen + 2) break;
                        const std::uint8_t seq = static_cast<std::uint8_t>(peerRx[1]);
                        const QByteArray payload = peerRx.mid(3, blkLen);
                        const std::uint16_t rxCrc = (std::uint16_t(static_cast<unsigned char>(peerRx[3 + blkLen])) << 8) |
                                                    std::uint16_t(static_cast<unsigned char>(peerRx[4 + blkLen]));
                        peerRx.remove(0, 5 + blkLen);
                        if (rxCrc != crc16Xmodem(payload)) { peer->write("\x15", 1); peer->flush(); continue; }
                        if (seq == 0 && eotCount == 0) {
                            const int z1 = payload.indexOf('\0');
                            receivedFileName = QString::fromUtf8(payload.left(z1));
                            const int z2 = payload.indexOf('\0', z1 + 1);
                            receivedFileSize = payload.mid(z1 + 1, z2 - z1 - 1).toLongLong();
                            peer->write("\x06""C", 2); // ACK + 'C' for data blocks
                            peer->flush();
                        } else if (seq == 0 && eotCount >= 2) {
                            sawEmptyBlock0 = (payload[0] == '\0');
                            peer->write("\x06", 1);
                            peer->flush();
                        } else {
                            assembledData.append(payload);
                            peer->write("\x06", 1);
                            peer->flush();
                        }
                    }
                });
            });

            SessionController ctrl;
            ConnectionConfig cfg;
            cfg.kind = TransportKind::TcpClient;
            cfg.name = "YmodemTest";
            cfg.localAddress = "0.0.0.0";
            cfg.localPort = 0;
            cfg.remoteAddress = "127.0.0.1";
            cfg.remotePort = srv.serverPort();
            cfg.framingMode = "none";
            ctrl.start(cfg);
            QTRY_VERIFY(ctrl.connected() && peer != nullptr);

            QTemporaryDir td;
            QVERIFY(td.isValid());
            const QString ymPath = td.filePath(QStringLiteral("firmware_v2.bin"));
            QByteArray ymBytes(1200, '\0'); // 1024 B STX + 128 B SOH (with remaining 176 -> 2nd block 1024 B or 128 B)
            for (int i = 0; i < ymBytes.size(); ++i) ymBytes[i] = char((i * 13 + 7) & 0xFF);
            { QFile f(ymPath); QVERIFY(f.open(QIODevice::WriteOnly)); f.write(ymBytes); }

            FileTransferEngine ft;
            FileTransferProgress lastProg;
            ft.setOnProgress([&](const FileTransferProgress& p) { lastProg = p; });
            FileTransferOptions opts;
            opts.filePath = ymPath;
            opts.mode = FileTransferMode::Ymodem1K;
            QString err;
            QVERIFY2(ft.start(&ctrl, opts, &err), qPrintable(err));
            peer->write("C", 1);
            peer->flush();

            QTRY_VERIFY_WITH_TIMEOUT(!ft.active(), 5000);
            QVERIFY2(lastProg.succeeded, qPrintable(lastProg.errorText));
            QCOMPARE(receivedFileName, QStringLiteral("firmware_v2.bin"));
            QCOMPARE(receivedFileSize, qint64(ymBytes.size()));
            QVERIFY(sawEmptyBlock0);
            QCOMPARE(assembledData.left(ymBytes.size()), ymBytes);
            ctrl.stop();
        }

        // 5) Gap 3c: Modbus timeout recovery & exact write echo mismatch rejection
        {
            bool slaveSilent = true;
            bool corruptWriteEcho = true;
            QTcpServer mockSlave;
            QVERIFY(mockSlave.listen(QHostAddress::LocalHost, 0));
            QObject::connect(&mockSlave, &QTcpServer::newConnection, &mockSlave, [&] {
                auto* sock = mockSlave.nextPendingConnection();
                QObject::connect(sock, &QTcpSocket::readyRead, sock, [sock, &slaveSilent, &corruptWriteEcho] {
                    const QByteArray req = sock->readAll();
                    if (slaveSilent || req.size() < 12) return;
                    const std::uint8_t fc = static_cast<std::uint8_t>(req[7]);
                    if (fc == 0x03) {
                        QByteArray resp;
                        resp.append(req[0]); resp.append(req[1]);
                        resp.append('\0'); resp.append('\0');
                        resp.append('\0'); resp.append(char(5));
                        resp.append(req[6]);
                        resp.append(char(0x03)); resp.append(char(2));
                        resp.append(char(0x00)); resp.append(char(0x7B)); // 123
                        sock->write(resp);
                        sock->flush();
                    } else if (fc == 0x06) {
                        QByteArray echo = req;
                        if (corruptWriteEcho) echo[11] = char(0x99); // Wrong echoed value!
                        sock->write(echo);
                        sock->flush();
                    }
                });
            });

            ui::ModbusWorkbenchPage page;
            page.setReplyTimeoutMs(180);
            page.findChild<QLineEdit*>(QStringLiteral("modbusHostEdit"))->setText(QStringLiteral("127.0.0.1"));
            page.findChild<QSpinBox*>(QStringLiteral("modbusPortSpin"))->setValue(mockSlave.serverPort());
            page.findChild<QSpinBox*>(QStringLiteral("modbusQuantity"))->setValue(1);
            page.findChild<QPushButton*>(QStringLiteral("modbusConnectButton"))->click();
            QTRY_VERIFY(page.connected());

            // Enable periodic polling while slave is silent -> MUST time out and keep polling!
            page.findChild<QCheckBox*>(QStringLiteral("modbusPollCheck"))->setChecked(true);
            page.findChild<QPushButton*>(QStringLiteral("modbusReadOnceButton"))->click();
            QTRY_VERIFY_WITH_TIMEOUT(page.timeoutCount() >= 1, 1500);

            // Slave wakes up -> periodic polling automatically recovers and populates table!
            slaveSilent = false;
            auto* tbl = page.findChild<QTableWidget*>(QStringLiteral("modbusRegisterTable"));
            QTRY_VERIFY_WITH_TIMEOUT(tbl->rowCount() == 1 && tbl->item(0, 2)->text() == QStringLiteral("123"), 2500);
            page.findChild<QCheckBox*>(QStringLiteral("modbusPollCheck"))->setChecked(false);

            // Corrupt write echo MUST be rejected (writeMismatchCount increments!)
            QTimer::singleShot(40, &page, [] {
                if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    if (auto* sp = dlg->findChild<QSpinBox*>(QStringLiteral("modbusWriteValueSpin"))) sp->setValue(500);
                    dlg->accept();
                }
            });
            QMetaObject::invokeMethod(tbl, "cellDoubleClicked", Q_ARG(int, 0), Q_ARG(int, 1));
            QTRY_COMPARE(page.writeMismatchCount(), 1);
            QVERIFY(page.findChild<QLabel*>(QStringLiteral("modbusFrameLog"))->text().contains(QStringLiteral("不匹配")));
            page.stopAll();
        }
    }

    void refactoringEightPrinciplesEndToEndLogicClosure() {
        // 1) L-5 + DIP + OCP: Directory-explicit config I/O never mutates activeWorkspaceProjectId(),
        //    and the unified declarative asset registry exposes all 5 portable project assets.
        {
            const QString beforeProj = activeWorkspaceProjectId();
            QCOMPARE(workspaceProjectAssets().size(), 5);

            QTemporaryDir isolatedDir;
            QVERIFY(isolatedDir.isValid());
            ConnectionConfig extCfg;
            extCfg.kind = TransportKind::Udp;
            extCfg.name = "IsolatedDirUdp";
            extCfg.localAddress = "127.0.0.1";
            extCfg.localPort = 19999;
            extCfg.remoteAddress = "127.0.0.1";
            extCfg.remotePort = 29999;

            Command extCmd;
            extCmd.name = QStringLiteral("IsoPing");
            extCmd.hex = false;
            extCmd.input = QStringLiteral("PING");

            AutoReplyRule extAr;
            extAr.name = QStringLiteral("IsoPong");
            extAr.matchMode = QStringLiteral("text_contains");
            extAr.pattern = QStringLiteral("PING");
            extAr.response.hex = false;
            extAr.response.input = QStringLiteral("PONG");

            ProtocolParserRule extPr;
            extPr.id = QStringLiteral("rule-iso");
            extPr.name = QStringLiteral("IsoJson");
            extPr.mode = QStringLiteral("json");
            ProtocolParserField pf;
            pf.id = QStringLiteral("f-val");
            pf.name = QStringLiteral("Val");
            pf.type = QStringLiteral("path");
            pf.path = QStringLiteral("v");
            extPr.fields.push_back(pf);

            QString ioErr;
            QVERIFY2(saveProfilesToDir(isolatedDir.path(), {extCfg}, &ioErr), qPrintable(ioErr));
            QVERIFY2(saveCommandsToDir(isolatedDir.path(), {extCmd}, &ioErr), qPrintable(ioErr));
            QVERIFY2(saveAutoReplyRulesToDir(isolatedDir.path(), {extAr}, &ioErr), qPrintable(ioErr));
            QVERIFY2(saveProtocolParserRulesToDir(isolatedDir.path(), {extPr}, &ioErr), qPrintable(ioErr));
            QCOMPARE(activeWorkspaceProjectId(), beforeProj);

            const auto loadedP = loadProfilesFromDir(isolatedDir.path(), &ioErr);
            QVERIFY2(ioErr.isEmpty() && loadedP.size() == 1, qPrintable(ioErr));
            QCOMPARE(QString::fromStdString(loadedP[0].name), QStringLiteral("IsolatedDirUdp"));
            QCOMPARE(loadCommandsFromDir(isolatedDir.path(), &ioErr).size(), 1);
            QCOMPARE(loadAutoReplyRulesFromDir(isolatedDir.path(), &ioErr).size(), 1);
            QCOMPARE(loadProtocolParserRulesFromDir(isolatedDir.path(), &ioErr).size(), 1);
            QCOMPARE(activeWorkspaceProjectId(), beforeProj);
        }

        // 2) L-2 + LSP + ISP + EWP: TcpServer target-client disconnect immediately revokes SendLeaseToken
        //    so FileTransferEngine aborts within <= 300 ms (instead of waiting timeoutMs * maxRetries = 40 s),
        //    and MainWindow locks serverClientTarget / serverBroadcast / disconnectClient while leased.
        {
            SessionController srvCtrl;
            MainWindow w(&srvCtrl);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));

            // Select TCP Server profile
            auto* profileList = get<QListWidget>(w, "profileList");
            int tcpSrvIdx = -1;
            for (int i = 0; i < profileList->count(); ++i) {
                if (profileList->item(i)->text().contains(QStringLiteral("TCP 服务端"))) { tcpSrvIdx = i; break; }
            }
            QVERIFY(tcpSrvIdx >= 0);
            profileList->setCurrentRow(tcpSrvIdx);
            get<QSpinBox>(w, "localPort")->setValue(0);
            get<QComboBox>(w, "framingMode")->setCurrentIndex(0); // "none"
            get<QPushButton>(w, "connectButton")->click();
            QTRY_VERIFY(srvCtrl.connected());
            const auto srvPort = srvCtrl.localEndpoint().port;

            QTcpSocket clientA;
            clientA.connectToHost(QHostAddress::LocalHost, srvPort);
            QVERIFY(clientA.waitForConnected(2000));
            QTRY_COMPARE(srvCtrl.clients().size(), std::size_t(1));
            const auto idA = srvCtrl.clients().front().id;

            auto* targetCombo = get<QComboBox>(w, "serverClientTarget");
            auto* bcastCheck = get<QCheckBox>(w, "serverBroadcast");
            auto* discBtn = get<QPushButton>(w, "disconnectClient");
            QTRY_VERIFY(targetCombo->count() >= 2);
            bcastCheck->setChecked(false);
            targetCombo->setCurrentIndex(1);
            QVERIFY(targetCombo->isEnabled());
            QVERIFY(bcastCheck->isEnabled());
            QVERIFY(discBtn->isEnabled());

            // Verify narrow ISP interfaces compile & work directly without SessionController*
            IRawStreamSource* roStream = &srvCtrl;
            ILeasedSender* leasedSender = &srvCtrl;

            QTemporaryDir td;
            QVERIFY(td.isValid());
            const QString fwPath = td.filePath(QStringLiteral("fast_fail.bin"));
            {
                QFile f(fwPath);
                QVERIFY(f.open(QIODevice::WriteOnly));
                f.write(QByteArray(256, '\x5A'));
            }

            FileTransferEngine ft;
            FileTransferProgress lastProg;
            ft.setOnProgress([&](const FileTransferProgress& p) { lastProg = p; });
            FileTransferOptions opts;
            opts.filePath = fwPath;
            opts.mode = FileTransferMode::Xmodem128;
            opts.targetClientId = idA;
            opts.broadcast = false;
            opts.timeoutMs = 8000; // Deliberately long 8 s x 5 = 40 s budget!
            opts.maxRetries = 5;
            QString startErr;
            QVERIFY2(ft.startWithInterfaces(roStream, leasedSender, opts, &startErr), qPrintable(startErr));
            QVERIFY(ft.active());
            QVERIFY(srvCtrl.hasExclusiveSendLease());

            // MainWindow target controls MUST be locked while lease is held!
            QTRY_VERIFY(!targetCombo->isEnabled());
            QVERIFY(!bcastCheck->isEnabled());
            QVERIFY(!discBtn->isEnabled());

            // Disconnect target clientA while TcpServer itself stays listening (connected() == true)
            QElapsedTimer fastFailClock;
            fastFailClock.start();
            clientA.disconnectFromHost();
            QTRY_VERIFY_WITH_TIMEOUT(!ft.active(), 1000);
            const qint64 elapsedMs = fastFailClock.elapsed();
            QVERIFY2(elapsedMs < 800, qPrintable(QStringLiteral("Expected immediate lease fast-fail, took %1 ms").arg(elapsedMs)));
            QVERIFY(srvCtrl.connected()); // TcpServer is still listening!
            QVERIFY(!lastProg.succeeded);
            QVERIFY(lastProg.errorText.contains(QStringLiteral("租约")) || lastProg.errorText.contains(QStringLiteral("目标对端")));
            QTRY_VERIFY(bcastCheck->isEnabled()); // Target controls unlocked after lease release!

            get<QPushButton>(w, "connectButton")->click();
            QTRY_VERIFY(!srvCtrl.connected());
        }

        // 3) L-1 + L-3 + L-4 + CRP + SRP:
        //    - Background tab preserves ANSI SGR 256-color spans AND decodes protocol fields continuously
        //    - MCP get_parsed_fields reads background tab-2 without UI tab switch AND redacts Bearer tokens
        //    - Dirty invalid connection form blocks switchToProject() without losing user input (L-3)
        //    - Valid project switch fences old <projA>:tab-2 MCP queries with -32002 (L-4)
        {
            ProtocolParserRule jsonRule;
            jsonRule.id = QStringLiteral("rule-bg-telemetry");
            jsonRule.name = QStringLiteral("BgJson");
            jsonRule.mode = QStringLiteral("json");
            ProtocolParserField fTemp;
            fTemp.id = QStringLiteral("temp");
            fTemp.name = QStringLiteral("Temp");
            fTemp.type = QStringLiteral("path");
            fTemp.path = QStringLiteral("temp");
            fTemp.unit = QStringLiteral("C");
            ProtocolParserField fAuth;
            fAuth.id = QStringLiteral("auth");
            fAuth.name = QStringLiteral("AuthToken");
            fAuth.type = QStringLiteral("path");
            fAuth.path = QStringLiteral("auth");
            jsonRule.fields = {fTemp, fAuth};
            QString ruleErr;
            QVERIFY2(saveProtocolParserRules({jsonRule}, &ruleErr), qPrintable(ruleErr));

            WorkspaceProjectInfo projB;
            QString projErr;
            QVERIFY2(createWorkspaceProject(QStringLiteral("TargetProjectB"), {}, QStringLiteral("blank"), {}, &projB, &projErr), qPrintable(projErr));
            const QString projAId = activeWorkspaceProjectId();

            SessionController ctrl0;
            MainWindow w(&ctrl0);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));

            // Bind Tab 1 (index 0) on UDP 127.0.0.1:0
            loopbackConfig(w, 3);
            get<QSpinBox>(w, "remotePort")->setValue(19001);
            get<QPushButton>(w, "connectButton")->click();
            QTRY_VERIFY(ctrl0.connected());

            // Open Tab 2 (index 1) and bind on UDP 127.0.0.1:0
            get<QToolButton>(w, "addSessionTabButton")->click();
            auto* tabBar = get<QTabBar>(w, "rawSessionTabBar");
            QCOMPARE(tabBar->count(), 2);
            QCOMPARE(tabBar->currentIndex(), 1);
            loopbackConfig(w, 3);
            get<QSpinBox>(w, "remotePort")->setValue(19002);
            get<QPushButton>(w, "connectButton")->click();
            QTRY_VERIFY(get<QPushButton>(w, "connectButton")->text().contains(QStringLiteral("解除")));
            const QString epText = get<QLabel>(w, "actualEndpoint")->text();
            const std::uint16_t tab2Port = std::uint16_t(epText.section(':', -1).toUShort());
            QVERIFY(tab2Port > 0);

            // Switch UI back to Tab 1 (index 0) so Tab 2 is strictly running in the background!
            tabBar->setCurrentIndex(0);
            QCOMPARE(tabBar->currentIndex(), 0);

            // Enable Local MCP Bridge via extracted showLocalMcpBridgeDialog
            std::uint16_t mcpPort = 0;
            QString mcpToken;
            auto* mcpAct = w.findChild<QAction*>(QStringLiteral("localMcpBridgeAction"));
            QVERIFY(mcpAct != nullptr);
            QTimer::singleShot(40, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg != nullptr);
                QCOMPARE(dlg->objectName(), QStringLiteral("localMcpBridgeDialog"));
                dlg->findChild<QSpinBox*>(QStringLiteral("mcpPortSpin"))->setValue(0);
                dlg->findChild<QCheckBox*>(QStringLiteral("mcpEnableCheck"))->setChecked(true);
                const QString url = dlg->findChild<QLineEdit*>(QStringLiteral("mcpEndpointUrl"))->text();
                mcpPort = std::uint16_t(QUrl(url).port());
                mcpToken = dlg->findChild<QLineEdit*>(QStringLiteral("mcpBearerToken"))->text();
                dlg->accept();
            });
            mcpAct->trigger();
            QVERIFY(mcpPort > 0 && !mcpToken.isEmpty());

            auto postMcpRpc = [&](const QJsonObject& rpc) -> QJsonObject {
                const QByteArray body = QJsonDocument(rpc).toJson(QJsonDocument::Compact);
                QByteArray req = "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\n";
                req += "Authorization: Bearer " + mcpToken.toUtf8() + "\r\n";
                req += "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body;
                QTcpSocket sock;
                sock.connectToHost(QHostAddress::LocalHost, mcpPort);
                if (!sock.waitForConnected(2000)) return {};
                sock.write(req);
                sock.flush();
                QByteArray resp;
                QElapsedTimer t; t.start();
                while (t.elapsed() < 2000) {
                    QCoreApplication::processEvents();
                    if (sock.waitForReadyRead(50)) resp.append(sock.readAll());
                    if (sock.state() == QAbstractSocket::UnconnectedState) break;
                }
                resp.append(sock.readAll());
                const int sep = resp.indexOf("\r\n\r\n");
                return sep >= 0 ? QJsonDocument::fromJson(resp.mid(sep + 4)).object() : QJsonObject{};
            };

            // Send ANSI 256-color text + JSON telemetry with secret Bearer token to BACKGROUND Tab 2!
            QUdpSocket sender;
            const QByteArray ansiMsg("\x1b[38;5;46mBG_ANSI_256_OK\x1b[0m\n");
            const QByteArray jsonMsg(R"({"temp":37.5,"auth":"Bearer SUPER_SECRET_BG_TOKEN_888"})");
            QCOMPARE(sender.writeDatagram(ansiMsg, QHostAddress::LocalHost, tab2Port), qint64(ansiMsg.size()));
            QCOMPARE(sender.writeDatagram(jsonMsg, QHostAddress::LocalHost, tab2Port), qint64(jsonMsg.size()));

            const QString tab2ScopedId = QStringLiteral("%1:tab-2").arg(projAId);
            const QString tab1ScopedId = QStringLiteral("%1:tab-1").arg(projAId);

            // Without ever switching UI to Tab 2, wait for background analysis pump & query MCP get_parsed_fields!
            QJsonArray tab2Fields;
            QTRY_VERIFY_WITH_TIMEOUT(([&] {
                const auto r = postMcpRpc(QJsonObject{
                    {"jsonrpc", "2.0"}, {"id", 101}, {"method", "tools/call"},
                    {"params", QJsonObject{{"name", "get_parsed_fields"}, {"arguments", QJsonObject{{"sessionId", tab2ScopedId}}}}}
                });
                tab2Fields = r.value("result").toObject().value("structuredContent").toArray();
                return tab2Fields.size() == 2;
            }()), 3000);

            bool sawTemp = false, sawRedactedAuth = false;
            for (const auto& item : tab2Fields) {
                const auto obj = item.toObject();
                if (obj.value("field").toString() == QStringLiteral("Temp")) {
                    QCOMPARE(obj.value("value").toString(), QStringLiteral("37.5 C"));
                    sawTemp = true;
                } else if (obj.value("field").toString() == QStringLiteral("AuthToken")) {
                    QVERIFY(obj.value("redacted").toBool());
                    QVERIFY(!obj.value("value").toString().contains(QStringLiteral("SUPER_SECRET_BG_TOKEN_888")));
                    QVERIFY(!obj.value("rawText").toString().contains(QStringLiteral("SUPER_SECRET_BG_TOKEN_888")));
                    sawRedactedAuth = true;
                }
            }
            QVERIFY(sawTemp && sawRedactedAuth);

            // Tab 1 parsed fields MUST be empty (strict per-tab isolation)
            const auto tab1Res = postMcpRpc(QJsonObject{
                {"jsonrpc", "2.0"}, {"id", 102}, {"method", "tools/call"},
                {"params", QJsonObject{{"name", "get_parsed_fields"}, {"arguments", QJsonObject{{"sessionId", tab1ScopedId}}}}}
            });
            QVERIFY(tab1Res.value("result").toObject().value("structuredContent").toArray().isEmpty());

            // Switch UI to Tab 2 -> verify ANSI 256-color green (0,255,0) was rendered while in background!
            tabBar->setCurrentIndex(1);
            get<QPushButton>(w, "dataViewTab1")->click(); // Text stream view
            auto* streamView = get<QPlainTextEdit>(w, "normalStreamView");
            QTRY_VERIFY(streamView->toPlainText().contains(QStringLiteral("BG_ANSI_256_OK")));
            QVERIFY(!streamView->toPlainText().contains(QChar(0x1b)));
            bool foundAnsiGreenFragment = false;
            for (auto blk = streamView->document()->begin(); blk.isValid(); blk = blk.next()) {
                for (auto it = blk.begin(); !it.atEnd(); ++it) {
                    const auto frag = it.fragment();
                    if (frag.isValid() && frag.text().contains(QStringLiteral("BG_ANSI_256_OK"))) {
                        if (frag.charFormat().foreground().color() == QColor(0, 255, 0))
                            foundAnsiGreenFragment = true;
                    }
                }
            }
            QVERIFY2(foundAnsiGreenFragment, "Background tab must preserve ANSI SGR 256-color formatting");

            // Also verify parserLiveTable immediately restored Tab 2's decoded fields upon switching!
            auto* parserLiveTbl = get<QTableWidget>(w, "parserLiveTable");
            QCOMPARE(parserLiveTbl->rowCount(), 2);

            // L-3: Disconnect Tab 1 & Tab 2 so form is editable, enter an INVALID UDP multicast IP,
            //      and attempt to switch projects -> switch MUST abort and preserve user's draft input!
            get<QPushButton>(w, "connectButton")->click();
            tabBar->setCurrentIndex(0);
            get<QPushButton>(w, "connectButton")->click();
            QTRY_VERIFY(!ctrl0.connected());

            auto* mcastEdit = get<QLineEdit>(w, "multicastGroupEdit");
            mcastEdit->setText(QStringLiteral("10.20.30.40")); // Invalid non-multicast IPv4!
            auto* selector = get<QComboBox>(w, "projectSelector");
            const int projBIdx = selector->findData(projB.id);
            QVERIFY(projBIdx >= 0);
            selector->setCurrentIndex(projBIdx);
            QTest::qWait(60);

            QCOMPARE(activeWorkspaceProjectId(), projAId); // Switch strictly blocked!
            QCOMPARE(mcastEdit->text(), QStringLiteral("10.20.30.40")); // User's draft preserved!
            QVERIFY(get<QLabel>(w, "runtimeBanner")->text().contains(QStringLiteral("切换工程中止")));

            // Fix the invalid input and switch cleanly to TargetProjectB
            mcastEdit->clear();
            selector->setCurrentIndex(projBIdx);
            QTRY_COMPARE(activeWorkspaceProjectId(), projB.id);

            // L-4: Querying old project's sessionId (<projA>:tab-2) after switching to projB MUST fail with -32002!
            const auto crossProjRes = postMcpRpc(QJsonObject{
                {"jsonrpc", "2.0"}, {"id", 103}, {"method", "tools/call"},
                {"params", QJsonObject{{"name", "read_recent_records"}, {"arguments", QJsonObject{{"sessionId", tab2ScopedId}}}}}
            });
            QCOMPARE(crossProjRes.value("error").toObject().value("code").toInt(), -32002);
        }
    }
};
int main(int argc,char** argv) {
    // Windows offscreen uses FreeType rather than the normal native font loader.
    // Register real installed fonts so screenshot artifacts remain reviewable.
    if(qEnvironmentVariable("QT_QPA_PLATFORM")=="offscreen" && qEnvironmentVariableIsEmpty("QT_QPA_FONTDIR"))
        qputenv("QT_QPA_FONTDIR",(qEnvironmentVariable("WINDIR","C:/Windows")+"/Fonts").toUtf8());
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc,argv);
    if(QGuiApplication::platformName()=="offscreen") {
        const auto fontDir=qEnvironmentVariable("WINDIR","C:/Windows")+"/Fonts/";
        for(const auto& file:{"segoeui.ttf","consola.ttf","msyh.ttc"})QFontDatabase::addApplicationFont(fontDir+QString::fromLatin1(file));
    }
    UiTest tests;return QTest::qExec(&tests,argc,argv);
}
#include "test_ui.moc"
