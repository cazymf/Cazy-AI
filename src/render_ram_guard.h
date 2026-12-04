#pragma once
#include <QSettings>
#include <QString>
#include <QtGlobal>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

// Physical system RAM threshold plus a best-effort Windows worker-tree
// commit limit. Neither can reserve memory against unrelated programs.
namespace CazyRam {
constexpr quint64 GiB = 1024ull * 1024 * 1024;
struct Usage { quint64 total = 0; quint64 used = 0; };
inline Usage usage() {
#ifdef Q_OS_WIN
    MEMORYSTATUSEX memory{};
    memory.dwLength = sizeof(memory);
    if (GlobalMemoryStatusEx(&memory))
        return {memory.ullTotalPhys, memory.ullTotalPhys - memory.ullAvailPhys};
#endif
    return {};
}
inline int defaultBudget() {
    const auto total = usage().total;
    return total ? qBound(1, int(double(total) / GiB * .85), 48) : 48;
}
inline int budgetGiB() {
    return qBound(1, QSettings().value("render/ramBudgetGiB", defaultBudget()).toInt(), 1024);
}
inline quint64 limitBytes() {
    const auto u = usage();
    const auto limit = quint64(budgetGiB()) * GiB;
    return u.total ? qMin(limit, u.total * 9 / 10) : limit;
}
inline QString pressure() {
    const auto u = usage();
    if (!u.total) return {};
    const auto limit = limitBytes();
    if (u.used < limit) return {};
    return QString("RAM protection: %1 GiB in use (limit %2 GiB). Render stopped. Free RAM or reduce processing settings.")
        .arg(double(u.used) / GiB, 0, 'f', 1).arg(double(limit) / GiB, 0, 'f', 1);
}
class WorkerJob {
public:
    WorkerJob() = default;
    WorkerJob(const WorkerJob&) = delete;
    WorkerJob& operator=(const WorkerJob&) = delete;
    ~WorkerJob() { close(); }
    void attach(qint64 pid) {
        close();
#ifdef Q_OS_WIN
        if (pid <= 0) return;
        const auto process = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, DWORD(pid));
        if (!process) return;
        const auto job = CreateJobObjectW(nullptr, nullptr);
        if (job) {
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
            info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_JOB_MEMORY;
            info.JobMemoryLimit = SIZE_T(limitBytes());
            if (SetInformationJobObject(job, JobObjectExtendedLimitInformation, &info, sizeof(info))
                && AssignProcessToJobObject(job, process)) handle = job;
            else CloseHandle(job);
        }
        CloseHandle(process);
#else
        Q_UNUSED(pid);
#endif
    }
    void close() {
#ifdef Q_OS_WIN
        if (handle) { CloseHandle(handle); handle = nullptr; }
#endif
    }
private:
#ifdef Q_OS_WIN
    HANDLE handle = nullptr;
#endif
};
}
