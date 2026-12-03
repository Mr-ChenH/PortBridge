#include "portbridge/analysis_pipeline.hpp"
#include "portbridge/session_controller.hpp"
#include "ui/waveform_plot_widget.hpp"
#include <QApplication>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>
#include <QUdpSocket>
#include <QtTest>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <thread>
#include <vector>

using namespace portbridge;

// Integrated 60-second live acceptance test per PortBridge v2.0 final plan:
// - Real loopback TCP + UDP simultaneous capture at 8 channels x 200 Hz for 60 continuous seconds
// - Simultaneous lossless .pbc binary capture on disk
// - Live AnalysisPipeline + WaveformPlotWidget painting on Qt UI thread (30 s sliding window)
// - 20 ms UI heartbeat jitter measurement
// - Post-run streaming .pbc byte-for-byte verification against all transmitted frames
class SoakAcceptanceTest final : public QObject {
    Q_OBJECT
private slots:
    void sixtySecondLiveTcpUdpWaveformCaptureAndUiHeartbeat() {
        constexpr int kDurationSec = 60;
        constexpr int kRateHz = 200;
        constexpr int kTotalFrames = kDurationSec * kRateHz; // 12,000 frames x 8 ch = 96,000 samples

        QTemporaryDir capDir;
        QVERIFY(capDir.isValid());

        // 1) Start live TCP Server (receiving 8-ch FireWater stream at 200 Hz + .pbc capture)
        SessionController tcpSession;
        ConnectionConfig tcpCfg;
        tcpCfg.kind = TransportKind::TcpServer;
        tcpCfg.name = "SoakTCP200Hz";
        tcpCfg.localAddress = "127.0.0.1";
        tcpCfg.localPort = 0;
        tcpCfg.framingMode = "none";
        tcpSession.start(tcpCfg);
        QTRY_VERIFY(tcpSession.connected());
        const auto tcpPort = tcpSession.localEndpoint().port;

        // 2) Start live UDP endpoint (receiving simultaneous UDP telemetry + .pbc capture)
        SessionController udpSession;
        ConnectionConfig udpCfg;
        udpCfg.kind = TransportKind::Udp;
        udpCfg.name = "SoakUDP";
        udpCfg.localAddress = "127.0.0.1";
        udpCfg.localPort = 0;
        udpSession.start(udpCfg);
        QTRY_VERIFY(udpSession.connected());
        const auto udpPort = udpSession.localEndpoint().port;

        // Start lossless .pbc recording on BOTH TCP and UDP sessions (separate subdirs to avoid filename collision)
        const QString tcpCapDir = capDir.filePath(QStringLiteral("tcp"));
        const QString udpCapDir = capDir.filePath(QStringLiteral("udp"));
        QVERIFY(QDir().mkpath(tcpCapDir) && QDir().mkpath(udpCapDir));
        RecordingOptions tcpRecOpts;
        tcpRecOpts.directory = tcpCapDir.toStdString();
        tcpRecOpts.rotateBytes = 256 * 1024 * 1024;
        tcpRecOpts.queueBytes = 32 * 1024 * 1024;
        RecordingOptions udpRecOpts = tcpRecOpts;
        udpRecOpts.directory = udpCapDir.toStdString();
        QVERIFY(tcpSession.startRecording(tcpRecOpts));
        QVERIFY(udpSession.startRecording(udpRecOpts));
        QTRY_VERIFY(tcpSession.recording() && udpSession.recording());

        // Attach UI-free AnalysisPipeline (FireWater mode) and live WaveformPlotWidget
        AnalysisPipeline pipeline(8 * 1024 * 1024);
        pipeline.setPlotMode(AnalysisSourceMode::FireWater);
        pipeline.attach(&tcpSession);
        QVERIFY(pipeline.isSubscribed());

        ui::WaveformPlotWidget plot;
        plot.resize(900, 380);
        plot.setWindowSeconds(30);
        plot.show();

        // Pre-build deterministic frames for byte-exact verification
        QByteArray expectedTcpStream;
        expectedTcpStream.reserve(kTotalFrames * 64);
        QVector<QByteArray> expectedUdpDatagrams;
        expectedUdpDatagrams.reserve(kDurationSec * 20); // 20 Hz UDP datagrams = 1200 packets

        std::atomic<bool> senderDone{false};
        std::atomic<bool> senderOk{true};

        // Background sender thread pacing real 200 Hz TCP (8 channels) + 20 Hz UDP for 60s
        std::thread sender([&] {
            QTcpSocket tcpSock;
            tcpSock.connectToHost(QHostAddress::LocalHost, tcpPort);
            if (!tcpSock.waitForConnected(3000)) { senderOk = false; senderDone = true; return; }
            QUdpSocket udpSock;
            const auto startTp = std::chrono::steady_clock::now();
            for (int f = 0; f < kTotalFrames; ++f) {
                const auto targetTp = startTp + std::chrono::microseconds(std::int64_t(f) * 5000);
                auto now = std::chrono::steady_clock::now();
                if (targetTp > now) {
                    const auto waitUs = std::chrono::duration_cast<std::chrono::microseconds>(targetTp - now).count();
                    if (waitUs > 1500) std::this_thread::sleep_for(std::chrono::microseconds(waitUs - 500));
                    while (std::chrono::steady_clock::now() < targetTp) {}
                }

                // 8-channel FireWater line
                char buf[160];
                const double t = double(f) / double(kRateHz);
                const int n = std::snprintf(
                    buf, sizeof(buf),
                    "%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f\n",
                    std::sin(t * 2.0) * 50.0,
                    std::cos(t * 2.0) * 50.0,
                    std::sin(t * 4.0) * 25.0 + 10.0,
                    std::cos(t * 4.0) * 25.0 - 10.0,
                    std::sin(t * 1.0) * 100.0,
                    double(f % 100),
                    double((f * 3) % 100) * 0.5,
                    20.0 + std::sin(t * 0.5) * 5.0);
                if (n <= 0) { senderOk = false; break; }
                expectedTcpStream.append(buf, n);
                if (tcpSock.write(buf, n) != n || !tcpSock.waitForBytesWritten(2000)) {
                    senderOk = false;
                    break;
                }

                // Every 10th frame (20 Hz), send a deterministic UDP telemetry datagram
                if (f % 10 == 0) {
                    const QByteArray dgram = QStringLiteral("UDP_SEQ_%1_CH8_OK").arg(f / 10, 5, 10, QChar('0')).toLatin1();
                    expectedUdpDatagrams.push_back(dgram);
                    udpSock.writeDatagram(dgram, QHostAddress::LocalHost, udpPort);
                }
            }
            tcpSock.flush();
            tcpSock.waitForBytesWritten(3000);
            tcpSock.disconnectFromHost();
            if (tcpSock.state() != QAbstractSocket::UnconnectedState) tcpSock.waitForDisconnected(2000);
            senderDone = true;
        });

        // UI thread: 20 ms heartbeat jitter monitor + 50 ms pipeline poll & waveform render
        QVector<double> heartbeatIntervalsMs;
        heartbeatIntervalsMs.reserve(kDurationSec * 55);
        QElapsedTimer hbClock;
        hbClock.start();
        QTimer hbTimer;
        hbTimer.setInterval(20);
        QObject::connect(&hbTimer, &QTimer::timeout, &hbTimer, [&] {
            heartbeatIntervalsMs.push_back(double(hbClock.nsecsElapsed()) / 1e6);
            hbClock.restart();
        });
        hbTimer.start();

        std::uint64_t liveSamplesCount = 0;
        int liveGapCount = 0;
        QTimer pollTimer;
        pollTimer.setInterval(50);
        QObject::connect(&pollTimer, &QTimer::timeout, &pollTimer, [&] {
            const auto batch = pipeline.poll();
            if (batch.gapOccurred) ++liveGapCount;
            if (!batch.samples.isEmpty()) {
                liveSamplesCount += std::uint64_t(batch.samples.size());
                plot.appendSamples(batch.samples);
            }
            plot.renderToImageForBenchmark(1);
            // Keep display queue drained just like MainWindow::snapshot()
            (void)tcpSession.takeDisplayRecords();
            (void)udpSession.takeDisplayRecords();
        });
        pollTimer.start();

        QElapsedTimer totalClock;
        totalClock.start();
        while (!senderDone.load(std::memory_order_acquire) && totalClock.elapsed() < 90000) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        }
        sender.join();
        QVERIFY(senderOk.load());

