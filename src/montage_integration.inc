    void showMontage()
    {
        if (!montage) {
            montage = new MontageDialog(this);
            connect(montage, &MontageDialog::openRequested, this, [this](const QString& path) {
                EditProject result;
                QString error;
                if (!EditProject::load(path, result, error))
                    QMessageBox::warning(this, "Montage Replicator", error);
                else if (confirmDiscard()) open(std::move(result), path);
            });
            connect(montage, &MontageDialog::characterRequested, this, [this] {
                if (auto* action = menuBar()->findChild<QAction*>("motionStudioWorkspace")) action->trigger();
            });
            const auto flag = [this](const QString& name, bool enabled) {
                if (montageJob.isEmpty()) return;
                QFile file(QDir(montageJob).filePath(name));
                if (enabled) file.open(QIODevice::WriteOnly);
                else file.remove();
            };
            connect(montage, &MontageDialog::pauseRequested, this, [flag](bool paused) { flag("pause", paused); });
            connect(montage, &MontageDialog::cancelRequested, this, [flag] { flag("cancel", true); });
            connect(montage, &MontageDialog::runRequested, this, &Studio::runMontage);
        }
        montage->show();
        montage->raise();
    }

    void runMontage(QJsonObject request)
    {
        runStudioWorker(montage, montageJob, "Montage", request,
                        {"montage.py", "dna_vision.py", "dna_signals.py", "dna_project.py"});
    }

    FightStudio* fightStudio = nullptr;

    void showFightStudio()
    {
        if (!fightStudio) {
            fightStudio=new FightStudio(this);
            connect(fightStudio,&FightStudio::sendToTimeline,this,[this](const QString& path,qint64 length,int fps,QJsonArray beats) {
                QString reason;
                if (!placeStudioRender(path,length,fps,beats,reason)) {
                    fightStudio->timelineError(reason);
                    return;
                }
                fightStudio->placed();
                if (isVisible()) { raise(); activateWindow(); }
            });
        }
        fightStudio->show();
        fightStudio->raise();
        fightStudio->activateWindow();
    }

    MmdDialog* mmd = nullptr;
    QString mmdJob;

    void showMmdStudio()
    {
        if (!mmd) {
            mmd = new MmdDialog(this);
            connect(mmd, &MmdDialog::fightRequested, this, &Studio::showFightStudio);
            connect(mmd, &MmdDialog::runRequested, this, [this](QJsonObject request) {
                request["blender"] = MotionStudio::blenderPath();
                request["runtime"] = MotionStudio::runtime();
                request["solo"] = true;
                runStudioWorker(mmd, mmdJob, "MMD Studio", request,
                                {"mmd_job.py", "mmd_motion.py", "mmd_scene.py", "mmd_review.py", "capture.py", "vision.py"});
            });
            connect(mmd, &MmdDialog::cancelRequested, this, [this] {
                if (mmdJob.isEmpty()) return;
                QFile flag(QDir(mmdJob).filePath("cancel"));
                flag.open(QIODevice::WriteOnly);
            });
            connect(mmd, &MmdDialog::qualityRequested, this, [this](const QString& file) {
                if (qualityLab && qualityLab->busy()) {
                    QMessageBox::information(mmd, "Quality Lab", "Wait for the current export to finish.");
                    return;
                }
                openQualityLab();
                qualityLab->loadSource(file);
            });
            connect(mmd, &MmdDialog::importRequested, this, [this](const QString& file) {
                addMotionRender(file, mmd->property("renderMs").toLongLong());
                mmd->hide();
            });
        }
        mmd->show();
        mmd->raise();
        mmd->activateWindow();
    }

    template<class Dialog>
    void runStudioWorker(Dialog* dialog, QString& jobDirectory, const QString& workspaceName,
                         QJsonObject request, const QStringList& scripts)
    {
        if (!jobDirectory.isEmpty()) return;
        const auto python = QDir(MotionStudio::runtime()).filePath("python/Scripts/python.exe");
        if (!QFileInfo(python).isFile()) {
            dialog->completed(false, "Install the local runtime from 3D Studio first.");
            return;
        }
        QDir job(QDir(cazyProjectsDirectory()).filePath(workspaceName + "/" + QUuid::createUuid().toString(QUuid::WithoutBraces)));
        if (!QDir().mkpath(job.path())) {
            dialog->completed(false, "Could not create the project folder.");
            return;
        }
        for (const auto& name : scripts) {
            if (!QFile::copy(":/motion-studio/" + name, job.filePath(name))) {
                dialog->completed(false, "Could not prepare the worker.");
                return;
            }
        }
        request["app"] = QCoreApplication::applicationFilePath();
        request["ffmpeg"] = VideoExport::ffmpegExecutable();
        QFile input(job.filePath("request.json"));
        const auto bytes = QJsonDocument(request).toJson();
        if (!input.open(QIODevice::WriteOnly) || input.write(bytes) != bytes.size() || !input.flush()) {
            dialog->completed(false, "Could not save the request.");
            return;
        }
        input.close();
        jobDirectory = job.path();
        auto* worker = new QProcess(dialog);
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert("PYTHONUTF8", "1");
        worker->setProcessEnvironment(environment);
        const auto read = [dialog, worker] {
            while (worker->canReadLine()) {
                const auto event = QJsonDocument::fromJson(worker->readLine()).object();
                if (event.contains("durationMs") && event.contains("video"))
                    dialog->setProperty("renderMs", event.value("durationMs").toInteger());
                if (!event.isEmpty()) dialog->progress(event);
            }
        };
        connect(worker, &QProcess::readyReadStandardOutput, this, read);
        auto errors = std::make_shared<QByteArray>();
        connect(worker, &QProcess::readyReadStandardError, this, [worker, errors] {
            *errors = (*errors + worker->readAllStandardError()).right(4096);
        });
        connect(worker, &QProcess::finished, this, [dialog, worker, read, errors, &jobDirectory](int code, QProcess::ExitStatus status) {
            read();
            jobDirectory.clear();
            const bool ok = code == 0 && status == QProcess::NormalExit;
            const auto details = QString::fromUtf8(*errors + worker->readAllStandardError()).trimmed();
            dialog->completed(ok, ok ? QString("Finished") :
                                         (details.isEmpty() ? QString("Worker stopped") : details));
            worker->deleteLater();
        });
        connect(worker, &QProcess::errorOccurred, this, [dialog, worker, &jobDirectory](QProcess::ProcessError error) {
            if (error != QProcess::FailedToStart) return;
            jobDirectory.clear();
            dialog->completed(false, worker->errorString());
            worker->deleteLater();
        });
        connect(qApp, &QCoreApplication::aboutToQuit, worker, [worker, job] {
            if (worker->state() == QProcess::NotRunning) return;
            QFile flag(job.filePath("cancel"));
            if (flag.open(QIODevice::WriteOnly)) flag.close();
            worker->waitForFinished(1500);
        });
        worker->start(python, {"-B", "-u", job.filePath(scripts.first()), input.fileName()});
    }

    MontageDialog* montage = nullptr;
    QString montageJob;
