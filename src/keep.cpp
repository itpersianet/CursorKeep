#define UNICODE
#define _UNICODE
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <commctrl.h>
#include <bcrypt.h>
#include <tlhelp32.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <stdio.h>
extern "C" {
#include "miniz.h"
}
#include <string>
#include <vector>

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "advapi32.lib")

static const wchar_t* kMarker = L"<!-- cursor-rtl-fix -->";
static const char* kMarkerA = "<!-- cursor-rtl-fix -->";
static const char* kVersion = "cursorrtl-version:2";
static const char* kSumKey = "\"vs/code/electron-sandbox/workbench/workbench.html\"";
static const UINT kTray = WM_APP + 1;
static const UINT ID_BACKUP = 1;
static const UINT ID_RESTORE = 2;
static const UINT ID_RTL = 3;
static const UINT ID_UNRTL = 4;
static const UINT ID_FOLDER = 5;
static const UINT ID_EXIT = 6;
static const UINT ID_UNINSTALL = 7;
static const UINT IDC_FOLDER = 101;
static const UINT IDC_BROWSE = 102;
static const UINT IDC_STARTUP = 103;
static const UINT_PTR kRtlTimer = 1;

static HINSTANCE g_inst;
static HMODULE g_module;
BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) g_module = module;
    return TRUE;
}
static HWND g_hwnd;
static HWND g_folder;
static HWND g_startup;
static HWND g_status;
static HICON g_icon;
static NOTIFYICONDATAW g_nid;
static HWND g_bar;
static int g_percent;
static bool g_loading;
static bool g_busy;
static mz_uint64 g_base;
static mz_uint64 g_high;
static mz_uint64 g_total;

static std::wstring AppData() {
    wchar_t b[MAX_PATH];
    SHGetFolderPathW(NULL, CSIDL_APPDATA, NULL, 0, b);
    return b;
}
static std::wstring LocalApp() {
    wchar_t b[MAX_PATH];
    SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, 0, b);
    return b;
}
static std::wstring Profile() {
    wchar_t b[MAX_PATH];
    SHGetFolderPathW(NULL, CSIDL_PROFILE, NULL, 0, b);
    return b;
}
static std::wstring Join(const std::wstring& a, const std::wstring& b) {
    if (a.empty()) return b;
    if (a.back() == L'\\') return a + b;
    return a + L"\\" + b;
}
static bool Exists(const std::wstring& p) {
    return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES;
}
static bool IsDir(const std::wstring& p) {
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}
static std::wstring Long(const std::wstring& p) {
    if (p.size() >= 4 && p.compare(0, 4, L"\\\\?\\") == 0) return p;
    if (p.size() > 2 && p[1] == L':') return L"\\\\?\\" + p;
    return p;
}
static void EnsureDir(const std::wstring& p) {
    if (p.empty()) return;
    std::wstring plain = p;
    if (plain.compare(0, 4, L"\\\\?\\") == 0) plain = plain.substr(4);
    if (IsDir(plain) || IsDir(Long(plain))) return;
    size_t s = plain.find_last_of(L'\\');
    if (s != std::wstring::npos) EnsureDir(plain.substr(0, s));
    CreateDirectoryW(Long(plain).c_str(), NULL);
}
static std::wstring g_copyError;
static bool CopyShared(const std::wstring& from, const std::wstring& to) {
    HANDLE in = CreateFileW(Long(from).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (in == INVALID_HANDLE_VALUE) {
        g_copyError = from + L"\r\n" + std::to_wstring(GetLastError());
        return false;
    }
    HANDLE out = CreateFileW(Long(to).c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (out == INVALID_HANDLE_VALUE) {
        g_copyError = to + L"\r\n" + std::to_wstring(GetLastError());
        CloseHandle(in);
        return false;
    }
    std::vector<BYTE> buf(1 << 20);
    DWORD got = 0, wrote = 0;
    bool ok = true;
    while (ReadFile(in, buf.data(), (DWORD)buf.size(), &got, NULL) && got) {
        if (!WriteFile(out, buf.data(), got, &wrote, NULL) || wrote != got) { ok = false; break; }
    }
    if (!ok) g_copyError = from;
    CloseHandle(in);
    CloseHandle(out);
    return ok;
}
static std::wstring Lower(std::wstring s) {
    for (size_t i = 0; i < s.size(); i++) s[i] = (wchar_t)towlower(s[i]);
    return s;
}
static std::wstring NameOf(const std::wstring& p) {
    size_t s = p.find_last_of(L"\\/");
    return s == std::wstring::npos ? p : p.substr(s + 1);
}
static std::wstring ExtOf(const std::wstring& name) {
    size_t s = name.find_last_of(L'.');
    if (s == std::wstring::npos) return L"";
    return Lower(name.substr(s));
}

static void Balloon(const wchar_t* text) {
    g_nid.uFlags = NIF_INFO;
    wcscpy_s(g_nid.szInfoTitle, L"CursorKeep");
    wcscpy_s(g_nid.szInfo, text);
    Shell_NotifyIconW(NIM_MODIFY, &g_nid);
    g_nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
}

static void PumpUi() {
    MSG m;
    while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
}
static LRESULT CALLBACK BarProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        static HBRUSH track = CreateSolidBrush(RGB(16, 26, 44));
        static HBRUSH accent = CreateSolidBrush(RGB(46, 230, 207));
        FillRect(dc, &rc, track);
        int pct = g_percent;
        if (pct < 0) pct = 0;
        if (pct > 100) pct = 100;
        if (pct > 0) {
            RECT fill = rc;
            fill.right = rc.left + (rc.right - rc.left) * pct / 100;
            FillRect(dc, &fill, accent);
        }
        wchar_t text[16];
        if (g_loading) wcscpy_s(text, L"Loading");
        else swprintf(text, 16, L"%d%%", pct);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, (!g_loading && pct > 50) ? RGB(4, 18, 26) : RGB(238, 243, 255));
        DrawTextW(dc, text, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        EndPaint(hwnd, &ps);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
static void ShowLoading() {
    g_loading = true;
    g_percent = 0;
    if (g_bar) {
        ShowWindow(g_bar, SW_SHOW);
        InvalidateRect(g_bar, NULL, FALSE);
    }
    PumpUi();
}
static void SetBar(int percent) {
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    if (percent > 0) g_loading = false;
    g_percent = percent;
    if (g_bar) {
        ShowWindow(g_bar, SW_SHOW);
        InvalidateRect(g_bar, NULL, FALSE);
    }
    PumpUi();
}
static void NoteBytes(mz_uint64 done) {
    int pct = g_total ? (int)(done * 100 / g_total) : 0;
    static DWORD tick = 0;
    DWORD now = GetTickCount();
    if (pct == g_percent && now - tick < 100) return;
    tick = now;
    SetBar(pct);
}
static void SetStatus(const wchar_t* text);
static void SetProgress(const std::wstring& text) {
    SetStatus(text.c_str());
    PumpUi();
}
static void HideProgress() {
    SetBar(100);
}

static bool CursorRunning() {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W pe;
    pe.dwSize = sizeof(pe);
    bool found = false;
    if (Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, L"Cursor.exe") == 0) { found = true; break; }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return found;
}

static std::string ReadFileA(const std::wstring& path) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return "";
    LARGE_INTEGER sz;
    GetFileSizeEx(h, &sz);
    std::string s;
    if (sz.QuadPart > 0 && sz.QuadPart < 200LL * 1024 * 1024) {
        s.resize((size_t)sz.QuadPart);
        DWORD got = 0;
        ReadFile(h, &s[0], (DWORD)s.size(), &got, NULL);
        s.resize(got);
    }
    CloseHandle(h);
    return s;
}
static bool WriteAtomicA(const std::wstring& path, const std::string& text) {
    std::wstring tmp = path + L".cursorkeep-tmp";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD w = 0;
    BOOL ok = WriteFile(h, text.data(), (DWORD)text.size(), &w, NULL);
    CloseHandle(h);
    if (!ok) { DeleteFileW(tmp.c_str()); return false; }
    if (!MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    return true;
}

static std::string B64(const BYTE* data, ULONG len) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string o;
    for (ULONG i = 0; i < len; i += 3) {
        unsigned n = (unsigned)data[i] << 16;
        if (i + 1 < len) n |= (unsigned)data[i + 1] << 8;
        if (i + 2 < len) n |= data[i + 2];
        o.push_back(t[(n >> 18) & 63]);
        o.push_back(t[(n >> 12) & 63]);
        o.push_back(i + 1 < len ? t[(n >> 6) & 63] : '=');
        o.push_back(i + 2 < len ? t[n & 63] : '=');
    }
    while (!o.empty() && o.back() == '=') o.pop_back();
    return o;
}
static std::string HashFile(const std::wstring& path) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return "";
    BCRYPT_ALG_HANDLE alg = NULL;
    BCRYPT_HASH_HANDLE hash = NULL;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, NULL, 0) != 0) { CloseHandle(h); return ""; }
    DWORD objLen = 0, cb = 0;
    BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, (PUCHAR)&objLen, sizeof(objLen), &cb, 0);
    std::vector<BYTE> obj(objLen), dig(32);
    if (BCryptCreateHash(alg, &hash, obj.data(), objLen, NULL, 0, 0) != 0) { BCryptCloseAlgorithmProvider(alg, 0); CloseHandle(h); return ""; }
    BYTE buf[1 << 16];
    DWORD got = 0;
    while (ReadFile(h, buf, sizeof(buf), &got, NULL) && got) BCryptHashData(hash, buf, got, 0);
    BCryptFinishHash(hash, dig.data(), 32, 0);
    BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(alg, 0);
    CloseHandle(h);
    return B64(dig.data(), 32);
}

