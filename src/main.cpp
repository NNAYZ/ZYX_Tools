#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <wrl.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "WebView2.h"
#include "resource.h"
#include "runner.h"

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

namespace {

constexpr UINT WM_WORKER = WM_APP + 1;
constexpr wchar_t kClassName[] = L"ZYXToolsWindow";
constexpr wchar_t kHostName[] = L"zyx.local";
constexpr wchar_t kStartUrl[] = L"https://zyx.local/index.html";

HWND g_window = nullptr;
ComPtr<ICoreWebView2Controller> g_controller;
ComPtr<ICoreWebView2> g_webview;
fs::path g_toolsDir;
std::wstring g_saveFolder;

Task g_infoTask;
Task g_downloadTask;
Task g_ytdlpVersionTask;
Task g_ffmpegVersionTask;

struct CreditsState {
    std::mutex lock;
    std::wstring ytdlp;
    std::wstring ffmpeg;
    bool ytdlpDone = false;
    bool ffmpegDone = false;
    bool active = false;
    bool wantsDisplay = false;
};

CreditsState g_credits;

void sendFromWorker(std::wstring pText);

std::wstring creditsMessageLocked() {
    return L"credits\tyt-dlp.exe|" + (g_credits.ytdlp.empty() ? L"unknown" : g_credits.ytdlp) +
           L"\tffmpeg.exe|" + (g_credits.ffmpeg.empty() ? L"unknown" : g_credits.ffmpeg);
}

void finishCreditsLocked() {
    if (!g_credits.ytdlpDone || !g_credits.ffmpegDone) return;

    if (g_credits.wantsDisplay) {
        sendFromWorker(creditsMessageLocked());
        g_credits.wantsDisplay = false;
    }

    g_credits.active = false;
}

std::vector<std::wstring> split(std::wstring const& pText, wchar_t pSeparator) {
    std::vector<std::wstring> parts;
    size_t start = 0;

    while (true) {
        size_t at = pText.find(pSeparator, start);
        if (at == std::wstring::npos) {
            parts.push_back(pText.substr(start));
            break;
        }

        parts.push_back(pText.substr(start, at - start));
        start = at + 1;
    }

    return parts;
}

std::wstring tidy(std::wstring pText) {
    for (auto& c : pText) {
        if (c == L'\t' || c == L'\r' || c == L'\n') c = L' ';
    }

    return pText;
}

bool oneOf(std::wstring const& pValue, std::initializer_list<const wchar_t*> pAllowed) {
    for (const wchar_t* item : pAllowed) {
        if (pValue == item) return true;
    }

    return false;
}

bool looksLikeUrl(std::wstring const& pUrl) {
    if (pUrl.size() > 2000) return false;
    if (pUrl.rfind(L"https://", 0) != 0 && pUrl.rfind(L"http://", 0) != 0) return false;

    for (wchar_t c : pUrl) {
        if (c <= L' ') return false;
    }

    return true;
}

std::wstring ytdlpPath() { return (g_toolsDir / L"yt-dlp.exe").wstring(); }
std::wstring ffmpegPath() { return (g_toolsDir / L"ffmpeg.exe").wstring(); }

bool toolsReady() {
    return fs::exists(g_toolsDir / L"yt-dlp.exe") && fs::exists(g_toolsDir / L"ffmpeg.exe");
}

std::wstring knownFolder(KNOWNFOLDERID const& pID) {
    PWSTR raw = nullptr;
    std::wstring path;

    if (SUCCEEDED(SHGetKnownFolderPath(pID, 0, nullptr, &raw)) && raw) path = raw;
    CoTaskMemFree(raw);

    return path;
}

void sendToPage(std::wstring const& pText) {
    if (g_webview) g_webview->PostWebMessageAsString(pText.c_str());
}

void sendFromWorker(std::wstring pText) {
    PostMessageW(g_window, WM_WORKER, 0, reinterpret_cast<LPARAM>(new std::wstring(std::move(pText))));
}

std::wstring pickFolder() {
    ComPtr<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&dialog)))) return L"";

    DWORD options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);

    if (FAILED(dialog->Show(g_window))) return L"";

    ComPtr<IShellItem> item;
    if (FAILED(dialog->GetResult(&item))) return L"";

    PWSTR raw = nullptr;
    if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &raw)) || !raw) return L"";

    std::wstring path = raw;
    CoTaskMemFree(raw);

    return path;
}

