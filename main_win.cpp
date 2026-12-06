#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>

#include <atomic>
#include <memory>
#include <string>
#include <vector>

#include "gmad_core.hpp"

#ifdef _MSC_VER
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#endif

namespace fs = std::filesystem;

namespace {
enum {
    ID_FILES = 101, ID_BROWSE_FILES, ID_OUT, ID_BROWSE_OUT, ID_SOUNDS, ID_IMAGES, ID_OTHER,
    ID_PNG, ID_KEEP, ID_FLAT, ID_PROGRESS, ID_LOG, ID_START, ID_CANCEL, ID_BROWSE_DIR
};
const UINT WM_LOGMSG = WM_APP + 1;
const UINT WM_PROG = WM_APP + 2;
const UINT WM_DONE = WM_APP + 3;

std::wstring widen(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

std::string narrow(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

struct App {
    HINSTANCE inst = nullptr;
    HWND wnd = nullptr;
    HWND filesEdit = nullptr, outEdit = nullptr, progress = nullptr, log = nullptr;
    HWND startBtn = nullptr, cancelBtn = nullptr, keepChk = nullptr;
    HFONT font = nullptr;
    int dpi = 96;
    std::vector<std::wstring> files;
    std::wstring lastAutoOut;
    std::atomic<bool> running{false};
    std::atomic<bool> cancel{false};
};
App g;

int S(int v) { return MulDiv(v, g.dpi, 96); }

std::wstring iniPath() {
    wchar_t buf[MAX_PATH * 2];
    DWORD n = GetModuleFileNameW(nullptr, buf, (DWORD)(sizeof(buf) / sizeof(buf[0])));
    std::wstring p(buf, n);
    size_t slash = p.find_last_of(L"\\/");
    return (slash == std::wstring::npos ? L"" : p.substr(0, slash + 1)) + L"GMadPlus.ini";
}

bool checked(int id) { return SendDlgItemMessageW(g.wnd, id, BM_GETCHECK, 0, 0) == BST_CHECKED; }
void setChecked(int id, bool on) { SendDlgItemMessageW(g.wnd, id, BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0); }

std::wstring getText(HWND h) {
    int n = GetWindowTextLengthW(h);
    std::wstring s((size_t)n + 1, L'\0');
    GetWindowTextW(h, &s[0], n + 1);
    s.resize((size_t)n);
    return s;
}

void trim(std::wstring& s) {
    size_t a = s.find_first_not_of(L" \t\r\n\"");
    size_t b = s.find_last_not_of(L" \t\r\n\"");
    s = (a == std::wstring::npos) ? L"" : s.substr(a, b - a + 1);
}

void loadSettings() {
    std::wstring ini = iniPath();
    auto flag = [&](const wchar_t* k, int def) { return GetPrivateProfileIntW(L"settings", k, def, ini.c_str()) != 0; };
    setChecked(ID_SOUNDS, flag(L"sounds", 1));
    setChecked(ID_IMAGES, flag(L"images", 1));
    setChecked(ID_OTHER, flag(L"other", 1));
    setChecked(ID_PNG, flag(L"convertPng", 1));
    setChecked(ID_KEEP, flag(L"keepOriginals", 0));
    setChecked(ID_FLAT, flag(L"flatten", 0));
    wchar_t out[MAX_PATH * 2] = L"";
    GetPrivateProfileStringW(L"settings", L"outputFolder", L"", out, MAX_PATH * 2, ini.c_str());
    SetWindowTextW(g.outEdit, out);
    EnableWindow(g.keepChk, checked(ID_PNG));
}

void saveSettings() {
    std::wstring ini = iniPath();
    auto put = [&](const wchar_t* k, bool v) { WritePrivateProfileStringW(L"settings", k, v ? L"1" : L"0", ini.c_str()); };
    put(L"sounds", checked(ID_SOUNDS));
    put(L"images", checked(ID_IMAGES));
    put(L"other", checked(ID_OTHER));
    put(L"convertPng", checked(ID_PNG));
    put(L"keepOriginals", checked(ID_KEEP));
    put(L"flatten", checked(ID_FLAT));
    WritePrivateProfileStringW(L"settings", L"outputFolder", getText(g.outEdit).c_str(), ini.c_str());
}

void appendLog(const std::wstring& s) {
    int len = GetWindowTextLengthW(g.log);
    SendMessageW(g.log, EM_SETSEL, (WPARAM)len, (LPARAM)len);
    std::wstring t = s + L"\r\n";
    SendMessageW(g.log, EM_REPLACESEL, FALSE, (LPARAM)t.c_str());
}

void setFiles(const std::vector<std::wstring>& list) {
    g.files = list;
    std::wstring shown;
    for (size_t i = 0; i < list.size(); ++i) {
        size_t slash = list[i].find_last_of(L"\\/");
        if (i) shown += L"; ";
        shown += slash == std::wstring::npos ? list[i] : list[i].substr(slash + 1);
    }
    SetWindowTextW(g.filesEdit, shown.c_str());

    if (!list.empty()) {
        size_t slash = list[0].find_last_of(L"\\/");
        std::wstring dir = slash == std::wstring::npos ? L"" : list[0].substr(0, slash);
        std::wstring cur = getText(g.outEdit);
        trim(cur);
        if (cur.empty() || cur == g.lastAutoOut) {
            g.lastAutoOut = dir;
            SetWindowTextW(g.outEdit, dir.c_str());
        }
    }
}

void pickFiles() {
    std::vector<wchar_t> buf(65536, L'\0');
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g.wnd;
    ofn.lpstrFilter = L"Addons and images\0*.gma;*.vtf;*.tga;*.bmp;*.jpg;*.jpeg;*.gif;*.dds\0Addon File (*.gma)\0*.gma\0Images\0*.vtf;*.tga;*.bmp;*.jpg;*.jpeg;*.gif;*.dds\0All files (*.*)\0*.*\0";
    ofn.lpstrFile = buf.data();
    ofn.nMaxFile = (DWORD)buf.size();
    ofn.lpstrTitle = L"Open addon or image files";
    ofn.Flags = OFN_ALLOWMULTISELECT | OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    if (!GetOpenFileNameW(&ofn)) return;
    std::vector<std::wstring> parts;
    for (const wchar_t* p = buf.data(); *p; p += wcslen(p) + 1) parts.push_back(p);
    std::vector<std::wstring> list;
    if (parts.size() == 1) {
        list.push_back(parts[0]);
    } else if (parts.size() > 1) {
        std::wstring dir = parts[0];
        if (!dir.empty() && dir.back() != L'\\') dir += L'\\';
        for (size_t i = 1; i < parts.size(); ++i) list.push_back(dir + parts[i]);
    }
    if (!list.empty()) setFiles(list);
}

std::wstring browseForFolder(const wchar_t* title) {
    BROWSEINFOW bi = {};
    bi.hwndOwner = g.wnd;
    bi.lpszTitle = title;
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    if (!pidl) return L"";
    wchar_t path[MAX_PATH * 2] = L"";
    SHGetPathFromIDListW(pidl, path);
    CoTaskMemFree(pidl);
    return path;
}

void pickFolder() {
    std::wstring p = browseForFolder(L"Select a folder where the results shall be saved");
    if (!p.empty()) SetWindowTextW(g.outEdit, p.c_str());
}

void pickInputFolder() {
    std::wstring p = browseForFolder(L"Select a folder of images to convert to PNG");
    if (!p.empty()) setFiles({p});
}

struct Job {
    HWND wnd;
    std::vector<std::wstring> files;
    std::wstring out;
    gmad::Options opts;
};

void postLog(HWND wnd, const std::string& utf8) {
    auto* s = new std::wstring(widen(utf8));
    if (!PostMessageW(wnd, WM_LOGMSG, 0, (LPARAM)s)) delete s;
}

DWORD WINAPI worker(LPVOID param) {
    Job* job = static_cast<Job*>(param);
    HWND wnd = job->wnd;
    try {
        for (const auto& file : job->files) {
            fs::path p(file);
            int lastPercent = -1;
            try {
                gmad::processInput(
                    p, fs::path(job->out), job->opts, [&](const std::string& m) { postLog(wnd, m); },
                    [&](size_t done, size_t total) {
                        int pct = total ? (int)(done * 100 / total) : 0;
                        if (pct != lastPercent || done == total) {
                            lastPercent = pct;
                            PostMessageW(wnd, WM_PROG, (WPARAM)done, (LPARAM)total);
                        }
                    },
                    &g.cancel);
            } catch (const gmad::Cancelled&) {
                throw;
            } catch (const std::exception& ex) {
                postLog(wnd, "Error in " + narrow(p.filename().wstring()) + ": " + ex.what());
            }
        }
    } catch (const gmad::Cancelled&) {
        postLog(wnd, "Cancelled.");
    }
    delete job;
    SendMessageW(wnd, WM_DONE, 0, 0);
    return 0;
}

void startJob() {
    if (g.running) return;
    if (g.files.empty()) {
        MessageBoxW(g.wnd, L"Choose an addon file first.", L"GMad+", MB_OK | MB_ICONINFORMATION);
        return;
    }
    std::wstring out = getText(g.outEdit);
    trim(out);
    if (out.empty()) {
        MessageBoxW(g.wnd, L"Choose an output folder first.", L"GMad+", MB_OK | MB_ICONINFORMATION);
        return;
    }
    gmad::Options o;
    o.sounds = checked(ID_SOUNDS);
    o.images = checked(ID_IMAGES);
    o.other = checked(ID_OTHER);
    o.convertPng = checked(ID_PNG);
    o.keepOriginals = checked(ID_KEEP);
    o.flatten = checked(ID_FLAT);
    if (!o.sounds && !o.images && !o.other) {
        MessageBoxW(g.wnd, L"Tick at least one thing to extract.", L"GMad+", MB_OK | MB_ICONINFORMATION);
        return;
    }
    saveSettings();
    g.cancel = false;
    g.running = true;
    EnableWindow(g.startBtn, FALSE);
    EnableWindow(g.cancelBtn, TRUE);
    SendMessageW(g.progress, PBM_SETPOS, 0, 0);

    Job* job = new Job{g.wnd, g.files, out, o};
    HANDLE th = CreateThread(nullptr, 0, worker, job, 0, nullptr);
    if (!th) {
        delete job;
        g.running = false;
        EnableWindow(g.startBtn, TRUE);
        EnableWindow(g.cancelBtn, FALSE);
        appendLog(L"Could not start the extraction thread.");
        return;
    }
    CloseHandle(th);
}

HWND mk(const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w, int h, int id, DWORD ex = 0) {
    HWND hw = CreateWindowExW(ex, cls, text, WS_CHILD | WS_VISIBLE | style, S(x), S(y), S(w), S(h), g.wnd,
                              (HMENU)(INT_PTR)id, g.inst, nullptr);
    return hw;
}

BOOL CALLBACK setFontProc(HWND h, LPARAM) {
    SendMessageW(h, WM_SETFONT, (WPARAM)g.font, TRUE);
    return TRUE;
}

void createControls() {
    mk(L"STATIC", L"Input file(s):", 0, 12, 16, 92, 20, -1);
    g.filesEdit = mk(L"EDIT", L"", ES_AUTOHSCROLL | ES_READONLY | WS_TABSTOP, 106, 12, 330, 24, ID_FILES, WS_EX_CLIENTEDGE);
    mk(L"BUTTON", L"Browse...", BS_PUSHBUTTON | WS_TABSTOP, 444, 11, 80, 26, ID_BROWSE_FILES);
    mk(L"BUTTON", L"Folder...", BS_PUSHBUTTON | WS_TABSTOP, 530, 11, 80, 26, ID_BROWSE_DIR);
    mk(L"STATIC", L"Output folder:", 0, 12, 50, 92, 20, -1);
    g.outEdit = mk(L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, 106, 46, 414, 24, ID_OUT, WS_EX_CLIENTEDGE);
    mk(L"BUTTON", L"Browse...", BS_PUSHBUTTON | WS_TABSTOP, 530, 45, 80, 26, ID_BROWSE_OUT);

    mk(L"BUTTON", L"What to extract", BS_GROUPBOX, 12, 82, 598, 96, -1);
    mk(L"BUTTON", L"Sounds (.wav  .mp3  .ogg)", BS_AUTOCHECKBOX | WS_TABSTOP, 26, 102, 560, 20, ID_SOUNDS);
    mk(L"BUTTON", L"Images (textures, icons)", BS_AUTOCHECKBOX | WS_TABSTOP, 26, 126, 560, 20, ID_IMAGES);
    mk(L"BUTTON", L"Everything else (models, Lua, maps ...)", BS_AUTOCHECKBOX | WS_TABSTOP, 26, 150, 560, 20, ID_OTHER);

    mk(L"BUTTON", L"Options", BS_GROUPBOX, 12, 186, 598, 100, -1);
    mk(L"BUTTON", L"Convert images (.vtf  .tga  .jpg  .bmp  .gif) to PNG", BS_AUTOCHECKBOX | WS_TABSTOP, 26, 206, 560, 20, ID_PNG);
    g.keepChk = mk(L"BUTTON", L"Also keep the original image files", BS_AUTOCHECKBOX | WS_TABSTOP, 50, 230, 536, 20, ID_KEEP);
    mk(L"BUTTON", L"Flat folders (sounds / images / other) instead of the addon's folder tree",
       BS_AUTOCHECKBOX | WS_TABSTOP, 26, 254, 570, 20, ID_FLAT);

    g.progress = mk(PROGRESS_CLASSW, L"", 0, 12, 298, 598, 18, ID_PROGRESS);
    g.log = mk(L"EDIT", L"", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL, 12, 324, 598, 160, ID_LOG,
               WS_EX_CLIENTEDGE);
    SendMessageW(g.log, EM_SETLIMITTEXT, 0x3FFFFFFF, 0);

    g.startBtn = mk(L"BUTTON", L"Extract", BS_PUSHBUTTON | WS_TABSTOP, 12, 494, 104, 30, ID_START);
    g.cancelBtn = mk(L"BUTTON", L"Cancel", BS_PUSHBUTTON | WS_TABSTOP, 124, 494, 104, 30, ID_CANCEL);
    EnableWindow(g.cancelBtn, FALSE);

    EnumChildWindows(g.wnd, setFontProc, 0);
    loadSettings();
}

LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE:
            g.wnd = hwnd;
            createControls();
            return 0;
        case WM_COMMAND:
            if (HIWORD(wp) == BN_CLICKED) {
                switch (LOWORD(wp)) {
                    case ID_BROWSE_FILES: pickFiles(); break;
                    case ID_BROWSE_OUT: pickFolder(); break;
                    case ID_BROWSE_DIR: pickInputFolder(); break;
                    case ID_PNG: EnableWindow(g.keepChk, checked(ID_PNG)); break;
                    case ID_START: startJob(); break;
                    case ID_CANCEL: g.cancel = true; break;
                }
            }
            return 0;
        case WM_DROPFILES: {
            HDROP drop = (HDROP)wp;
            UINT n = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
            std::vector<std::wstring> list;
            for (UINT i = 0; i < n; ++i) {
                UINT len = DragQueryFileW(drop, i, nullptr, 0);
                std::wstring p((size_t)len + 1, L'\0');
                DragQueryFileW(drop, i, &p[0], len + 1);
                p.resize(len);
                list.push_back(p);
            }
            DragFinish(drop);
            if (!list.empty() && !g.running) setFiles(list);
            return 0;
        }
        case WM_LOGMSG: {
            std::unique_ptr<std::wstring> s(reinterpret_cast<std::wstring*>(lp));
            appendLog(*s);
            return 0;
        }
        case WM_PROG:
            SendMessageW(g.progress, PBM_SETRANGE32, 0, (LPARAM)(lp > 0 ? lp : 1));
            SendMessageW(g.progress, PBM_SETPOS, wp, 0);
            return 0;
        case WM_DONE:
            g.running = false;
            EnableWindow(g.startBtn, TRUE);
            EnableWindow(g.cancelBtn, FALSE);
            return 0;
        case WM_CLOSE:
            if (g.running &&
                MessageBoxW(hwnd, L"An extraction is still running. Quit anyway?", L"GMad+",
                            MB_YESNO | MB_ICONQUESTION) != IDYES)
                return 0;
            saveSettings();
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE, LPSTR, int show) {
    g.inst = inst;
    OleInitialize(nullptr);
    INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);

    HDC dc = GetDC(nullptr);
    g.dpi = GetDeviceCaps(dc, LOGPIXELSX);
    ReleaseDC(nullptr, dc);
    NONCLIENTMETRICSW ncm = {};
    ncm.cbSize = sizeof(ncm);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    g.font = CreateFontIndirectW(&ncm.lfMessageFont);

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = wndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.hIcon = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXICON),
                                 GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR);
    wc.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                   GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
    if (!wc.hIcon) wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.lpszClassName = L"GMadPlusWindow";
    RegisterClassExW(&wc);

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT r = {0, 0, S(622), S(536)};
    AdjustWindowRect(&r, style, FALSE);
    HWND wnd = CreateWindowExW(WS_EX_ACCEPTFILES, wc.lpszClassName, L"GMad+ - Addon Extractor", style, CW_USEDEFAULT,
                               CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, nullptr, nullptr, inst, nullptr);
    if (!wnd) return 1;
    ShowWindow(wnd, show);
    UpdateWindow(wnd);

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv) {
        std::vector<std::wstring> list;
        for (int i = 1; i < argc; ++i)
            if (argv[i][0] != L'-') list.push_back(argv[i]);
        LocalFree(argv);
        if (!list.empty()) setFiles(list);
    }

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(wnd, &m)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
    return (int)m.wParam;
}