static bool PutChecksum(const std::wstring& product, const std::string& hash) {
    std::string text = ReadFileA(product);
    size_t k = text.find(kSumKey);
    if (k == std::string::npos) return false;
    size_t q1 = text.find('"', k + strlen(kSumKey));
    if (q1 == std::string::npos) return false;
    size_t colon = text.find(':', k + strlen(kSumKey));
    q1 = text.find('"', colon);
    if (q1 == std::string::npos) return false;
    size_t q2 = text.find('"', q1 + 1);
    if (q2 == std::string::npos) return false;
    text.replace(q1 + 1, q2 - q1 - 1, hash);
    return WriteAtomicA(product, text);
}
static std::string CurrentChecksum(const std::wstring& product) {
    std::string text = ReadFileA(product);
    size_t k = text.find(kSumKey);
    if (k == std::string::npos) return "";
    size_t colon = text.find(':', k + strlen(kSumKey));
    if (colon == std::string::npos) return "";
    size_t q1 = text.find('"', colon);
    if (q1 == std::string::npos) return "";
    size_t q2 = text.find('"', q1 + 1);
    if (q2 == std::string::npos) return "";
    return text.substr(q1 + 1, q2 - q1 - 1);
}

static std::string StripBlock(std::string html) {
    for (;;) {
        size_t a = html.find(kMarkerA);
        if (a == std::string::npos) break;
        size_t b = html.find("</style>", a);
        if (b == std::string::npos) break;
        size_t start = a;
        if (start >= 2 && html[start - 2] == '\r' && html[start - 1] == '\n') start -= 2;
        else if (start >= 1 && html[start - 1] == '\n') start -= 1;
        html.erase(start, b + 8 - start);
    }
    return html;
}

static std::string LoadCss() {
    HRSRC r = FindResourceW(g_module, L"RTLCSS", L"DATA");
    if (!r) return "";
    HGLOBAL g = LoadResource(g_module, r);
    DWORD n = SizeofResource(g_module, r);
    const char* p = (const char*)LockResource(g);
    return std::string(p, p + n);
}

struct Install {
    std::wstring root, html, product, backup;
};
static void AddRoot(std::vector<std::wstring>& roots, const std::wstring& root) {
    if (!IsDir(root)) return;
    std::wstring full = root;
    for (size_t i = 0; i < roots.size(); i++) if (_wcsicmp(roots[i].c_str(), full.c_str()) == 0) return;
    roots.push_back(full);
}
static std::vector<Install> FindInstalls() {
    std::vector<std::wstring> roots;
    AddRoot(roots, Join(LocalApp(), L"Programs\\cursor"));
    wchar_t pf[MAX_PATH], pf86[MAX_PATH];
    SHGetFolderPathW(NULL, CSIDL_PROGRAM_FILES, NULL, 0, pf);
    SHGetFolderPathW(NULL, CSIDL_PROGRAM_FILESX86, NULL, 0, pf86);
    AddRoot(roots, Join(pf, L"cursor"));
    AddRoot(roots, Join(pf, L"Cursor"));
    AddRoot(roots, Join(pf86, L"cursor"));
    AddRoot(roots, Join(pf86, L"Cursor"));
    std::vector<Install> out;
    for (size_t i = 0; i < roots.size(); i++) {
        Install n;
        n.root = roots[i];
        n.html = Join(n.root, L"resources\\app\\out\\vs\\code\\electron-sandbox\\workbench\\workbench.html");
        n.product = Join(n.root, L"resources\\app\\product.json");
        if (!Exists(n.html) || !Exists(n.product)) continue;
        std::string id = HashFile(n.product).substr(0, 8);
        std::wstring wid(id.begin(), id.end());
        n.backup = Join(Join(LocalApp(), L"CursorKeep\\rtl"), wid);
        out.push_back(n);
    }
    return out;
}

static bool ApplyOne(const Install& n, bool* changed, std::wstring* message) {
    *changed = false;
    std::string html = ReadFileA(n.html);
    if (html.empty()) { *message = L"Could not read the chat page."; return false; }
    if (html.find(kVersion) != std::string::npos) {
        std::string hash = HashFile(n.html);
        if (!hash.empty() && hash == CurrentChecksum(n.product)) {
            *message = L"Right-to-left is already applied.";
            return true;
        }
        if (hash.empty() || !PutChecksum(n.product, hash)) {
            *message = L"Right-to-left is applied, but the file stamp could not be updated.";
            return false;
        }
        *changed = true;
        *message = L"Right-to-left is applied. The file stamp was corrected.";
        return true;
    }
    bool had = html.find(kMarkerA) != std::string::npos;
    if (!had) {
        EnsureDir(n.backup);
        std::wstring hb = Join(n.backup, L"workbench.html");
        if (!Exists(hb)) CopyFileW(n.html.c_str(), hb.c_str(), TRUE);
        std::wstring sb = Join(n.backup, L"checksum.txt");
        if (!Exists(sb)) {
            std::string product = ReadFileA(n.product);
            size_t k = product.find(kSumKey);
            if (k != std::string::npos) {
                size_t colon = product.find(':', k + strlen(kSumKey));
                size_t q1 = product.find('"', colon);
                size_t q2 = product.find('"', q1 + 1);
                if (q1 != std::string::npos && q2 != std::string::npos) {
                    std::string old = product.substr(q1 + 1, q2 - q1 - 1);
                    WriteAtomicA(sb, old);
                }
            }
        }
    }
    std::string stripped = StripBlock(html);
    size_t head = stripped.find("</head>");
    if (head == std::string::npos) { *message = L"Could not find where to insert the style."; return false; }
    std::string css = LoadCss();
    if (css.empty()) { *message = L"The right-to-left style is missing from the program."; return false; }
    std::string block = std::string("\r\n") + kMarkerA + "\r\n<style id=\"cursor-rtl-fix\">\r\n" + css + "\r\n</style>\r\n";
    stripped.insert(head, block);
    if (!WriteAtomicA(n.html, stripped)) { *message = L"Could not write the chat page."; return false; }
    std::string hash = HashFile(n.html);
    if (!PutChecksum(n.product, hash)) { *changed = true; *message = L"The style was written, but the file stamp was not updated."; return false; }
    *changed = true;
    *message = L"Applied. Quit Cursor completely, then open it again.";
    return true;
}
static bool RemoveOne(const Install& n, std::wstring* message) {
    std::wstring hb = Join(n.backup, L"workbench.html");
    std::wstring sb = Join(n.backup, L"checksum.txt");
    if (Exists(hb)) CopyFileW(hb.c_str(), n.html.c_str(), FALSE);
    else {
        std::string html = StripBlock(ReadFileA(n.html));
        if (!WriteAtomicA(n.html, html)) { *message = L"Could not remove the style."; return false; }
    }
    if (Exists(sb)) {
        std::string old = ReadFileA(sb);
        while (!old.empty() && (old.back() == '\r' || old.back() == '\n' || old.back() == ' ')) old.pop_back();
        PutChecksum(n.product, old);
    } else PutChecksum(n.product, HashFile(n.html));
    *message = L"Removed. Quit Cursor completely, then open it again.";
    return true;
}

