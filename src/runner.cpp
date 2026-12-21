#include "runner.h"

namespace {

std::wstring quoteArg(std::wstring const& pText) {
    std::wstring out = L"\"";
    size_t slashes = 0;

    for (wchar_t c : pText) {
        if (c == L'\\') {
            ++slashes;
            out += c;
        } else if (c == L'"') {
            out.append(slashes + 1, L'\\');
            out += L'"';
            slashes = 0;
        } else {
            slashes = 0;
            out += c;
        }
    }

    out.append(slashes, L'\\');
    out += L'"';

    return out;
}

std::wstring fromUtf8(std::string const& pText) {
    if (pText.empty()) return L"";

    int size = MultiByteToWideChar(CP_UTF8, 0, pText.data(), static_cast<int>(pText.size()), nullptr, 0);
    std::wstring out(size, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, pText.data(), static_cast<int>(pText.size()), out.data(), size);

    return out;
}

}

Task::~Task() {
    cancel();
    if (m_worker.joinable()) m_worker.join();
}

bool Task::start(std::wstring const& pExe, std::vector<std::wstring> const& pArgs,
                 LineHandler pOnLine, DoneHandler pOnDone) {
    if (m_active) return false;
    if (m_worker.joinable()) m_worker.join();

    std::wstring command = quoteArg(pExe);
    for (auto const& arg : pArgs) command += L" " + quoteArg(arg);

    SECURITY_ATTRIBUTES inherit{};
    inherit.nLength = sizeof(inherit);
    inherit.bInheritHandle = TRUE;

    HANDLE readEnd = nullptr;
    HANDLE writeEnd = nullptr;
    if (!CreatePipe(&readEnd, &writeEnd, &inherit, 0)) return false;
    SetHandleInformation(readEnd, HANDLE_FLAG_INHERIT, 0);

    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit,
                             OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = nul;
    startup.hStdOutput = writeEnd;
    startup.hStdError = writeEnd;

    PROCESS_INFORMATION process{};
    BOOL started = CreateProcessW(pExe.c_str(), command.data(), nullptr, nullptr, TRUE,
                                  CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, nullptr,
                                  &startup, &process);

    CloseHandle(writeEnd);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);

    if (!started) {
        CloseHandle(readEnd);
        return false;
    }

    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits));
        AssignProcessToJobObject(job, process.hProcess);
    }

    {
        std::lock_guard<std::mutex> guard(m_lock);
        m_job = job;
    }

    m_cancelled = false;
    m_active = true;
    ResumeThread(process.hThread);
    CloseHandle(process.hThread);

    m_worker = std::thread(&Task::readLoop, this, readEnd, process.hProcess,
                           std::move(pOnLine), std::move(pOnDone));
    return true;
}

void Task::cancel() {
    std::lock_guard<std::mutex> guard(m_lock);
    if (m_job) {
        m_cancelled = true;
        TerminateJobObject(m_job, 1);
    }
}

void Task::readLoop(HANDLE pPipe, HANDLE pProcess, LineHandler pOnLine, DoneHandler pOnDone) {
    std::string pending;
    char buffer[4096];
    DWORD got = 0;

    auto flush = [&](bool pEverything) {
        size_t start = 0;
        for (size_t i = 0; i < pending.size(); ++i) {
            if (pending[i] == '\n' || pending[i] == '\r') {
                if (i > start) pOnLine(fromUtf8(pending.substr(start, i - start)));
                start = i + 1;
            }
        }
        pending.erase(0, start);
        if (pEverything && !pending.empty()) {
            pOnLine(fromUtf8(pending));
            pending.clear();
        }
    };

    while (ReadFile(pPipe, buffer, sizeof(buffer), &got, nullptr) && got > 0) {
        pending.append(buffer, got);
        flush(false);
    }
    flush(true);

    WaitForSingleObject(pProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pProcess, &code);
    CloseHandle(pProcess);
    CloseHandle(pPipe);

    {
        std::lock_guard<std::mutex> guard(m_lock);
        if (m_job) {
            CloseHandle(m_job);
            m_job = nullptr;
        }
    }

    bool wasCancelled = m_cancelled;
    m_active = false;
    pOnDone(static_cast<int>(code), wasCancelled);
}
