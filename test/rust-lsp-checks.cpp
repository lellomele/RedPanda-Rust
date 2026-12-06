// Copyright © 2026 Ing. prof. Raffaele Mele (lellomele@gmail.com)
// SPDX-License-Identifier: GPL-3.0-or-later
#include <QtTest>
#include <QTemporaryDir>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QJsonDocument>
#include <QJsonArray>
#include <QThread>
#include <QRegularExpression>
#include <cstdio>
#ifdef Q_OS_WIN
#include <io.h>
#include <fcntl.h>
#endif
#include "rustlspclient.h"
#include "rusttools.h"

namespace {
void frame(QJsonObject object,bool fragmented=false){
    object.insert("jsonrpc","2.0");const auto body=QJsonDocument(object).toJson(QJsonDocument::Compact);
    const auto bytes="Content-Length: "+QByteArray::number(body.size())+"\r\n\r\n"+body;
    if(fragmented){for(int offset=0;offset<bytes.size();offset+=7){const auto count=std::min(7,int(bytes.size())-offset);std::fwrite(bytes.constData()+offset,1,count,stdout);std::fflush(stdout);QThread::msleep(1);}}
    else {std::fwrite(bytes.constData(),1,bytes.size(),stdout);std::fflush(stdout);}
}
int fakeServer(){
#ifdef Q_OS_WIN
    _setmode(_fileno(stdin),_O_BINARY);_setmode(_fileno(stdout),_O_BINARY);
#endif
    const auto logPath=qEnvironmentVariable("REDPANDA_FAKE_LSP_LOG");
    const auto mode=qEnvironmentVariable("REDPANDA_FAKE_LSP_MODE");
    QHash<QString,int> versions;
    QHash<QString,QString> documents;
    QSet<QString> cancelledOutline;
    bool delayedOutline=false,firstMacro=true;
    for(;;){
        char line[8192];int length=-1;
        while(std::fgets(line,sizeof(line),stdin)){
            const QByteArray header(line);if(header=="\r\n"||header=="\n")break;
            if(header.startsWith("Content-Length:"))length=header.mid(15).trimmed().toInt();
        }
        if(length<0||length>16*1024*1024)return 0;
        QByteArray body(length,Qt::Uninitialized);if(std::fread(body.data(),1,length,stdin)!=size_t(length))return 0;
        const auto message=QJsonDocument::fromJson(body).object();const auto method=message.value("method").toString();
        const auto params=message.value("params").toObject();
        if(!logPath.isEmpty()){QFile log(logPath);if(log.open(QIODevice::Append)){log.write(body);log.write("\n");}}
        if(method=="initialize"){
            if(mode=="crash")return 9;
            if(mode=="header"){std::fwrite("Content-Length: -8\r\n\r\n",1,23,stdout);std::fflush(stdout);QThread::msleep(30000);return 9;}
            frame({{"id",message.value("id")},{"result",QJsonObject{{"capabilities",QJsonObject{{"positionEncoding",mode=="encoding"?"utf-8":"utf-16"}}}}}},true);
            frame({{"id","configuration-1"},{"method","workspace/configuration"},{"params",QJsonObject{{"items",QJsonArray{QJsonObject{{"section","rust-analyzer"}}}}}}});
        }else if(method=="initialized"&&mode=="status"){
            for(const bool idle:{false,true,true})frame({{"method","experimental/serverStatus"},{"params",QJsonObject{{"quiescent",idle},{"health","ok"}}}});
        }else if(method=="textDocument/didOpen"||method=="textDocument/didChange"){
            const auto document=params.value("textDocument").toObject();const auto uri=document.value("uri").toString();
            versions[uri]=document.value("version").toInt();
            documents[uri]=method=="textDocument/didOpen"?document.value("text").toString():params.value("contentChanges").toArray().first().toObject().value("text").toString();
            frame({{"method","textDocument/publishDiagnostics"},{"params",QJsonObject{{"uri",uri},{"version",versions[uri]},
                {"diagnostics",QJsonArray{QJsonObject{{"message","fake semantic error"},{"severity",1},
                {"range",QJsonObject{{"start",QJsonObject{{"line",0},{"character",3}}},{"end",QJsonObject{{"line",0},{"character",4}}}}}}}}}}});
        }else if(method=="textDocument/documentSymbol"){
            if(mode=="outline-overlap"&&!delayedOutline){
                // Keep the first reply in flight until the UI test has edited
                // the document and opened another tab. Ignore cancellation to
                // emulate a server that has already started computing a reply.
                delayedOutline=true;QElapsedTimer deadline;deadline.start();
                const auto release=QFileInfo(logPath).dir().filePath("overlap-release");
                while(!QFileInfo::exists(release)&&deadline.elapsed()<30000)QThread::msleep(10);
                if(!QFileInfo::exists(release))return 11;
            }
            // A responsive server is allowed to omit experimental status
            // notifications. Return symbols from the latest in-memory text.
            const auto uri=params.value("textDocument").toObject().value("uri").toString();
            if((mode=="outline-cancel"&&!cancelledOutline.contains(uri))||mode=="outline-cancel-always"){
                cancelledOutline.insert(uri);frame({{"id",message.value("id")},{"error",QJsonObject{{"code",-32801},{"message","content modified during indexing"}}}});continue;
            }
            QJsonArray symbols;const auto lines=documents.value(uri).split('\n');
            const QRegularExpression declaration("\\bfn\\s+([A-Za-z_][A-Za-z0-9_]*)\\s*\\(");
            for(int row=0;row<lines.size();++row){const auto match=declaration.match(lines[row]);if(!match.hasMatch())continue;
                const QJsonObject start{{"line",row},{"character",int(match.capturedStart(1))}},end{{"line",row},{"character",int(match.capturedEnd(1))}};
                const QJsonObject range{{"start",start},{"end",end}};
                symbols.append(QJsonObject{{"name",match.captured(1)},{"kind",12},{"range",range},{"selectionRange",range}});
            }
            frame({{"id",message.value("id")},{"result",symbols}});
        }else if(mode=="outline-overlap"&&method=="textDocument/rename"){
            frame({{"id",message.value("id")},{"result",QJsonValue::Null}});
            frame({{"method","experimental/serverStatus"},{"params",QJsonObject{{"quiescent",false},{"health","ok"}}}});
        }else if(mode=="outline-overlap"&&method=="rust-analyzer/expandMacro"){
            const QJsonValue reply=firstMacro?QJsonValue(QJsonValue::Null):QJsonValue(QJsonObject{{"name","fixture!"},{"expansion","42"}});
            firstMacro=false;frame({{"id",message.value("id")},{"result",reply}});
        }else if(method=="textDocument/completion"){
            if(mode=="completion-index-race"){
                static bool first=true;
                if(first){
                    first=false;
                    for(const bool idle:{false,true})
                        frame({{"method","experimental/serverStatus"},{"params",QJsonObject{{"quiescent",idle},{"health","ok"}}}});
                    frame({{"id",message.value("id")},{"result",QJsonValue::Null}});
                }else{
                    frame({{"id",message.value("id")},{"result",QJsonArray{QJsonObject{{"label","semantic_answer()"},{"insertText","semantic_answer()"}}}}});
                }
                continue;
            }
            if(mode=="delay")QThread::msleep(500);
            frame({{"id",message.value("id")},{"result",QJsonArray{QJsonObject{{"label",QString::fromUtf8("città_🦀")},{"insertText","completed"}}}}},true);
        }else if(method=="textDocument/hover"){
            frame({{"id",message.value("id")},{"result",QJsonObject{{"contents",QJsonObject{{"kind","plaintext"},{"value","fn sample() -> i32"}}}}}});
        }else if(method=="shutdown")frame({{"id",message.value("id")},{"result",QJsonValue::Null}});
        else if(method=="exit")return 0;
    }
}
bool put(const QString &path,const QByteArray &text){QFile file(path);return file.open(QIODevice::WriteOnly)&&file.write(text)==text.size();}
QList<QJsonObject> traffic(const QString &path){
    QFile file(path);QList<QJsonObject> messages;if(!file.open(QIODevice::ReadOnly))return messages;
    while(!file.atEnd())messages.append(QJsonDocument::fromJson(file.readLine()).object());return messages;
}
}
class RustLspChecks final:public QObject{
    Q_OBJECT
    QTemporaryDir mTemp;
    QString mFile,mLog;
private slots:
    void init(){
        QVERIFY(mTemp.isValid());mFile=mTemp.filePath("file con accenti.rs");mLog=mTemp.filePath("traffic.jsonl");
        QVERIFY(put(mFile,"fn main() {}\n"));QFile::remove(mLog);
        RustTools::setSettingsFile(mTemp.filePath("settings.ini"));QString error;
        const QString mock=QCoreApplication::applicationFilePath();
        QVERIFY2(RustTools::save({{"rustc",mock},{"rust-analyzer",mock}},"2024",error),qPrintable(error));
        const auto sysroot=mTemp.filePath(QStringLiteral("toolchain-")+QString::fromLatin1(QTest::currentTestFunction()));
        QVERIFY(QDir().mkpath(sysroot));
        qputenv("REDPANDA_FAKE_SYSROOT",sysroot.toUtf8());
        qputenv("REDPANDA_FAKE_LSP","1");qputenv("REDPANDA_FAKE_LSP_LOG",mLog.toUtf8());qunsetenv("REDPANDA_FAKE_LSP_MODE");
    }
    void cleanup(){RustTools::setSettingsFile({});qunsetenv("REDPANDA_FAKE_SYSROOT");qunsetenv("REDPANDA_FAKE_LSP");qunsetenv("REDPANDA_FAKE_LSP_LOG");qunsetenv("REDPANDA_FAKE_LSP_MODE");}
    void fragmentedFramesAndUtf16(){
        RustLspClient client;QSignalSpy result(&client,&RustLspClient::result),diagnostics(&client,&RustLspClient::diagnostics);
        QCOMPARE(client.updateDocument(mFile,QString::fromUtf8("fn città_🦀() {}\n")),1);QTRY_VERIFY_WITH_TIMEOUT(client.ready(),15000);
        const int id=client.requestAt("textDocument/completion",mFile,0,12);QVERIFY(id>0);
        QTRY_VERIFY_WITH_TIMEOUT(!result.isEmpty(),10000);QCOMPARE(result.first()[0].toInt(),id);
        QCOMPARE(result.first()[4].value<QJsonValue>().toArray().first().toObject().value("label").toString(),QString::fromUtf8("città_🦀"));
        QTRY_VERIFY_WITH_TIMEOUT(!diagnostics.isEmpty(),10000);
        bool configurationAnswered=false;for(const auto &message:traffic(mLog))if(message.value("id")=="configuration-1"&&message.contains("result"))configurationAnswered=true;
        QVERIFY(configurationAnswered);
    }
    void staleResponseAndCancellation(){
        qputenv("REDPANDA_FAKE_LSP_MODE","delay");RustLspClient client;QSignalSpy result(&client,&RustLspClient::result);
        client.updateDocument(mFile,"fn main() {}\n");QTRY_VERIFY_WITH_TIMEOUT(client.ready(),15000);
        const int stale=client.requestAt("textDocument/completion",mFile,0,3);QVERIFY(stale>0);
        QCOMPARE(client.updateDocument(mFile,"fn changed() {}\n"),2);QTest::qWait(900);QCOMPARE(result.count(),0);
        const int cancelled=client.requestAt("textDocument/completion",mFile,0,3);client.cancel(cancelled);QTest::qWait(900);QCOMPARE(result.count(),0);
        const int fresh=client.requestAt("textDocument/completion",mFile,0,3);QTRY_COMPARE_WITH_TIMEOUT(result.count(),1,10000);QCOMPARE(result.first()[0].toInt(),fresh);QCOMPARE(result.first()[3].toInt(),2);
    }
    void documentSymbolsWithoutExperimentalStatus(){
        RustLspClient client;QSignalSpy results(&client,&RustLspClient::result);
        QVERIFY(client.updateDocument(mFile,"fn original() {}\n")>0);QTRY_VERIFY_WITH_TIMEOUT(client.ready(),15000);
        QVERIFY(!client.analysisReady());QVERIFY(client.synchronizeAll());
        const int first=client.requestDocument("textDocument/documentSymbol",mFile);QVERIFY(first>0);
        QTRY_COMPARE_WITH_TIMEOUT(results.count(),1,10000);
        QCOMPARE(results.first()[4].value<QJsonValue>().toArray().first().toObject().value("name").toString(),QString("original"));
        QVERIFY(client.updateDocument(mFile,"fn unsaved_edit() {}\n")>0);results.clear();QVERIFY(client.synchronizeAll());
        const int edited=client.requestDocument("textDocument/documentSymbol",mFile);QVERIFY(edited>0);QTRY_COMPARE_WITH_TIMEOUT(results.count(),1,10000);
        QCOMPARE(results.first()[4].value<QJsonValue>().toArray().first().toObject().value("name").toString(),QString("unsaved_edit"));
        QFile disk(mFile);QVERIFY(disk.open(QIODevice::ReadOnly));QCOMPARE(disk.readAll(),QByteArray("fn main() {}\n"));QVERIFY(!client.analysisReady());
    }
    void configurationPrecedesFirstCompletionInNewDocument(){
        RustLspClient client;
        client.updateDocument(mFile,"fn a() {}");
        QTRY_VERIFY_WITH_TIMEOUT(client.ready(),15000);
        const auto second=mTemp.filePath("standalone-second.rs");
        QVERIFY(put(second,"fn b() {}"));
        QVERIFY(client.updateDocument(second,"fn b() {}")>0);
        const auto id=client.requestAt("textDocument/completion",second,0,4);
        QVERIFY(id>0);
        QTRY_VERIFY_WITH_TIMEOUT([&]{
            bool configured=false;
            for(const auto &message:traffic(mLog)){
                if(message.value("method")=="workspace/didChangeConfiguration"&&
                   QJsonDocument(message).toJson(QJsonDocument::Compact).contains("standalone-second.rs"))configured=true;
                if(message.value("method")=="textDocument/completion"&&message.value("id").toInt()==id)return configured;
            }
            return false;
        }(),10000);
    }
#ifdef Q_OS_WIN
    void sysrootOwnershipAndUtf8(){
        const auto lib=QDir(qEnvironmentVariable("REDPANDA_FAKE_SYSROOT")).filePath("lib/rustlib/src/rust/library");
        for(const auto &name:QStringList{"std","core","alloc"})QVERIFY(QDir().mkpath(lib+"/"+name+"/src"));
        const auto standard=lib+"/std/src/lib.rs",bad=lib+"/core/src/lib.rs",big=lib+"/alloc/src/lib.rs";
        QVERIFY(put(standard,"pub fn standard() {}\n"));QVERIFY(put(bad,QByteArray("\xff",1)));QVERIFY(put(big,QByteArray(256*1024+1,'x')));
        RustLspClient client;client.updateDocument(mFile,"fn main() {}");QTRY_VERIFY_WITH_TIMEOUT(client.ready(),15000);
        const auto count=[&](const QString &file,const QString &method){
            int n=0;for(const auto &message:traffic(mLog))
                if(message.value("method")==method&&message.value("params").toObject().value("textDocument").toObject().value("uri")==RustLspClient::uri(file))++n;
            return n;
        };
        QTRY_COMPARE_WITH_TIMEOUT(count(standard,"textDocument/didOpen"),1,6000);
        QCOMPARE(count(bad,"textDocument/didOpen"),0);QCOMPARE(count(big,"textDocument/didOpen"),0);
        client.updateDocument(standard,"// editor revision\n");QVERIFY(client.synchronizeAll());
        QTRY_COMPARE_WITH_TIMEOUT(count(standard,"textDocument/didChange"),1,6000);
        QCOMPARE(count(standard,"textDocument/didOpen"),1);
        client.closeDocument(standard);QTRY_COMPARE_WITH_TIMEOUT(count(standard,"textDocument/didClose"),1,6000);
        client.restart();QTRY_VERIFY_WITH_TIMEOUT(client.ready(),15000);
        QTRY_COMPARE_WITH_TIMEOUT(count(standard,"textDocument/didOpen"),2,6000);
    }
#endif
    void savedRevisionPrecedesSaveAndLaterUnsavedText(){
        RustLspClient client;
        const QString saved="fn saved() {}\n",unsaved="fn editing() {}\n";
        const int first=client.updateDocument(mFile,saved);
        QVERIFY(first>0);
        client.savedDocument(mFile);
        const int next=client.updateDocument(mFile,unsaved);
        QVERIFY(next>first);
        auto events=[&]{
            QStringList result;
            for(const auto &msg:traffic(mLog)){
                const auto params=msg.value("params").toObject();
                const auto doc=params.value("textDocument").toObject();
                if(doc.value("uri")!=RustLspClient::uri(mFile))continue;
                const auto method=msg.value("method").toString();
                if(method=="textDocument/didOpen")result.append(doc.value("text").toString());
                if(method=="textDocument/didSave")result.append("didSave");
                if(method=="textDocument/didChange")result.append(params.value("contentChanges").toArray().first().toObject().value("text").toString());
            }
            return result;
        };
        const QStringList expected{saved,"didSave",unsaved};
        QTRY_COMPARE_WITH_TIMEOUT(events(),expected,15000);
        QCOMPARE(client.documentText(mFile),unsaved);
    }
    void indexingFinishedOnlyOnTransition(){
        qputenv("REDPANDA_FAKE_LSP_MODE","status");RustLspClient client;QSignalSpy finished(&client,&RustLspClient::indexingFinished);
        QVERIFY(client.updateDocument(mFile,"fn main() {}")>0);
        QTRY_VERIFY_WITH_TIMEOUT(client.ready(),15000);
        QTRY_VERIFY_WITH_TIMEOUT(client.analysisReady(),5000);
        QCOMPARE(finished.count(),1);QTest::qWait(100);QCOMPARE(finished.count(),1);
    }
    void restartFromIndexingFinished(){
        qputenv("REDPANDA_FAKE_LSP_MODE","status");RustLspClient client;int callbacks=0;
        int handshakes=0;connect(&client,&RustLspClient::readyChanged,this,[&](bool ready){if(ready)++handshakes;});
        connect(&client,&RustLspClient::indexingFinished,this,[&]{if(++callbacks==1){client.closeDocument(mFile);client.restart();}});
        QVERIFY(client.updateDocument(mFile,"fn main() {}")>0);QTRY_COMPARE_WITH_TIMEOUT(handshakes,1,15000);
        QTRY_COMPARE_WITH_TIMEOUT(callbacks,1,5000);
        QCOMPARE(client.version(mFile),0);QVERIFY(!client.ready());
        QVERIFY(client.updateDocument(mFile,"fn recovered() {}")>0);QTRY_COMPARE_WITH_TIMEOUT(handshakes,2,15000);
        QTRY_VERIFY_WITH_TIMEOUT(client.analysisReady(),5000);QCOMPARE(callbacks,2);
    }
    void closeDuringStartupAndReopen(){
        RustLspClient client;client.updateDocument(mFile,"fn main() {}\n");client.closeDocument(mFile);
        QTest::qWait(500);QVERIFY(!client.ready());QCOMPARE(client.version(mFile),0);
        client.updateDocument(mFile,"fn reopened() {}\n");QTRY_VERIFY_WITH_TIMEOUT(client.ready(),15000);
        client.closeDocument(mFile);QCOMPARE(client.version(mFile),0);
        client.updateDocument(mFile,"fn reopened_twice() {}\n");QTRY_VERIFY_WITH_TIMEOUT(client.ready(),15000);
    }
    void boundedCrashRecoveryAndManualRestart(){
        qputenv("REDPANDA_FAKE_LSP_MODE","crash");RustLspClient client;QSignalSpy status(&client,&RustLspClient::status);
        client.updateDocument(mFile,"fn main() {}\n");
        QTRY_VERIFY_WITH_TIMEOUT([&]{for(const auto &entry:status)if(entry[0].toString().contains("tre errori"))return true;return false;}(),20000);
        int starts=0;for(const auto &message:traffic(mLog))if(message.value("method")=="initialize")++starts;QCOMPARE(starts,3);
        QTest::qWait(1000);QVERIFY(!client.ready());qunsetenv("REDPANDA_FAKE_LSP_MODE");client.restart();QTRY_VERIFY_WITH_TIMEOUT(client.ready(),15000);
    }
    void malformedHeaderRecovery(){
        qputenv("REDPANDA_FAKE_LSP_MODE","header");RustLspClient client;QSignalSpy status(&client,&RustLspClient::status);
        client.updateDocument(mFile,"fn main() {}\n");
        QTRY_VERIFY_WITH_TIMEOUT([&]{for(const auto &entry:status)if(entry[0].toString().contains("Content-Length"))return true;return false;}(),10000);
        qunsetenv("REDPANDA_FAKE_LSP_MODE");client.restart();QTRY_VERIFY_WITH_TIMEOUT(client.ready(),15000);
    }
    void unsupportedPositionEncoding(){
        qputenv("REDPANDA_FAKE_LSP_MODE","encoding");RustLspClient client;QSignalSpy status(&client,&RustLspClient::status);
        client.updateDocument(mFile,"fn main() {}\n");
        QTRY_VERIFY_WITH_TIMEOUT([&]{for(const auto &entry:status)if(entry[0].toString().contains("codifica"))return true;return false;}(),10000);
        QVERIFY(!client.ready());
    }
    void documentSizeLimit(){
        RustLspClient client;QSignalSpy status(&client,&RustLspClient::status);
        QCOMPARE(client.updateDocument(mFile,QString(4*1024*1024+1,'x')),0);QCOMPARE(client.version(mFile),0);QVERIFY(!status.isEmpty());
    }
    void closeFromDiagnosticCallback(){
        RustLspClient client;client.setSuspended(true);QVERIFY(client.updateDocument(mFile,"fn a() {}")>0);
        int calls=0;connect(&client,&RustLspClient::diagnostics,this,[&](const QString &file,int,const QJsonArray &){++calls;client.closeDocument(file);});
        QString secondReceiver;connect(&client,&RustLspClient::diagnostics,this,[&](const QString &file,int,const QJsonArray &){secondReceiver=file;});
        QCOMPARE(client.updateDocument(mFile,"fn b() {}"),0);QCOMPARE(calls,1);QCOMPARE(secondReceiver,QFileInfo(mFile).absoluteFilePath());QCOMPARE(client.version(mFile),0);
    }
    void resetCallbacksCanChangeDocumentSet(){
        RustLspClient client;client.setSuspended(true);const auto second=mTemp.filePath("second.rs");
        QVERIFY(client.updateDocument(mFile,"fn a() {}")>0);QVERIFY(client.updateDocument(second,"fn b() {}")>0);
        bool once=true;connect(&client,&RustLspClient::diagnostics,this,[&](const QString &file,int,const QJsonArray &){
            client.closeDocument(file);if(once){once=false;client.restart();}
        });
        client.restart();QCOMPARE(client.version(mFile),0);QCOMPARE(client.version(second),0);
        QVERIFY(client.updateDocument(mFile,"fn recovered() {}")>0);QVERIFY(client.version(mFile)>0);
    }
    void restartFromStatusDuringStartup(){
        RustLspClient client;bool once=true;connect(&client,&RustLspClient::status,this,[&](const QString &status){
            if(once&&status.contains("avvio")){once=false;client.closeDocument(mFile);client.restart();}
        });
        QCOMPARE(client.updateDocument(mFile,"fn main() {}"),0);QCOMPARE(client.version(mFile),0);QTest::qWait(400);QVERIFY(!client.ready());
        QVERIFY(client.updateDocument(mFile,"fn main() {}")>0);QTRY_VERIFY_WITH_TIMEOUT(client.ready(),15000);
    }
    void realRustAnalyzer(){
        qunsetenv("REDPANDA_FAKE_LSP");qunsetenv("REDPANDA_FAKE_SYSROOT");QString error;QVERIFY(RustTools::save({},"2024",error));
        RustLspClient client;QSignalSpy result(&client,&RustLspClient::result);
        const QString text="fn answer() -> i32 { 42 }\nfn main(){ let value = answer(); println!(\"{}\", value); }\n";
        client.updateDocument(mFile,text);QTRY_VERIFY_WITH_TIMEOUT(client.ready(),120000);
        bool found=false;int pending=0;QElapsedTimer timer;timer.start();
        while(!found&&timer.elapsed()<240000){
            if(!pending)pending=client.requestAt("textDocument/hover",mFile,1,17);
            QTest::qWait(500);
            while(!result.isEmpty()){
                const auto entry=result.takeFirst();
                if(entry[0].toInt()!=pending)continue;
                pending=0;
                const auto hover=entry[4].value<QJsonValue>().toObject().value("contents").toObject().value("value").toString();
                if(hover.contains("i32"))found=true;
            }
        }
        QVERIFY2(found,"rust-analyzer did not return semantic information for the standalone file");
    }
    void realReferencesRenameOutlineSignaturesAndMacros(){
        qunsetenv("REDPANDA_FAKE_LSP");qunsetenv("REDPANDA_FAKE_SYSROOT");QString error;QVERIFY(RustTools::save({},"2024",error));
        const auto root=mTemp.filePath("navigation-project");QDir().mkpath(root+"/src");
        QVERIFY(put(root+"/Cargo.toml","[package]\nname=\"navigation_checks\"\nversion=\"0.1.0\"\nedition=\"2024\"\n"));
        const auto main=root+"/src/main.rs",helper=root+"/src/helpers.rs";
        const QString mainText="mod helpers;\nuse helpers::answer;\nfn add(a:i32,b:i32)->i32 {a+b}\nfn main(){\n let value = answer();\n let result = add(value, 1);\n println!(\"{}\", result);\n}\nmacro_rules! identity { ($v:expr) => { $v } }\nfn local(){let n=identity!(1); }\n";
        const QString helperText="pub fn answer()->i32 {41}\n";QVERIFY(put(main,mainText.toUtf8()));QVERIFY(put(helper,helperText.toUtf8()));
        RustLspClient client;client.updateDocument(main,mainText);client.updateDocument(helper,helperText);QTRY_VERIFY_WITH_TIMEOUT(client.ready(),120000);
        struct Check {
            QString method,file;int line,column;QJsonObject extra;
            std::function<bool(const QJsonValue &)> accepts;
            int id=0;
            qint64 finished=-1,nextAttempt=0;
        };
        const auto array=[](const QJsonValue &v){return !v.toArray().isEmpty();};
        QVector<Check> checks{
            {"textDocument/references",helper,0,9,{{"context",QJsonObject{{"includeDeclaration",true}}}},[](const QJsonValue &v){return v.toArray().size()>=3;}},
            {"textDocument/rename",helper,0,9,{{"newName","renamed_answer"}},[](const QJsonValue &v){const auto obj=v.toObject();return obj.value("changes").toObject().size()==2||obj.value("documentChanges").toArray().size()==2;}},
            {"textDocument/documentSymbol",main,0,0,{},array},
            {"workspace/symbol",{},0,0,{{"query","answer"}},array},
            {"textDocument/signatureHelp",main,5,18,{},[](const QJsonValue &v){return !v.toObject().value("signatures").toArray().isEmpty();}},
            {"rust-analyzer/expandMacro",main,6,4,{},[](const QJsonValue &v){const auto obj=v.toObject();return obj.value("name")=="println!"&&obj.value("expansion").toString().contains("result");}},
            {"rust-analyzer/expandMacro",main,9,20,{},[](const QJsonValue &v){const auto obj=v.toObject();return obj.value("name")=="identity!"&&obj.value("expansion").toString().trimmed()=="1";}},
        };
        QElapsedTimer clock;clock.start();
        // Track the exact request until it answers or the client's watchdog expires.
        // Each capability is measured independently against the same cold workspace.
        const auto connection=connect(&client,&RustLspClient::result,this,[&](int id,const QString &,const QString &,int,const QJsonValue &value){
            for(auto &check:checks)if(check.id==id){
                check.id=0;
                if(check.accepts(value))check.finished=clock.elapsed();
                else check.nextAttempt=clock.elapsed()+4000;
                break;
            }
        });
        while(clock.elapsed()<360000){
            bool pending=false;
            for(auto &check:checks){
                if(check.finished>=0)continue;
                pending=true;if(check.id||clock.elapsed()<check.nextAttempt)continue;
                if(check.file.isEmpty())check.id=client.requestWorkspace(check.method,check.extra);
                else if(check.method=="textDocument/documentSymbol")check.id=client.requestDocument(check.method,check.file);
                else check.id=client.requestAt(check.method,check.file,check.line,check.column,check.extra);
            }
            if(!pending)break;
            QTest::qWait(750);
        }
        disconnect(connection);
        for(const auto &check:checks){
            const auto description=QString("%1 line %2").arg(check.method).arg(check.line+1);
            qInfo().noquote()<<description<<"milliseconds after ready"<<check.finished;
            QTest::qVerify(check.finished>=0,qPrintable(description),"Missing semantic result within cold-start budget",__FILE__,__LINE__);
        }
    }
};
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    if(app.arguments().value(1)=="--print"&&qEnvironmentVariableIsSet("REDPANDA_FAKE_SYSROOT")){
        if(app.arguments().mid(1)!=QStringList{"--print","sysroot","--print","cfg"})return 2;
        const auto path=qgetenv("REDPANDA_FAKE_SYSROOT");std::fwrite(path.constData(),1,path.size(),stdout);std::fputs("\nwindows\n",stdout);return 0;
    }
    if(qEnvironmentVariable("REDPANDA_FAKE_LSP")=="1")return fakeServer();
    RustLspChecks checks;return QTest::qExec(&checks,argc,argv);
}
#include "rust-lsp-checks.moc"
