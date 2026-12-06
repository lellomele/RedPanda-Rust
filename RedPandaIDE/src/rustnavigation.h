// Copyright © 2026 Ing. prof. Raffaele Mele (lellomele@gmail.com)
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef REDPANDA_RUSTNAVIGATION_H
#define REDPANDA_RUSTNAVIGATION_H
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QElapsedTimer>
#include <QHash>
#include <QSet>
#include <QJsonValue>
#include <QJsonObject>
#include <QJsonArray>
#include <functional>
#include "rusttextedits.h"
#include "rustoutlinemodel.h"
class Editor;class EditorManager;class RustLspClient;class RustOutlineCache;class QTreeView;class QWidget;
class RustNavigation final:public QObject{
    Q_OBJECT
public:
    RustNavigation(EditorManager *manager,RustLspClient *client,QTreeView *outline,QWidget *window,
        const QString &cacheDirectory,const std::function<Editor *(const QString &)> &openFile);
    void attachEditors();
    void references();
    void rename();
    bool renameTo(const QString &name);
    void searchSymbols();
    void macroExpansion();
    void codeActions();
    bool applyEdits(const QJsonObject &workspaceEdit,Editor *source,const QHash<QString,QString> &snapshot,bool preview,const QString &oldName={});
    void setOutlineOptions(bool name,bool type,bool traits);
    void setOutlineStyler(RustOutlineModel::Styler styler);
    void activateOutline(const QModelIndex &index);
    RustOutlineModel *outlineModel() const {return mOutlineModel;}
signals:
    void savedOutlineVisible(bool visible);
    void status(const QString &text);
    void referencesReady(const QJsonArray &locations);
    void generatedText(const QString &title,const QString &text);
    void editsApplied(int documents,int edits);
private:
    struct Pending {
        QString method,text,oldName;QPointer<Editor> editor;QHash<QString,QString> snapshot;
        QJsonObject arguments;int line=-1,character=-1;quint64 action=0;bool retryAfterIndexing=false;
        QString outlineConfiguration;
    };
    Editor *active()const;
    bool synchronizeEditor(Editor *editor);
    bool synchronizeWorkspace(QHash<QString,QString> *snapshot);
    void rememberOutlineView();
    void restoreOutlineView();
    bool cancelRequests(Editor *editor);
    bool request(const QString &method,const QJsonObject &extra={},bool workspaceEdit=false,bool canRetry=true);
    void resumeSemanticAction();
    void receive(int id,const QString &method,const QString &path,int version,const QJsonValue &value);
    void refreshOutline();
    void scheduleOutlineRefresh();
    void retryOutline();
    void restoreSavedOutline();
    void setSavedOutlineVisible(bool visible);
    void editorIdentityChanged();
    QPointer<EditorManager> mManager;
    QPointer<RustLspClient> mClient;
    QPointer<QWidget> mWindow;
    QPointer<QTreeView> mOutline;
    QPointer<RustOutlineModel> mOutlineModel;
    std::function<Editor *(const QString &)> mOpen;
    QTimer mRefresh;
    RustOutlineCache *mOutlineCache;
    QTimer mRestoreOutline;
    QPointer<Editor> mRestoreEditor;
    QString mRestoreFile;
    quint64 mRestoreTicket=0;
    bool mShowingSaved=false;
    QTimer mSemanticDeadline;
    QElapsedTimer mSemanticAge;
    int mSemanticDelay=1000;
    Pending mDeferredAction;
    quint64 mAction=0;
    QHash<int,Pending> mPending;
    struct ViewState { QSet<QString> expanded; QString selected; };
    QHash<QString,ViewState> mOutlineViews;
    bool mApplyingEdits=false;
    int mOutlineRetries=0;
};
#endif