struct ResourceData {
    const void* data = nullptr;
    DWORD size = 0;
};

ResourceData loadResource(int pID) {
    HRSRC res = FindResourceW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(pID), RT_RCDATA);
    if (!res) return {};

    HGLOBAL handle = LoadResource(GetModuleHandleW(nullptr), res);
    if (!handle) return {};

    ResourceData out;
    out.size = SizeofResource(GetModuleHandleW(nullptr), res);
    out.data = LockResource(handle);

    return out;
}

bool writeResourceToFile(int pID, fs::path const& pDest) {
    ResourceData r = loadResource(pID);
    if (!r.data || r.size == 0) return false;

    std::error_code ec;
    fs::create_directories(pDest.parent_path(), ec);

    if (fs::exists(pDest, ec)) {
        auto existing = fs::file_size(pDest, ec);
        if (!ec && existing == r.size) return true;
    }

    fs::path tmp = pDest;
    tmp += L".tmp";

    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out.write(static_cast<const char*>(r.data), r.size);
        if (!out) return false;
    }

    fs::remove(pDest, ec);
    ec.clear();
    fs::rename(tmp, pDest, ec);

    if (ec) {
        std::error_code ec2;
        if (fs::exists(pDest, ec2) && fs::file_size(pDest, ec2) == r.size) {
            fs::remove(tmp, ec2);
            return true;
        }

        return false;
    }

    return true;
}

std::atomic<bool> g_toolsExtracting{false};

bool extractBundledTools() {
    std::wstring base = knownFolder(FOLDERID_LocalAppData);
    if (base.empty()) return false;

    g_toolsDir = fs::path(base) / L"ZYXTools" / L"bin";

    bool ok = true;
    ok = writeResourceToFile(IDR_TOOL_YTDLP, g_toolsDir / L"yt-dlp.exe") && ok;
    ok = writeResourceToFile(IDR_TOOL_FFMPEG, g_toolsDir / L"ffmpeg.exe") && ok;

    return ok;
}

void startToolExtraction() {
    bool expected = false;
    if (!g_toolsExtracting.compare_exchange_strong(expected, true)) return;

    std::thread([]() {
        bool ok = extractBundledTools();
        g_toolsExtracting = false;
        sendFromWorker(ok && toolsReady() ? L"tools\t1" : L"tools\t0");
    }).detach();
}

std::wstring mimeForPath(std::wstring const& pPath) {
    if (pPath.size() >= 5 && pPath.rfind(L".html") == pPath.size() - 5) return L"text/html";
    if (pPath.size() >= 4 && pPath.rfind(L".css") == pPath.size() - 4) return L"text/css";
    if (pPath.size() >= 3 && pPath.rfind(L".js") == pPath.size() - 3) return L"application/javascript";
    return L"application/octet-stream";
}

void requestInfo(std::wstring const& pUrl) {
    if (!looksLikeUrl(pUrl)) {
        sendToPage(L"info\terror\tThat does not look like a valid link.");
        return;
    }

    auto lines = std::make_shared<std::vector<std::wstring>>();

    std::vector<std::wstring> args = {
        L"--no-playlist", L"--no-warnings", L"--skip-download",
        L"--print", L"%(title)s",
        L"--print", L"%(uploader)s",
        L"--print", L"%(duration)s",
        L"--print", L"%(thumbnail)s",
        L"--", pUrl
    };

    bool started = g_infoTask.start(
        ytdlpPath(), args,
        [lines](std::wstring const& pLine) { lines->push_back(pLine); },
        [lines](int pCode, bool) {
            std::wstring problem;
            std::vector<std::wstring> good;

            for (auto const& line : *lines) {
                if (line.rfind(L"ERROR", 0) == 0)
                    problem = line.size() > 7 ? line.substr(7) : line;
                else
                    good.push_back(line);
            }

            if (pCode == 0 && good.size() >= 4) {
                sendFromWorker(L"info\tok\t" + tidy(good[0]) + L"\t" + tidy(good[1]) + L"\t" +
                               tidy(good[2]) + L"\t" + tidy(good[3]));
            } else {
                if (problem.empty()) problem = L"Could not read that link.";
                sendFromWorker(L"info\terror\t" + tidy(problem));
            }
        });

    if (!started) sendToPage(L"info\terror\tCould not start yt-dlp. The bundled tools may be missing.");
}

