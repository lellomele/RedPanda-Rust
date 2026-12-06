#include "sessionrecovery.h"
#include "sessionstore.h"
#include "mainwindow.h"
#include "editormanager.h"
#include "editor.h"
#include <qsynedit/document.h>
#include "settings.h"
#include <QtConcurrent/QtConcurrentRun>
#include <QDir>
#include <QUuid>
#include <QMessageBox>
#include <QStatusBar>

SessionRecovery::SessionRecovery(MainWindow *window) : QObject(window), mWindow(window) {
    mDirectory = QDir(pSettings->dirs().config()).filePath("recovery");
    if (QDir().mkpath(mDirectory)) {
        mRunName = "run-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
        mPath = QDir(mDirectory).filePath(mRunName);
        mLock = std::make_unique<QLockFile>(mPath + ".lock");
        mLock->setStaleLockTime(0);
        if (!mLock->tryLock() || !QDir().mkpath(mPath)) mPath.clear();
    }
    if (mPath.isEmpty()) {
        qWarning() << "Recovery storage unavailable:" << mDirectory;
        mWindow->statusBar()->showMessage(tr("Recovery backups are unavailable: %1").arg(mDirectory), 15000);
    }
    connect(&mWriter, &QFutureWatcher<WriteResult>::finished, this, [this] {
        const auto result = mWriter.result();
        mWriterPending = false;
        for (auto it = result.written.cbegin(); it != result.written.cend(); ++it) {
            const auto &entry = mScheduledDocuments.value(it.key());
            if (entry && mDocumentIds.value(entry) == it.key() && mTextCache.contains(entry)
                    && mTextCache.value(entry) == it.value().text)
                mBackedUp.insert(entry, it.value());
        }
        mScheduledDocuments.clear();
        if (result.errors.isEmpty()) {
            mLastError.clear();
            mLastState = mScheduledState;
            for (const auto &path : mScheduledSources) {
                if (!QFile::exists(path) || QFile::remove(path)) {
                    mConsumed.removeAll(path);
                    mSourceLocks.remove(path);
                }
            }
        } else {
            const QString error = result.errors.join('\n');
            if (error != mLastError) {
                mLastError = error;
                qWarning() << "Recovery snapshot incomplete:" << error;
                mWindow->statusBar()->showMessage(tr("Some recovery backups could not be saved: %1").arg(error), 15000);
            }
        }
        mScheduledSources.clear();
    });
    mElapsed.start(); mTimer.setInterval(1000);
    connect(&mTimer, &QTimer::timeout, this, [this] {
        // Persist saved-file paths and working folder independently of the
        // optional, less frequent backup of modified document contents.
        mWindow->saveLastOpens(false);
        if (pSettings->environment().recoveryEnabled() && mElapsed.elapsed() >= pSettings->environment().recoveryInterval() * 1000)
            checkpoint();
    });
    mTimer.start();
}
SessionRecovery::~SessionRecovery() { mStopping = true; mTimer.stop(); mWriter.waitForFinished(); }
void SessionRecovery::checkpoint() {
    if (mStopping || mRestoring || mPath.isEmpty() || mWriterPending || !pSettings->environment().recoveryEnabled()) return;
    mElapsed.restart();
    struct Pending { QString id; RecoveryDocument document; };
    qsizetype documentLimit = SessionStore::MaxDocumentUnits;
#ifdef REDPANDA_UI_CHECKS
    const auto testLimit = property("testRecoveryDocumentLimit").toInt();
    if (testLimit > 0) documentLimit = qMin(documentLimit, qsizetype(testLimit));
#endif
    QList<Pending> documents;
    QSet<QString> active;
    QStringList rejected;
    QString state = QString::number(mRevision);
    auto *manager = mWindow->editorManager();
    for (int i = 0; i < manager->pageCount(); ++i) {
        auto *editor = (*manager)[i];
        if (!editor) continue;
        if (!mObserved.contains(editor)) {
            mObserved.insert(editor);
            connect(editor->document().get(), &QSynedit::Document::changed, this, [this, guard=QPointer<Editor>(editor)] {
                if (!guard) return;
                mTextCache.remove(guard);
                mBackedUp.remove(guard);
                ++mRevision;
            });
            connect(editor, &QObject::destroyed, this, [this, editor] {
                mTextCache.remove(editor); mObserved.remove(editor); mDocumentIds.remove(editor); mBackedUp.remove(editor); ++mRevision;
            });
        }
        if (!editor->modified()) { mTextCache.remove(editor); mBackedUp.remove(editor); continue; }
        if (!mDocumentIds.contains(editor))
            mDocumentIds.insert(editor, QUuid::createUuid().toString(QUuid::WithoutBraces) + ".json");
        const auto id = mDocumentIds.value(editor);
        active.insert(id);
        const auto caret = editor->caretXY();
        state += QString("|%1|%2|%3|%4").arg(id, editor->filename()).arg(caret.line).arg(caret.ch);
        if (!mTextCache.contains(editor)) {
            qint64 units = qint64(qMax(0, editor->lineCount() - 1)) * editor->lineBreak().size();
            for (int line = 0; line < editor->lineCount() && units <= documentLimit; ++line)
                units += editor->lineText(line).size();
            if (units > documentLimit) {
                rejected.append(editor->filename() + tr(": exceeds the recovery size limit"));
                continue;
            }
            mTextCache.insert(editor, editor->text());
        }
        const auto previous = mBackedUp.constFind(editor);
        if (previous != mBackedUp.cend() && previous->filename == editor->filename()
            && previous->line == caret.line && previous->column == caret.ch) continue;
        documents.append({id, {editor->filename(), mTextCache.value(editor), caret.line, caret.ch}});
        mScheduledDocuments.insert(id, editor);
    }
    if (state == mLastState && mConsumed.isEmpty()) return;
    mScheduledState = state;
    mScheduledSources = mConsumed;
    mWriterPending = true;
    const QDir directory(mPath);
    mWriter.setFuture(QtConcurrent::run([documents, active, rejected, directory] {
        WriteResult result;
        result.errors = rejected;
        for (const auto &item : documents) {
            QString error;
            if (!SessionStore::write(directory.filePath(item.id), {item.document}, error))
                result.errors.append(item.document.filename + ": " + error);
            else result.written.insert(item.id, item.document);
        }
        for (const auto &name : directory.entryList({"*.json"}, QDir::Files)) {
            if (!active.contains(name) && !QFile::remove(directory.filePath(name)))
                result.errors.append(directory.filePath(name));
        }
        return result;
    }));
}
void SessionRecovery::restorePreviousSessions() {
    if (mRestoring || mDirectory.isEmpty() || !QDir(mDirectory).exists()) return;
    mRestoring = true;
    QDir dir(mDirectory);
    QStringList sources;
    std::vector<std::unique_ptr<QLockFile>> runLocks;
    for (const auto &name : dir.entryList({"*.json"}, QDir::Files, QDir::Time))
        sources.append(dir.filePath(name)); // legacy aggregate snapshot
    for (const auto &run : dir.entryList({"run-*"}, QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
        const QDir previous(dir.filePath(run));
        if (previous.path() == mPath) continue;
        auto lock = std::make_unique<QLockFile>(previous.path() + ".lock");
        lock->setStaleLockTime(0);
        if (!lock->tryLock()) continue;
        const auto entries = previous.entryList({"*.json"}, QDir::Files | QDir::NoSymLinks);
        if (entries.isEmpty()) { dir.rmdir(run); continue; }
        for (const auto &name : entries) sources.append(previous.filePath(name));
        runLocks.push_back(std::move(lock));
    }
    for (const auto &path : sources) {
        if (mConsumed.contains(path)) continue;
        auto lock = std::make_shared<QLockFile>(path + ".lock");
        lock->setStaleLockTime(0);
        if (!lock->tryLock()) continue;
        QList<RecoveryDocument> documents; QString error;
        if (!SessionStore::read(path, documents, error)) { qWarning() << "Invalid recovery snapshot retained:" << path << error; continue; }
        if (documents.isEmpty()) { QFile::remove(path); continue; }
        const auto choice = QMessageBox::question(mWindow, tr("Recover unsaved documents"),
            tr("%1 unsaved document(s) were found from a previous session. Recover them as new documents? Original files will not be overwritten.").arg(documents.size()),
            QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, QMessageBox::Yes);
        if (choice == QMessageBox::Cancel) continue;
        if (choice == QMessageBox::No) { QFile::remove(path); continue; }
        bool complete = true;
        for (const auto &document : documents) {
            try {
                const QString name = QString("recovered-%1-%2").arg(QUuid::createUuid().toString(QUuid::WithoutBraces).left(8), QFileInfo(document.filename).fileName());
                auto *editor = mWindow->editorManager()->newEditor(name, ENCODING_UTF8, FileType::None, document.filename, false, true);
                if (!editor) { complete = false; break; }
                // setContent(QString) discards a final empty line. Recovery
                // must preserve every line of the stored buffer instead.
                editor->setContentPreservingEndings(document.text);editor->setModified(true);
                editor->setCaretXY({document.column, document.line});
                mWindow->editorManager()->activeEditor(editor,true);
            } catch (const BaseError &error) { complete = false; QMessageBox::warning(mWindow, tr("Recovery error"), error.reason()); break; }
        }
        if (complete) {
            mConsumed.append(path);
            mSourceLocks.insert(path, std::move(lock));
        }
    }
    // Old snapshots are deleted only after a new snapshot has been committed successfully.
    mRestoring = false;
    if (!mConsumed.isEmpty()) checkpoint();
}
void SessionRecovery::finishCleanly() {
    mStopping = true;
    mTimer.stop();
    mWriter.waitForFinished();
    // A platform quit may bypass the normal document-close sequence. Keep
    // every existing backup whenever a dirty editor is still present.
    auto *manager = mWindow->editorManager();
    for (int i = 0; i < manager->pageCount(); ++i) {
        const auto *editor = (*manager)[i];
        if (editor && editor->modified()) return;
    }
    for (const auto &path : mConsumed) QFile::remove(path);
    mSourceLocks.clear();
    if (!mPath.isEmpty()) {
        QDir directory(mPath);
        for (const auto &name : directory.entryList({"*.json"}, QDir::Files))
            QFile::remove(directory.filePath(name));
        QDir(mDirectory).rmdir(mRunName);
    }
}