        // Drain final in-flight bytes & poll final samples
        QTRY_VERIFY_WITH_TIMEOUT(tcpSession.statistics().recordedBytes >= std::uint64_t(expectedTcpStream.size()), 5000);
        for (int i = 0; i < 6; ++i) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            const auto batch = pipeline.poll();
            if (!batch.samples.isEmpty()) {
                liveSamplesCount += std::uint64_t(batch.samples.size());
                plot.appendSamples(batch.samples);
            }
        }
        hbTimer.stop();
        pollTimer.stop();

        const double elapsedSec = double(totalClock.elapsed()) / 1000.0;
        const auto tcpStats = tcpSession.statistics();
        const auto udpStats = udpSession.statistics();
        const auto plotMem = plot.estimatedMemoryBytes();
        const double paintP95 = plot.paintP95Ms();

        double hbP95 = 0.0, hbMax = 0.0;
        if (!heartbeatIntervalsMs.isEmpty()) {
            QVector<double> sorted = heartbeatIntervalsMs;
            std::sort(sorted.begin(), sorted.end());
            hbP95 = sorted[std::min(int(sorted.size()) - 1, int(std::ceil(sorted.size() * 0.95)) - 1)];
            hbMax = sorted.last();
        }

        tcpSession.stopRecording();
        udpSession.stopRecording();
        QTRY_VERIFY(!tcpSession.recording() && !udpSession.recording());
        tcpSession.stop();
        udpSession.stop();

        // 3) Byte-for-byte streaming verification of BOTH .pbc capture files!
        tcpSession.refreshCaptures(tcpCapDir);
        udpSession.refreshCaptures(udpCapDir);
        QTRY_VERIFY_WITH_TIMEOUT(
            !tcpSession.captures().empty() && tcpSession.captures().back().complete &&
            !udpSession.captures().empty() && udpSession.captures().back().complete,
            5000);
        std::vector<CaptureInfo> caps;
        for (const auto& c : tcpSession.captures()) caps.push_back(c);
        for (const auto& c : udpSession.captures()) caps.push_back(c);
        QVERIFY2(caps.size() >= 2, qPrintable(QStringLiteral("Expected >= 2 captures, got %1").arg(caps.size())));

        QByteArray actualTcpStream;
        QVector<QByteArray> actualUdpDatagrams;
        for (const auto& cap : caps) {
            QVERIFY2(cap.complete, qPrintable(QStringLiteral("Capture incomplete: %1").arg(QString::fromStdString(cap.path))));
            CaptureReadSummary sum;
            QString readErr;
            QVERIFY2(streamCaptureFile(
                QString::fromStdString(cap.path),
                [&](const DataRecord& r, std::uint64_t, std::uint64_t) -> bool {
                    if (r.direction == Direction::Receive && r.payload && !r.payload->empty()) {
                        const QByteArray bytes(reinterpret_cast<const char*>(r.payload->data()), qsizetype(r.payload->size()));
                        if (r.transport == TransportKind::TcpServer) actualTcpStream.append(bytes);
                        else if (r.transport == TransportKind::Udp) actualUdpDatagrams.push_back(bytes);
                    }
                    return true;
                },
                &sum,
                &readErr), qPrintable(readErr));
            QVERIFY(sum.complete);
        }

        qInfo().noquote() << QStringLiteral(
            "60s Integrated Soak Acceptance Results:\n"
            "  Duration: %1 s | TCP RX: %2 B (%3 failures) | UDP RX: %4/%5 datagrams (%6 failures)\n"
            "  Live Waveform: %7 ch, %8 samples, gaps=%9, memory=%10 B (%11 MiB), paintP95=%12 ms\n"
            "  UI Heartbeat (20ms target): count=%13, P95=%14 ms, max=%15 ms\n"
            "  .pbc Byte-Exact TCP Match: %16 / %17 B")
            .arg(elapsedSec, 0, 'f', 2)
            .arg(tcpStats.rxBytes).arg(tcpStats.recordingFailures)
            .arg(actualUdpDatagrams.size()).arg(expectedUdpDatagrams.size()).arg(udpStats.recordingFailures)
            .arg(plot.channelCount()).arg(liveSamplesCount).arg(liveGapCount)
            .arg(plotMem).arg(double(plotMem) / (1024.0 * 1024.0), 0, 'f', 2).arg(paintP95, 0, 'f', 2)
            .arg(heartbeatIntervalsMs.size()).arg(hbP95, 0, 'f', 2).arg(hbMax, 0, 'f', 2)
            .arg(actualTcpStream.size()).arg(expectedTcpStream.size());

        QCOMPARE(tcpStats.recordingFailures, std::uint64_t(0));
        QCOMPARE(udpStats.recordingFailures, std::uint64_t(0));
        QCOMPARE(liveGapCount, 0);
        QCOMPARE(plot.channelCount(), 8);
        QCOMPARE(liveSamplesCount, std::uint64_t(kTotalFrames) * 8ull);
        QCOMPARE(actualTcpStream, expectedTcpStream); // 100% byte-for-byte match!
        QCOMPARE(actualUdpDatagrams, expectedUdpDatagrams); // 100% UDP datagram-for-datagram match!
        QVERIFY2(plotMem <= 16ull * 1024 * 1024, qPrintable(QStringLiteral("Plot memory %1 B > 16 MiB").arg(plotMem)));
        QVERIFY2(paintP95 <= 12.0, qPrintable(QStringLiteral("Paint P95 %1 ms > 12 ms").arg(paintP95)));
        QVERIFY2(hbP95 <= 60.0, qPrintable(QStringLiteral("UI heartbeat P95 %1 ms > 60 ms").arg(hbP95)));
    }
};

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    SoakAcceptanceTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "test_soak_acceptance.moc"