static std::wstring RegGet(const wchar_t* name) {
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\ITPersian\\CursorKeep", 0, KEY_READ, &k) != 0) return L"";
    wchar_t b[1024];
    DWORD n = sizeof(b), t = 0;
    if (RegQueryValueExW(k, name, NULL, &t, (LPBYTE)b, &n) != 0) { RegCloseKey(k); return L""; }
    RegCloseKey(k);
    return b;
}
static void RegSet(const wchar_t* name, const std::wstring& value) {
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\ITPersian\\CursorKeep", 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL) != 0) return;
    RegSetValueExW(k, name, 0, REG_SZ, (const BYTE*)value.c_str(), (DWORD)((value.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
}
static std::wstring DefaultBackupRoot() {
    std::wstring one = Join(Profile(), L"OneDrive\\CursorKeep");
    if (IsDir(Join(Profile(), L"OneDrive"))) return one;
    return Join(Profile(), L"CursorKeep");
}
static std::wstring DirOf(const std::wstring& path) {
    if (path.empty()) return DefaultBackupRoot();
    if (IsDir(path)) return path;
    size_t slash = path.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return DefaultBackupRoot();
    return path.substr(0, slash);
}
static bool IsAutoName(const std::wstring& path) {
    std::wstring name = NameOf(path);
    if (_wcsicmp(name.c_str(), L"CursorKeep.cursorkeep") == 0) return true;
    if (name.size() < 22 || _wcsnicmp(name.c_str(), L"CursorKeep-", 11) != 0) return false;
    return _wcsicmp(name.c_str() + name.size() - 11, L".cursorkeep") == 0;
}
static std::wstring Stamp();
static std::wstring DatedBackup(const std::wstring& dir) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t name[40];
    swprintf(name, 40, L"CursorKeep-%04u-%02u-%02u.cursorkeep", st.wYear, st.wMonth, st.wDay);
    std::wstring path = Join(dir, name);
    if (!Exists(path)) return path;
    return Join(dir, L"CursorKeep-" + Stamp() + L".cursorkeep");
}
static std::wstring FreshBackupPath(const std::wstring& current) {
    if (!current.empty() && !IsDir(current) && !IsAutoName(current)) return current;
    return DatedBackup(DirOf(current));
}
static std::wstring BackupFile() {
    std::wstring s = RegGet(L"BackupFile");
    if (s.empty()) s = Join(DefaultBackupRoot(), L"CursorKeep.cursorkeep");
    return FreshBackupPath(s);
}
static std::string WideUtf8(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), NULL, 0, NULL, NULL);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, NULL, NULL);
    return s;
}
static std::wstring Utf8Wide(const char* s) {
    if (!s || !s[0]) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s, -1, &w[0], n);
    if (!w.empty() && w.back() == 0) w.pop_back();
    return w;
}
static std::string ArchiveName(const std::wstring& rel) {
    std::wstring s = rel;
    for (size_t i = 0; i < s.size(); i++) if (s[i] == L'\\') s[i] = L'/';
    if (s.compare(0, 5, L"pack/") == 0) s = s.substr(5);
    return WideUtf8(s);
}
struct ZipRead {
    HANDLE file;
};
static size_t ZipReadAt(void* opaque, mz_uint64 ofs, void* buf, size_t n) {
    ZipRead* z = (ZipRead*)opaque;
    LARGE_INTEGER li;
    li.QuadPart = (LONGLONG)ofs;
    if (!SetFilePointerEx(z->file, li, NULL, FILE_BEGIN)) return 0;
    DWORD got = 0;
    DWORD want = n > 0x40000000u ? 0x40000000u : (DWORD)n;
    if (!ReadFile(z->file, buf, want, &got, NULL)) return 0;
    if ((mz_uint64)ofs + got > g_high) g_high = (mz_uint64)ofs + got;
    NoteBytes(g_base + g_high);
    return got;
}
struct ZipWrite {
    HANDLE file;
};
static size_t ZipWriteAt(void* opaque, mz_uint64, const void* buf, size_t n) {
    ZipWrite* z = (ZipWrite*)opaque;
    DWORD wrote = 0;
    DWORD want = n > 0x40000000u ? 0x40000000u : (DWORD)n;
    if (!WriteFile(z->file, buf, want, &wrote, NULL) || wrote != want) return 0;
    g_base += wrote;
    NoteBytes(g_base);
    return wrote;
}
static std::wstring DestForEntry(const std::wstring& name) {
    std::wstring n = name;
    for (size_t i = 0; i < n.size(); i++) if (n[i] == L'/') n[i] = L'\\';
    if (n.compare(0, 15, L"appdata\\Cursor\\") == 0) return Join(AppData(), n.substr(8));
    if (n.compare(0, 5, L"home\\") == 0) return Join(Profile(), n.substr(5));
    if (n.compare(0, 13, L"local\\Cursor\\") == 0) return Join(LocalApp(), n.substr(6));
    return L"";
}

static bool SkipHomeDir(const std::wstring& name) {
    std::wstring n = Lower(name);
    return n == L"ai-tracking" || n == L"browser-logs";
}
static bool SkipSsh(const std::wstring& name) {
    if (!name.empty() && name[0] == L'_') return true;
    std::wstring e = ExtOf(name);
    return e == L".py" || e == L".sql" || e == L".html" || e == L".mjs" || e == L".txt" || e == L".json" || e == L".js";
}

