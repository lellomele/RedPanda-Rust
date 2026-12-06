#ifndef SESSIONRECOVERY_H
#define SESSIONRECOVERY_H
#include <QObject>
#include <QTimer>
#include <QFutureWatcher>
#include <QElapsedTimer>
#include <QLockFile>
#include <memory>
#include <QHash>
#include <QSet>
#include <QPointer>
#include "sessionstore.h"
class Editor;
class MainWindow;
class SessionRecovery : public QObject {
    Q_OBJECT
public:
    explicit SessionRecovery(MainWindow *window);
    ~SessionRecovery();
    void restorePreviousSessions();
    void checkpoint();
    void finishCleanly();
private:
    MainWindow *mWindow;
    QString mDirectory;
    QString mRunName;
    QString mPath;
    std::unique_ptr<QLockFile> mLock;
    QTimer mTimer;
    QElapsedTimer mElapsed;
    struct WriteResult {
        QStringList errors;
        QHash<QString, RecoveryDocument> written;
    };
    QFutureWatcher<WriteResult> mWriter;
    bool mWriterPending = false;
    bool mRestoring = false;
    QStringList mScheduledSources;
    QHash<QString, std::shared_ptr<QLockFile>> mSourceLocks;
    QHash<QString, QPointer<Editor>> mScheduledDocuments;
    QHash<Editor *, RecoveryDocument> mBackedUp;
    QHash<Editor *, QString> mDocumentIds;
    QStringList mConsumed;
    QString mLastError;
    QHash<Editor *, QString> mTextCache;
    QSet<Editor *> mObserved;
    quint64 mRevision = 0;
    QString mLastState;
    QString mScheduledState;
    bool mStopping = false;
};
#endif
