// Copyright (C) 2026 Raffaele Mele
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QDebug>
#include <QElapsedTimer>
#include <QProcess>

namespace RustTest {
// A cold build may initialize the linker and scan the Rust standard library.
constexpr int coldCommandMs = 180000;

inline bool compileFixture(const QString &compiler, const QStringList &arguments){
    QElapsedTimer elapsed;
    elapsed.start();
    QProcess process;
    process.setProcessChannelMode(QProcess::MergedChannels);
    qInfo().noquote()<<"fixture compiler start"<<compiler<<arguments;
    process.start(compiler,arguments);
    const bool finished=process.waitForFinished(coldCommandMs);
    const auto error=process.errorString();
    if(!finished && process.state()!=QProcess::NotRunning){
        process.kill();
        process.waitForFinished(10000);
    }
    const auto output=process.readAll().right(4096);
    qInfo().noquote()<<"fixture compiler end, ms"<<elapsed.elapsed()<<"exit"<<process.exitCode()
                     <<(finished ? QString{} : error)<<QString::fromUtf8(output);
    return finished && process.exitStatus()==QProcess::NormalExit && process.exitCode()==0;
}
}
