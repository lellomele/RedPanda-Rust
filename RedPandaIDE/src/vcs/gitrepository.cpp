#include "gitrepository.h"
#include "gitmanager.h"

#include <QDir>
#include <QtConcurrent>
#include "../settings.h"

GitRepository::GitRepository(const QString& folder, QObject *parent)
    : QObject{parent}
{
    mManager = new GitManager();
    connect(&mWatcher, &QFutureWatcher<GitFolderStatus>::finished, this, [this] {
        mQueryActive = false;
        if (mGeneration == mStartedGeneration) {
            publish(mWatcher.result());
            emit statusUpdated();
        } else {
            startQuery();
        }
    });
    setFolder(folder);
}

GitRepository::~GitRepository()
{
    delete mManager;
}

QString GitRepository::folder() const
{
    const auto status = snapshot();
    return status->root.isEmpty() ? mFolder : status->root;
}

bool GitRepository::createRepository(QString &output)
{
    return mManager->createRepository(mFolder, output);
}

bool GitRepository::hasRepository(QString& currentBranch)
{
    const auto status = snapshot();
    currentBranch = status->branch;
    return !status->root.isEmpty();
}

bool GitRepository::add(const QString &path, QString& output)
{
    return mManager->add(folder(),path, output);
}

bool GitRepository::remove(const QString &path, QString& output)
{
    return mManager->remove(folder(),path, output);
}

bool GitRepository::rename(const QString &oldName, const QString &newName, QString& output)
{
    return mManager->rename(folder(), oldName, newName,output);
}

bool GitRepository::restore(const QString &path, QString& output)
{
    return mManager->restore(folder(), path, output);
}

QSet<QString> GitRepository::listFiles(bool refresh)
{
    if (refresh)
        update();
    return snapshot()->files;
}

bool GitRepository::clone(const QString &url, QString& output)
{
    return mManager->clone(mFolder,url, output);
}

bool GitRepository::commit(const QString &message, QString& output, bool autoStage)
{
    return mManager->commit(mFolder, message, autoStage, output);
}

bool GitRepository::revert(QString& output)
{
    return mManager->revert(mFolder, output);
}

void GitRepository::setFolder(const QString &newFolder)
{
    if (mFolder != newFolder)
        publish({});
    mFolder = newFolder;
    update();
}

void GitRepository::publish(GitFolderStatus status)
{
    std::atomic_store(&mStatus, std::make_shared<const GitFolderStatus>(std::move(status)));
}

QString GitRepository::realFolder() const
{
    return snapshot()->root;
}

void GitRepository::update()
{
    ++mGeneration;
    if (!mQueryActive)
        startQuery();
}

void GitRepository::startQuery()
{
    if (mFolder.isEmpty() || !mManager->isValid()) {
        publish({});
        return;
    }
    const QString folder = mFolder, git = pSettings->vcs().gitPath();
    const QString appDir = pSettings->dirs().appDir(), helperDir = pSettings->dirs().appLibexecDir();
    if (git.isEmpty()) {
        publish({});
        return;
    }
    mStartedGeneration = mGeneration;
    mQueryActive = true;
    mWatcher.setFuture(QtConcurrent::run([folder, git, appDir, helperDir] {
        GitManager query(git, appDir, helperDir);
        GitFolderStatus status;
        const QString root = query.rootFolder(folder);
        if (root.isEmpty() || !query.hasRepository(root, status.branch))
            return status;
        status.root = root;
        const auto absolute = [&root](const QStringList &names) {
            QSet<QString> result;
            const QDir directory(root);
            for (const QString &name : names)
                result.insert(cleanPath(directory.absoluteFilePath(name)));
            return result;
        };
        status.files = absolute(query.listFiles(root));
        status.changed = absolute(query.listChangedFiles(root));
        status.staged = absolute(query.listStagedFiles(root));
        status.conflicts = absolute(query.listConflicts(root));
        return status;
    }));
}