struct Job {
    std::wstring from, to;
};
static void AddFile(std::vector<Job>& jobs, const std::wstring& from, const std::wstring& to) {
    if (!Exists(from) || IsDir(from)) return;
    Job j;
    j.from = from;
    j.to = to;
    jobs.push_back(j);
}
static void PumpSometimes();
static void AddDir(std::vector<Job>& jobs, const std::wstring& from, const std::wstring& to, bool ssh, bool home) {
    if (!IsDir(from)) return;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(Join(from, L"*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        PumpSometimes();
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        std::wstring name = fd.cFileName;
        if (ssh && SkipSsh(name)) continue;
        if (home && (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && SkipHomeDir(name)) continue;
        std::wstring a = Join(from, name);
        std::wstring b = Join(to, name);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) AddDir(jobs, a, b, ssh, home);
        else AddFile(jobs, a, b);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static void PumpSometimes() {
    static DWORD tick = 0;
    DWORD now = GetTickCount();
    if (now - tick < 100) return;
    tick = now;
    PumpUi();
}
static void CollectBackup(const std::wstring& dest, std::vector<Job>& jobs) {
    std::wstring user = Join(AppData(), L"Cursor\\User");
    std::wstring gs = Join(user, L"globalStorage");
    const wchar_t* files[] = { L"state.vscdb", L"state.vscdb.backup", L"state.vscdb-wal", L"state.vscdb-shm", L"storage.json" };
    for (int i = 0; i < 5; i++) AddFile(jobs, Join(gs, files[i]), Join(Join(dest, L"appdata\\Cursor\\User\\globalStorage"), files[i]));
    AddDir(jobs, Join(gs, L"anysphere.cursor-agent-worker"), Join(dest, L"appdata\\Cursor\\User\\globalStorage\\anysphere.cursor-agent-worker"), false, false);
    AddFile(jobs, Join(user, L"settings.json"), Join(dest, L"appdata\\Cursor\\User\\settings.json"));
    AddFile(jobs, Join(user, L"keybindings.json"), Join(dest, L"appdata\\Cursor\\User\\keybindings.json"));
    AddDir(jobs, Join(user, L"snippets"), Join(dest, L"appdata\\Cursor\\User\\snippets"), false, false);
    AddDir(jobs, Join(user, L"workspaceStorage"), Join(dest, L"appdata\\Cursor\\User\\workspaceStorage"), false, false);
    AddDir(jobs, Join(Profile(), L".cursor"), Join(dest, L"home\\.cursor"), false, true);
    AddDir(jobs, Join(Profile(), L".ssh"), Join(dest, L"home\\.ssh"), true, false);
    AddDir(jobs, Join(LocalApp(), L"Cursor\\AgentStores"), Join(dest, L"local\\Cursor\\AgentStores"), false, false);
}

static std::wstring Stamp() {
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t b[32];
    swprintf(b, 32, L"%04u-%02u-%02u-%02u%02u", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);
    return b;
}
static void RememberFolder() {
    if (!g_folder) return;
    wchar_t buf[1024];
    GetWindowTextW(g_folder, buf, 1024);
    if (buf[0]) RegSet(L"BackupFile", buf);
}
static void SetStatus(const wchar_t* text) {
    if (g_status) SetWindowTextW(g_status, text);
}
static void SetRun(bool on) {
    HKEY key;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL) != 0) return;
    if (!on) {
        RegDeleteValueW(key, L"CursorKeep");
        RegCloseKey(key);
        return;
    }
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(NULL, path, MAX_PATH);
    std::wstring cmd = L"\"" + std::wstring(path) + L"\" --tray";
    RegSetValueExW(key, L"CursorKeep", 0, REG_SZ, (const BYTE*)cmd.c_str(), (DWORD)((cmd.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
}
static void DoUninstall() {
    if (MessageBoxW(g_hwnd, L"Uninstall CursorKeep from Windows?", L"CursorKeep", MB_OKCANCEL | MB_ICONQUESTION) != IDOK) return;
    HKEY root;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall", 0, KEY_READ, &root) != 0) return;
    wchar_t name[256];
    for (DWORD i = 0; ; i++) {
        DWORD n = 256;
        if (RegEnumKeyExW(root, i, name, &n, NULL, NULL, NULL, NULL) != 0) break;
        HKEY key;
        if (RegOpenKeyExW(root, name, 0, KEY_READ, &key) != 0) continue;
        wchar_t disp[256];
        DWORD sz = sizeof(disp), kind = 0;
        bool match = RegQueryValueExW(key, L"DisplayName", NULL, &kind, (LPBYTE)disp, &sz) == 0 && wcscmp(disp, L"CursorKeep") == 0;
        wchar_t cmd[512];
        sz = sizeof(cmd);
        bool has = match && RegQueryValueExW(key, L"UninstallString", NULL, &kind, (LPBYTE)cmd, &sz) == 0;
        RegCloseKey(key);
        if (!has) continue;
        RegCloseKey(root);
        const wchar_t* arg = wcsstr(cmd, L"/");
        if (!arg) arg = L"/x CursorKeep";
        ShellExecuteW(NULL, L"open", L"msiexec.exe", arg, NULL, SW_SHOWNORMAL);
        DestroyWindow(g_hwnd);
        return;
    }
    RegCloseKey(root);
}
static bool WriteZip(const std::vector<Job>& jobs, const std::wstring& path) {
    size_t slash = path.find_last_of(L'\\');
    if (slash != std::wstring::npos) EnsureDir(path.substr(0, slash));
    FILE* out = _wfopen(path.c_str(), L"wb");
    if (!out) { g_copyError = L"Could not create the backup file."; return false; }
    mz_zip_archive zip;
    memset(&zip, 0, sizeof(zip));
    if (!mz_zip_writer_init_cfile(&zip, out, MZ_ZIP_FLAG_WRITE_ZIP64)) {
        fclose(out);
        g_copyError = L"Could not start the archive.";
        return false;
    }
    const char* manifest = "CursorKeep 1.2.0\n";
    mz_zip_writer_add_mem(&zip, "manifest.txt", manifest, strlen(manifest), MZ_BEST_SPEED);
    g_base = 0;
    g_high = 0;
    g_total = 0;
    SetStatus(L"Measuring backup size...");
    PumpUi();
    for (size_t i = 0; i < jobs.size(); i++) {
        PumpSometimes();
        HANDLE measure = CreateFileW(Long(jobs[i].from).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (measure != INVALID_HANDLE_VALUE) {
            LARGE_INTEGER bytes;
            if (GetFileSizeEx(measure, &bytes)) g_total += (mz_uint64)bytes.QuadPart;
            CloseHandle(measure);
        }
    }
    SetBar(0);
    for (size_t i = 0; i < jobs.size(); i++) {
        SetProgress(NameOf(jobs[i].from) + L"  " + std::to_wstring(i + 1) + L"/" + std::to_wstring(jobs.size()));
        HANDLE in = CreateFileW(Long(jobs[i].from).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (in == INVALID_HANDLE_VALUE) {
            g_copyError = jobs[i].from;
            mz_zip_writer_end(&zip);
            fclose(out);
            DeleteFileW(path.c_str());
            return false;
        }
        LARGE_INTEGER sz;
        GetFileSizeEx(in, &sz);
        ZipRead box;
        box.file = in;
        std::string name = ArchiveName(jobs[i].to);
        mz_bool ok = mz_zip_writer_add_read_buf_callback(&zip, name.c_str(), ZipReadAt, &box, (mz_uint64)sz.QuadPart, NULL, NULL, 0, MZ_BEST_SPEED, NULL, 0, NULL, 0);
        CloseHandle(in);
        g_base += (mz_uint64)sz.QuadPart;
        g_high = 0;
        NoteBytes(g_base);
        if (!ok) {
            g_copyError = jobs[i].from;
            mz_zip_writer_end(&zip);
            fclose(out);
            DeleteFileW(path.c_str());
            return false;
        }
    }
    mz_bool fin = mz_zip_writer_finalize_archive(&zip);
    mz_zip_writer_end(&zip);
    fclose(out);
    if (!fin) { g_copyError = path; DeleteFileW(path.c_str()); return false; }
    return true;
}
static bool ReadZip(const std::wstring& path) {
    FILE* in = _wfopen(path.c_str(), L"rb");
    if (!in) { g_copyError = L"Could not open the backup file."; return false; }
    mz_zip_archive zip;
    memset(&zip, 0, sizeof(zip));
    _fseeki64(in, 0, SEEK_END);
    mz_uint64 zsz = (mz_uint64)_ftelli64(in);
    _fseeki64(in, 0, SEEK_SET);
    if (!mz_zip_reader_init_cfile(&zip, in, zsz, 0)) {
        fclose(in);
        g_copyError = L"This is not a CursorKeep backup.";
        return false;
    }
    mz_uint count = mz_zip_reader_get_num_files(&zip);
    g_base = 0;
    g_high = 0;
    g_total = 0;
    for (mz_uint i = 0; i < count; i++) {
        mz_zip_archive_file_stat measure;
        if (mz_zip_reader_file_stat(&zip, i, &measure) && !measure.m_is_directory)
            g_total += measure.m_uncomp_size;
    }
    SetBar(0);
    for (mz_uint i = 0; i < count; i++) {
        mz_zip_archive_file_stat st;
        if (!mz_zip_reader_file_stat(&zip, i, &st)) continue;
        if (st.m_is_directory) continue;
        std::wstring name = Utf8Wide(st.m_filename);
        if (name == L"manifest.txt") continue;
        if (name.find(L"..") != std::wstring::npos) continue;
        std::wstring dest = DestForEntry(name);
        if (dest.empty()) continue;
        SetProgress(NameOf(dest) + L"  " + std::to_wstring(i + 1) + L"/" + std::to_wstring(count));
        size_t slash = dest.find_last_of(L'\\');
        if (slash != std::wstring::npos) EnsureDir(dest.substr(0, slash));
        HANDLE out = CreateFileW(Long(dest).c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (out == INVALID_HANDLE_VALUE) {
            g_copyError = dest;
            mz_zip_reader_end(&zip);
            fclose(in);
            return false;
        }
        ZipWrite box;
        box.file = out;
        mz_bool ok = mz_zip_reader_extract_to_callback(&zip, i, ZipWriteAt, &box, 0);
        CloseHandle(out);
        if (!ok) {
            g_copyError = dest;
            mz_zip_reader_end(&zip);
            fclose(in);
            return false;
        }
    }
    mz_zip_reader_end(&zip);
    fclose(in);
    return true;
}
static const wchar_t* kIdle = L"Closing this window keeps CursorKeep in the tray.";
static void HideBar() {
    g_loading = false;
    g_percent = 0;
    if (g_bar) ShowWindow(g_bar, SW_HIDE);
}
static void SetBusy(bool busy) {
    g_busy = busy;
    const UINT ids[] = { ID_BACKUP, ID_RESTORE, ID_RTL, ID_UNRTL, IDC_BROWSE, IDC_FOLDER };
    for (int i = 0; i < 6; i++) {
        HWND h = GetDlgItem(g_hwnd, ids[i]);
        if (h) EnableWindow(h, busy ? FALSE : TRUE);
    }
    PumpUi();
}
struct BusyLock {
    BusyLock() { SetBusy(true); }
    ~BusyLock() { SetBusy(false); }
};
static void DoBackup() {
    if (g_busy) return;
    std::wstring dest;
    if (g_folder) {
        wchar_t buf[1024];
        GetWindowTextW(g_folder, buf, 1024);
        if (buf[0]) dest = buf;
    }
    if (dest.empty()) dest = BackupFile();
    if (dest.size() < 11 || _wcsicmp(dest.c_str() + dest.size() - 11, L".cursorkeep") != 0)
        dest += L".cursorkeep";
    if (IsDir(dest) || IsAutoName(dest)) dest = DatedBackup(DirOf(dest));
    if (g_folder) SetWindowTextW(g_folder, dest.c_str());
    RememberFolder();
    SetStatus((L"Creating " + NameOf(dest)).c_str());
    ShowLoading();
    PumpUi();
    if (Exists(dest)) {
        if (MessageBoxW(g_hwnd, L"Replace the existing backup file?", L"CursorKeep", MB_OKCANCEL | MB_ICONQUESTION) != IDOK) {
            SetStatus(kIdle);
            HideBar();
            return;
        }
    }
    BusyLock lock;
    SetStatus(L"Collecting files...");
    PumpUi();
    std::vector<Job> jobs;
    CollectBackup(L"pack", jobs);
    if (jobs.empty()) {
        MessageBoxW(g_hwnd, L"Nothing was found to back up.", L"CursorKeep", MB_OK);
        SetStatus(kIdle);
        HideBar();
        return;
    }
    bool ok = WriteZip(jobs, dest);
    if (ok) SetBar(100);
    if (!ok) {
        MessageBoxW(g_hwnd, (L"The backup stopped at:\r\n" + g_copyError).c_str(), L"CursorKeep", MB_OK | MB_ICONWARNING);
        SetStatus(L"Backup stopped.");
        return;
    }
    RegSet(L"BackupFile", dest);
    if (g_folder) SetWindowTextW(g_folder, dest.c_str());
    SetStatus(L"Backup file is ready.");
    Balloon(L"Backup file is ready.");
}

static bool PickRestoreFile(wchar_t* path) {
    path[0] = 0;
    OPENFILENAMEW ofn;
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_hwnd;
    ofn.lpstrFilter = L"CursorKeep backup\0*.cursorkeep\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = 1024;
    ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    ofn.lpstrTitle = L"Choose a backup file";
    return GetOpenFileNameW(&ofn) == TRUE;
}
static bool Md5Hex(const std::string& data, std::string* hex) {
    BCRYPT_ALG_HANDLE alg = NULL;
    BCRYPT_HASH_HANDLE hash = NULL;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_MD5_ALGORITHM, NULL, 0) != 0) return false;
    DWORD objLen = 0, cb = 0;
    if (BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, (PUCHAR)&objLen, sizeof(objLen), &cb, 0) != 0) {
        BCryptCloseAlgorithmProvider(alg, 0);
        return false;
    }
    std::vector<BYTE> obj(objLen);
    BYTE digest[16];
    bool ok = BCryptCreateHash(alg, &hash, obj.data(), objLen, NULL, 0, 0) == 0
        && BCryptHashData(hash, (PUCHAR)data.data(), (ULONG)data.size(), 0) == 0
        && BCryptFinishHash(hash, digest, 16, 0) == 0;
    if (hash) BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(alg, 0);
    if (!ok) return false;
    static const char* digits = "0123456789abcdef";
    hex->clear();
    for (int i = 0; i < 16; i++) {
        hex->push_back(digits[digest[i] >> 4]);
        hex->push_back(digits[digest[i] & 15]);
    }
    return true;
}
static int HexNibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
static std::string UrlDecode(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '%' && i + 2 < s.size()) {
            int a = HexNibble(s[i + 1]), b = HexNibble(s[i + 2]);
            if (a >= 0 && b >= 0) {
                o.push_back((char)(a * 16 + b));
                i += 2;
                continue;
            }
        }
        o.push_back(s[i]);
    }
    return o;
}
static std::wstring FileUriToPath(const std::string& uri) {
    if (uri.size() < 8 || _strnicmp(uri.c_str(), "file://", 7) != 0) return L"";
    std::string decoded = UrlDecode(uri.substr(7));
    if (decoded.size() >= 3 && decoded[0] == '/' && decoded[2] == ':') decoded = decoded.substr(1);
    for (size_t i = 0; i < decoded.size(); i++) if (decoded[i] == '/') decoded[i] = '\\';
    if (decoded.size() >= 2 && decoded[1] == ':') decoded[0] = (char)tolower((unsigned char)decoded[0]);
    return Utf8Wide(decoded.c_str());
}
static std::string JsonString(const std::string& text, const char* key) {
    std::string mark = std::string("\"") + key + "\"";
    size_t i = text.find(mark);
    if (i == std::string::npos) return "";
    i = text.find(':', i + mark.size());
    if (i == std::string::npos) return "";
    i = text.find('"', i);
    if (i == std::string::npos) return "";
    std::string o;
    for (size_t j = i + 1; j < text.size(); j++) {
        if (text[j] == '\\' && j + 1 < text.size()) {
            o.push_back(text[j + 1]);
            j++;
            continue;
        }
        if (text[j] == '"') break;
        o.push_back(text[j]);
    }
    return o;
}
static bool BirthMillis(const std::wstring& path, std::string* out) {
    WIN32_FILE_ATTRIBUTE_DATA info;
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info)) return false;
    ULARGE_INTEGER ft;
    ft.LowPart = info.ftCreationTime.dwLowDateTime;
    ft.HighPart = info.ftCreationTime.dwHighDateTime;
    const unsigned long long epoch = 116444736000000000ULL;
    if (ft.QuadPart < epoch) return false;
    *out = std::to_string((ft.QuadPart - epoch) / 10000ULL);
    return true;
}
static bool FolderWorkspaceId(const std::string& folderUri, std::string* id) {
    std::wstring path = FileUriToPath(folderUri);
    if (path.empty() || !IsDir(path)) return false;
    std::string born;
    if (!BirthMillis(path, &born)) return false;
    return Md5Hex(WideUtf8(path) + born, id);
}

