// Copyright (C) 2026 Raffaele Mele
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "rustworkspace.h"
#include <QDebug>
#include <QElapsedTimer>

// Keep diagnostics bounded even when the test intentionally emits 16 MiB.
class RustWorkspaceTrace final : public QObject {
public:
    explicit RustWorkspaceTrace(RustWorkspace &workspace){
        connect(&workspace,&RustWorkspace::output,this,[this,&workspace](const QString &text){
            if(!mElapsed.isValid()){
                mElapsed.start();
                mCommand=workspace.command();
                mOutput.clear();
                qInfo().noquote()<<"workspace start"<<mCommand<<text.trimmed().left(1024);
            }
            mOutput=(mOutput+text.right(2048)).right(2048);
        });
        connect(&workspace,&RustWorkspace::finished,this,[this](int code,bool cancelled){
            qInfo().noquote()<<"workspace end"<<mCommand<<"ms"<<(mElapsed.isValid()?mElapsed.elapsed():0)
                             <<"exit"<<code<<"cancelled"<<cancelled;
            if(code || cancelled) qInfo().noquote()<<mOutput;
            mElapsed.invalidate();
        });
    }
    ~RustWorkspaceTrace() override {
        if(mElapsed.isValid())
            qWarning().noquote()<<"workspace unfinished"<<mCommand<<"ms"<<mElapsed.elapsed()<<mOutput;
    }
private:
    QElapsedTimer mElapsed;
    QString mCommand,mOutput;
};
