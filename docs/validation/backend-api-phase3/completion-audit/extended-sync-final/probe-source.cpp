#include "ui/openapi_document.hpp"
#include "ui/http_request_resolver.hpp"
#include "ui/http_project_store.hpp"
#include "ui/oauth_login.hpp"
#include "ui/http_template_preview.hpp"
#include "ui/backend_api_merge.hpp"
#include "ui/backend_api_merge_dialog.hpp"
#include "ui/backend_api_sync_dialog.hpp"
#include "ui/backend_api_sync.hpp"
#include <QSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QPushButton>
#include <QTimer>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include <QUrlQuery>
#include <functional>
using namespace portbridge;
struct Server : QTcpServer {
 QList<QByteArray> requests;
 std::function<QByteArray(const QByteArray&)> response;
 Server(){listen(QHostAddress::LocalHost,0);QObject::connect(this,&QTcpServer::newConnection,this,[this]{while(hasPendingConnections()){
  auto *socket=nextPendingConnection();auto bytes=std::make_shared<QByteArray>();
  QObject::connect(socket,&QTcpSocket::disconnected,socket,&QObject::deleteLater);
  QObject::connect(socket,&QTcpSocket::readyRead,socket,[this,socket,bytes]{
   *bytes+=socket->readAll();const auto split=bytes->indexOf("\r\n\r\n");if(split<0)return;
   const auto length=QRegularExpression("Content-Length:\\s*(\\d+)",QRegularExpression::CaseInsensitiveOption).match(QString::fromLatin1(bytes->left(split))).captured(1).toInt();
   if(bytes->size()<split+4+length)return;
   socket->disconnect(socket);requests<<*bytes;auto body=response?response(*bytes):QByteArray("{}");
   socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "+QByteArray::number(body.size())+"\r\nConnection: close\r\n\r\n"+body);socket->disconnectFromHost();
  });
 }});}
 QString base()const{return "http://127.0.0.1:"+QString::number(serverPort());}
};
bool waitUntil(const std::function<bool()> &done,int timeout=5000){QElapsedTimer t;t.start();while(!done()&&t.elapsed()<timeout){QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(1);}return done();}
int main(int argc,char **argv){
 QApplication app(argc,argv);QCoreApplication::setOrganizationName("PortBridgeAudit");QCoreApplication::setApplicationName("Phase3Audit");QTemporaryDir temp;QSettings::setDefaultFormat(QSettings::IniFormat);QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temp.path());
 QJsonObject result;
 result["multipleOfNonMultipleAccepted"]=openapi::validateSchemaInstance(10000000000.5,QJsonObject{{"multipleOf",1}}).isEmpty();
 const auto passwordSchema=QJsonObject{{"type","object"},{"properties",QJsonObject{{"password",QJsonObject{{"type","string"},{"const","AUDIT_FAKE_CONST_PASSWORD"},{"enum",QJsonArray{"AUDIT_FAKE_ENUM_PASSWORD"}},{"default","AUDIT_FAKE_DEFAULT_PASSWORD"}}}}}};
 result["maskedSensitiveSchema"]=openapi::safeMetadata(passwordSchema);
 QSettings settings(temp.filePath("project.ini"),QSettings::IniFormat);HttpProjectStore store(&settings);QString error;
 QJsonObject request{{"schemaVersion",1},{"kind","http"},{"params",QJsonObject{{"url","http://127.0.0.1:9/check"},{"method","POST"}}},{"editor",QJsonObject{{"bodyKind",2},{"body","{}"},{"headers",QJsonArray{}}}},{"documentation",QJsonObject{{"requestBody",QJsonObject{{"content",QJsonObject{{"application/json",QJsonObject{{"schema",QJsonObject{{"type","object"},{"required",QJsonArray{"id"}}}}}}}}}}}}};
 auto resolved=resolveHttpRequest(request,store,&error);result["jsonSchemaRejectsMissingField"]=resolved.isEmpty();
 auto editor=request.value("editor").toObject();editor["headers"]=QJsonArray{QJsonObject{{"key","Content-Type"},{"value","application/vnd.audit+json"},{"enabled",true}}};request["editor"]=editor;
 resolved=resolveHttpRequest(request,store,&error);result["undeclaredJsonMediaBypassesSchema"]=!resolved.isEmpty();result["undeclaredJsonMediaError"]=error;
 const QByteArray swagger=R"json({"swagger":"2.0","info":{"title":"audit","version":"1"},"paths":{"/query":{"get":{"parameters":[{"in":"query","name":"ids","type":"array","items":{"type":"integer"},"collectionFormat":"csv"}],"responses":{"200":{"description":"ok"}}}}}})json";
 const auto parsed=openapi::parse(swagger,"http://localhost:8000/swagger.json");result["swaggerParseError"]=parsed.error;
 if(!parsed.operations.isEmpty()){
  auto row=parsed.operations.first().query.first().toObject();row["enabled"]=true;row["value"]="[1,2]";
  QJsonObject queryRequest{{"schemaVersion",1},{"kind","http"},{"params",QJsonObject{{"url","http://127.0.0.1:9/query"},{"method","GET"}}},{"editor",QJsonObject{{"query",QJsonArray{row}}}}};
  result["swaggerCsvSerialization"]=row.value("serialization");resolved=resolveHttpRequest(queryRequest,store,&error);result["swaggerCsvActualUrl"]=resolved.value("url");result["swaggerCsvResolutionError"]=error;
 }
 QJsonObject multipartRequest{{"schemaVersion",1},{"kind","http"},{"params",QJsonObject{{"url","http://127.0.0.1:9/upload"},{"method","POST"}}},{"editor",QJsonObject{{"bodyKind",3},{"headers",QJsonArray{QJsonObject{{"key","Content-Type"},{"value","multipart/form-data"},{"enabled",true}}}},{"formBody",QJsonArray{QJsonObject{{"key","password"},{"value","AUDIT_MULTIPART_PASSWORD"},{"enabled",true}}}}}}};
 resolved=resolveHttpRequest(multipartRequest,store,&error);result["multipartResolved"]=!resolved.isEmpty();
 result["multipartCredentialSamples"]=resolved.value("credentialSamples");workflowUi::SecretSamples samples;workflowUi::collectSecrets(resolved,samples);
 result["multipartEchoPasswordVisible"]=workflowUi::redact(QJsonObject{{"echo","AUDIT_MULTIPART_PASSWORD"}},{},samples).toObject().value("echo")=="AUDIT_MULTIPART_PASSWORD";
 result["multipartPreviewPasswordVisible"]=workflowUi::redact(resolved,{},samples).toObject().value("bodyBase64")==resolved.value("bodyBase64");
 auto multipartEditor=multipartRequest.value("editor").toObject();multipartEditor["formBody"]=QJsonArray{QJsonObject{{"key","password"},{"value",QStringLiteral("[已遮蔽]")},{"enabled",true}}};multipartRequest["editor"]=multipartEditor;
 result["multipartMaskedPasswordAccepted"]=!resolveHttpRequest(multipartRequest,store,&error).isEmpty();
 QJsonObject localRequest{{"schemaVersion",1},{"kind","http"},{"id","local"},{"projectId","project"},{"name","local request"},{"params",QJsonObject{{"url","http://localhost:8000/old"},{"method","GET"}}},{"editor",QJsonObject{{"baseUrl","http://localhost:8000/old"}}}};
 localRequest["documentation"]=QJsonObject{{"schemaVersion",1},{"source","http://localhost:8000/openapi.json"},{"path","/old"},{"method","GET"},{"operationId","move"},{"executionBaseline",QJsonObject{{"params",QJsonObject{{"url","http://localhost:8000/old"},{"method","GET"}}},{"editor",localRequest.value("editor")}}}};
 auto remoteRequest=localRequest;remoteRequest["params"]=QJsonObject{{"url","http://localhost:8000/new"},{"method","POST"}};remoteRequest["editor"]=QJsonObject{{"baseUrl","http://localhost:8000/new"}};auto remoteDocumentation=remoteRequest.value("documentation").toObject();remoteDocumentation["path"]="/new";remoteDocumentation["method"]="POST";remoteRequest["documentation"]=remoteDocumentation;
 const auto invalidPolicy=openapi::mergePlan(QJsonArray{localRequest},"project",QJsonObject{{"schemaVersion",2},{"type","portbridge-http-project"},{"requests",QJsonArray{remoteRequest}},{"backendApiMergeOptions",QJsonObject{{"matchOperationId",true},{"address","invalid-mode"}}}});
 result["mergeInvalidPolicyError"]=invalidPolicy.error;result["mergeInvalidPolicyUrl"]=invalidPolicy.requests.first().toObject().value("params").toObject().value("url");result["mergeInvalidPolicyBaseUrl"]=invalidPolicy.requests.first().toObject().value("editor").toObject().value("baseUrl");
 auto storedLocal=localRequest;storedLocal["projectId"]=store.projectId();const bool savedLocal=store.setRequests(QJsonArray{storedLocal},&error);result["mergeUiFixtureSaved"]=savedLocal;
 if(savedLocal){QWidget parent;bool visibleKeep=false;QTimer::singleShot(10,&parent,[&]{auto *dialog=parent.findChild<QDialog*>("backendApiMergeDialog");if(!dialog)return;auto *choice=dialog->findChild<QComboBox*>("backendApiMergePolicy-address");visibleKeep=choice&&choice->currentData().toString()=="keep";auto *apply=dialog->findChild<QPushButton*>("backendApiMergeApply");if(apply)apply->click();else dialog->reject();});
  const auto presetIncoming=QJsonObject{{"schemaVersion",2},{"type","portbridge-http-project"},{"requests",QJsonArray{remoteRequest}},{"backendApiMergeOptions",QJsonObject{{"matchOperationId",true},{"address","remote"}}}};
  result["mergeUiAccepted"]=confirmBackendApiMerge(&parent,&store,presetIncoming,&error);result["mergeUiDisplayedKeep"]=visibleKeep;result["mergeUiActualUrl"]=store.requests().first().toObject().value("params").toObject().value("url");result["mergeUiError"]=error;
 }
 {
  QFile definitionFile(temp.filePath("sync-definition.json"));definitionFile.open(QIODevice::WriteOnly);definitionFile.write(R"json({"openapi":"3.2.0","info":{"title":"audit-sync","version":"1"},"paths":{"/x":{"get":{"responses":{"200":{"description":"ok"}}}}}})json");definitionFile.close();
  auto syncRequest=store.requests().first().toObject();auto syncDoc=syncRequest.value("documentation").toObject();syncDoc["source"]=QUrl::fromLocalFile(definitionFile.fileName()).toString();syncRequest["documentation"]=syncDoc;
  result["syncFixtureSaved"]=store.setRequests(QJsonArray{syncRequest},&error);QWidget parent;ProtocolDebugSession syncActivity(ProtocolDebugSession::Mode::Http);showBackendApiSync(&parent,&store,&syncActivity,[](const QJsonObject&,QString*){return false;});auto *dialog=parent.findChild<QDialog*>("backendApiSyncDialog");
  if(dialog){auto *minutes=dialog->findChild<QSpinBox*>("backendApiSyncMinutes");auto *start=dialog->findChild<QPushButton*>("backendApiSyncStart");auto *controller=dialog->findChild<BackendApiSyncController*>();
   if(minutes&&start&&controller){int checks=0;QObject::connect(controller,&BackendApiSyncController::checkRequested,dialog,[&](const QString&,const QJsonObject&){++checks;});minutes->setValue(1);start->click();controller->setIntervalMs(1000);result["syncProbeControllerIntervalMs"]=1000;result["syncFirstCheckFinished"]=waitUntil([&]{return checks>=1&&controller->active()&&!syncActivity.active()&&controller->status()!=QStringLiteral("正在后台检查定义…");});minutes->setValue(1440);result["syncIntervalEditorEnabled"]=minutes->isEnabled();result["syncDisplayedIntervalMinutes"]=minutes->value();result["syncContinuedShortIntervalChecks"]=waitUntil([&]{return checks>=3;},3000);result["syncCheckCount"]=checks;}delete dialog;
  }
 }
 oauth::Flow queryFlow;queryFlow.kind="oauth2";queryFlow.authorizationUrl="https://provider.example/authorize?state=FOREIGN_STATE&redirect_uri=https%3A%2F%2Fother.example%2Fcb&code_challenge=FOREIGN_CHALLENGE&client_id=foreign-client";queryFlow.tokenUrl="https://provider.example/token";auto queryPending=oauth::begin(queryFlow,"http://127.0.0.1:12345/oauth/callback");const QUrlQuery authorizationQuery(QUrl(oauth::authorizationUrl(queryPending,"chosen-client","read")));int states=0,redirects=0,challenges=0;for(const auto &item:authorizationQuery.queryItems()){if(item.first=="state")++states;if(item.first=="redirect_uri")++redirects;if(item.first=="code_challenge")++challenges;}result["oauthDuplicateStateCount"]=states;result["oauthDuplicateRedirectCount"]=redirects;result["oauthDuplicateChallengeCount"]=challenges;result["oauthFirstStateIsForeign"]=authorizationQuery.queryItemValue("state")=="FOREIGN_STATE";
 Server a,b;a.response=[](const QByteArray&){return QByteArray(R"({"access_token":"AUDIT_ACCESS_A","refresh_token":"AUDIT_REFRESH_A","token_type":"Bearer"})");};
 b.response=[&](const QByteArray &req){if(req.startsWith("GET /issuer/.well-known/"))return QJsonDocument(QJsonObject{{"issuer",b.base()+"/issuer"},{"authorization_endpoint",b.base()+"/authorize"},{"token_endpoint",b.base()+"/token"}}).toJson();return QByteArray(R"({"access_token":"AUDIT_ACCESS_B","token_type":"Bearer"})");};
 ProtocolDebugSession activity(ProtocolDebugSession::Mode::Http);OAuthLoginSession login(&activity);
 oauth::Flow flow;flow.kind="oauth2";flow.authorizationUrl=a.base()+"/authorize";flow.tokenUrl=a.base()+"/token";flow.refreshUrl=a.base()+"/refresh";
 const bool started=login.authorize(flow,"audit-client","read",{},false,&error);result["authorizeAStarted"]=started;result["authorizeAError"]=error;
 if(started){QUrl callback(login.callbackUrl());QUrlQuery params;params.addQueryItem("state",QUrlQuery(QUrl(login.authorizationUrl())).queryItemValue("state"));params.addQueryItem("code","AUDIT_CODE");callback.setQuery(params);QNetworkAccessManager manager;auto *reply=manager.get(QNetworkRequest(callback));
  result["exchangeAFinished"]=waitUntil([&]{return !login.busy();});result["hasRefreshA"]=login.token().refreshToken=="AUDIT_REFRESH_A";reply->deleteLater();
  result["refreshAStarted"]=login.refresh(&error);if(result.value("refreshAStarted").toBool())result["refreshAFinished"]=waitUntil([&]{return !login.busy();});result["declaredRefreshEndpointIgnored"]=!a.requests.isEmpty()&&a.requests.last().startsWith("POST /token ");
  const bool discovery=login.discover(b.base()+"/issuer/.well-known/openid-configuration",{},&error);result["discoveryBStarted"]=discovery;
  if(discovery){result["discoveryBFinished"]=waitUntil([&]{return !login.busy();});result["newTokenEndpoint"]=login.discoveredFlow().tokenUrl;const bool refresh=login.refresh(&error);result["refreshAfterProviderSwitchStarted"]=refresh;if(refresh)result["refreshBFinished"]=waitUntil([&]{return !login.busy();});}
  bool leaked=false;for(const auto &req:b.requests)if(req.startsWith("POST /token ")&&req.contains("refresh_token=AUDIT_REFRESH_A"))leaked=true;result["foreignProviderRefreshTokenSent"]=leaked;result["oauthLastError"]=error;
 }
 QFile out(argc>1?QString::fromLocal8Bit(argv[1]):"phase3-audit-probe.json");if(!out.open(QIODevice::WriteOnly))return 2;out.write(QJsonDocument(result).toJson());return 0;
}