struct SqliteApi {
    HMODULE lib;
    int (*open16)(const void*, void**);
    int (*close)(void*);
    int (*prepare)(void*, const void*, int, void**, const void**);
    int (*step)(void*);
    int (*finalize)(void*);
    int (*bind)(void*, int, const void*, int, void*);
    const wchar_t* (*text)(void*, int);
    int (*exec)(void*, const char*, void*, void*, char**);
    int (*busy)(void*, int);
    const wchar_t* (*errmsg)(void*);
};
static bool LoadSqlite(SqliteApi* api) {
    memset(api, 0, sizeof(*api));
    api->lib = LoadLibraryW(L"winsqlite3.dll");
    if (!api->lib) return false;
    api->open16 = (int (*)(const void*, void**))GetProcAddress(api->lib, "sqlite3_open16");
    api->close = (int (*)(void*))GetProcAddress(api->lib, "sqlite3_close");
    api->prepare = (int (*)(void*, const void*, int, void**, const void**))GetProcAddress(api->lib, "sqlite3_prepare16_v2");
    api->step = (int (*)(void*))GetProcAddress(api->lib, "sqlite3_step");
    api->finalize = (int (*)(void*))GetProcAddress(api->lib, "sqlite3_finalize");
    api->bind = (int (*)(void*, int, const void*, int, void*))GetProcAddress(api->lib, "sqlite3_bind_text16");
    api->text = (const wchar_t* (*)(void*, int))GetProcAddress(api->lib, "sqlite3_column_text16");
    api->exec = (int (*)(void*, const char*, void*, void*, char**))GetProcAddress(api->lib, "sqlite3_exec");
    api->busy = (int (*)(void*, int))GetProcAddress(api->lib, "sqlite3_busy_timeout");
    api->errmsg = (const wchar_t* (*)(void*))GetProcAddress(api->lib, "sqlite3_errmsg16");
    if (!api->open16 || !api->close || !api->prepare || !api->step || !api->finalize || !api->bind || !api->text || !api->exec) {
        FreeLibrary(api->lib);
        api->lib = NULL;
        return false;
    }
    return true;
}
static void ReplaceAll(std::wstring& s, const std::wstring& from, const std::wstring& to) {
    if (from.empty()) return;
    size_t i = 0;
    while ((i = s.find(from, i)) != std::wstring::npos) {
        s.replace(i, from.size(), to);
        i += to.size();
    }
}
static bool RebindChats(const std::wstring& dbPath, const std::wstring& workspaceRoot, int* moved, std::wstring* why) {
    *moved = 0;
    if (why) why->clear();
    if (!Exists(dbPath) || !IsDir(workspaceRoot)) return true;
    struct Move { std::wstring from, to, json; };
    std::vector<Move> moves;
    WIN32_FIND_DATAW fd;
    HANDLE find = FindFirstFileW(Join(workspaceRoot, L"*").c_str(), &fd);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
            std::wstring dir = Join(workspaceRoot, fd.cFileName);
            std::string meta = ReadFileA(Join(dir, L"workspace.json"));
            std::string folder = JsonString(meta, "folder");
            if (folder.compare(0, 5, "file:") != 0) continue;
            std::string current;
            if (!FolderWorkspaceId(folder, &current)) continue;
            std::wstring now = Utf8Wide(current.c_str());
            if (now == fd.cFileName) continue;
            Move m;
            m.from = fd.cFileName;
            m.to = now;
            m.json = Join(dir, L"workspace.json");
            moves.push_back(m);
        } while (FindNextFileW(find, &fd));
        FindClose(find);
    }
    if (moves.empty()) return true;
    SqliteApi sql;
    if (!LoadSqlite(&sql)) {
        if (why) *why = L"Windows SQLite was not found.";
        return false;
    }
    void* db = NULL;
    void (*transient)(void*) = (void (*)(void*))-1;
    bool ok = true;
    if (sql.open16(dbPath.c_str(), &db) != 0 || !db) {
        if (why) *why = L"Could not open the chat database.";
        if (db) sql.close(db);
        FreeLibrary(sql.lib);
        return false;
    }
    if (sql.busy) sql.busy(db, 60000);
    if (sql.exec(db, "BEGIN IMMEDIATE", NULL, NULL, NULL) != 0) {
        if (why && sql.errmsg) *why = sql.errmsg(db);
        sql.close(db);
        FreeLibrary(sql.lib);
        return false;
    }
    for (size_t i = 0; i < moves.size() && ok; i++) {
        void* select = NULL;
        if (sql.prepare(db, L"SELECT composerId, value FROM composerHeaders WHERE workspaceId = ?", -1, &select, NULL) != 0) {
            ok = false;
            if (why && sql.errmsg) *why = sql.errmsg(db);
            break;
        }
        sql.bind(select, 1, moves[i].from.c_str(), -1, transient);
        struct Hit { std::wstring id, value; };
        std::vector<Hit> hits;
        while (sql.step(select) == 100) {
            Hit h;
            const wchar_t* id = sql.text(select, 0);
            const wchar_t* value = sql.text(select, 1);
            if (id) h.id = id;
            if (value) h.value = value;
            hits.push_back(h);
        }
        sql.finalize(select);
        for (size_t h = 0; h < hits.size() && ok; h++) {
            ReplaceAll(hits[h].value, moves[i].from, moves[i].to);
            void* update = NULL;
            if (sql.prepare(db, L"UPDATE composerHeaders SET workspaceId = ?, value = ? WHERE composerId = ?", -1, &update, NULL) != 0) {
                ok = false;
                if (why && sql.errmsg) *why = sql.errmsg(db);
                break;
            }
            sql.bind(update, 1, moves[i].to.c_str(), -1, transient);
            sql.bind(update, 2, hits[h].value.c_str(), -1, transient);
            sql.bind(update, 3, hits[h].id.c_str(), -1, transient);
            if (sql.step(update) != 101) {
                ok = false;
                if (why && sql.errmsg) *why = sql.errmsg(db);
            } else (*moved)++;
            sql.finalize(update);
        }
        if (!ok) break;
        std::wstring dest = Join(workspaceRoot, moves[i].to);
        EnsureDir(dest);
        std::wstring destJson = Join(dest, L"workspace.json");
        if (!Exists(destJson) && Exists(moves[i].json)) CopyFileW(moves[i].json.c_str(), destJson.c_str(), TRUE);
    }
    if (ok) ok = sql.exec(db, "COMMIT", NULL, NULL, NULL) == 0;
    else sql.exec(db, "ROLLBACK", NULL, NULL, NULL);
    if (!ok && why && why->empty() && sql.errmsg) *why = sql.errmsg(db);
    sql.close(db);
    FreeLibrary(sql.lib);
    return ok;
}

