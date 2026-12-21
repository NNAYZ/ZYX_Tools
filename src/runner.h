#pragma once

#include <windows.h>

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class Task {
public:
    using LineHandler = std::function<void(std::wstring const&)>;
    using DoneHandler = std::function<void(int pExitCode, bool pCancelled)>;

    Task() = default;
    Task(Task const&) = delete;
    Task& operator=(Task const&) = delete;
    ~Task();

    bool start(std::wstring const& pExe, std::vector<std::wstring> const& pArgs,
               LineHandler pOnLine, DoneHandler pOnDone);
    void cancel();
    bool running() const { return m_active; }

protected:
    void readLoop(HANDLE pPipe, HANDLE pProcess, LineHandler pOnLine, DoneHandler pOnDone);

    std::thread m_worker;
    std::atomic<bool> m_active{false};
    std::atomic<bool> m_cancelled{false};
    std::mutex m_lock;
    HANDLE m_job = nullptr;
};
