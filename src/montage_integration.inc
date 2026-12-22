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
        if (!montageJob.isEmpty()) return;
        const auto python = QDir(MotionStudio::runtime()).filePath("python/Scripts/python.exe");
        if (!QFileInfo(python).isFile()) {
            montage->completed(false, "Install the local runtime from 3D Studio first.");
            return;
        }
        QDir job(QDir(cazyProjectsDirectory()).filePath("Montage/" + QUuid::createUuid().toString(QUuid::WithoutBraces)));
        if (!QDir().mkpath(job.path())) {
            montage->completed(false, "Could not create the montage project folder.");
            return;
        }
        for (const QString& name : {QString("montage.py"), QString("dna_vision.py"),
                                    QString("dna_signals.py"), QString("dna_project.py")}) {
            if (!QFile::copy(":/motion-studio/" + name, job.filePath(name))) {
                montage->completed(false, "Could not prepare the montage worker.");
                return;
            }
        }
        request["app"] = QCoreApplication::applicationFilePath();
        request["ffmpeg"] = VideoExport::ffmpegExecutable();
        QFile input(job.filePath("request.json"));
        const auto bytes = QJsonDocument(request).toJson();
        if (!input.open(QIODevice::WriteOnly) || input.write(bytes) != bytes.size() || !input.flush()) {
            montage->completed(false, "Could not save the montage request.");
            return;
        }
        input.close();
        montageJob = job.path();
        auto* worker = new QProcess(montage);
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert("PYTHONUTF8", "1");
        worker->setProcessEnvironment(environment);
        const auto read = [this, worker] {
            while (worker->canReadLine()) {
                const auto event = QJsonDocument::fromJson(worker->readLine()).object();
                if (!event.isEmpty()) montage->progress(event);
            }
        };
        connect(worker, &QProcess::readyReadStandardOutput, this, read);
        auto errors = std::make_shared<QByteArray>();
        connect(worker, &QProcess::readyReadStandardError, this, [worker, errors] {
            *errors = (*errors + worker->readAllStandardError()).right(4096);
        });
        connect(worker, &QProcess::finished, this, [this, worker, read, errors](int code, QProcess::ExitStatus status) {
            read();
            montageJob.clear();
            const bool ok = code == 0 && status == QProcess::NormalExit;
            const auto details = QString::fromUtf8(*errors + worker->readAllStandardError()).trimmed();
            montage->completed(ok, ok ? QString("Montage job finished") :
                                         (details.isEmpty() ? QString("Montage worker stopped") : details));
            worker->deleteLater();
        });
        connect(worker, &QProcess::errorOccurred, this, [this, worker](QProcess::ProcessError error) {
            if (error != QProcess::FailedToStart) return;
            montageJob.clear();
            montage->completed(false, worker->errorString());
            worker->deleteLater();
        });
        worker->start(python, {"-B", "-u", job.filePath("montage.py"), input.fileName()});
    }

    MontageDialog* montage = nullptr;
    QString montageJob;