static void DoRestore() {
    if (g_busy) return;
    wchar_t picked[1024];
    SetStatus(L"Choose a backup file.");
    if (!PickRestoreFile(picked)) {
        SetStatus(kIdle);
        return;
    }
    if (CursorRunning()) {
        MessageBoxW(g_hwnd, L"Cursor is open. Quit it completely before restoring.", L"CursorKeep", MB_OK | MB_ICONINFORMATION);
        SetStatus(kIdle);
        return;
    }
    std::wstring pick = picked;
    SetStatus(L"Restoring...");
    ShowLoading();
    BusyLock lock;
    bool ok = ReadZip(pick);
    if (ok) SetBar(100);
    if (!ok) {
        SetStatus(L"Restore stopped.");
        MessageBoxW(g_hwnd, (L"Restore stopped at:\r\n" + g_copyError).c_str(), L"CursorKeep", MB_OK | MB_ICONWARNING);
        return;
    }
    SetStatus(L"Relinking chats to the current project folders.");
    int moved = 0;
    std::wstring relinkWhy;
    bool relinked = RebindChats(
        Join(Join(AppData(), L"Cursor\\User\\globalStorage"), L"state.vscdb"),
        Join(Join(AppData(), L"Cursor\\User"), L"workspaceStorage"),
        &moved, &relinkWhy);
    if (!relinked) {
        SetStatus(L"Files are back. Chat list relink failed.");
        MessageBoxW(g_hwnd, (L"Files are back. Chat list relink failed:\r\n" + relinkWhy).c_str(), L"CursorKeep", MB_OK | MB_ICONWARNING);
        return;
    }
    SetStatus(L"Restored. Chat lists follow the current folders. Sign in once.");
    Balloon(L"Restored. Chat lists follow the current folders. Sign in once.");
}
struct RtlSeen {
    std::wstring html;
    std::wstring product;
    FILETIME htmlTime;
    FILETIME productTime;
    DWORD htmlSize;
    DWORD productSize;
    bool used;
};
static RtlSeen g_rtlSeen[4];

static bool SameStamp(const std::wstring& path, const FILETIME& time, DWORD size) {
    WIN32_FILE_ATTRIBUTE_DATA info;
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info)) return false;
    return info.nFileSizeLow == size && CompareFileTime(&info.ftLastWriteTime, &time) == 0;
}
static bool RtlUnchanged(const Install& n) {
    for (int i = 0; i < 4; i++) {
        if (!g_rtlSeen[i].used || g_rtlSeen[i].html != n.html) continue;
        return SameStamp(n.html, g_rtlSeen[i].htmlTime, g_rtlSeen[i].htmlSize)
            && SameStamp(n.product, g_rtlSeen[i].productTime, g_rtlSeen[i].productSize);
    }
    return false;
}
static void RememberRtl(const Install& n) {
    WIN32_FILE_ATTRIBUTE_DATA html;
    WIN32_FILE_ATTRIBUTE_DATA product;
    if (!GetFileAttributesExW(n.html.c_str(), GetFileExInfoStandard, &html)) return;
    if (!GetFileAttributesExW(n.product.c_str(), GetFileExInfoStandard, &product)) return;
    int slot = -1;
    int freeSlot = -1;
    for (int i = 0; i < 4; i++) {
        if (g_rtlSeen[i].used && g_rtlSeen[i].html == n.html) { slot = i; break; }
        if (!g_rtlSeen[i].used && freeSlot < 0) freeSlot = i;
    }
    if (slot < 0) slot = freeSlot >= 0 ? freeSlot : 0;
    g_rtlSeen[slot].used = true;
    g_rtlSeen[slot].html = n.html;
    g_rtlSeen[slot].product = n.product;
    g_rtlSeen[slot].htmlTime = html.ftLastWriteTime;
    g_rtlSeen[slot].productTime = product.ftLastWriteTime;
    g_rtlSeen[slot].htmlSize = html.nFileSizeLow;
    g_rtlSeen[slot].productSize = product.nFileSizeLow;
}
static void ClearRtlSeen(const std::wstring& html) {
    for (int i = 0; i < 4; i++) if (g_rtlSeen[i].html == html) g_rtlSeen[i].used = false;
}
static void AdoptExistingRtl() {
    if (!RegGet(L"Rtl").empty()) return;
    std::vector<Install> all = FindInstalls();
    for (size_t i = 0; i < all.size(); i++) {
        std::string html = ReadFileA(all[i].html);
        if (html.find(kVersion) != std::string::npos) {
            RegSet(L"Rtl", L"1");
            return;
        }
    }
}
static void MaintainRtl() {
    if (g_busy) return;
    if (RegGet(L"Rtl") != L"1") return;
    std::vector<Install> all = FindInstalls();
    for (size_t i = 0; i < all.size(); i++) {
        if (RtlUnchanged(all[i])) continue;
        bool changed = false;
        std::wstring msg;
        if (!ApplyOne(all[i], &changed, &msg)) continue;
        RememberRtl(all[i]);
        if (changed && g_nid.hWnd) Balloon(L"Right-to-left was written again. It shows after Cursor is opened again.");
    }
}
static void DoRtl(bool apply) {
    std::vector<Install> all = FindInstalls();
    if (all.empty()) {
        MessageBoxW(g_hwnd, L"Cursor installation was not found.", L"CursorKeep", MB_OK);
        return;
    }
    SetStatus(apply ? L"Applying right-to-left..." : L"Removing right-to-left...");
    PumpUi();
    std::wstring msg;
    bool changed = false;
    bool ok = apply ? ApplyOne(all[0], &changed, &msg) : RemoveOne(all[0], &msg);
    SetStatus(msg.c_str());
    if (ok) {
        RegSet(L"Rtl", apply ? L"1" : L"0");
        if (apply) RememberRtl(all[0]);
        else ClearRtlSeen(all[0].html);
    }
    MessageBoxW(g_hwnd, msg.c_str(), L"CursorKeep", MB_OK | (ok ? MB_ICONINFORMATION : MB_ICONWARNING));
}
static void ChooseFile() {
    wchar_t path[1024];
    path[0] = 0;
    if (g_folder) GetWindowTextW(g_folder, path, 1024);
    if (!path[0]) wcscpy_s(path, BackupFile().c_str());
    OPENFILENAMEW ofn;
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_hwnd;
    ofn.lpstrFilter = L"CursorKeep backup\0*.cursorkeep\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = 1024;
    ofn.lpstrDefExt = L"cursorkeep";
    ofn.Flags = OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT;
    ofn.lpstrTitle = L"Backup file";
    if (!GetSaveFileNameW(&ofn)) return;
    RegSet(L"BackupFile", path);
    if (g_folder) SetWindowTextW(g_folder, path);
}

