#include "portbridge/workflow.hpp"
#include "portbridge/workspace_project.hpp"
#include "../src/session/session_private.hpp"
#include <QtTest>
#include <QTemporaryDir>
#include <QSettings>
#include <QUdpSocket>
#include <QTcpServer>
#include <QTcpSocket>
#include <QSignalSpy>
#include <QTimer>
using namespace portbridge;
namespace {
WorkflowNode node(QString id, QString type, QJsonObject p = {}) { return {id, type, type, {}, p}; }
WorkflowDocument sequence(QVector<WorkflowNode> nodes) {
    WorkflowDocument d; d.id = "test"; d.name = "test"; d.nodes = nodes;
    for (int i = 1; i < nodes.size(); ++i) d.edges.append({QString::number(i), nodes[i - 1].id, nodes[i].id, "success"});
    return d;
}
WorkflowDocument rawFlow(QJsonObject wait) { return sequence({node("s", "start"), node("r", "raw"), node("w", "sendWait", wait), node("e", "end")}); }
ConnectionConfig udpConfig(quint16 remote) { ConnectionConfig c; c.localAddress = "127.0.0.1"; c.localPort = 0; c.remotePort = remote; return c; }
SharedBytes shared(const QByteArray& b) { return std::make_shared<const Bytes>(reinterpret_cast<const std::uint8_t*>(b.constData()), reinterpret_cast<const std::uint8_t*>(b.constData()) + b.size()); }
}
class WorkflowTest : public QObject {
    Q_OBJECT
private slots:
    void templatesAndRoundtrip() {
        for (const auto& tpl : workflowTemplates()) {
            auto d = WorkflowDocument::templateDocument(tpl.key); QVERIFY2(d.validate().isEmpty(), qPrintable(d.validate().isEmpty() ? "" : (tpl.key + ": " + d.validate().first().message))); WorkflowDocument copy; QString error;
            QVERIFY2(WorkflowDocument::fromJson(d.toJson(), &copy, &error), qPrintable(error)); QCOMPARE(copy.toJson(), d.toJson());
        }
        WorkflowRunner runner; QCOMPARE(runner.state(), WorkflowRunState::Idle); QVERIFY(runner.resourceSummary().contains("未绑定"));
    }
    void strictSchemaAndValidation() {
        auto d = WorkflowDocument::templateDocument("blank"); auto json = d.toJson(); WorkflowDocument out; QString error;
        json["prototypeOnly"] = true; QVERIFY(!WorkflowDocument::fromJson(json, &out, &error));
        json = d.toJson(); json["schemaVersion"] = 2; QVERIFY(!WorkflowDocument::fromJson(json, &out, &error));
        d.nodes[1].type = "script"; QVERIFY(!d.validate().isEmpty()); QVERIFY(!WorkflowDocument::fromJson(d.toJson(), &out, &error));
        d = WorkflowDocument::templateDocument("blank"); d.nodes[0].parameters["execute"] = "evil"; QVERIFY(!d.validate().isEmpty());
        d = sequence({node("s", "start"), node("a", "log"), node("b", "log"), node("e", "end")}); d.edges.append({"cycle", "b", "a", "error"}); QVERIFY(!d.validate().isEmpty());
        d = WorkflowDocument::templateDocument("blank"); d.edges[0].to = "missing"; QVERIFY(!d.validate().isEmpty());
        d = WorkflowDocument::templateDocument("blank"); d.limits.maxSteps = 0; QVERIFY(!d.validate().isEmpty());
        ConnectionConfig c; auto snapshot = workflowConnectionConfigToJson(c); ConnectionConfig copy; QVERIFY(workflowConnectionConfigFromJson(snapshot, &copy, &error)); QCOMPARE(workflowConnectionConfigToJson(copy), snapshot);
        snapshot["remotePort"] = 70000; QVERIFY(!workflowConnectionConfigFromJson(snapshot, &copy, &error));
        auto imported = d.toJson(); QJsonObject deep; for (int i = 0; i < 18; ++i) deep = {{"nested", deep}}; imported["variables"] = deep; QVERIFY(!WorkflowDocument::fromJson(imported, &out, &error));
    }
    void variablesBranchLoopAndImmutablePlan() {
        WorkflowDocument d; d.id = "logic"; d.name = "logic";
        d.nodes = {node("s", "start"), node("v", "variable", {{"variable", "status"}, {"value", "ready"}}), node("if", "branch", {{"variable", "status"}, {"expected", "other"}}), node("bad", "end", {{"success", false}}), node("l", "loop", {{"count", "3"}}), node("body", "log", {{"text", "${status}"}}), node("e", "end")};
        d.edges = {{"1", "s", "v"}, {"2", "v", "if"}, {"3", "if", "bad", "true"}, {"4", "if", "l", "false"}, {"5", "l", "body", "body"}, {"6", "body", "l"}, {"7", "l", "e", "done"}};
        QVERIFY2(d.validate().isEmpty(), qPrintable(d.validate().isEmpty() ? "" : d.validate().first().message));
        WorkflowRunner runner; QString error; QVERIFY2(runner.start(d, &error), qPrintable(error)); d.nodes[1].parameters["value"] = "mutated";
        QTRY_COMPARE_WITH_TIMEOUT(runner.state(), WorkflowRunState::Completed, 2000); QCOMPARE(runner.variables()["status"].toString(), QString("ready")); QCOMPARE(runner.result("if").state, WorkflowNodeState::Succeeded); QCOMPARE(runner.result("if").output["matched"].toBool(), false); QCOMPARE(runner.result("bad").state, WorkflowNodeState::Skipped);
        int bodyCount = 0; for (const auto& log : runner.logs()) if (log.nodeId == "body") { ++bodyCount; QCOMPARE(log.detail, QString("ready")); } QCOMPARE(bodyCount, 3);
        d.limits.maxSteps = 4; QVERIFY(runner.start(d, &error)); QTRY_COMPARE_WITH_TIMEOUT(runner.state(), WorkflowRunState::Failed, 2000);
    }
    void extractionAndErrorBranches() {
        auto d = sequence({node("s", "start"), node("x", "extract", {{"source", "response.body"}, {"path", "$.token"}, {"variable", "token"}}), node("a", "assert", {{"source", "token"}, {"expected", "secret"}}), node("e", "end")}); d.initialVariables = {{"response", QJsonObject{{"body", "{\"token\":\"secret\"}"}}}};
        WorkflowRunner runner; QString error; QVERIFY(runner.start(d, &error)); QTRY_COMPARE_WITH_TIMEOUT(runner.state(), WorkflowRunState::Completed, 2000); QCOMPARE(runner.variables()["token"].toString(), QString("secret"));
        d.nodes[1].parameters["path"] = "$.missing"; d.edges.append({"handler", "x", "e", "error"}); QVERIFY(runner.start(d, &error)); QTRY_COMPARE_WITH_TIMEOUT(runner.state(), WorkflowRunState::Completed, 2000); QCOMPARE(runner.result("x").state, WorkflowNodeState::Failed); QCOMPARE(runner.result("a").state, WorkflowNodeState::Skipped);
        d.edges.removeLast(); QVERIFY(runner.start(d, &error)); QTRY_COMPARE_WITH_TIMEOUT(runner.state(), WorkflowRunState::Failed, 2000);
    }
    void pauseCancellationDeadlineAndBounds() {
        auto d = sequence({node("s", "start"), node("d", "delay", {{"duration", "50"}}), node("v", "variable", {{"variable", "after"}, {"value", true}}), node("e", "end")}); WorkflowRunner runner; QString error;
        QVERIFY(runner.start(d, &error)); QTRY_COMPARE(runner.activeNodeId(), QString("d")); runner.pause(); QTest::qWait(100); QCOMPARE(runner.state(), WorkflowRunState::Paused); QCOMPARE(runner.result("d").state, WorkflowNodeState::Succeeded); QVERIFY(!runner.variables().contains("after")); runner.resume(); QTRY_COMPARE(runner.state(), WorkflowRunState::Completed);
        QVERIFY(runner.start(d, &error)); QTRY_COMPARE(runner.activeNodeId(), QString("d")); const auto oldRun = runner.runId(); runner.stop(); QCOMPARE(runner.state(), WorkflowRunState::Stopped); QCOMPARE(runner.result("d").state, WorkflowNodeState::Failed);
        auto fast = sequence({node("s", "start"), node("e", "end")}); QVERIFY(runner.start(fast, &error)); QVERIFY(oldRun != runner.runId()); QTRY_COMPARE(runner.state(), WorkflowRunState::Completed); QTest::qWait(100); QVERIFY(!runner.variables().contains("after")); QCOMPARE(runner.logs().size(), 2);
        d.limits.maxDurationMs = 20; QVERIFY(runner.start(d, &error)); QTRY_COMPARE(runner.state(), WorkflowRunState::Failed);
        d = sequence({node("s", "start"), node("v", "variable", {{"variable", "big"}, {"value", QString(2000, 'x')}}), node("e", "end")}); d.limits.maxVariableBytes = 256; QVERIFY(runner.start(d, &error)); QTRY_COMPARE(runner.state(), WorkflowRunState::Failed); QVERIFY(!runner.variables().contains("big"));
    }
    void udpFastReplyPausedAndSourceFilter() {
        QUdpSocket peer, impostor; QVERIFY(peer.bind(QHostAddress::LocalHost, 0)); QVERIFY(impostor.bind(QHostAddress::LocalHost, 0));
        connect(&peer, &QUdpSocket::readyRead, this, [&] { while (peer.hasPendingDatagrams()) { QByteArray b(int(peer.pendingDatagramSize()), '\0'); QHostAddress from; quint16 port; peer.readDatagram(b.data(), b.size(), &from, &port); impostor.writeDatagram("ready", from, port); peer.writeDatagram("ready", from, port); } });
        SessionController session; session.start(udpConfig(peer.localPort())); QTRY_VERIFY(session.connected()); session.setDisplayPaused(true); session.setHighSpeed(true);
        auto d = rawFlow({{"format", "text"}, {"payload", "ping"}, {"match", "equals"}, {"expected", "ready"}, {"timeout", "1000"}, {"sourceFilter", QJsonObject{{"address", "127.0.0.1"}, {"port", peer.localPort()}}}});
        WorkflowRunner runner; runner.setSessionProvider([&] { return &session; }); QString error; QVERIFY2(runner.start(d, &error), qPrintable(error)); QTRY_VERIFY_WITH_TIMEOUT(!runner.active(), 3000); QVERIFY2(runner.state() == WorkflowRunState::Completed, qPrintable(runner.logs().last().detail)); QCOMPARE(runner.variables()["message"].toObject()["text"].toString(), QString("ready")); QVERIFY(session.connected()); QVERIFY(session.takeDisplayRecords().empty()); QVERIFY(session.statistics().rxDatagrams >= 2);
        d.nodes[2].parameters["sourceFilter"] = QJsonObject{{"port", 1}}; d.nodes[2].parameters["timeout"] = "50"; QVERIFY(runner.start(d, &error)); QTRY_COMPARE(runner.state(), WorkflowRunState::Failed);
    }
    void tcpSplitCoalescedDelimiterFixedAndHeader() {
        for (const auto& mode : {"delimiter", "fixed", "lengthHeader"}) {
            QTcpServer server; QVERIFY(server.listen(QHostAddress::LocalHost)); QPointer<QTcpSocket> socket;
            connect(&server, &QTcpServer::newConnection, this, [&] { socket = server.nextPendingConnection(); connect(socket, &QTcpSocket::readyRead, this, [&, mode] { socket->readAll(); QByteArray first, last; if (QString(mode) == "delimiter") { first = "no\nrea"; last = "dy\nextra\n"; } else if (QString(mode) == "fixed") { first = "nope!rea"; last = "dyextra"; } else { first = QByteArray::fromHex("00026e6f0005") + "rea"; last = "dy"; } socket->write(first); socket->flush(); QTimer::singleShot(15, this, [&, last] { if (socket) { socket->write(last); socket->flush(); } }); }); });
            SessionController session; auto config = udpConfig(server.serverPort()); config.kind = TransportKind::TcpClient; session.start(config); QTRY_VERIFY(session.connected()); session.setDisplayPaused(true);
            QJsonObject framing = QString(mode) == "delimiter" ? QJsonObject{{"mode", mode}, {"delimiter", "\n"}} : QString(mode) == "fixed" ? QJsonObject{{"mode", mode}, {"length", 5}} : QJsonObject{{"mode", mode}, {"headerBytes", 2}, {"byteOrder", "big"}};
            auto d = rawFlow({{"format", "text"}, {"payload", "ping"}, {"match", "equals"}, {"expected", "ready"}, {"timeout", "1000"}, {"framing", framing}}); WorkflowRunner runner; runner.setSessionProvider([&] { return &session; }); QString error; QVERIFY2(runner.start(d, &error), qPrintable(error)); QTRY_VERIFY_WITH_TIMEOUT(!runner.active(), 3000); QVERIFY2(runner.state() == WorkflowRunState::Completed, qPrintable(runner.logs().last().detail)); QCOMPARE(runner.variables()["message"].toObject()["text"].toString(), QString("ready")); QVERIFY(session.connected()); session.stop();
        }
    }
    void rawObserverCapacityEpochAndNoDisplayCoupling() {
        SessionController session; session.start(udpConfig(9)); QTRY_VERIFY(session.connected()); session.setDisplayPaused(true); const auto token = detailSessionTestAccess::generation(session);
        QString error; const auto observer = session.observeRaw(1024, &error); QVERIFY(observer); DataRecord r; r.direction = Direction::Receive; r.payload = shared("hello"); r.transport = TransportKind::Udp;
        QVERIFY(detailSessionTestAccess::data(session, r, token)); auto batch = session.takeRawObservation(observer); QCOMPARE(batch.records.size(), size_t(1)); QVERIFY(batch.records[0].payload == r.payload); QVERIFY(session.takeRawObservation(observer).records.empty());
        auto allocation = std::make_shared<Bytes>(1, 42); allocation->reserve(4096); r.payload = allocation; QVERIFY(detailSessionTestAccess::data(session, r, token)); batch = session.takeRawObservation(observer); QVERIFY(batch.error.contains("overflow")); QVERIFY(batch.records.empty()); QVERIFY(session.takeRawObservation(observer).error.contains("overflow")); session.removeRawObserver(observer);
        const auto second = session.observeRaw(1024, &error); QVERIFY(second); session.start(udpConfig(9)); batch = session.takeRawObservation(second); QVERIFY(batch.error.contains("replaced")); QVERIFY(batch.epoch != session.sessionEpoch()); session.removeRawObserver(second);
    }
    void sessionReplacementStopsRunAndOwnedCleanup() {
        SessionController session; session.start(udpConfig(9)); QTRY_VERIFY(session.connected());
        auto d = rawFlow({{"format", "text"}, {"payload", "ping"}, {"match", "any"}, {"timeout", "1000"}}); WorkflowRunner runner; runner.setSessionProvider([&] { return &session; }); QString error; QVERIFY(runner.start(d, &error)); QTRY_COMPARE(runner.activeNodeId(), QString("w")); session.start(udpConfig(9)); QTRY_COMPARE(runner.state(), WorkflowRunState::Failed); QTRY_VERIFY(session.connected());
        QVERIFY(runner.start(d, &error)); QTRY_COMPARE(runner.activeNodeId(), QString("w")); runner.stop(); QVERIFY(session.connected());
        session.stop(); auto owned = sequence({node("s", "start"), node("r", "raw", {{"ownership", "owned"}, {"config", workflowConnectionConfigToJson(udpConfig(9))}}), node("e", "end")}); QVERIFY2(runner.start(owned, &error), qPrintable(error)); QTRY_COMPARE(runner.state(), WorkflowRunState::Completed); QVERIFY(!session.connected());
    }
    void workflowObserverOverflowAndSampledDisplay() {
        QUdpSocket peer; QVERIFY(peer.bind(QHostAddress::LocalHost, 0));
        connect(&peer, &QUdpSocket::readyRead, this, [&] {
            while (peer.hasPendingDatagrams()) {
                QByteArray b(int(peer.pendingDatagramSize()), '\0'); QHostAddress from; quint16 port;
                peer.readDatagram(b.data(), b.size(), &from, &port);
                for (int i = 0; i < 64; ++i) peer.writeDatagram("other", from, port);
                peer.writeDatagram("ready", from, port);
            }
        });
        SessionController session; session.start(udpConfig(peer.localPort())); QTRY_VERIFY(session.connected()); session.setHighSpeed(true);
        auto d = rawFlow({{"format", "text"}, {"payload", "ping"}, {"match", "equals"}, {"expected", "ready"}, {"timeout", "1000"}});
        WorkflowRunner runner; runner.setSessionProvider([&] { return &session; }); QString error;
        QVERIFY(runner.start(d, &error)); QTRY_COMPARE(runner.state(), WorkflowRunState::Completed); QVERIFY(session.statistics().displayOmitted > 0);
        session.setDisplayPaused(true); d.limits.observerQueueBytes = 256;
        QVERIFY(runner.start(d, &error)); QTRY_COMPARE(runner.state(), WorkflowRunState::Failed);
        QVERIFY2(runner.result("w").detail.contains("溢出"), qPrintable(runner.result("w").detail)); QVERIFY(session.connected());
    }
    void ownedReplacementDoesNotStopReplacement() {
        SessionController session; auto d = sequence({node("s", "start"), node("r", "raw", {{"ownership", "owned"}, {"config", workflowConnectionConfigToJson(udpConfig(9))}}), node("d", "delay", {{"duration", "500"}}), node("e", "end")});
        WorkflowRunner runner; runner.setSessionProvider([&] { return &session; }); QString error;
        QVERIFY(runner.start(d, &error)); QTRY_COMPARE(runner.activeNodeId(), QString("d")); auto replacement = udpConfig(19); replacement.name = "manual"; session.start(replacement);
        QTRY_COMPARE(runner.state(), WorkflowRunState::Failed); QTRY_VERIFY(session.connected()); QCOMPARE(session.config().name, std::string("manual"));
    }
    void tcpDisconnectAndAssemblyOverflow() {
        QTcpServer server; QVERIFY(server.listen(QHostAddress::LocalHost)); QPointer<QTcpSocket> socket; bool overflow = true;
        connect(&server, &QTcpServer::newConnection, this, [&] { socket = server.nextPendingConnection(); connect(socket, &QTcpSocket::readyRead, this, [&] { socket->readAll(); if (overflow) { socket->write(QByteArray(1024, 'x')); socket->flush(); } else socket->disconnectFromHost(); }); });
        SessionController session; auto config = udpConfig(server.serverPort()); config.kind = TransportKind::TcpClient; session.start(config); QTRY_VERIFY(session.connected()); auto d = rawFlow({{"format", "text"}, {"payload", "ping"}, {"match", "any"}, {"timeout", "1000"}, {"framing", QJsonObject{{"mode", "delimiter"}, {"delimiter", "\n"}}}}); d.limits.maxMessageBytes = 256;
        WorkflowRunner runner; runner.setSessionProvider([&] { return &session; }); QString error; QVERIFY(runner.start(d, &error)); QTRY_COMPARE(runner.state(), WorkflowRunState::Failed); QVERIFY2(runner.result("w").detail.contains("上限"), qPrintable(runner.result("w").detail));
        overflow = false; QVERIFY(runner.start(d, &error)); QTRY_COMPARE(runner.state(), WorkflowRunState::Failed);
    }
    void expressionEvaluatorTransformSwitchAndForEach() {
        WorkflowDocument d; d.id = "expr-flow"; d.name = "expr-flow";
        d.initialVariables = {{"slaves", QJsonArray{1, 2, 3}}, {"sumAddr", 0}};
        d.nodes = {
            node("s", "start"),
            node("fe", "forEach", {{"source", "slaves"}, {"itemVariable", "sid"}, {"indexVariable", "idx"}}),
            node("tr", "transform", {{"assignments", "sumAddr = sumAddr + sid * 10 + idx\nhexFrame = hex(sid, 2) + \" 03 \" + hexBytes(258, 2)\ncrcVal = crc16(\"01 03 00 00 00 02\")"}}),
            node("sw", "switch", {{"source", "sumAddr"}, {"case1", "10"}, {"case2", "63"}, {"case3", "99"}}),
            node("okAssert", "assert", {{"operator", "expression"}, {"expression", "sumAddr == 63 && hexFrame == \"03 03 01 02\" && crcVal == \"C4 0B\" && exists(hexFrame)"}}),
            node("badEnd", "end", {{"success", false}, {"error", "switch missed case2"}}),
            node("e", "end")
        };
        d.edges = {
            {"e1", "s", "fe", "success"},
            {"e2", "fe", "tr", "body"},
            {"e3", "tr", "fe", "success"},
            {"e4", "fe", "sw", "done"},
            {"e5", "sw", "okAssert", "case2"},
            {"e6", "sw", "badEnd", "default"},
            {"e7", "okAssert", "e", "success"}
        };
        QVERIFY2(d.validate().isEmpty(), qPrintable(d.validate().isEmpty() ? "" : d.validate().first().message));
        WorkflowRunner runner; QString error;
        QVERIFY2(runner.start(d, &error), qPrintable(error));
        QTRY_COMPARE_WITH_TIMEOUT(runner.state(), WorkflowRunState::Completed, 2000);
        QCOMPARE(runner.variables()["sumAddr"].toInt(), 63);
        QCOMPARE(runner.variables()["hexFrame"].toString(), QString("03 03 01 02"));
        QCOMPARE(runner.variables()["crcVal"].toString(), QString("C4 0B"));
        QVERIFY(runner.visitedEdges().contains("sw/case2"));
        QVERIFY(!runner.visitedEdges().contains("sw/default"));
    }
    void binaryUnpackRegexExtractSerialPulseCrcAndIdleFraming() {
        QTcpServer server; QVERIFY(server.listen(QHostAddress::LocalHost));
        int attemptCount = 0;
        QByteArray lastReq;
        connect(&server, &QTcpServer::newConnection, this, [&] {
            auto* sock = server.nextPendingConnection();
            connect(sock, &QTcpSocket::readyRead, sock, [&, sock] {
                lastReq = sock->readAll();
                ++attemptCount;
                if (attemptCount == 1) return; // Trigger node retry on 1st attempt!
                // Build valid Modbus RTU reply: 01 03 04 00 FA 01 F4 (+CSQ text trailer inside separate packet test)
                // Wait: send 2 chunks 5ms apart so idle-timeout (25ms) merges them into one complete CRC-valid frame!
                QByteArray body = QByteArray::fromHex("01030400FA01F4"); // temp=25.0, hum=50.0
                QString crcErr;
                QByteArray full = appendChecksum(body, "ModbusCRC16", &crcErr);
                sock->write(full.left(4)); sock->flush();
                QTimer::singleShot(5, sock, [sock, full] {
                    if (sock) { sock->write(full.mid(4)); sock->flush(); }
                });
            });
        });

        SessionController session;
        auto cfg = udpConfig(server.serverPort());
        cfg.kind = TransportKind::TcpClient;
        session.start(cfg);
        QTRY_VERIFY(session.connected());
        session.setSerialLines(true, false);

        WorkflowDocument d = sequence({
            node("s", "start"),
            node("r", "raw", {{"handle", "bus"}, {"ownership", "borrow"}}),
            node("pin", "serialLines", {{"handle", "bus"}, {"dtr", "low"}, {"rts", "high"}, {"pulseMs", "30"}}),
            node("sw", "sendWait", {
                {"handle", "bus"}, {"resource", "raw"}, {"format", "HEX"},
                {"payload", "01 03 00 00 00 02"}, {"checksum", "ModbusCRC16"},
                {"match", "校验码通过"}, {"expected", "ModbusCRC16"},
                {"timeout", "150"}, {"retryCount", 2}, {"retryIntervalMs", 30},
                {"output", "rtu"},
                {"framing", QJsonObject{{"mode", "timeout"}, {"idleMs", 25}}}
            }),
            node("unpack", "binaryUnpack", {
                {"source", "rtu"}, {"checksum", "ModbusCRC16"},
                {"fields", QJsonArray{
                    QJsonObject{{"name", "tempC"}, {"offset", 3}, {"type", "int16_be"}, {"scale", 0.1}, {"bias", 0.0}},
                    QJsonObject{{"name", "humPct"}, {"offset", 5}, {"type", "uint16_be"}, {"scale", 0.1}, {"bias", 0.0}},
                    QJsonObject{{"name", "funcBit0"}, {"offset", 1}, {"type", "bool_bit"}, {"bit", 0}}
                }}
            }),
            node("atVar", "variable", {{"variable", "atLog"}, {"value", "OK\r\n+CSQ: 26,99\r\n"}}),
            node("rx", "regexExtract", {{"source", "atLog"}, {"pattern", "\\+CSQ:\\s*(\\d+),(\\d+)"}, {"variables", "rssi,ber"}, {"valueType", "number"}}),
            node("check", "assert", {{"operator", "expression"}, {"expression", "tempC == 25 && humPct == 50 && funcBit0 == true && rssi == 26 && ber == 99"}}),
            node("e", "end")
        });
        QVERIFY2(d.validate().isEmpty(), qPrintable(d.validate().isEmpty() ? "" : d.validate().first().message));
        WorkflowRunner runner;
        runner.setNamedSessionProvider([&](const QString& h) -> SessionController* { return h == "bus" ? &session : nullptr; });
        QString error;
        QVERIFY2(runner.start(d, &error), qPrintable(error));
        QTRY_COMPARE_WITH_TIMEOUT(runner.state(), WorkflowRunState::Completed, 3500);
        QCOMPARE(attemptCount, 2);
        QCOMPARE(lastReq.toHex().toUpper(), QByteArray("010300000002C40B"));
        QCOMPARE(runner.variables()["tempC"].toDouble(), 25.0);
        QCOMPARE(runner.variables()["humPct"].toDouble(), 50.0);
        QCOMPARE(runner.variables()["rssi"].toInt(), 26);
        // Pulse flipped (low->high, high->low) on completion
        QCOMPARE(session.serialDtr(), true);
        QCOMPARE(session.serialRts(), false);
        session.stop();
    }
    void breakpointsStepOverHotVariableEditAndSingleNodeRun() {
        auto d = sequence({
            node("s", "start"),
            node("v1", "variable", {{"variable", "x"}, {"value", "10"}, {"valueType", "number"}}),
            node("calc", "transform", {{"assignments", "y = x * 3 + 5"}}),
            node("a", "assert", {{"source", "y"}, {"operator", "equals"}, {"expected", "65"}}),
            node("e", "end")
        });
        WorkflowRunner runner;
        runner.setBreakpoints({"calc"});
        QSignalSpy bpSpy(&runner, &WorkflowRunner::breakpointHit);
        QString error;
        QVERIFY2(runner.start(d, &error), qPrintable(error));
        QTRY_COMPARE_WITH_TIMEOUT(bpSpy.count(), 1, 2000);
        QCOMPARE(bpSpy[0][0].toString(), QString("calc"));
        QCOMPARE(runner.state(), WorkflowRunState::Paused);
        QCOMPARE(runner.nextNodeId(), QString("calc"));
        QCOMPARE(runner.variables()["x"].toDouble(), 10.0);

        // Hot-edit x = 20 while paused at breakpoint before `calc`!
        QVERIFY(runner.setRuntimeVariable("x", 20, &error));
        QVERIFY(runner.stepOver(d, &error));
        QTRY_COMPARE_WITH_TIMEOUT(runner.state(), WorkflowRunState::Paused, 2000);
        QCOMPARE(runner.result("calc").state, WorkflowNodeState::Succeeded);
        QCOMPARE(runner.variables()["y"].toDouble(), 65.0);
        QCOMPARE(runner.nextNodeId(), QString("a"));

        runner.resume();
        QTRY_COMPARE_WITH_TIMEOUT(runner.state(), WorkflowRunState::Completed, 2000);

        // Single-node isolated test run reusing seed variables
        QVERIFY2(runner.startFromNode(d, "calc", {{"x", 7}}, true, &error), qPrintable(error));
        QTRY_COMPARE_WITH_TIMEOUT(runner.state(), WorkflowRunState::Completed, 2000);
        QCOMPARE(runner.variables()["y"].toDouble(), 26.0);
        QCOMPARE(runner.result("a").state, WorkflowNodeState::Skipped);
    }
    void workspaceProjectsBlueprintsVariablesAndBundleRoundTrip() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        QCoreApplication::setOrganizationName("PortBridgeWorkflowTests");
        QCoreApplication::setApplicationName("IsolatedProjectTests");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, tempDir.path());
        QSettings settings;
        settings.setValue("storage/directory", tempDir.path());
        settings.setValue("project/activeId", "default");

        QVERIFY(workflowTemplates().size() >= 12);
        QCOMPARE(workspaceProjectBlueprints().size(), 6);

        // 1) Create Modbus RTU industry project from blueprint and verify isolated assets
        ProjectBlueprintParams params;
        params.serialPort = "COM6";
        params.baudRate = 19200;
        params.remoteHost = "192.168.10.88";
        params.remotePort = 1502;
        params.slaveId = 3;

        WorkspaceProjectInfo modbusProj;
        QString err;
        QVERIFY2(createWorkspaceProject("Modbus 温湿度产线", "RS485 传感器出厂校准", "modbus_rtu_suite", params, &modbusProj, &err), qPrintable(err));
        QVERIFY(setActiveWorkspaceProject(modbusProj.id, &err));
        QCOMPARE(activeWorkspaceProjectId(), modbusProj.id);

        const auto profiles = loadProfiles(&err);
        QCOMPARE(profiles.size(), 3);
        QCOMPARE(QString::fromStdString(profiles[0].serialPort), QString("COM6"));
        QCOMPARE(profiles[0].baudRate, 19200);
        QCOMPARE(QString::fromStdString(profiles[1].remoteAddress), QString("192.168.10.88"));
        QCOMPARE(int(profiles[1].remotePort), 1502);

        const auto commands = loadCommands(&err);
        QVERIFY(commands.size() >= 3);
        QVERIFY(commands[0].input.startsWith("03 "));
        QCOMPARE(commands[0].checksum, QString("ModbusCRC16"));

        const auto rules = loadAutoReplyRules(&err);
        QVERIFY(rules.size() >= 1);

        const auto flows = listSavedWorkflows();
        QCOMPARE(flows.size(), 3);

        // 2) Verify WorkflowRunner inherits projectVariables while initialVariables can override
        auto meta = activeWorkspaceProject();
        meta.projectVariables["calibrationGain"] = 2.5;
        meta.projectVariables["overrideMe"] = "fromProject";
        QVERIFY(updateWorkspaceProjectMeta(meta, &err));

        auto d = sequence({
            node("s", "start"),
            node("calc", "transform", {{"assignments", "scaled = slaveId * calibrationGain\ntag = overrideMe"}}),
            node("e", "end")
        });
        d.initialVariables["overrideMe"] = "fromWorkflow";
        WorkflowRunner runner;
        QVERIFY2(runner.start(d, &err), qPrintable(err));
        QTRY_COMPARE_WITH_TIMEOUT(runner.state(), WorkflowRunState::Completed, 2000);
        QCOMPARE(runner.variables()["scaled"].toDouble(), 7.5);
        QCOMPARE(runner.variables()["tag"].toString(), QString("fromWorkflow"));

        // 3) Export single-file .pbproj.json bundle and import into a clean workspace
        const QString bundlePath = tempDir.filePath("exported_modbus.pbproj.json");
        QVERIFY2(exportWorkspaceProjectBundle(modbusProj.id, bundlePath, &err), qPrintable(err));
        QVERIFY(QFile::exists(bundlePath));

        WorkspaceProjectInfo imported;
        QVERIFY2(importWorkspaceProjectBundle(bundlePath, &imported, &err), qPrintable(err));
        QVERIFY(imported.id != modbusProj.id);
        QVERIFY(setActiveWorkspaceProject(imported.id, &err));
        QCOMPARE(loadProfiles(&err).size(), 3);
        QCOMPARE(listSavedWorkflows().size(), 3);
        QCOMPARE(activeWorkspaceProject().projectVariables["calibrationGain"].toDouble(), 2.5);

        // 4) Custom multi-channel project assembly + stats inspection
        CustomProjectSpec custom;
        custom.name = "双口定制主板工程";
        custom.description = "主控串口 + 调试网口并发";
        custom.receiveEncoding = "GBK";
        custom.defaultTextDisplay = true;
        custom.pureStream = true;
        CustomChannelSpec ch1;
        ch1.name = "主控调试口";
        ch1.kind = TransportKind::Serial;
        ch1.serialPort = "COM9";
        ch1.baudRate = 460800;
        ch1.encoding = "GBK";
        ch1.eol = "LF";
        ch1.openAsTab = true;
        CustomChannelSpec ch2;
        ch2.name = "采集网口";
        ch2.kind = TransportKind::TcpClient;
        ch2.remoteHost = "192.168.2.20";
        ch2.remotePort = 9100;
        ch2.sendHex = true;
        ch2.checksum = "CRC32";
        ch2.openAsTab = true;
        custom.channels = {ch1, ch2};
        custom.workflowTemplateKeys = {"uart_gbk_cli", "dual_port_loopback"};

        WorkspaceProjectInfo customOut;
        QVERIFY2(createCustomWorkspaceProject(custom, &customOut, &err), qPrintable(err));
        const auto stats = inspectWorkspaceProjectStats(customOut.id);
        QCOMPARE(stats.profileCount, 2);
        QCOMPARE(stats.tabCount, 2);
        QCOMPARE(stats.workflowCount, 2);
        QVERIFY(stats.primarySummary.contains("COM9"));

        settings.clear();
    }
};
QTEST_GUILESS_MAIN(WorkflowTest)
#include "test_workflow.moc"