struct DownloadState {
    std::wstring lastError;
};

void requestDownload(std::vector<std::wstring> const& pParts) {
    if (pParts.size() < 5 || !looksLikeUrl(pParts[1])) {
        sendToPage(L"done\tfail\tThat does not look like a valid link.");
        return;
    }

    const std::wstring& url = pParts[1];
    const std::wstring& mode = pParts[2];

    std::vector<std::wstring> args = {
        L"--no-playlist", L"--no-warnings", L"--newline", L"--windows-filenames",
        L"-N", L"4",
        L"--ffmpeg-location", g_toolsDir.wstring(),
        L"-P", g_saveFolder,
        L"-o", L"%(title).150B.%(ext)s",
        L"--progress-template",
        L"download:ZYXP|%(progress.downloaded_bytes)s|%(progress.total_bytes)s|"
        L"%(progress.total_bytes_estimate)s|%(progress.speed)s|%(progress.eta)s"
    };

    if (mode == L"audio") {
        const std::wstring& format = pParts[3];
        const std::wstring& rate = pParts[4];

        if (!oneOf(format, {L"mp3", L"m4a", L"opus", L"ogg", L"wav", L"flac"}) ||
            !oneOf(rate, {L"64", L"96", L"128", L"160", L"192", L"256", L"320"})) {
            sendToPage(L"done\tfail\tInvalid audio options.");
            return;
        }

        args.insert(args.end(), {L"-f", L"bestaudio/best", L"-x", L"--audio-format",
                                 format == L"ogg" ? L"vorbis" : format});

        if (format != L"wav" && format != L"flac")
            args.insert(args.end(), {L"--audio-quality", rate + L"K"});
    } else if (mode == L"video") {
        const std::wstring& container = pParts[3];
        const std::wstring& height = pParts[4];

        if (!oneOf(container, {L"mp4", L"webm", L"mkv"}) ||
            !oneOf(height, {L"0", L"2160", L"1440", L"1080", L"720", L"480", L"360", L"240", L"144"})) {
            sendToPage(L"done\tfail\tInvalid video options.");
            return;
        }

        std::wstring sort = height == L"0" ? L"res" : L"res:" + height;
        if (container == L"mp4") sort += L",vcodec:h264,acodec:aac";
        if (container == L"webm") sort += L",vcodec:vp9,acodec:opus";
        args.insert(args.end(), {L"-f", L"bv*+ba/b", L"-S", sort, L"--merge-output-format", container});
    } else {
        sendToPage(L"done\tfail\tChoose audio or video.");
        return;
    }

    args.push_back(L"--");
    args.push_back(url);

    auto state = std::make_shared<DownloadState>();

    bool started = g_downloadTask.start(
        ytdlpPath(), args,
        [state](std::wstring const& pLine) {
            if (pLine.rfind(L"ZYXP|", 0) == 0) {
                auto f = split(pLine, L'|');
                if (f.size() >= 6) {
                    double done = wcstod(f[1].c_str(), nullptr);
                    double total = wcstod(f[2].c_str(), nullptr);
                    if (total <= 0) total = wcstod(f[3].c_str(), nullptr);
                    double percent = total > 0 ? done * 100.0 / total : -1.0;
                    sendFromWorker(L"progress\t" + std::to_wstring(percent) + L"\t" + f[4] + L"\t" + f[5]);
                }
            } else if (pLine.find(L"[Merger]") != std::wstring::npos ||
                       pLine.find(L"[ExtractAudio]") != std::wstring::npos ||
                       pLine.find(L"[VideoRemuxer]") != std::wstring::npos ||
                       pLine.find(L"[FFmpeg") != std::wstring::npos) {
                sendFromWorker(L"status\tConverting and saving...");
            } else if (pLine.find(L"[download] Destination") != std::wstring::npos) {
                sendFromWorker(L"status\tDownloading...");
            } else if (pLine.rfind(L"ERROR", 0) == 0) {
                state->lastError = pLine.size() > 7 ? pLine.substr(7) : pLine;
            }
        },
        [state](int pCode, bool pCancelled) {
            if (pCancelled)
                sendFromWorker(L"done\tcancelled");
            else if (pCode == 0)
                sendFromWorker(L"done\tok");
            else {
                std::wstring message = state->lastError.empty() ? L"The download failed." : state->lastError;
                sendFromWorker(L"done\tfail\t" + tidy(message));
            }
        });

    if (!started) sendToPage(L"done\tfail\tCould not start yt-dlp. The bundled tools may be missing.");
}