static HMENU BuildMenu() {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, ID_BACKUP, L"Backup");
    AppendMenuW(m, MF_STRING, ID_RESTORE, L"Restore");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, ID_RTL, L"Apply right-to-left");
    AppendMenuW(m, MF_STRING, ID_UNRTL, L"Remove right-to-left");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, ID_FOLDER, L"Settings");
    AppendMenuW(m, MF_STRING, ID_EXIT, L"Exit");
    return m;
}
static BOOL CALLBACK SetChildFont(HWND child, LPARAM font) {
    SendMessageW(child, WM_SETFONT, (WPARAM)font, TRUE);
    return TRUE;
}
static void ShowSettings() {
    ShowWindow(g_hwnd, SW_SHOW);
    ShowWindow(g_hwnd, SW_RESTORE);
    SetForegroundWindow(g_hwnd);
}
static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_CREATE) {
        CreateWindowW(L"STATIC", L"CursorKeep", WS_CHILD | WS_VISIBLE, 28, 22, 280, 32, hwnd, (HMENU)(UINT_PTR)200, g_inst, NULL);
        CreateWindowW(L"STATIC", L"One compressed file for chats, settings, and SSH keys.", WS_CHILD | WS_VISIBLE, 28, 58, 560, 22, hwnd, (HMENU)(UINT_PTR)201, g_inst, NULL);
        CreateWindowW(L"STATIC", L"Backup file", WS_CHILD | WS_VISIBLE, 28, 108, 200, 18, hwnd, (HMENU)(UINT_PTR)202, g_inst, NULL);
        g_folder = CreateWindowExW(0, L"EDIT", BackupFile().c_str(), WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 28, 134, 470, 32, hwnd, (HMENU)(UINT_PTR)IDC_FOLDER, g_inst, NULL);
        CreateWindowW(L"BUTTON", L"Choose", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 508, 132, 140, 36, hwnd, (HMENU)(UINT_PTR)IDC_BROWSE, g_inst, NULL);
        bool run = false;
        HKEY key;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_READ, &key) == 0) {
            wchar_t buf[8];
            DWORD n = sizeof(buf), kind = 0;
            run = RegQueryValueExW(key, L"CursorKeep", NULL, &kind, (LPBYTE)buf, &n) == 0;
            RegCloseKey(key);
        }
        g_startup = CreateWindowW(L"BUTTON", L"Start with Windows", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, 28, 292, 280, 24, hwnd, (HMENU)(UINT_PTR)IDC_STARTUP, g_inst, NULL);
        SendMessageW(g_startup, BM_SETCHECK, run ? BST_CHECKED : BST_UNCHECKED, 0);
        CreateWindowW(L"BUTTON", L"Create backup", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 28, 196, 220, 44, hwnd, (HMENU)(UINT_PTR)ID_BACKUP, g_inst, NULL);
        CreateWindowW(L"BUTTON", L"Restore", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 260, 196, 160, 44, hwnd, (HMENU)(UINT_PTR)ID_RESTORE, g_inst, NULL);
        g_bar = CreateWindowW(L"KeepBar", L"", WS_CHILD, 28, 252, 620, 18, hwnd, NULL, g_inst, NULL);
        CreateWindowW(L"BUTTON", L"Apply right-to-left", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 28, 340, 220, 40, hwnd, (HMENU)(UINT_PTR)ID_RTL, g_inst, NULL);
        CreateWindowW(L"BUTTON", L"Remove right-to-left", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 260, 340, 220, 40, hwnd, (HMENU)(UINT_PTR)ID_UNRTL, g_inst, NULL);
        g_status = CreateWindowW(L"STATIC", kIdle, WS_CHILD | WS_VISIBLE, 28, 400, 600, 24, hwnd, NULL, g_inst, NULL);
        HFONT title = CreateFontW(-26, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        HFONT body = CreateFontW(-16, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        SendMessageW(GetDlgItem(hwnd, 200), WM_SETFONT, (WPARAM)title, TRUE);
        EnumChildWindows(hwnd, SetChildFont, (LPARAM)body);
        return 0;
    }
    if (msg == kTray && (lp == WM_LBUTTONUP || lp == WM_LBUTTONDBLCLK)) {
        ShowSettings();
        return 0;
    }
    if (msg == kTray && lp == WM_RBUTTONUP) {
        POINT p; GetCursorPos(&p);
        SetForegroundWindow(hwnd);
        HMENU m = BuildMenu();
        TrackPopupMenu(m, TPM_RIGHTALIGN | TPM_BOTTOMALIGN, p.x, p.y, 0, hwnd, NULL);
        DestroyMenu(m);
        return 0;
    }
    if (msg == WM_TIMER && wp == kRtlTimer) {
        MaintainRtl();
        return 0;
    }
    if (msg == WM_COMMAND) {
        switch (LOWORD(wp)) {
        case IDC_BROWSE: ChooseFile(); break;
        case IDC_STARTUP: SetRun(SendMessageW(g_startup, BM_GETCHECK, 0, 0) == BST_CHECKED); break;
        case ID_BACKUP: if (!g_busy) DoBackup(); break;
        case ID_RESTORE: if (!g_busy) DoRestore(); break;
        case ID_RTL: DoRtl(true); break;
        case ID_UNRTL: DoRtl(false); break;
        case ID_FOLDER: ShowSettings(); break;
        case ID_EXIT: DestroyWindow(hwnd); break;
        }
        return 0;
    }
    if (msg == WM_DRAWITEM) {
        DRAWITEMSTRUCT* d = (DRAWITEMSTRUCT*)lp;
        int id = (int)GetDlgCtrlID(d->hwndItem);
        bool primary = id == ID_BACKUP;
        bool pressed = (d->itemState & ODS_SELECTED) != 0;
        bool disabled = (d->itemState & ODS_DISABLED) != 0;
        COLORREF fill = primary ? RGB(46, 230, 207) : RGB(16, 26, 44);
        COLORREF text = primary ? RGB(4, 18, 26) : RGB(238, 243, 255);
        if (pressed) fill = primary ? RGB(24, 168, 148) : RGB(10, 18, 32);
        if (disabled) {
            fill = RGB(22, 28, 38);
            text = RGB(120, 130, 145);
        }
        HBRUSH brush = CreateSolidBrush(fill);
        HPEN pen = CreatePen(PS_SOLID, 1, disabled ? RGB(50, 60, 74) : (primary ? fill : RGB(46, 230, 207)));
        HGDIOBJ oldB = SelectObject(d->hDC, brush);
        HGDIOBJ oldP = SelectObject(d->hDC, pen);
        RoundRect(d->hDC, d->rcItem.left, d->rcItem.top, d->rcItem.right, d->rcItem.bottom, 12, 12);
        SelectObject(d->hDC, oldB);
        SelectObject(d->hDC, oldP);
        DeleteObject(brush);
        DeleteObject(pen);
        wchar_t label[80];
        GetWindowTextW(d->hwndItem, label, 80);
        SetBkMode(d->hDC, TRANSPARENT);
        SetTextColor(d->hDC, text);
        RECT labelRc = d->rcItem;
        if (pressed) OffsetRect(&labelRc, 1, 1);
        DrawTextW(d->hDC, label, -1, &labelRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        return TRUE;
    }
    if (msg == WM_CTLCOLORSTATIC || msg == WM_CTLCOLORBTN) {
        HDC dc = (HDC)wp;
        SetTextColor(dc, RGB(238, 243, 255));
        SetBkMode(dc, TRANSPARENT);
        return (LRESULT)GetStockObject(NULL_BRUSH);
    }
    if (msg == WM_CTLCOLOREDIT) {
        HDC dc = (HDC)wp;
        SetTextColor(dc, RGB(238, 243, 255));
        SetBkColor(dc, RGB(8, 14, 26));
        static HBRUSH editBrush = CreateSolidBrush(RGB(8, 14, 26));
        return (LRESULT)editBrush;
    }
    if (msg == WM_ERASEBKGND) {
        RECT rc;
        GetClientRect(hwnd, &rc);
        static HBRUSH bg = CreateSolidBrush(RGB(6, 10, 20));
        FillRect((HDC)wp, &rc, bg);
        return 1;
    }
    if (msg == WM_CLOSE) {
        ShowWindow(hwnd, SW_HIDE);
        return 0;
    }
    if (msg == WM_DESTROY) {
        KillTimer(hwnd, kRtlTimer);
        Shell_NotifyIconW(NIM_DELETE, &g_nid);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void RunApp(bool showWindow) {
    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);
    g_icon = LoadIconW(g_inst, MAKEINTRESOURCEW(1));
    if (!g_icon) g_icon = LoadIconW(NULL, IDI_APPLICATION);
    WNDCLASSW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = WndProc;
    wc.hInstance = g_inst;
    wc.hIcon = g_icon;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(RGB(6, 10, 20));
    wc.lpszClassName = L"CursorKeepWindow";
    RegisterClassW(&wc);
    WNDCLASSW bar;
    ZeroMemory(&bar, sizeof(bar));
    bar.lpfnWndProc = BarProc;
    bar.hInstance = g_inst;
    bar.hCursor = LoadCursorW(NULL, IDC_ARROW);
    bar.lpszClassName = L"KeepBar";
    RegisterClassW(&bar);
    g_hwnd = CreateWindowExW(WS_EX_APPWINDOW, L"CursorKeepWindow", L"CursorKeep",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT, 700, 560, NULL, NULL, g_inst, NULL);
    BOOL dark = TRUE;
    DwmSetWindowAttribute(g_hwnd, 20, &dark, sizeof(dark));
    SendMessageW(g_hwnd, WM_SETICON, ICON_BIG, (LPARAM)g_icon);
    SendMessageW(g_hwnd, WM_SETICON, ICON_SMALL, (LPARAM)g_icon);
    ZeroMemory(&g_nid, sizeof(g_nid));
    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = g_hwnd;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    g_nid.uCallbackMessage = kTray;
    g_nid.hIcon = g_icon;
    wcscpy_s(g_nid.szTip, L"CursorKeep");
    Shell_NotifyIconW(NIM_ADD, &g_nid);
    SetTimer(g_hwnd, kRtlTimer, 60000, NULL);
    AdoptExistingRtl();
    MaintainRtl();
    if (showWindow) ShowWindow(g_hwnd, SW_SHOW);
    MSG m;
    while (GetMessageW(&m, NULL, 0, 0)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
}

extern "C" void CALLBACK SelfTest(HWND, HINSTANCE, LPSTR, int);

static void AddDesktopIcon() {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(NULL, exe, MAX_PATH);
    wchar_t desk[MAX_PATH];
    SHGetFolderPathW(NULL, CSIDL_DESKTOP, NULL, 0, desk);
    std::wstring lnk = Join(desk, L"CursorKeep.lnk");
    CoInitialize(NULL);
    IShellLinkW* link = NULL;
    if (CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_IShellLinkW, (void**)&link) != S_OK) return;
    link->SetPath(exe);
    link->SetDescription(L"CursorKeep");
    link->SetIconLocation(exe, 0);
    IPersistFile* file = NULL;
    if (link->QueryInterface(IID_IPersistFile, (void**)&file) == S_OK) {
        file->Save(lnk.c_str(), TRUE);
        file->Release();
    }
    link->Release();
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR cmd, int) {
    g_inst = inst;
    g_module = inst;
    if (cmd && wcsstr(cmd, L"--add-desktop-icon")) {
        AddDesktopIcon();
        return 0;
    }
    if (cmd && wcsstr(cmd, L"--self-test")) {
        SelfTest(NULL, inst, NULL, 0);
        wchar_t tmp[MAX_PATH];
        GetTempPathW(MAX_PATH, tmp);
        std::string result = ReadFileA(Join(tmp, L"cursorkeep-selftest.txt"));
        return result.find("OK") == 0 ? 0 : 1;
    }
    HANDLE mutex = CreateMutexW(NULL, TRUE, L"Local\\ITPersian.CursorKeep");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(L"CursorKeepWindow", NULL);
        if (existing) {
            ShowWindow(existing, SW_SHOW);
            ShowWindow(existing, SW_RESTORE);
            SetForegroundWindow(existing);
        }
        return 0;
    }
    bool tray = cmd && wcsstr(cmd, L"--tray");
    RunApp(!tray);
    if (mutex) CloseHandle(mutex);
    return 0;
}

static void WriteResult(const wchar_t* text) {
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    std::wstring path = Join(tmp, L"cursorkeep-selftest.txt");
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    int n = WideCharToMultiByte(CP_UTF8, 0, text, -1, NULL, 0, NULL, NULL);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, text, -1, &s[0], n, NULL, NULL);
    DWORD w = 0;
    WriteFile(h, s.data(), (DWORD)strlen(s.c_str()), &w, NULL);
    CloseHandle(h);
}

