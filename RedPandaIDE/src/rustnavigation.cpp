// Copyright © 2026 Ing. prof. Raffaele Mele (lellomele@gmail.com)
// SPDX-License-Identifier: GPL-3.0-or-later
#include "rustnavigation.h"
#include "rustlspclient.h"
#include "rustoutlinecache.h"
#include "rusttools.h"
#include "rusteditorsupport.h"
#include "rustworkspace.h"
#include "editor.h"
#include <qsynedit/document.h>
#include "editormanager.h"
#include <QTreeWidget>
#include <QTreeView>
#include <QInputDialog>
#include <QDialog>
#include <QDialogButtonBox>
#include <QVBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSplitter>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QUrl>
#include <QJsonDocument>
#include <QMessageBox>
#include <QRegularExpression>
#include <QEventLoop>
#include <QElapsedTimer>
#include <QStringConverter>
#include <QComboBox>
#include <cmath>
#include <utility>
namespace {
constexpr int SemanticActionTimeoutMs=360000;
QString text(Editor *editor){return editor->text().replace("\r\n","\n").replace('\r','\n');}
QString path(const QString &value){
    auto file=QDir::cleanPath(QFileInfo(value).absoluteFilePath());
#ifdef Q_OS_WIN
    if(file.size()>=2&&file[1]==':')file[0]=file.at(0).toUpper();
#endif
    return file;
}
QString prompt(QWidget *parent,const QString &title,const QString &label,const QString &initial,bool &ok,const QStringList &items={}){
    auto dialog=new QInputDialog(parent);const QPointer<QInputDialog> guard(dialog);
    dialog->setWindowTitle(title);dialog->setLabelText(label);
    if(!items.isEmpty()){dialog->setComboBoxItems(items);dialog->setComboBoxEditable(false);}
    dialog->setTextValue(initial);const int result=dialog->exec();ok=guard&&result==QDialog::Accepted;
    const auto value=ok?guard->textValue():QString{};if(guard)guard->deleteLater();return value;
}
bool rust(Editor *editor){return editor&&!editor->removing()&&editor->syntaxer()&&editor->syntaxer()->language()==QSynedit::ProgrammingLanguage::Rust;}
QString outlineConfiguration() {
    // This local navigation preview is scoped to the file, edition and selected
    // tools. Semantic actions always go through the running language server.
    const QJsonArray settings{RustTools::edition(), RustTools::configuredPath("rust-analyzer"),
                              RustTools::configuredPath("rustc"), qEnvironmentVariable("REDPANDA_RUST_ANALYZER"),
                              qEnvironmentVariable("RUSTUP_TOOLCHAIN")};
    return QString::fromUtf8(QJsonDocument(settings).toJson(QJsonDocument::Compact));
}
template<class Visitor>
void visitSymbols(const QPointer<RustOutlineModel> &model,const QModelIndex &parent,const QString &prefix,const Visitor &visit){
    QHash<QString,int> occurrences;
    for(int row=0;model&&row<model->rowCount(parent);++row){
        const auto index=model->index(row,0,parent);
        const auto name=index.data(RustOutlineModel::NameRole).toString();
        const QString sibling=QString::number(index.data(RustOutlineModel::KindRole).toInt())+':'+QString::number(name.size())+':'+name;
        const QString key=prefix+sibling+'#'+QString::number(occurrences[sibling]++)+'/';
        if(!visit(index,key))return;
        if(model&&model->hasChildren(index))visitSymbols(model,index,key,visit);
    }
}
}
RustNavigation::RustNavigation(EditorManager *manager,RustLspClient *client,QTreeView *outline,QWidget *window,const QString &cacheDirectory,const std::function<Editor *(const QString &)> &open):QObject(window),mManager(manager),mClient(client),mWindow(window),mOutline(outline),mOutlineModel(new RustOutlineModel(outline)),mOpen(open),mOutlineCache(new RustOutlineCache(cacheDirectory,this)){
    outline->setModel(mOutlineModel);outline->setUniformRowHeights(true);
    connect(mOutlineModel,&QAbstractItemModel::modelAboutToBeReset,this,&RustNavigation::rememberOutlineView);
    connect(mOutlineModel,&QAbstractItemModel::modelReset,this,&RustNavigation::restoreOutlineView);
    connect(mOutlineModel,&RustOutlineModel::rejected,this,&RustNavigation::status);
    mRestoreOutline.setSingleShot(true);
    connect(&mRestoreOutline,&QTimer::timeout,this,&RustNavigation::restoreSavedOutline);
    connect(mOutlineCache,&RustOutlineCache::restored,this,
            [this](quint64 ticket,const QString &file,const QString &source,const QString &config,const QJsonArray &symbols) {
        const QPointer<Editor> editor(mRestoreEditor);
        if (ticket != mRestoreTicket || symbols.isEmpty() || !mOutlineModel || !editor || editor != active() ||
            path(editor->filename()) != file || text(editor) != source || outlineConfiguration() != config)
            return;
        const QPointer<RustNavigation> self(this);
        // A model reset can synchronously close or edit the document.
        setSavedOutlineVisible(true);
        if (!self || !mOutlineModel || ticket != mRestoreTicket)
            return;
        QString error;
        if (!mOutlineModel->setSymbols(symbols,file,source,error) && self && ticket == mRestoreTicket)
            setSavedOutlineVisible(false);
    });
    mRefresh.setSingleShot(true);mRefresh.setInterval(500);connect(&mRefresh,&QTimer::timeout,this,&RustNavigation::refreshOutline);
    mSemanticDeadline.setSingleShot(true);
    connect(&mSemanticDeadline,&QTimer::timeout,this,&RustNavigation::resumeSemanticAction);
    connect(client,&RustLspClient::result,this,&RustNavigation::receive);
    connect(client,&RustLspClient::readyChanged,this,[this](bool ready){
        if(ready){scheduleOutlineRefresh();if(mDeferredAction.editor)mSemanticDeadline.start(0);}
        else {mRefresh.stop();mSemanticDeadline.stop();mDeferredAction={};mOutlineRetries=0;mPending.clear();}
    });
    connect(client,&RustLspClient::indexingFinished,this,&RustNavigation::scheduleOutlineRefresh);
    connect(client,&RustLspClient::indexingFinished,this,&RustNavigation::resumeSemanticAction);
    connect(manager,&EditorManager::editorOpenned,this,&RustNavigation::attachEditors);
    connect(outline,&QTreeView::activated,this,&RustNavigation::activateOutline);attachEditors();
}
void RustNavigation::activateOutline(const QModelIndex &index){
    if(!mOutlineModel)return;const auto target=mOutlineModel->location(index);if(!target.valid)return;
    auto current=active();
    if(!current||path(current->filename())!=target.file)return;
    const QPointer<RustNavigation> self(this);const QPointer<Editor> editor=mOpen(target.file);
    if(!self||!editor)return;
    if(text(editor)!=target.source){scheduleOutlineRefresh();emit status(tr("La struttura è superata: aggiornamento in corso."));return;}
    if(target.line>=0&&target.line<editor->lineCount()&&target.character>=0&&target.character<=editor->lineText(target.line).size())editor->setCaretXYCentered({target.character,target.line});
}
void RustNavigation::setSavedOutlineVisible(bool visible) {
    if (mShowingSaved != visible) {
        mShowingSaved = visible;
        emit savedOutlineVisible(visible);
    }
}
void RustNavigation::editorIdentityChanged() {
    const QPointer<RustNavigation> self(this);
    ++mRestoreTicket;
    mRestoreEditor.clear();
    mRestoreFile.clear();
    setSavedOutlineVisible(false);
    if (!self) return;
    mRestoreOutline.start(0);
    scheduleOutlineRefresh();
}
void RustNavigation::restoreSavedOutline() {
    const QPointer<RustNavigation> self(this);
    const QPointer<Editor> editor(active());
    const QString file=editor ? path(editor->filename()) : QString{};
    if (!mOutlineModel || (editor == mRestoreEditor && file == mRestoreFile))
        return;
    const auto ticket=++mRestoreTicket;
    mRestoreEditor=editor;
    mRestoreFile=file;
    if (mOutlineModel->file()!=file) {
        setSavedOutlineVisible(false);
        if (!self || !mOutlineModel || ticket!=mRestoreTicket) return;
        mOutlineModel->clear();
    }
    if (!self || !editor || editor!=active() || ticket!=mRestoreTicket || !mOutlineModel ||
        mOutlineModel->file()==file)
        return;
    // On a cache hit even an absent analyzer must not delay local navigation.
    // Read the restored buffer, including unsaved edits from recovery.
    mOutlineCache->restore(ticket,{file,text(editor),outlineConfiguration()});
}
void RustNavigation::setOutlineOptions(bool name,bool type,bool traits){if(mOutlineModel)mOutlineModel->setOptions(name,type,traits);}
void RustNavigation::rememberOutlineView(){
    if(!mOutline||!mOutlineModel||mOutlineModel->file().isEmpty())return;
    ViewState state;
    const auto selected=mOutline->currentIndex();
    visitSymbols(mOutlineModel,{},{},[&](const QModelIndex &index,const QString &key){
        if(mOutline->isExpanded(index))state.expanded.insert(key);
        if(index==selected)state.selected=key;
        return true;
    });
    mOutlineViews.insert(mOutlineModel->file(),std::move(state));
}
void RustNavigation::restoreOutlineView(){
    if(!mOutline||!mOutlineModel||mOutlineModel->file().isEmpty())return;
    const auto it=mOutlineViews.constFind(mOutlineModel->file());
    if(it==mOutlineViews.cend()){mOutline->expandToDepth(1);return;}
    const ViewState state=it.value();
    const QPointer<QTreeView> view=mOutline;
    const QPointer<RustOutlineModel> model=mOutlineModel;
    visitSymbols(model,{},{},[&](const QModelIndex &index,const QString &key){
        if(!view||!model)return false;
        if(state.expanded.contains(key))view->setExpanded(index,true);
        if(view&&model&&state.selected==key)view->setCurrentIndex(index);
        return bool(view)&&bool(model);
    });
}
void RustNavigation::setOutlineStyler(RustOutlineModel::Styler styler){
    const QPointer<RustNavigation> self(this);if(mOutlineModel)mOutlineModel->setStyler(std::move(styler));if(self&&mOutline)mOutline->viewport()->update();
}
void RustNavigation::attachEditors(){
    if(!mManager)return;
    for(int i=0;i<mManager->pageCount();++i){auto editor=(*mManager)[i];if(!editor||editor->removing()||editor->property("rustNavigationAttached").toBool())continue;editor->setProperty("rustNavigationAttached",true);
        connect(editor,&Editor::focusInOccured,this,[this,editor]{
            const QPointer<RustNavigation> self(this);
            if(mOutlineModel&&mOutlineModel->file()!=path(editor->filename()))mOutlineModel->clear();
            if(self){mRestoreOutline.start(0);scheduleOutlineRefresh();}
        });
        connect(editor,&Editor::showOccured,this,[this]{mRestoreOutline.start(0);scheduleOutlineRefresh();});
        const auto renamed=[this,editor]{if(editor==active())editorIdentityChanged();};
        connect(editor,&Editor::fileRenamed,this,renamed);
        connect(editor,&Editor::fileSaveAsed,this,renamed);
        connect(editor->document().get(),&QSynedit::Document::changed,this,[this,editor]{
            const QPointer<RustNavigation> self(this);
            if(editor==mRestoreEditor){
                ++mRestoreTicket;
                if(mShowingSaved){
                    setSavedOutlineVisible(false);
                    if(!self)return;
                    if(mOutlineModel)mOutlineModel->clear();
                    if(!self)return;
                }
            }
            if(editor==active())scheduleOutlineRefresh();
        });
        connect(editor,&QSynedit::QSynEdit::changed,this,[this,editor]{
            if(cancelRequests(editor)&&editor==active())scheduleOutlineRefresh();
        });
        connect(editor,&Editor::aboutToDestroy,this,[this,editor]{
            const auto closedPath=path(editor->filename());if(!cancelRequests(editor))return;
            const QPointer<RustNavigation> self(this);
            if(mOutlineModel&&mOutlineModel->file()==closedPath)mOutlineModel->clear();
            if(self){mOutlineViews.remove(closedPath);if(editor==mRestoreEditor)editorIdentityChanged();else scheduleOutlineRefresh();}
        },Qt::DirectConnection);
    }
    mRestoreOutline.start(0);scheduleOutlineRefresh();
}
Editor *RustNavigation::active()const{auto editor=mManager?mManager->getEditor():nullptr;return rust(editor)&&!editor->isNew()?editor:nullptr;}
bool RustNavigation::cancelRequests(Editor *editor){
    if(mDeferredAction.editor==editor){mSemanticDeadline.stop();mDeferredAction={};}
    const QPointer<RustNavigation> self(this);const auto ids=mPending.keys();
    for(int id:ids)if(mPending.value(id).editor==editor){mPending.remove(id);if(mClient)mClient->cancel(id);if(!self)return false;}return true;
}
bool RustNavigation::synchronizeEditor(Editor *editor){
    if(!mClient||!rust(editor)||editor->isNew())return false;
    auto support=editor->findChild<RustEditorSupport *>("rustEditorSupport",Qt::FindDirectChildrenOnly);
    return support&&support->synchronize();
}
bool RustNavigation::synchronizeWorkspace(QHash<QString,QString> *snapshot){
    if(!mClient||!mManager)return false;
    const QPointer<RustNavigation> self(this);
    QList<QPointer<Editor>> editors;
    for(int i=0;i<mManager->pageCount();++i)editors.append((*mManager)[i]);
    for(const auto &editor:editors){
        if(!rust(editor)||editor->isNew())continue;
        const bool synced=synchronizeEditor(editor);
        if(!self||!mClient||!mManager||!rust(editor))return false;
        // An open document excluded from analysis must never receive unversioned
        // edits calculated from a different on-disk buffer.
        if(snapshot){
            auto source=synced?mClient->documentText(editor->filename()):QString();
            if(synced&&source.isNull())source=QStringLiteral("");
            snapshot->insert(path(editor->filename()),source);
        }
    }
    return mClient->synchronizeAll();
}
bool RustNavigation::request(const QString &method,const QJsonObject &extra,bool edit,bool canRetry){
    if(canRetry){++mAction;mSemanticAge.start();mSemanticDelay=1000;}
    mDeferredAction={};mSemanticDeadline.stop();
    const QPointer<RustNavigation> self(this);const QPointer<Editor> editor(active());
    QHash<QString,QString> snapshot;
    const bool synchronized=editor&&synchronizeEditor(editor);
    if(!self)return false;
    if(!synchronized||!rust(editor)||editor!=active()||!mClient){emit status(tr("Apri un file Rust salvato per usare l'analisi."));return false;}
    const auto before=mClient->documentText(editor->filename());
    const auto position=editor->caretXY();const auto word=editor->wordAtCursor();const auto file=editor->filename();
    if(!mClient->ready()){
        const auto remaining=SemanticActionTimeoutMs-mSemanticAge.elapsed();
        if(remaining<=0){emit status(tr("L'analizzatore Rust non è pronto. Ripeti il comando quando sarà disponibile."));return false;}
        mDeferredAction={method,before,word,editor,{},extra,position.line,position.ch,mAction,true};
        mSemanticDeadline.start(int(remaining));
        if(canRetry)emit status(tr("Avvio dell'analizzatore Rust. Il comando è in attesa per la posizione selezionata."));
        return true;
    }
    if(edit&&(!synchronizeWorkspace(&snapshot)||!self||!mClient||!rust(editor)||editor!=active()))return false;
    const auto id=mClient->requestAt(method,file,position.line,position.ch,extra);
    if(!self||!rust(editor)||!mClient||!id)return false;
    mPending.insert(id,{method,before,word,editor,std::move(snapshot),extra,position.line,position.ch,mAction,!mClient->analysisReady()&&mSemanticAge.elapsed()<SemanticActionTimeoutMs});
    return true;
}
void RustNavigation::resumeSemanticAction(){
    auto action=std::exchange(mDeferredAction,{});
    mSemanticDeadline.stop();
    if(!action.editor||action.editor!=active()||!mClient||action.action!=mAction)return;
    const auto caret=action.editor->caretXY();
    if(caret.line!=action.line||caret.ch!=action.character||text(action.editor)!=action.text)return;
    request(action.method,action.arguments,action.method=="textDocument/rename"||action.method=="textDocument/codeAction",false);
}
void RustNavigation::references(){request("textDocument/references",{{"context",QJsonObject{{"includeDeclaration",true}}}});}
void RustNavigation::rename(){
    const QPointer<RustNavigation> self(this);const QPointer<Editor> editor(active());if(!editor||editor->readOnly())return;
    const auto before=text(editor);const auto caret=editor->caretXY();bool ok=false;
    const auto name=prompt(mWindow,tr("Rinomina simbolo Rust"),tr("Nuovo nome:"),editor->wordAtCursor(),ok);
    if(!self||!ok)return;
    if(!editor||editor!=active()||editor->readOnly()||text(editor)!=before||editor->caretXY()!=caret){emit status(tr("Il documento o la posizione sono cambiati: ripetere la rinomina."));return;}const QRegularExpression identifier("^(?:r#)?[\\p{L}_][\\p{L}\\p{N}_]*$");
    if(!identifier.match(name).hasMatch()){emit status(tr("Il nuovo nome non è un identificatore Rust valido."));return;}request("textDocument/rename",{{"newName",name}},true);
}
bool RustNavigation::renameTo(const QString &name){return request("textDocument/rename",{{"newName",name}},true);}
void RustNavigation::macroExpansion(){request("rust-analyzer/expandMacro");}
void RustNavigation::codeActions(){
    const auto editor=active();if(!editor)return;const auto point=editor->caretXY();
    const auto position=QJsonObject{{"line",point.line},{"character",point.ch}};
    request("textDocument/codeAction",{{"range",QJsonObject{{"start",position},{"end",position}}},{"context",QJsonObject{{"diagnostics",QJsonArray{}}}}},true);
}
void RustNavigation::searchSymbols(){
    const QPointer<RustNavigation> self(this);bool ok=false;const auto query=prompt(mWindow,tr("Simboli Rust"),tr("Nome o parte del nome:"),{},ok);
    if(!self||!ok||query.trimmed().isEmpty()||!synchronizeWorkspace(nullptr)||!self||!mClient)return;
    const int id=mClient->requestWorkspace("workspace/symbol",{{"query",query.trimmed()}});if(id)mPending.insert(id,{"workspace/symbol",{}, {},nullptr,{}});
}
void RustNavigation::scheduleOutlineRefresh(){mOutlineRetries=0;mRefresh.start(500);}
void RustNavigation::retryOutline(){
    // Indexing can cancel a request even though its source version is current.
    // Bound retries; editing, focusing or finishing indexing opens a new cycle.
    if(mOutlineRetries<3)mRefresh.start(500*(1<<mOutlineRetries++));
    else emit status(tr("Struttura Rust non disponibile: modifica il documento o riavvia rust-analyzer per riprovare."));
}
void RustNavigation::refreshOutline(){
    const QPointer<RustNavigation> self(this);const QPointer<Editor> editor(active());if(!editor){if(mOutlineModel)mOutlineModel->clear();return;}
    // Document symbols describe the current syntax tree. They do not need
    // global semantic indexing, or an experimental server-status notification.
    if(!synchronizeEditor(editor)||!self||!mClient||!mClient->ready())return;
    if(!rust(editor)||editor!=active()||!mClient)return;
    for(int id:mPending.keys())if(mPending.value(id).method=="textDocument/documentSymbol"){mPending.remove(id);mClient->cancel(id);if(!self||!mClient||!rust(editor))return;}
    const auto file=editor->filename(),source=mClient->documentText(file);const auto id=mClient->requestDocument("textDocument/documentSymbol",file);if(!self||!rust(editor))return;
    if(id){
        Pending pending{"textDocument/documentSymbol",source,{},editor,{}};
        pending.outlineConfiguration=outlineConfiguration();
        mPending.insert(id,std::move(pending));
    }else retryOutline();
}
void RustNavigation::receive(int id,const QString &,const QString &responseFile,int version,const QJsonValue &value){
    if(!mPending.contains(id))return;const auto pending=mPending.take(id);
    if(pending.action&&(pending.action!=mAction||!pending.editor||pending.editor!=active()||
       pending.editor->caretY()!=pending.line||pending.editor->caretX()!=pending.character))return;
    if(pending.editor&&(!rust(pending.editor)||text(pending.editor)!=pending.text))return;
    // During indexing, references may already include the declaration even
    // though callers in other modules have not been loaded yet.
    const bool indexingReferences=pending.method=="textDocument/references"&&mClient&&mClient->indexing();
    const bool startingReferences=pending.method=="textDocument/references"&&mClient&&!mClient->analysisReady()&&mSemanticDelay==1000;
    if((pending.retryAfterIndexing||indexingReferences)&&mSemanticAge.elapsed()<SemanticActionTimeoutMs&&pending.editor&&pending.action==mAction&&
       (indexingReferences||startingReferences||value.isNull()||value.isUndefined()||(value.isArray()&&value.toArray().isEmpty()))){
        if(pending.editor!=active())return;
        mDeferredAction=pending;mDeferredAction.snapshot.clear();
        const int remaining=qMax<qint64>(0,SemanticActionTimeoutMs-mSemanticAge.elapsed());
        mSemanticDeadline.start(mClient&&mClient->analysisReady()?0:std::min(mSemanticDelay,remaining));
        const bool first=mSemanticDelay==1000;
        mSemanticDelay=std::min(30000,mSemanticDelay*2);
        if(first)emit status(tr("Indicizzazione Rust in corso. Il comando verrà ripetuto se il cursore resta nella stessa posizione."));
        return;
    }
    if(pending.method=="textDocument/documentSymbol"){
        if(!pending.editor||pending.editor!=active()||!mOutlineModel)return;
        const QPointer<RustNavigation> self(this);QString error;
        if(value.isNull()||value.isUndefined()){retryOutline();return;}
        if(!value.isArray()){emit status(tr("Risposta Struttura Rust non valida."));return;}
        const auto file=path(pending.editor->filename());
        if(responseFile!=file || !mClient || version!=mClient->version(file) ||
           pending.outlineConfiguration!=outlineConfiguration())return;
        const auto symbols=value.toArray();
        const auto ticket=++mRestoreTicket; // A late disk read cannot replace the server's reply.
        const bool ok=mOutlineModel->setSymbols(symbols,file,pending.text,error);
        if(!self)return;if(!ok){emit status(error);return;}
        if(ticket!=mRestoreTicket || !pending.editor || pending.editor!=active() ||
           file!=path(pending.editor->filename()) || text(pending.editor)!=pending.text)return;
        mOutlineRetries=0;
        mOutlineCache->save({file,pending.text,pending.outlineConfiguration},symbols);
        setSavedOutlineVisible(false);
    }else if(pending.method=="textDocument/references")emit referencesReady(value.toArray());
    else if(pending.method=="rust-analyzer/expandMacro"){
        const auto object=value.toObject();if(!object.value("expansion").toString().isEmpty())emit generatedText(tr("Espansione %1").arg(object.value("name").toString()),object.value("expansion").toString());else emit status(tr("Nessuna macro espandibile alla posizione corrente."));
    }else if(pending.method=="textDocument/rename"){
        if(pending.editor&&value.isObject())applyEdits(value.toObject(),pending.editor,pending.snapshot,true,pending.oldName);
        else emit status(tr("rust-analyzer non ha proposto una rinomina."));
    }else if(pending.method=="workspace/symbol"){
        QJsonArray locations;for(const auto &entry:value.toArray()){const auto symbol=entry.toObject();auto location=symbol.value("location").toObject();location.insert("name",symbol.value("name"));if(location.contains("range"))locations.append(location);}emit referencesReady(locations);
    }else if(pending.method=="textDocument/codeAction"){
        const auto actions=value.toArray();QStringList titles;QVector<QJsonObject> supported;
        for(const auto &entry:actions){const auto action=entry.toObject();if((action.contains("edit")||action.contains("data"))&&!action.contains("disabled")){supported.append(action);titles.append(action.value("title").toString());}}
        if(supported.isEmpty()){emit status(tr("Nessuna azione applicabile alla posizione corrente."));return;}
        const QPointer<RustNavigation> self(this);bool ok=false;const auto title=prompt(mWindow,tr("Azioni Rust"),tr("Azione:"),titles.first(),ok,titles);
        if(!self||!ok||!pending.editor)return;
        if(!rust(pending.editor)||pending.editor->readOnly()||text(pending.editor)!=pending.text){emit status(tr("Il documento è cambiato durante la scelta dell'azione: ripetere la richiesta."));return;}
        const int chosenIndex=titles.indexOf(title);if(chosenIndex<0||chosenIndex>=supported.size())return;
        const auto chosen=supported[chosenIndex];
        if(pending.editor&&chosen.contains("edit"))applyEdits(chosen.value("edit").toObject(),pending.editor,pending.snapshot,true);
        else if(mClient&&pending.editor){const auto id=mClient->requestWorkspace("codeAction/resolve",chosen);if(id){auto next=pending;next.method="codeAction/resolve";mPending.insert(id,next);}}
    }else if(pending.method=="codeAction/resolve"){
        if(pending.editor&&value.toObject().contains("edit"))applyEdits(value.toObject().value("edit").toObject(),pending.editor,pending.snapshot,true);
        else emit status(tr("L'azione richiede un comando del server non supportato."));
    }
}
bool RustNavigation::applyEdits(const QJsonObject &workspaceEdit,Editor *source,const QHash<QString,QString> &snapshot,bool preview,const QString &oldName){
    if(mApplyingEdits||!mManager||!source||source->isNew()||source->readOnly())return false;
    const QPointer<RustNavigation> self(this);const QPointer<Editor> sourceGuard(source);
    mApplyingEdits=true;const auto release=finally([self]{if(self)self->mApplyingEdits=false;});
    auto reject=[&](const QString &message){emit status(message);return false;};
    auto root=RustWorkspace::findRoot(source->filename());if(root.isEmpty())root=QFileInfo(source->filename()).absolutePath();root=QFileInfo(root).canonicalFilePath();
    if(root.isEmpty())return reject(tr("Cartella del progetto non disponibile."));
    if((workspaceEdit.contains("changes")&&!workspaceEdit.value("changes").isObject())
        ||(workspaceEdit.contains("documentChanges")&&!workspaceEdit.value("documentChanges").isArray()))return reject(tr("Formato delle modifiche non valido."));
    QHash<QString,QJsonArray> changes;QHash<QString,int> versions;
    auto collect=[&](const QString &uri,const QJsonArray &edits,int version){
        const QUrl url(uri);if(!url.isLocalFile())return false;const auto file=path(url.toLocalFile());const auto canonical=QFileInfo(file).canonicalFilePath();
#ifdef Q_OS_WIN
        const auto sensitivity=Qt::CaseInsensitive;
#else
        const auto sensitivity=Qt::CaseSensitive;
#endif
        if(canonical.isEmpty()||!canonical.startsWith(root+'/',sensitivity))return false;
        if(changes.size()>=200&&!changes.contains(file))return false;for(const auto &edit:edits)changes[file].append(edit);versions[file]=version;return true;
    };
    const auto simple=workspaceEdit.value("changes").toObject();for(auto it=simple.begin();it!=simple.end();++it)if(!it.value().isArray()||!collect(it.key(),it.value().toArray(),-1))return reject(tr("Modifiche fuori dal progetto o non valide; nessun testo modificato."));
    for(const auto &entry:workspaceEdit.value("documentChanges").toArray()){
        if(!entry.isObject())return reject(tr("Modifica del documento non valida."));
        const auto edit=entry.toObject();if(edit.contains("kind"))return reject(tr("L'azione richiede operazioni sui file. Usa i comandi di gestione dei file del progetto; nessun testo modificato."));
        const auto document=edit.value("textDocument").toObject();const auto version=document.value("version");
        if(!edit.value("edits").isArray()||!edit.value("textDocument").isObject()
            ||(!version.isNull()&&!version.isUndefined()&&(!version.isDouble()||version.toDouble()<0||version.toDouble()>INT_MAX||std::floor(version.toDouble())!=version.toDouble())))return reject(tr("Modifica del documento non valida."));
        if(!collect(document.value("uri").toString(),edit.value("edits").toArray(),version.toInt(-1)))return reject(tr("Modifica del documento non valida."));
    }
    if(changes.isEmpty())return reject(tr("Nessuna modifica proposta."));
    struct Candidate{QString file,before,after;QVector<RustTextEdits::Edit> edits;QPointer<Editor> editor;};QVector<Candidate> candidates;int count=0;
    for(auto it=changes.begin();it!=changes.end();++it){
        Candidate candidate;candidate.file=it.key();candidate.editor=mManager->getOpenedEditor(it.key());
        if(candidate.editor){if(candidate.editor->readOnly())return reject(tr("Un documento è in sola lettura."));candidate.before=text(candidate.editor);
            if(snapshot.contains(it.key())&&(snapshot[it.key()].isNull()||snapshot[it.key()]!=candidate.before))return reject(tr("Un documento è cambiato o non è analizzabile; ripetere l'azione."));
            if(versions[it.key()]>=0&&mClient&&mClient->version(it.key())!=versions[it.key()])return reject(tr("Versione del documento superata."));
        }else{
            QFile file(it.key());if(!file.open(QIODevice::ReadOnly)||file.size()>8*1024*1024)return reject(tr("Documento non leggibile o troppo grande."));
            QStringDecoder decoder(QStringDecoder::Utf8);candidate.before=decoder(file.readAll());if(decoder.hasError())return reject(tr("Il documento non è UTF-8 valido."));candidate.before.replace("\r\n","\n").replace('\r','\n');
        }
        QString error;if(!RustTextEdits::plan(candidate.before,it.value(),candidate.edits,error))return reject(error);
        if(!oldName.isEmpty())for(const auto &edit:candidate.edits){auto original=candidate.before.mid(edit.start,edit.end-edit.start),expected=oldName;if(original.startsWith("r#"))original=original.mid(2);if(expected.startsWith("r#"))expected=expected.mid(2);
            if(original!=expected)return reject(tr("Il testo da rinominare non corrisponde alla proposta; nessun documento modificato."));}
        if(!RustTextEdits::applyChecked(candidate.before,candidate.edits,candidate.after,error))return reject(error);
        count+=candidate.edits.size();candidates.append(candidate);
    }
    if(preview){
        auto dialog=new QDialog(mWindow);const QPointer<QDialog> dialogGuard(dialog);dialog->setObjectName("rustWorkspaceEditPreview");dialog->setWindowTitle(tr("Anteprima modifiche Rust"));dialog->resize(800,500);auto layout=new QVBoxLayout(dialog);
        layout->addWidget(new QLabel(tr("%1 modifiche in %2 documenti. Il testo verrà aggiornato negli editor; i file saranno scritti solo con Salva/Salva tutto.").arg(count).arg(candidates.size()),dialog));
        auto split=new QSplitter(dialog);auto list=new QTreeWidget(split);list->setHeaderLabels({tr("File"),tr("Modifiche")});auto after=new QPlainTextEdit(split);after->setReadOnly(true);after->setLineWrapMode(QPlainTextEdit::NoWrap);layout->addWidget(split);
        for(int i=0;i<candidates.size();++i){const auto &candidate=candidates[i];auto item=new QTreeWidgetItem(list,{candidate.file,QString::number(candidate.edits.size())});item->setData(0,Qt::UserRole,i);}list->resizeColumnToContents(0);
        connect(list,&QTreeWidget::currentItemChanged,dialog,[candidates,after](QTreeWidgetItem *item){if(!item)return;const int row=item->data(0,Qt::UserRole).toInt();if(row>=0&&row<candidates.size())after->setPlainText(candidates[row].after);});list->setCurrentItem(list->topLevelItem(0));
        auto buttons=new QDialogButtonBox(QDialogButtonBox::Apply|QDialogButtonBox::Cancel,dialog);layout->addWidget(buttons);connect(buttons->button(QDialogButtonBox::Apply),&QPushButton::clicked,dialog,&QDialog::accept);connect(buttons,&QDialogButtonBox::rejected,dialog,&QDialog::reject);
        const int result=dialog->exec();if(dialogGuard)dialogGuard->deleteLater();
        if(!self||!sourceGuard||!dialogGuard||result!=QDialog::Accepted)return false;
    }
    // Open and validate every target before changing any buffer. Saving remains
    // explicit and reuses the inherited atomic-save and recovery machinery.
    for(auto &candidate:candidates){
        if(!candidate.editor)candidate.editor=mOpen(candidate.file);
        if(!self||!sourceGuard||!mManager)return false;
        if(!candidate.editor||candidate.editor->removing()||candidate.editor->readOnly()||mManager->getOpenedEditor(candidate.file)!=candidate.editor||path(candidate.editor->filename())!=candidate.file||text(candidate.editor)!=candidate.before)return reject(tr("Un documento è cambiato o non si apre; nessuna modifica applicata."));
    }
    // Opening the last file can alter an earlier target. Revalidate the entire
    // set after all open/focus callbacks, before starting any editing block.
    for(const auto &candidate:candidates)if(!candidate.editor||candidate.editor->removing()||candidate.editor->readOnly()||mManager->getOpenedEditor(candidate.file)!=candidate.editor||path(candidate.editor->filename())!=candidate.file||text(candidate.editor)!=candidate.before)return reject(tr("Un documento è cambiato durante l'apertura; nessuna modifica applicata."));
    QVector<QPointer<Editor>> editing;editing.reserve(candidates.size());
    QVector<int> written;written.reserve(candidates.size());
    const auto cleanup=finally([&editing]{while(!editing.isEmpty()){auto editor=editing.takeLast();if(editor)editor->endEditing();}});
    for(const auto &candidate:candidates){
        const auto editor=candidate.editor;
        if(!editor||editor->removing())return false;
        editor->beginEditing();editing.append(editor);
    }
    const auto matches=[&](const Candidate &candidate,const QString &expected){
        auto editor=candidate.editor;
        return self&&mManager&&editor&&!editor->removing()&&!editor->readOnly()
            &&mManager->getOpenedEditor(candidate.file)==editor&&path(editor->filename())==candidate.file&&text(editor)==expected;
    };
    bool complete=true;
    for(int i=0;i<candidates.size();++i){
        const auto &candidate=candidates[i];auto editor=candidate.editor;
        if(!matches(candidate,candidate.before)){complete=false;break;}
        if(candidate.before==candidate.after)continue;
        editor->setCaretAndSelection({0,0},{0,0},editor->fileEnd());
        if(!matches(candidate,candidate.before)){complete=false;break;}
        editor->setSelText(candidate.after);
        written.append(i);
        if(!matches(candidate,candidate.after)){complete=false;break;}
    }
    if(complete)for(const auto &candidate:candidates)if(!matches(candidate,candidate.after)){complete=false;break;}
    if(!complete){
        // Revert only our own exact result; preserve independent user/callback edits.
        bool restored=true;
        while(!written.isEmpty()){
            const auto &candidate=candidates[written.takeLast()];const auto editor=candidate.editor;
            if(!editor||editor->removing()||editor->readOnly()||path(editor->filename())!=candidate.file||text(editor)!=candidate.after){restored=false;continue;}
            editor->setCaretAndSelection({0,0},{0,0},editor->fileEnd());
            if(!editor||editor->removing()||editor->readOnly()||text(editor)!=candidate.after){restored=false;continue;}
            editor->setSelText(candidate.before);
            if(!editor||text(editor)!=candidate.before)restored=false;
        }
        if(self)emit status(restored?tr("Operazione interrotta. Le modifiche già applicate sono state ripristinate."):
            tr("Operazione interrotta. Alcuni documenti sono cambiati durante il ripristino: controllare i buffer aperti."));
        return false;
    }
    // All buffers now hold the intended text. Dispatch notifications only after commit.
    while(!editing.isEmpty()){const auto editor=editing.takeLast();if(editor)editor->endEditing();if(!self)return false;}
    emit editsApplied(candidates.size(),count);if(!self)return true;
    emit status(tr("Modifiche applicate negli editor. Usa Salva tutto per scriverle su disco."));return true;
}