void requestCredits() {
    {
        std::lock_guard<std::mutex> guard(g_credits.lock);

        if (!g_credits.active && g_credits.ytdlpDone && g_credits.ffmpegDone) {
            sendToPage(creditsMessageLocked());
            return;
        }

        g_credits.wantsDisplay = true;
        if (g_credits.active) return;

        g_credits.active = true;
        g_credits.ytdlp.clear();
        g_credits.ffmpeg.clear();
        g_credits.ytdlpDone = false;
        g_credits.ffmpegDone = false;
    }

    auto ytdlpStarted = g_ytdlpVersionTask.start(
        ytdlpPath(), {L"--version"},
        [](std::wstring const& pLine) {
            std::lock_guard<std::mutex> guard(g_credits.lock);
            if (g_credits.ytdlp.empty() && !pLine.empty()) g_credits.ytdlp = tidy(pLine);
        },
        [](int, bool) {
            std::lock_guard<std::mutex> guard(g_credits.lock);
            g_credits.ytdlpDone = true;
            finishCreditsLocked();
        });

    auto ffmpegStarted = g_ffmpegVersionTask.start(
        ffmpegPath(), {L"-version"},
        [](std::wstring const& pLine) {
            std::lock_guard<std::mutex> guard(g_credits.lock);
            if (g_credits.ffmpeg.empty() && !pLine.empty()) g_credits.ffmpeg = tidy(pLine);
        },
        [](int, bool) {
            std::lock_guard<std::mutex> guard(g_credits.lock);
            g_credits.ffmpegDone = true;
            finishCreditsLocked();
        });

    if (!ytdlpStarted || !ffmpegStarted) {
        if (ytdlpStarted) g_ytdlpVersionTask.cancel();
        if (ffmpegStarted) g_ffmpegVersionTask.cancel();

        std::lock_guard<std::mutex> guard(g_credits.lock);
        if (!g_credits.ytdlpDone) {
            g_credits.ytdlp = L"unavailable";
            g_credits.ytdlpDone = true;
        }
        if (!g_credits.ffmpegDone) {
            g_credits.ffmpeg = L"unavailable";
            g_credits.ffmpegDone = true;
        }

        finishCreditsLocked();
    }
}
void handleMessage(std::wstring const& pMessage) {
    auto parts = split(pMessage, L'\t');
    const std::wstring& command = parts[0];

    if (command == L"ready") {
        if (toolsReady())
            sendToPage(L"tools\t1");
        else if (g_toolsExtracting.load())
            sendToPage(L"tools\tpreparing");
        else {
            sendToPage(L"tools\tpreparing");
            startToolExtraction();
        }

        sendToPage(L"folder\t" + g_saveFolder);
    } else if (command == L"info" && parts.size() >= 2) {
        requestInfo(parts[1]);
    } else if (command == L"download") {
        requestDownload(parts);
    } else if (command == L"cancel") {
        g_downloadTask.cancel();
    } else if (command == L"pickfolder") {
        std::wstring chosen = pickFolder();
        if (!chosen.empty()) g_saveFolder = chosen;
        sendToPage(L"folder\t" + g_saveFolder);
    } else if (command == L"openfolder") {
        ShellExecuteW(nullptr, L"open", g_saveFolder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    } else if (command == L"credits") {
        requestCredits();
    }
}

void startWebView(HWND pWindow) {
    std::wstring dataFolder = knownFolder(FOLDERID_LocalAppData) + L"\\ZYXTools\\webview";

    CreateCoreWebView2EnvironmentWithOptions(
        nullptr, dataFolder.c_str(), nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [pWindow](HRESULT pResult, ICoreWebView2Environment* pEnvironment) -> HRESULT {
                if (FAILED(pResult) || !pEnvironment) {
                    MessageBoxW(pWindow,
                                L"The Microsoft Edge WebView2 Runtime is missing.\n"
                                L"Install it from microsoft.com/edge/webview2 and start the app again.",
                                L"ZYX Tools", MB_ICONERROR);
                    return pResult;
                }

                pEnvironment->CreateCoreWebView2Controller(
                    pWindow,
                    Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                        [pWindow, environment = ComPtr<ICoreWebView2Environment>(pEnvironment)](HRESULT pResult, ICoreWebView2Controller* pController) -> HRESULT {
                            if (FAILED(pResult) || !pController) return pResult;

                            g_controller = pController;
                            g_controller->get_CoreWebView2(&g_webview);

                            ComPtr<ICoreWebView2Controller2> colored;
                            if (SUCCEEDED(g_controller.As(&colored)))
                                colored->put_DefaultBackgroundColor(COREWEBVIEW2_COLOR{255, 28, 28, 28});

                            ComPtr<ICoreWebView2Settings> settings;
                            g_webview->get_Settings(&settings);
                            settings->put_AreDefaultContextMenusEnabled(FALSE);
                            settings->put_AreDevToolsEnabled(FALSE);
                            settings->put_IsStatusBarEnabled(FALSE);
                            settings->put_IsZoomControlEnabled(FALSE);

                            RECT bounds;
                            GetClientRect(pWindow, &bounds);
                            g_controller->put_Bounds(bounds);

                            g_webview->AddWebResourceRequestedFilter(
                                L"https://zyx.local/*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);

                            ComPtr<ICoreWebView2Environment> webEnv = environment;
                            EventRegistrationToken token;
                            g_webview->add_WebResourceRequested(
                                Callback<ICoreWebView2WebResourceRequestedEventHandler>(
                                    [webEnv = webEnv](ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* pArgs) -> HRESULT {
                                        ComPtr<ICoreWebView2WebResourceRequest> req;
                                        pArgs->get_Request(&req);
                                        if (!req) return S_OK;

                                        LPWSTR uriRaw = nullptr;
                                        req->get_Uri(&uriRaw);
                                        std::wstring uri = uriRaw ? uriRaw : L"";
                                        if (uriRaw) CoTaskMemFree(uriRaw);

                                        int resId = 0;
                                        if (uri.find(L"/index.html") != std::wstring::npos) resId = IDR_UI_HTML;
                                        else if (uri.find(L"/style.css") != std::wstring::npos) resId = IDR_UI_CSS;
                                        else if (uri.find(L"/app.js") != std::wstring::npos) resId = IDR_UI_JS;
                                        else return S_OK;

                                        ResourceData data = loadResource(resId);
                                        if (!data.data) return S_OK;

                                        ComPtr<IStream> stream;
                                        stream.Attach(SHCreateMemStream(static_cast<const BYTE*>(data.data), data.size));
                                        if (!stream) return S_OK;

                                        std::wstring headers = L"Content-Type: " + mimeForPath(uri) + L"\r\nCache-Control: no-store";
                                        ComPtr<ICoreWebView2WebResourceResponse> response;
                                        webEnv->CreateWebResourceResponse(stream.Get(), 200, L"OK", headers.c_str(), &response);
                                        if (response) pArgs->put_Response(response.Get());

                                        return S_OK;
                                    }).Get(),
                                &token);

                            g_webview->add_WebMessageReceived(
                                Callback<ICoreWebView2WebMessageReceivedEventHandler>(
                                    [](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* pArgs) -> HRESULT {
                                        PWSTR raw = nullptr;
                                        if (SUCCEEDED(pArgs->TryGetWebMessageAsString(&raw)) && raw) {
                                            handleMessage(raw);
                                            CoTaskMemFree(raw);
                                        }

                                        return S_OK;
                                    }).Get(),
                                &token);

                            g_webview->add_NavigationStarting(
                                Callback<ICoreWebView2NavigationStartingEventHandler>(
                                    [](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* pArgs) -> HRESULT {
                                        PWSTR raw = nullptr;
                                        pArgs->get_Uri(&raw);
                                        bool local = raw && std::wstring(raw).rfind(L"https://zyx.local/", 0) == 0;
                                        CoTaskMemFree(raw);
                                        if (!local) pArgs->put_Cancel(TRUE);
                                        return S_OK;
                                    }).Get(),
                                &token);

                            g_webview->add_NewWindowRequested(
                                Callback<ICoreWebView2NewWindowRequestedEventHandler>(
                                    [](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* pArgs) -> HRESULT {
                                        pArgs->put_Handled(TRUE);
                                        return S_OK;
                                    }).Get(),
                                &token);

                            g_webview->Navigate(kStartUrl);
                            return S_OK;
                        }).Get());
                return S_OK;
            }).Get());
}