extern "C" void CALLBACK SelfTest(HWND, HINSTANCE inst, LPSTR, int) {
    g_inst = inst ? inst : GetModuleHandleW(NULL);
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    std::wstring root = Join(tmp, L"cursorkeep-selftest");
    std::wstring html = Join(root, L"resources\\app\\out\\vs\\code\\electron-sandbox\\workbench\\workbench.html");
    std::wstring product = Join(root, L"resources\\app\\product.json");
    EnsureDir(html.substr(0, html.find_last_of(L'\\')));
    WriteAtomicA(html, "<html><head></head><body></body></html>");
    WriteAtomicA(product, std::string("{\r\n\t\t") + kSumKey + ": \"OLDHASH\"\r\n}\r\n");
    Install n;
    n.root = root;
    n.html = html;
    n.product = product;
    n.backup = Join(root, L"rtl-backup");
    bool changed = false;
    std::wstring msg;
    bool ok = ApplyOne(n, &changed, &msg);
    std::string after = ReadFileA(html);
    std::string prod = ReadFileA(product);
    bool has = after.find(kVersion) != std::string::npos && prod.find("OLDHASH") == std::string::npos;
    bool again = false;
    std::wstring msg2;
    ApplyOne(n, &again, &msg2);
    std::string stamp = CurrentChecksum(product);
    bool stampOk = !stamp.empty() && stamp == HashFile(html);
    bool broken = PutChecksum(product, "BROKEN");
    bool repaired = false;
    std::wstring msg3;
    bool repairOk = broken && ApplyOne(n, &repaired, &msg3);
    bool stampBack = CurrentChecksum(product) == HashFile(html);
    std::wstring home = Join(root, L"fakehome");
    std::wstring ssh = Join(home, L".ssh");
    EnsureDir(ssh);
    WriteAtomicA(Join(ssh, L"config"), "Host x\r\n");
    WriteAtomicA(Join(ssh, L"id_test"), "KEY\r\n");
    WriteAtomicA(Join(ssh, L"_skip.py"), "no\r\n");
    std::wstring dest = Join(root, L"backup1");
    std::vector<Job> jobs;
    AddDir(jobs, ssh, Join(dest, L"home\\.ssh"), true, false);
    bool copied = false;
    for (size_t i = 0; i < jobs.size(); i++) {
        EnsureDir(jobs[i].to.substr(0, jobs[i].to.find_last_of(L'\\')));
        CopyFileW(jobs[i].from.c_str(), jobs[i].to.c_str(), FALSE);
        if (NameOf(jobs[i].to) == L"config") copied = true;
        if (NameOf(jobs[i].to) == L"_skip.py") copied = false;
    }
    std::vector<Job> pack;
    Job one;
    one.from = Join(ssh, L"config");
    one.to = L"pack\\home\\.ssh\\config";
    pack.push_back(one);
    std::wstring zpath = Join(root, L"sample.cursorkeep");
    bool zipped = WriteZip(pack, zpath);
    bool entry = false;
    FILE* zin = _wfopen(zpath.c_str(), L"rb");
    if (zin) {
        _fseeki64(zin, 0, SEEK_END);
        mz_uint64 zsz = (mz_uint64)_ftelli64(zin);
        _fseeki64(zin, 0, SEEK_SET);
        mz_zip_archive zread;
        memset(&zread, 0, sizeof(zread));
        if (mz_zip_reader_init_cfile(&zread, zin, zsz, 0)) {
            entry = mz_zip_reader_locate_file(&zread, "home/.ssh/config", NULL, 0) >= 0;
            mz_zip_reader_end(&zread);
        }
        fclose(zin);
    }
    std::string known = WideUtf8(L"c:\\Users\\rezas\\OneDrive\\Desktop\\Backups\\Projects\\FreeCad") + "1790276442080";
    std::string digest;
    bool hashOk = Md5Hex(known, &digest) && digest == "d1adf5c7131fba356425b0272a1c6671";
    bool pathOk = FileUriToPath("file:///c%3A/Users/rezas/OneDrive/Desktop/Backups/Projects/FreeCad")
        == L"c:\\Users\\rezas\\OneDrive\\Desktop\\Backups\\Projects\\FreeCad";
    std::wstring wsDir = Join(root, L"ws-birth");
    EnsureDir(wsDir);
    std::wstring wsPath = wsDir;
    if (wsPath.size() >= 2 && wsPath[1] == L':') wsPath[0] = (wchar_t)towlower(wsPath[0]);
    std::string uri = "file:///";
    std::string utf = WideUtf8(wsPath);
    for (size_t i = 0; i < utf.size(); i++) {
        unsigned char c = (unsigned char)utf[i];
        if (c == '\\') uri.push_back('/');
        else if (c == ':') uri += "%3A";
        else if (c == ' ') uri += "%20";
        else uri.push_back((char)c);
    }
    std::string expect;
    bool expectOk = FolderWorkspaceId(uri, &expect);
    std::wstring storage = Join(root, L"workspaceStorage");
    std::wstring oldDir = Join(storage, L"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    EnsureDir(oldDir);
    WriteAtomicA(Join(oldDir, L"workspace.json"), std::string("{\"folder\":\"") + uri + "\"}");
    std::wstring db = Join(root, L"state.vscdb");
    DeleteFileW(db.c_str());
    SqliteApi sql;
    bool dbOk = LoadSqlite(&sql);
    void* raw = NULL;
    if (dbOk && sql.open16(db.c_str(), &raw) == 0) {
        dbOk = sql.exec(raw, "CREATE TABLE composerHeaders (composerId TEXT PRIMARY KEY, workspaceId TEXT, createdAt INTEGER, lastUpdatedAt INTEGER, isArchived INTEGER, isSubagent INTEGER, recency INTEGER, checkpointAt INTEGER, value TEXT, subagentTypeName TEXT)", NULL, NULL, NULL) == 0;
        std::wstring value = L"{\"workspaceIdentifier\":{\"id\":\"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\"}}";
        void* insert = NULL;
        void (*transient)(void*) = (void (*)(void*))-1;
        if (dbOk && sql.prepare(raw, L"INSERT INTO composerHeaders (composerId, workspaceId, value) VALUES ('c1', ?, ?)", -1, &insert, NULL) == 0) {
            sql.bind(insert, 1, L"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", -1, transient);
            sql.bind(insert, 2, value.c_str(), -1, transient);
            dbOk = sql.step(insert) == 101;
            sql.finalize(insert);
        } else dbOk = false;
        sql.close(raw);
    } else dbOk = false;
    if (sql.lib) FreeLibrary(sql.lib);
    int moved = 0;
    std::wstring relinkWhy;
    bool relinked = expectOk && dbOk && RebindChats(db, storage, &moved, &relinkWhy);
    bool relinkHit = false;
    if (relinked && moved == 1 && LoadSqlite(&sql)) {
        raw = NULL;
        if (sql.open16(db.c_str(), &raw) == 0) {
            void* q = NULL;
            if (sql.prepare(raw, L"SELECT workspaceId, value FROM composerHeaders WHERE composerId = 'c1'", -1, &q, NULL) == 0 && sql.step(q) == 100) {
                std::wstring got = sql.text(q, 0) ? sql.text(q, 0) : L"";
                std::wstring body = sql.text(q, 1) ? sql.text(q, 1) : L"";
                relinkHit = got == Utf8Wide(expect.c_str()) && body.find(got) != std::wstring::npos;
            }
            if (q) sql.finalize(q);
            sql.close(raw);
        }
        FreeLibrary(sql.lib);
    }
    wchar_t why[512];
    swprintf(why, 512, L"ok=%d changed=%d has=%d again=%d copied=%d jobs=%u css=%u zip=%d entry=%d hash=%d path=%d relink=%d moved=%d hit=%d stamp=%d repair=%d back=%d",
        ok ? 1 : 0, changed ? 1 : 0, has ? 1 : 0, again ? 1 : 0, copied ? 1 : 0,
        (unsigned)jobs.size(), (unsigned)LoadCss().size(), zipped ? 1 : 0, entry ? 1 : 0,
        hashOk ? 1 : 0, pathOk ? 1 : 0, relinked ? 1 : 0, moved, relinkHit ? 1 : 0,
        stampOk ? 1 : 0, (repairOk && repaired) ? 1 : 0, stampBack ? 1 : 0);
    if (ok && changed && has && !again && stampOk && repairOk && repaired && stampBack && copied && jobs.size() == 2 && zipped && entry && hashOk && pathOk && relinked && relinkHit)
        WriteResult(L"OK");
    else
        WriteResult(why);
}
