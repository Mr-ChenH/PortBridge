#include "ui/main_window.hpp"
#include "ui/port_bridge_page.hpp"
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