LRESULT CALLBACK windowProc(HWND pWindow, UINT pMessage, WPARAM pWparam, LPARAM pLparam) {
    switch (pMessage) {
    case WM_SIZE:
        if (g_controller) {
            RECT bounds;
            GetClientRect(pWindow, &bounds);
            g_controller->put_Bounds(bounds);
        }
        return 0;
    case WM_WORKER: {
        std::unique_ptr<std::wstring> text(reinterpret_cast<std::wstring*>(pLparam));
        sendToPage(*text);
        return 0;
    }
    case WM_DESTROY:
        g_downloadTask.cancel();
        g_infoTask.cancel();
        g_ytdlpVersionTask.cancel();
        g_ffmpegVersionTask.cancel();
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcW(pWindow, pMessage, pWparam, pLparam);
}

} // namespace

int WINAPI wWinMain(HINSTANCE pInstance, HINSTANCE, PWSTR, int pShowCommand) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    SetEnvironmentVariableW(L"PYTHONUTF8", L"1");
    SetEnvironmentVariableW(L"PYTHONIOENCODING", L"utf-8");

    g_saveFolder = knownFolder(FOLDERID_Downloads);
    g_toolsDir = fs::path(knownFolder(FOLDERID_LocalAppData)) / L"ZYXTools" / L"bin";

    if (!toolsReady())
        startToolExtraction(); // async so the window appears immediately

    HICON icon = static_cast<HICON>(LoadImageW(pInstance, MAKEINTRESOURCEW(IDI_APP_ICON),
                                               IMAGE_ICON, 0, 0, LR_DEFAULTSIZE | LR_SHARED));

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = windowProc;
    windowClass.hInstance = pInstance;
    windowClass.lpszClassName = kClassName;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.hbrBackground = CreateSolidBrush(RGB(28, 28, 28));
    windowClass.hIcon = icon ? icon : LoadIconW(nullptr, IDI_APPLICATION);
    windowClass.hIconSm = icon ? icon : LoadIconW(nullptr, IDI_APPLICATION);
    RegisterClassExW(&windowClass);

    g_window = CreateWindowExW(0, kClassName, L"ZYX Tools", WS_OVERLAPPEDWINDOW,
                               CW_USEDEFAULT, CW_USEDEFAULT, 780, 900,
                               nullptr, nullptr, pInstance, nullptr);
    if (!g_window) return 1;

    BOOL dark = TRUE;
    DwmSetWindowAttribute(g_window, 20, &dark, sizeof(dark));

    ShowWindow(g_window, pShowCommand);
    UpdateWindow(g_window);
    startWebView(g_window);

    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }

    return 0;
}
