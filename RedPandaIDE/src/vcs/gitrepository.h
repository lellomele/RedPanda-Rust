#ifndef GITREPOSITORY_H
#define GITREPOSITORY_H

#include <QFileInfo>
#include <QFutureWatcher>
#include <QObject>
#include <QSet>
#include <memory>
#include "gitutils.h"

struct GitFolderStatus {
    QString root, branch;
    QSet<QString> files, changed, staged, conflicts;
};
class GitManager;
class GitRepository : public QObject
{
    Q_OBJECT
public:
    explicit GitRepository(const QString& folder, QObject *parent = nullptr);
    ~GitRepository();

    QString folder() const;

    bool createRepository(QString &output);
    bool hasRepository(QString& currentBranch);

    bool isFileInRepository(const QFileInfo& fileInfo) {
        return isFileInRepository(fileInfo.absoluteFilePath());
    }
    bool isFileInRepository(const QString& filePath) {
        return snapshot()->files.contains(filePath);
    }
    bool isFileStaged(const QFileInfo& fileInfo) {
        return isFileStaged(fileInfo.absoluteFilePath());
    }
    bool isFileStaged(const QString& filePath) {
        return snapshot()->staged.contains(filePath);
    }
    bool hasStagedFiles() {
        return !snapshot()->staged.isEmpty();
    }
    bool isFileChanged(const QFileInfo& fileInfo) {
        return isFileChanged(fileInfo.absoluteFilePath());
    }
    bool isFileChanged(const QString& filePath) {
        return snapshot()->changed.contains(filePath);
    }
    bool hasChangedFiles() {
        return !snapshot()->changed.isEmpty();
    }
    bool isFileConflicting(const QFileInfo& fileInfo) {
        return isFileConflicting(fileInfo.absoluteFilePath());
    }
    bool isFileConflicting(const QString& filePath) {
        return snapshot()->conflicts.contains(filePath);
    }
    bool hasConflicts(){
        return !snapshot()->conflicts.isEmpty();
    }

    bool add(const QString& path, QString& output);
    bool remove(const QString& path, QString& output);
    bool rename(const QString& oldName, const QString& newName, QString& output);
    bool restore(const QString& path, QString& output);
    QSet<QString> listFiles(bool refresh);

    bool clone(const QString& url, QString& output);
    bool commit(const QString& message, QString& output, bool autoStage=true);
    bool revert(QString& output);


    void setFolder(const QString &newFolder);
    void update();

    QString realFolder() const;

signals:
    void statusUpdated();
private:
    std::shared_ptr<const GitFolderStatus> snapshot() const { return std::atomic_load(&mStatus); }
    void publish(GitFolderStatus status);
    void startQuery();
    QString mFolder;
    GitManager *mManager;
    std::shared_ptr<const GitFolderStatus> mStatus = std::make_shared<GitFolderStatus>();
    QFutureWatcher<GitFolderStatus> mWatcher;
    quint64 mGeneration = 0, mStartedGeneration = 0;
    bool mQueryActive = false;
};

#endif // GITREPOSITORY_H
