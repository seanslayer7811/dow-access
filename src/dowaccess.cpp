// DoW Access: speaks the Dawn of War Definitive Edition menus through NVDA (SAPI fallback) and lets them be
// used from the keyboard. Loaded as a dsound.dll proxy next to W40k.exe (64-bit, Steam). It reads the game's
// own UI widgets through UserInterface.dll; it changes no game files and sends nothing over the network.
#define NOMINMAX
#include <windows.h>
#include <sapi.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#define VERSION "0.1"

static HMODULE self;
static std::wstring dllDir, dataDir;

// ---------- dsound proxy ----------
// seInterface.dll imports DirectSoundCreate8 by ordinal (11). Every export goes on to the system's dsound.dll.
static HMODULE realDs;
static FARPROC RealDs(const char* name) {
    if (!realDs) {
        wchar_t path[MAX_PATH]; GetSystemDirectoryW(path, MAX_PATH); lstrcatW(path, L"\\dsound.dll");
        realDs = LoadLibraryW(path);
    }
    return realDs ? GetProcAddress(realDs, name) : nullptr;
}
#define DS_FAIL ((HRESULT)0x80004005L)
extern "C" {
HRESULT WINAPI P_DirectSoundCreate(const GUID* g, void** ds, void* outer) { auto f = (HRESULT(WINAPI*)(const GUID*, void**, void*))RealDs("DirectSoundCreate"); return f ? f(g, ds, outer) : DS_FAIL; }
HRESULT WINAPI P_DirectSoundCreate8(const GUID* g, void** ds, void* outer) { auto f = (HRESULT(WINAPI*)(const GUID*, void**, void*))RealDs("DirectSoundCreate8"); return f ? f(g, ds, outer) : DS_FAIL; }
HRESULT WINAPI P_DirectSoundEnumerateA(void* cb, void* ctx) { auto f = (HRESULT(WINAPI*)(void*, void*))RealDs("DirectSoundEnumerateA"); return f ? f(cb, ctx) : DS_FAIL; }
HRESULT WINAPI P_DirectSoundEnumerateW(void* cb, void* ctx) { auto f = (HRESULT(WINAPI*)(void*, void*))RealDs("DirectSoundEnumerateW"); return f ? f(cb, ctx) : DS_FAIL; }
HRESULT WINAPI P_DllCanUnloadNow() { auto f = (HRESULT(WINAPI*)())RealDs("DllCanUnloadNow"); return f ? f() : S_FALSE; }
HRESULT WINAPI P_DllGetClassObject(REFCLSID c, REFIID i, void** o) { auto f = (HRESULT(WINAPI*)(REFCLSID, REFIID, void**))RealDs("DllGetClassObject"); return f ? f(c, i, o) : DS_FAIL; }
HRESULT WINAPI P_DirectSoundCaptureCreate(const GUID* g, void** c, void* outer) { auto f = (HRESULT(WINAPI*)(const GUID*, void**, void*))RealDs("DirectSoundCaptureCreate"); return f ? f(g, c, outer) : DS_FAIL; }
HRESULT WINAPI P_DirectSoundCaptureCreate8(const GUID* g, void** c, void* outer) { auto f = (HRESULT(WINAPI*)(const GUID*, void**, void*))RealDs("DirectSoundCaptureCreate8"); return f ? f(g, c, outer) : DS_FAIL; }
HRESULT WINAPI P_DirectSoundCaptureEnumerateA(void* cb, void* ctx) { auto f = (HRESULT(WINAPI*)(void*, void*))RealDs("DirectSoundCaptureEnumerateA"); return f ? f(cb, ctx) : DS_FAIL; }
HRESULT WINAPI P_DirectSoundCaptureEnumerateW(void* cb, void* ctx) { auto f = (HRESULT(WINAPI*)(void*, void*))RealDs("DirectSoundCaptureEnumerateW"); return f ? f(cb, ctx) : DS_FAIL; }
HRESULT WINAPI P_GetDeviceID(const GUID* src, GUID* dst) { auto f = (HRESULT(WINAPI*)(const GUID*, GUID*))RealDs("GetDeviceID"); return f ? f(src, dst) : DS_FAIL; }
HRESULT WINAPI P_DirectSoundFullDuplexCreate(const GUID* a, const GUID* b, const void* c, const void* d, HWND w, DWORD l, void** e, void** f2, void** g, void* h) {
    auto f = (HRESULT(WINAPI*)(const GUID*, const GUID*, const void*, const void*, HWND, DWORD, void**, void**, void**, void*))RealDs("DirectSoundFullDuplexCreate");
    return f ? f(a, b, c, d, w, l, e, f2, g, h) : DS_FAIL;
}
}

// ---------- logging ----------
static std::mutex logLock;
// The activity log (activity.log): a plain record of a session for the player, with the clock time: every key
// pressed, everything said, what the mod did for you (orders, menus, placements) and every error. The full
// development log (dowaccess.log) has much more.
static std::mutex activityLock;
static void Activity(const std::string& line) {
    std::lock_guard<std::mutex> guard(activityLock);
    HANDLE f = CreateFileW((dataDir + L"activity.log").c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    SYSTEMTIME t; GetLocalTime(&t);
    char stamp[32]; wsprintfA(stamp, "%02u:%02u:%02u.%03u  ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    std::string s = stamp + line + "\r\n"; DWORD w; WriteFile(f, s.data(), (DWORD)s.size(), &w, nullptr); CloseHandle(f);
}
// Lines of the development log that also go to the activity log: what the mod did, and errors.
static void MirrorToActivity(const std::string& line) {
    static const char* errors[] = { "SCAR error", "CRASH", "NVDA did not", "NVDA client could not" };
    for (const char* e : errors) if (line.rfind(e, 0) == 0) { Activity("ERROR  " + line); return; }
    static const char* acts[] = { "SCREEN ", "ORDER ", "PLACED ", "POINT ", "PRESSED ", "WAITING ", "CANCEL ", "MENU ", "GROUP ",
                                  "SELECT ARMY", "BLOCKED ", "CAMERA ", "LEFT CLICK", "RIGHT CLICK", "SKIP movie", "PLACE ", "SPOT" };
    for (const char* a : acts) if (line.rfind(a, 0) == 0) { Activity("MOD    " + line); return; }
}
static void Log(const std::string& line) {
    MirrorToActivity(line);
    std::lock_guard<std::mutex> guard(logLock);
    HANDLE f = CreateFileW((dataDir + L"dowaccess.log").c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    char stamp[32]; wsprintfA(stamp, "%010u ", (unsigned)GetTickCount());
    std::string s = stamp + line + "\r\n"; DWORD w; WriteFile(f, s.data(), (DWORD)s.size(), &w, nullptr); CloseHandle(f);
}
static std::string Fmt(const char* f, ...) {
    char b[2048]; va_list a; va_start(a, f); _vsnprintf_s(b, sizeof b, _TRUNCATE, f, a); va_end(a); return b;
}
static void RotateLogs() {
    std::wstring cur = dataDir + L"dowaccess.log", p1 = dataDir + L"dowaccess-previous.log", p2 = dataDir + L"dowaccess-previous2.log";
    MoveFileExW(p1.c_str(), p2.c_str(), MOVEFILE_REPLACE_EXISTING);
    MoveFileExW(cur.c_str(), p1.c_str(), MOVEFILE_REPLACE_EXISTING);
    std::wstring a = dataDir + L"activity.log", a1 = dataDir + L"activity-previous.log", a2 = dataDir + L"activity-previous2.log";
    MoveFileExW(a1.c_str(), a2.c_str(), MOVEFILE_REPLACE_EXISTING);
    MoveFileExW(a.c_str(), a1.c_str(), MOVEFILE_REPLACE_EXISTING);
}
static LPTOP_LEVEL_EXCEPTION_FILTER previousFilter;
static LONG WINAPI CrashFilter(EXCEPTION_POINTERS* e) {
    static volatile LONG once; if (InterlockedExchange(&once, 1)) return previousFilter ? previousFilter(e) : EXCEPTION_CONTINUE_SEARCH;
    void* at = e->ExceptionRecord->ExceptionAddress; HMODULE m = nullptr; char mod[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)at, &m) && m) {
        GetModuleFileNameA(m, mod, MAX_PATH); char* slash = strrchr(mod, '\\'); if (slash) memmove(mod, slash + 1, strlen(slash));
    }
    char s[400]; sprintf_s(s, "CRASH code=%08X at %p (%s+%llX) thread=%u", e->ExceptionRecord->ExceptionCode, at, mod,
                           (unsigned long long)((char*)at - (char*)m), GetCurrentThreadId());
    lstrcatA(s, "\r\n");
    HANDLE f = CreateFileW((dataDir + L"dowaccess.log").c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, 0, nullptr);
    if (f != INVALID_HANDLE_VALUE) { DWORD w; WriteFile(f, s, lstrlenA(s), &w, nullptr); CloseHandle(f); }
    f = CreateFileW((dataDir + L"activity.log").c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, 0, nullptr);
    if (f != INVALID_HANDLE_VALUE) { DWORD w; WriteFile(f, "ERROR  ", 7, &w, nullptr); WriteFile(f, s, lstrlenA(s), &w, nullptr); CloseHandle(f); }
    return previousFilter ? previousFilter(e) : EXCEPTION_CONTINUE_SEARCH;
}

static std::wstring Wide(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0'); if (n) MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n); return w;
}
static std::string Utf8(const std::wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0'); if (n) WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr); return s;
}

// ---------- settings (Ctrl+F1), kept in settings.txt ----------
// Speech speed and volume are percentages of NVDA's own (or the Windows voice's): 100 leaves them as they are.
// Descriptions: what menu entries say after their name, 0 the whole tooltip, 1 its first sentence, 2 nothing.
static volatile int setRate = 100, setVolume = 100, setDescriptions = 0;
static void SaveSettings() {
    std::string s = Fmt("rate=%d\r\nvolume=%d\r\ndescriptions=%d\r\n", setRate, setVolume, setDescriptions);
    HANDLE f = CreateFileW((dataDir + L"settings.txt").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return; DWORD w; WriteFile(f, s.data(), (DWORD)s.size(), &w, nullptr); CloseHandle(f);
}
static void LoadSettings() {
    HANDLE f = CreateFileW((dataDir + L"settings.txt").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    char b[512] = ""; DWORD n = 0; ReadFile(f, b, sizeof b - 1, &n, nullptr); CloseHandle(f); b[n] = 0;
    auto get = [&](const char* key, int lo, int hi, volatile int& out) {
        const char* p = strstr(b, key); if (!p) return;
        int v = atoi(p + strlen(key)); if (v >= lo && v <= hi) out = v;
    };
    get("rate=", 50, 300, setRate); get("volume=", 10, 100, setVolume); get("descriptions=", 0, 2, setDescriptions);
}

// ---------- speech ----------
static std::mutex speechLock;
static HANDLE speechWake;
static std::wstring pendingSpeech;
static bool pendingInterrupt;
// The text as speech markup for NVDA, with the speed and volume settings.
static std::wstring SpeechSsml(const std::wstring& text) {
    std::wstring s = Wide(Fmt("<speak><prosody rate=\"%d%%\" volume=\"%d%%\">", setRate, setVolume));
    for (wchar_t c : text) {
        switch (c) {
        case L'&': s += L"&amp;"; break; case L'<': s += L"&lt;"; break; case L'>': s += L"&gt;"; break;
        case L'"': s += L"&quot;"; break; case L'\'': s += L"&apos;"; break; default: s += c;
        }
    }
    return s + L"</prosody></speak>";
}
// Windows voice: its rate runs -10..10, where 10 is three times as fast and -10 a third.
static long SapiRate() { long r = lroundf(10.0f * log10f(setRate / 100.0f) / log10f(3.0f)); return r < -10 ? -10 : r > 10 ? 10 : r; }
static void Speak(const std::string& utf8, bool interrupt = true) {
    if (utf8.empty()) return;
    Activity("SAID   " + utf8);
    { std::lock_guard<std::mutex> guard(speechLock);
      if (interrupt || pendingSpeech.empty()) { pendingSpeech = Wide(utf8); pendingInterrupt = interrupt; }
      else { pendingSpeech += L", " + Wide(utf8); } }
    SetEvent(speechWake);
}
static DWORD WINAPI SpeechWorker(void*) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    HMODULE nvda = LoadLibraryW((dllDir + L"nvdaControllerClient.dll").c_str());
    using SpeakFn = unsigned long(__stdcall*)(const wchar_t*); using VoidFn = unsigned long(__stdcall*)();
    auto speak = nvda ? (SpeakFn)GetProcAddress(nvda, "nvdaController_speakText") : nullptr;
    auto cancel = nvda ? (VoidFn)GetProcAddress(nvda, "nvdaController_cancelSpeech") : nullptr;
    auto running = nvda ? (VoidFn)GetProcAddress(nvda, "nvdaController_testIfRunning") : nullptr;
    // speakSsml (NVDA 2024.1 on): (ssml, symbol level -1 unchanged, priority 0 normal, asynchronous)
    using SsmlFn = unsigned long(__stdcall*)(const wchar_t*, int, int, unsigned char);
    auto speakSsml = nvda ? (SsmlFn)GetProcAddress(nvda, "nvdaController_speakSsml") : nullptr;
    bool ssmlFailed = false;
    if (!nvda) Log(Fmt("NVDA client could not be loaded (error %u): speech goes to the Windows voice", GetLastError()));
    else Log(speak ? "NVDA client loaded" : "NVDA client has no speakText: speech goes to the Windows voice");
    // The Windows voice is made only when NVDA does not take the speech, so it costs nothing while NVDA runs.
    ISpVoice* voice = nullptr; bool voiceTried = false;
    unsigned long lastFail = 0;
    for (;;) {
        WaitForSingleObject(speechWake, INFINITE);
        std::wstring text; bool interrupt;
        { std::lock_guard<std::mutex> guard(speechLock); text.swap(pendingSpeech); interrupt = pendingInterrupt; }
        if (text.empty()) continue;
        Log(std::string("SPOKEN") + (interrupt ? "! " : " ") + Utf8(text));
        if (speak) {
            unsigned long r = running ? running() : 0;
            if (r == 0) {
                if (interrupt && cancel) cancel();
                // Speed or volume set (Ctrl+F1): as speech markup, which NVDA applies on top of its own settings.
                r = 1;
                if ((setRate != 100 || setVolume != 100) && speakSsml && !ssmlFailed) {
                    r = speakSsml(SpeechSsml(text).c_str(), -1, 0, 1);
                    if (r != 0) { ssmlFailed = true; Log(Fmt("NVDA did not take speech markup (code %lu): speed and volume settings are off", r)); }
                }
                if (r != 0) r = speak(text.c_str());
                if (r == 0) { if (voice) voice->Speak(L"", SPF_ASYNC | SPF_PURGEBEFORESPEAK, nullptr); lastFail = 0; continue; }
            }
            if (r != lastFail) { Log(Fmt("NVDA did not take the speech (code %lu): Windows voice", r)); lastFail = r; }
        }
        if (!voice && !voiceTried) { voiceTried = true; CoCreateInstance(CLSID_SpVoice, nullptr, CLSCTX_ALL, IID_ISpVoice, (void**)&voice); }
        if (voice) {
            voice->SetRate(SapiRate()); voice->SetVolume((USHORT)setVolume);
            voice->Speak(text.c_str(), SPF_ASYNC | SPF_IS_NOT_XML | (interrupt ? SPF_PURGEBEFORESPEAK : 0), nullptr);
        }
    }
}

// ---------- game memory ----------
// UserInterface.dll (build stamp 6AA50F8D) exports its widget classes. What the mod relies on:
//   ScreenManager::i()        the manager; +20 std::list<ActiveScreenInfo> head node, +28 size, +30 state
//                             (3 = not usable). A list node is next +0, prev +8, value +10 (Screen* first).
//                             The last node is the current (topmost) screen (GetCurrentScreen).
//   Screen                    +08 char name[64] ("mainmenu"), +48 root Widget*.
//   Widget                    +00 id, +04 char name[64], +44 state bits (bit 3 disabled, bit 4 hidden),
//                             +48 rect: left, right, top, bottom floats, relative to the parent's left/top
//                             (HitTest), +68 parent, +C8/+D0 extension table (0x28-byte entries: +08 id
//                             array, +10 id count), +278 tooltip LocString.
//   Widget::QI(id)            an extension of the widget: 1 children (+18/+20 vector<Widget*>), 7 text
//                             (+38 LocString), 8 edit text (+28 std::wstring), 9 button, 11 check or radio
//                             button (+18 checked byte), 17 list box.
// Localizer.dll LocString::c_str() gives a LocString's text.
static const DWORD kUiStamp = 0x6AA50F8D;
enum : unsigned long { EXT_CHILDREN = 1, EXT_TEXT = 7, EXT_EDIT = 8, EXT_BUTTON = 9, EXT_TOGGLE = 11, EXT_LIST = 17, EXT_COMBO = 18, EXT_COMBO2 = 19 };
using QIFn = void* (*)(void*, unsigned long);
using InstanceFn = void* (*)();
using CStrFn = const wchar_t* (*)(const void*);
static QIFn pQI;
static InstanceFn pManager;
static CStrFn pCStr;

static bool RP(const void* a, void*& v) { __try { v = *(void* volatile*)a; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
static bool RU(const void* a, DWORD& v) { __try { v = *(volatile DWORD*)a; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
static bool RQ(const void* a, unsigned long long& v) { __try { v = *(volatile unsigned long long*)a; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
static bool RF(const void* a, float& v) { __try { v = *(volatile float*)a; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
static bool RB(const void* a, BYTE& v) { __try { v = *(volatile BYTE*)a; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
static void* At(void* p, size_t off) { return (char*)p + off; }
static void* P(void* p, size_t off) { void* v = nullptr; return p && RP(At(p, off), v) ? v : nullptr; }
static bool RName(const void* a, char* out, int cap) {
    __try { int i = 0; for (; i < cap - 1; i++) { char c = ((const volatile char*)a)[i]; if (!c) break; out[i] = c; } out[i] = 0; return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { out[0] = 0; return false; }
}
static void* QI(void* w, unsigned long id) { __try { return w && pQI ? pQI(w, id) : nullptr; } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; } }
static int CopyLoc(const void* loc, wchar_t* out, int cap) {
    __try {
        const wchar_t* s = pCStr ? pCStr(loc) : nullptr; int n = 0;
        if (s) for (; n < cap - 1 && s[n]; n++) out[n] = s[n];
        out[n] = 0; return n;
    } __except (EXCEPTION_EXECUTE_HANDLER) { out[0] = 0; return 0; }
}
static int CopyWString(const void* ws, wchar_t* out, int cap) {
    __try {
        unsigned long long size = *(volatile unsigned long long*)At((void*)ws, 0x10), capacity = *(volatile unsigned long long*)At((void*)ws, 0x18);
        if (size > 4096 || capacity < size) { out[0] = 0; return 0; }
        const wchar_t* p = capacity > 7 ? *(wchar_t* const*)ws : (const wchar_t*)ws;
        int n = (int)std::min<unsigned long long>(size, (unsigned long long)cap - 1);
        memcpy(out, p, n * sizeof(wchar_t)); out[n] = 0; return n;
    } __except (EXCEPTION_EXECUTE_HANDLER) { out[0] = 0; return 0; }
}
static std::string Clean(std::wstring w) {
    // Strip the game's formatting: line breaks become spaces, runs of spaces collapse.
    std::wstring o; bool space = false;
    for (wchar_t c : w) {
        if (c == L'\r' || c == L'\n' || c == L'\t') c = L' ';
        if (c == L' ') { if (!o.empty()) space = true; continue; }
        if (space) { o += L' '; space = false; }
        o += c;
    }
    return Utf8(o);
}
static std::string WidgetName(void* w) { char b[72]; RName(At(w, 4), b, 65); return b; }
static std::string ScreenName(void* s) { char b[72]; RName(At(s, 8), b, 65); return b; }
static std::string WidgetText(void* w) {
    void* t = QI(w, EXT_TEXT); if (!t) return "";
    wchar_t b[2048]; CopyLoc(At(t, 0x38), b, 2048); return Clean(b);
}
static std::string WidgetTooltip(void* w) { wchar_t b[2048]; CopyLoc(At(w, 0x278), b, 2048); return Clean(b); }
static DWORD WidgetState(void* w) { DWORD s = 0; RU(At(w, 0x44), s); return s; }
static std::vector<void*> Children(void* w) {
    std::vector<void*> out; void* ext = QI(w, EXT_CHILDREN); if (!ext) return out;
    void* b = P(ext, 0x18); void* e = P(ext, 0x20);
    if (!b || e < b || ((char*)e - (char*)b) > 8 * 4000) return out;
    for (char* p = (char*)b; p < (char*)e; p += 8) { void* c = nullptr; if (RP(p, c) && c) out.push_back(c); }
    return out;
}
static std::vector<unsigned long> ExtIds(void* w) {
    std::vector<unsigned long> ids; void* tab = P(w, 0xC8); unsigned long long n = 0;
    if (!tab || !RQ(At(w, 0xD0), n) || n > 64) return ids;
    for (unsigned long long i = 0; i < n; i++) {
        void* e = At(tab, (size_t)i * 0x28); void* arr = P(e, 8); unsigned long long cnt = 0;
        if (!arr || !RQ(At(e, 0x10), cnt) || cnt > 16) continue;
        for (unsigned long long j = 0; j < cnt; j++) { DWORD id; if (RU(At(arr, (size_t)j * 4), id)) ids.push_back(id); }
    }
    return ids;
}
static void* Manager() { __try { return pManager ? pManager() : nullptr; } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; } }
// Active screens, bottom first (the last is the topmost).
static std::vector<void*> ActiveScreens() {
    std::vector<void*> out; void* sm = Manager(); DWORD state = 0;
    if (!sm || !RU(At(sm, 0x30), state) || state == 3) return out;
    void* head = P(sm, 0x20); if (!head) return out;
    void* node = P(head, 0);
    for (int i = 0; node && node != head && i < 64; i++) { void* s = P(node, 0x10); if (s) out.push_back(s); node = P(node, 0); }
    return out;
}

// ---------- SCAR (the game's mission script Lua) ----------
// The console's Scar_DoString (W40k.exe 00CEF5A0) finds the SCAR state this way, and the mod does the same:
//   Plat::App::GetApplication() -> 00BD6C80 ([app+8]+278) -> 00CC2B60 (World*; reads [x+20]+10 first)
//   -> World::GetScar -> Scar::GetState (LuaConfig*) -> LuaConfig::GetState (lua_State*).
// Code runs there with the Lua 5.0 API that LuaConfig.dll exports; it reports back through DOWA_Out(text),
// a C function the mod registers. Everything runs on the game's main thread, as the console does.
static const DWORD kW40kStamp = 0x6AA50F3E;
struct lua_State;
using lua_CFunction = int (*)(lua_State*);
static void* (*pGetApplication)();
static void* (*pAppSim)(void*);       // 00BD6C80
static void* (*pSimWorld)(void*);     // 00CC2B60
static void* (*pGetScar)(void*);
static void* (*pScarState)(void*);
static lua_State* (*pLuaState)(void*);
static int (*p_gettop)(lua_State*); static void (*p_settop)(lua_State*, int);
static void (*p_pushstring)(lua_State*, const char*); static void (*p_pushcclosure)(lua_State*, lua_CFunction, int);
static void (*p_settable)(lua_State*, int); static const char* (*p_tostring)(lua_State*, int);
static int (*p_loadbuffer)(lua_State*, const char*, size_t, const char*); static int (*p_pcall)(lua_State*, int, int, int);
static bool scarResolved;
static const int LUA_GLOBALSINDEX = -10001;
static std::vector<std::string> scarOut;
static int ScarOutFn(lua_State* L) { const char* s = p_tostring(L, 1); scarOut.push_back(s ? s : ""); return 0; }
static void* World() {
    if (!scarResolved) return nullptr;
    __try {
        void* app = pGetApplication(); if (!app) return nullptr;
        void* sim = pAppSim(app); if (!sim) return nullptr;
        void* a = *(void**)((char*)sim + 0x20); if (!a || !*(void**)((char*)a + 0x10)) return nullptr;
        return pSimWorld(sim);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}
static lua_State* ScarState() {
    void* w = World(); if (!w) return nullptr;
    __try { void* scar = pGetScar(w); if (!scar) return nullptr; void* cfg = pScarState(scar); return cfg ? pLuaState(cfg) : nullptr; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}
static int RunScarRaw(lua_State* L, const char* code, size_t len, char* err, int errCap) {
    __try {
        int top = p_gettop(L);
        p_pushstring(L, "DOWA_Out"); p_pushcclosure(L, ScarOutFn, 0); p_settable(L, LUA_GLOBALSINDEX);
        int r = p_loadbuffer(L, code, len, "=dowaccess");
        if (r == 0) r = p_pcall(L, 0, 0, 0);
        if (r != 0) { const char* m = p_tostring(L, -1); lstrcpynA(err, m ? m : "?", errCap); }
        p_settop(L, top);
        return r;
    } __except (EXCEPTION_EXECUTE_HANDLER) { lstrcpynA(err, "exception", errCap); return -1; }
}
// Runs SCAR code; returns what it passed to DOWA_Out. ok is false when no match is running or it failed.
static std::vector<std::string> Scar(const std::string& code, bool* ok = nullptr) {
    scarOut.clear(); if (ok) *ok = false;
    lua_State* L = ScarState(); if (!L) return {};
    char err[512] = "";
    int r = RunScarRaw(L, code.c_str(), code.size(), err, sizeof err);
    if (r != 0) { Log(Fmt("SCAR error %d: %s", r, err)); return scarOut; }
    if (ok) *ok = true;
    return scarOut;
}
static void ResolveScar() {
    HMODULE exe = GetModuleHandleW(nullptr), plat = GetModuleHandleW(L"Platform.dll"), sim = GetModuleHandleW(L"SimEngine.dll"), lc = GetModuleHandleW(L"LuaConfig.dll");
    if (!exe || !plat || !sim || !lc) { Log("SCAR: modules missing"); return; }
    auto nt = (IMAGE_NT_HEADERS*)((char*)exe + ((IMAGE_DOS_HEADER*)exe)->e_lfanew);
    if (nt->FileHeader.TimeDateStamp != kW40kStamp) { Log(Fmt("SCAR: W40k.exe stamp %08X is not the build this mod knows (%08X): the scanner is off", nt->FileHeader.TimeDateStamp, kW40kStamp)); return; }
    pGetApplication = (void* (*)())GetProcAddress(plat, "?GetApplication@App@Plat@@YAPEAVApplication@12@XZ");
    pAppSim = (void* (*)(void*))((char*)exe + 0xBD6C80);
    pSimWorld = (void* (*)(void*))((char*)exe + 0xCC2B60);
    pGetScar = (void* (*)(void*))GetProcAddress(sim, "?GetScar@World@@QEAAPEAVScar@@XZ");
    pScarState = (void* (*)(void*))GetProcAddress(sim, "?GetState@Scar@@QEAAPEAVLuaConfig@@XZ");
    pLuaState = (lua_State * (*)(void*))GetProcAddress(lc, "?GetState@LuaConfig@@QEAAPEAUlua_State@@XZ");
    p_gettop = (int (*)(lua_State*))GetProcAddress(lc, "lua_gettop");
    p_settop = (void (*)(lua_State*, int))GetProcAddress(lc, "lua_settop");
    p_pushstring = (void (*)(lua_State*, const char*))GetProcAddress(lc, "lua_pushstring");
    p_pushcclosure = (void (*)(lua_State*, lua_CFunction, int))GetProcAddress(lc, "lua_pushcclosure");
    p_settable = (void (*)(lua_State*, int))GetProcAddress(lc, "lua_settable");
    p_tostring = (const char* (*)(lua_State*, int))GetProcAddress(lc, "lua_tostring");
    p_loadbuffer = (int (*)(lua_State*, const char*, size_t, const char*))GetProcAddress(lc, "luaL_loadbuffer");
    p_pcall = (int (*)(lua_State*, int, int, int))GetProcAddress(lc, "lua_pcall");
    scarResolved = pGetApplication && pGetScar && pScarState && pLuaState && p_gettop && p_settop && p_pushstring && p_pushcclosure &&
                   p_settable && p_tostring && p_loadbuffer && p_pcall;
    Log(scarResolved ? "SCAR bridge ready" : "SCAR: an export is missing; the scanner is off");
}

// ---------- the screen model ----------
struct Rect { float l = 0, r = 0, t = 0, b = 0; };
struct Item {
    void* w = nullptr;
    void* list = nullptr;   // the list box Enter opens (a list, or a combo box's choices)
    bool generic = false;   // the label is only made from the widget name: a text beside it names it better
    std::string group;      // "Player 1, seanslayer1187" for the controls in a list row
    // A setting with fixed choices (a row of radio buttons merged into one item, or a slider): Enter opens them.
    std::vector<void*> choiceW; std::vector<std::string> choiceText; int choiceSel = -1;
    void* sliderBar = nullptr; void* sliderButton = nullptr;
    void* section = nullptr; // what it is read together with: its list, or its parent group
    std::string name, label, role, value;
    bool disabled = false;
    Rect abs;
};
struct Model {
    void* screen = nullptr;
    std::string screenName;
    Rect root;
    std::vector<Item> items;
    std::vector<std::string> texts;   // text outside the items, in reading order
};

static std::string Pretty(std::string n) {
    // "btn_skirmish_game" -> "skirmish game", "OptionsButton" -> "Options"
    static const char* prefixes[] = { "btn_", "button_", "lbl_", "label_", "txt_", "text_", "chk_", "cb_", "rb_", "edit_", "lb_",
                                      "combobox", "cmb", "lstbox", "lst", "btn", "chk", "txt", "lbl", "edt", "edit" };
    std::string low = n; for (auto& c : low) c = (char)tolower((unsigned char)c);
    for (auto p : prefixes) if (low.rfind(p, 0) == 0) { n = n.substr(strlen(p)); break; }
    for (const char* suf : { "_button", "button", "_btn", "btn" }) {
        size_t L = strlen(suf); std::string l2 = n; for (auto& c : l2) c = (char)tolower((unsigned char)c);
        if (l2.size() > L && l2.compare(l2.size() - L, L, suf) == 0) { n = n.substr(0, n.size() - L); break; }
    }
    std::string o;
    for (size_t i = 0; i < n.size(); i++) {
        char c = n[i];
        if (c == '_' || c == '-') { if (!o.empty()) o += ' '; continue; }
        if (i && isupper((unsigned char)c) && islower((unsigned char)n[i - 1]) && !o.empty() && o.back() != ' ') o += ' ';
        o += c;
    }
    while (!o.empty() && o.back() == ' ') o.pop_back();
    return o.empty() ? n : o;
}
static std::string DescendantText(void* w, int depth) {
    if (depth > 12) return "";
    std::string all;
    for (void* c : Children(w)) {
        if (WidgetState(c) & 0x10) continue;
        std::string t = WidgetText(c);
        if (!t.empty()) { if (!all.empty()) all += " "; all += t; }
        std::string d = DescendantText(c, depth + 1);
        if (!d.empty()) { if (!all.empty()) all += " "; all += d; }
    }
    return all;
}
// List boxes. QI(list widget, 17) - 8 is the list: +18 the widget holding the rows (its children, one row
// widget each, with the row's text), +38 the selected row (-1 none). TextListBox::SelectItem selects a row
// and publishes the selection-changed event, so the game reacts as to a click. Proxy methods only use
// +10, the widget, so a three-pointer stand-in works as the TextListBox.
using SelectItemFn = void (*)(void*, long);
static SelectItemFn pSelectItem;
static std::vector<std::pair<void*, std::string>> ListRows(void* listWidget) {
    std::vector<std::pair<void*, std::string>> rows;
    void* ext = QI(listWidget, EXT_LIST); if (!ext) return rows;
    void* holder = P(ext, 0x10); if (!holder) return rows;
    for (void* r : Children(holder)) {
        std::string t = WidgetText(r);
        if (t.empty()) t = DescendantText(r, 0);
        rows.push_back({ r, t });
    }
    return rows;
}
static int ListSelected(void* listWidget) {
    void* ext = QI(listWidget, EXT_LIST); DWORD v = 0xFFFFFFFF;
    if (ext) RU(At(ext, 0x30), v);
    return (int)v;
}
static bool CallSelect(void* listWidget, long index) {
    void* fake[3] = { nullptr, nullptr, listWidget };
    __try { if (!pSelectItem) return false; pSelectItem(fake, index); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static bool HasControls(void* w, int depth) {
    if (!w || depth > 12 || (WidgetState(w) & 0x10)) return false;
    if (QI(w, EXT_COMBO) || QI(w, EXT_COMBO2) || QI(w, EXT_TOGGLE) || QI(w, EXT_EDIT)) return true;
    if (depth > 0 && QI(w, EXT_BUTTON) && !QI(w, EXT_CHILDREN)) return true;   // a row itself is clickable; a button in it counts
    for (void* c : Children(w)) if (HasControls(c, depth + 1)) return true;
    return false;
}
static std::string FindNamedText(void* w, const char* part, int depth) {
    if (!w || depth > 10) return "";
    for (void* c : Children(w)) {
        if (WidgetState(c) & 0x10) continue;
        if (WidgetName(c).find(part) != std::string::npos) { std::string t = WidgetText(c); if (!t.empty()) return t; }
        std::string t = FindNamedText(c, part, depth + 1); if (!t.empty()) return t;
    }
    return "";
}
// Friendlier names for widgets whose own text says nothing (or says it badly).
static std::string FriendlyName(const std::string& name) {
    static const std::map<std::string, std::string> names = {
        { "cmbslotmodename", "Player type" }, { "cmbrace", "Race" }, { "cmbcolour", "Colour" }, { "cmbteam", "Team" },
        { "comboboxteammode", "Team mode" }, { "btneditcustomization", "Army Painter" },
    };
    std::string low = name; for (auto& ch : low) ch = (char)tolower((unsigned char)ch);
    auto f = names.find(low); return f != names.end() ? f->second : "";
}
static bool CoversScreen(const Rect& a) { return a.l <= 0.001f && a.r >= 0.999f && a.t <= 0.001f && a.b >= 0.999f; }
struct Collect {
    std::vector<Item>* items; std::vector<std::pair<Rect, std::string>>* texts; int count = 0;
    // The last full-screen layer (started last) that holds items: a panel drawn over the screen, such as the
    // skirmish Game Options. While it is up, only its items are read.
    size_t layerItems = 0, layerItemsEnd = 0, layerTexts = 0, layerTextsEnd = 0; bool layer = false;
    void* listSection = nullptr;   // while walking a list's rows: the list
    bool loadScreen = false;       // a loading screen: its lists (the players) are text, not something to pick
};
// A settings row (the Options list): its name is its txtName text. Its radio buttons (ON/OFF, HIGH/MED/LOW)
// become one item, "Model Detail, HIGH", whose choices Enter opens; its other controls (a combo box, a slider,
// a test button) are named after the row.
static Rect AbsRect(void* w);
static void SettingRow(void* row, std::vector<Item>& items, size_t from) {
    std::string rowName = FindNamedText(row, "txtName", 0);
    if (rowName.empty()) return;
    std::vector<size_t> radios;
    for (size_t i = from; i < items.size(); i++) if (items[i].role == "radio button") radios.push_back(i);
    if (radios.size() >= 2) {
        Item m = items[radios[0]];
        std::vector<std::pair<float, size_t>> order; for (size_t i : radios) order.push_back({ items[i].abs.l, i });
        std::sort(order.begin(), order.end());
        m.choiceW.clear(); m.choiceText.clear(); m.choiceSel = -1; m.value.clear();
        for (auto& o : order) {
            const Item& r = items[o.second];
            if (r.value == "checked") { m.choiceSel = (int)m.choiceW.size(); m.value = r.label; }
            m.choiceW.push_back(r.w); m.choiceText.push_back(r.label);
        }
        m.label = rowName; m.role = "choice"; m.generic = false; m.name = "setting_" + rowName;
        if (m.value.empty()) m.value = "not set";
        for (size_t k = radios.size(); k-- > 0;) items.erase(items.begin() + radios[k]);
        items.insert(items.begin() + radios[0], m);
    }
    for (size_t i = from; i < items.size(); i++) {
        Item& it = items[i];
        if (it.role == "choice") continue;
        std::string low = it.name; for (auto& ch : low) ch = (char)tolower((unsigned char)ch);
        if (low.find("btn_test") != std::string::npos) it.label = rowName + ", test";
        else if (it.generic || it.label.empty()) it.label = rowName;
        it.generic = false;
    }
}
static void Walk(void* w, float pl, float pt, int depth, Collect& c) {
    if (!w || depth > 40 || ++c.count > 5000) return;
    DWORD st = WidgetState(w);
    if (st & 0x10) return;                       // hidden, and so is everything under it
    Rect rel, a; RF(At(w, 0x48), rel.l); RF(At(w, 0x4C), rel.r); RF(At(w, 0x50), rel.t); RF(At(w, 0x54), rel.b);
    a.l = pl + rel.l; a.r = pl + rel.r; a.t = pt + rel.t; a.b = pt + rel.b;
    std::string name = WidgetName(w);
    if (name.find("scrlBar") != std::string::npos) return;          // list scroll bars: the mod scrolls lists itself
    // Groups (grp_Screen, grpButtons, ...) carry the button extension too, but they have children: they are
    // containers, not buttons. A real button has no children.
    bool button = QI(w, EXT_BUTTON) != nullptr && !QI(w, EXT_CHILDREN);
    if (button && rel.r - rel.l <= 0.0001f && rel.b - rel.t <= 0.0001f) return;   // zero-size placeholders
    void* toggle = QI(w, EXT_TOGGLE);
    void* edit = QI(w, EXT_EDIT);
    void* list = QI(w, EXT_LIST);
    std::string friendly = FriendlyName(name);
    if (QI(w, EXT_COMBO) || QI(w, EXT_COMBO2)) {
        // A combo box (cmbRace, comboBoxTeamMode): lbl_<name> shows the value, btn_<name> opens it, and the
        // hidden lstBox_<name> holds the choices. One item; Enter opens its list.
        Item it; it.w = w; it.name = name; it.abs = a; it.disabled = (st & 0x08) != 0; it.role = "combo box";
        it.label = friendly.empty() ? Pretty(name) : friendly; it.generic = friendly.empty();
        for (void* ch : Children(w)) {
            std::string cn = WidgetName(ch);
            if (QI(ch, EXT_LIST)) it.list = ch;
            else if (it.value.empty() && cn.rfind("lbl", 0) == 0) it.value = WidgetText(ch);
        }
        if (it.value.empty()) it.value = "empty";
        it.section = c.listSection ? c.listSection : (void*)((char*)P(w, 0x68) + (it.role == "button" ? 1 : 0)); c.items->push_back(it);
        return;
    }
    if (button || toggle || edit) {
        Item it; it.w = w; it.name = name; it.abs = a; it.disabled = (st & 0x08) != 0;
        it.label = WidgetText(w);
        if (it.label.empty()) it.label = DescendantText(w, 0);
        if (edit) {
            wchar_t b[2048]; CopyWString(At(edit, 0x28), b, 2048);
            it.role = "edit"; it.value = Clean(b);
            if (it.value == it.label) it.label.clear();
        } else if (toggle) {
            BYTE on = 0; RB(At(toggle, 0x18), on);
            std::string low = name; for (auto& ch : low) ch = (char)tolower((unsigned char)ch);
            bool radio = QI(w, 12) != nullptr || low.find("radio") != std::string::npos || low.rfind("rb", 0) == 0;
            it.role = radio ? "radio button" : "check box";
            it.value = on ? "checked" : "not checked";
            // Page tabs (Options: Graphics, Sound, Gameplay in grpOptionsToggle) read as tabs.
            std::string parentName = WidgetName(P(w, 0x68)); for (auto& ch : parentName) ch = (char)tolower((unsigned char)ch);
            if (radio && parentName.find("toggle") != std::string::npos) { it.role = "tab"; it.value = on ? "selected" : ""; }
            if (low.rfind("btnnumteams", 0) == 0) it.label = "Auto teams " + it.label;
        } else it.role = "button";
        if (!friendly.empty() && it.label.empty()) it.label = friendly;
        if (it.label.empty()) { it.label = WidgetTooltip(w); it.generic = true; }
        if (it.label.empty()) it.label = Pretty(name);
        it.section = c.listSection ? c.listSection : (void*)((char*)P(w, 0x68) + (it.role == "button" ? 1 : 0)); c.items->push_back(it);
        return;                                  // its own text is part of it
    }
    if (list) {
        auto rows = ListRows(w);
        std::string low = name; for (auto& ch : low) ch = (char)tolower((unsigned char)ch);
        bool readOnly = c.loadScreen || low.rfind("lbl", 0) == 0 || low.rfind("txt", 0) == 0 || (low.size() > 4 && low.compare(low.size() - 4, 4, "read") == 0);
        if (readOnly) {
            // A list used as a text box (lblMapDesc, lstWinConditionsRead): its rows are text, each where it sits.
            void* ext = QI(w, EXT_LIST); void* holder = ext ? P(ext, 0x10) : nullptr;
            float hl = 0, ht = 0; if (holder) { RF(At(holder, 0x48), hl); RF(At(holder, 0x50), ht); }
            for (auto& r : rows) {
                if (r.second.empty()) continue;
                Rect rr; RF(At(r.first, 0x48), rr.l); RF(At(r.first, 0x4C), rr.r); RF(At(r.first, 0x50), rr.t); RF(At(r.first, 0x54), rr.b);
                Rect ra{ a.l + hl + rr.l, a.l + hl + rr.r, a.t + ht + rr.t, a.t + ht + rr.b };
                c.texts->push_back({ ra, r.second });
            }
            return;
        }
        if (rows.empty()) return;                // nothing in it yet (the players list before a map is accepted)
        bool controls = false;
        for (auto& r : rows) if (HasControls(r.first, 0)) { controls = true; break; }
        if (controls) {
            // Rows with controls of their own (the skirmish player slots): each row's controls are items, and
            // they carry the row's name ("Player 1, seanslayer1187").
            void* ext = QI(w, EXT_LIST); void* holder = ext ? P(ext, 0x10) : nullptr;
            float hl = 0, ht = 0; if (holder) { RF(At(holder, 0x48), hl); RF(At(holder, 0x50), ht); }
            int n = 0; bool players = low.find("player") != std::string::npos;
            void* outer = c.listSection; c.listSection = w;
            for (auto& r : rows) {
                if (WidgetState(r.first) & 0x10) continue;
                size_t before = c.items->size();
                Walk(r.first, a.l + hl, a.t + ht, depth + 2, c);
                if (c.items->size() == before) continue;
                if (!players) { SettingRow(r.first, *c.items, before); continue; }
                n++;
                std::string who = FindNamedText(r.first, "PlayerName", 0);
                std::string group = Fmt("Player %d", n) + (who.empty() ? "" : ", " + who);
                for (size_t i = before; i < c.items->size(); i++) (*c.items)[i].group = group;
            }
            c.listSection = outer;
            return;
        }
        // A list is one item; Enter opens it and its rows are read one by one (ListRows).
        Item it; it.w = w; it.list = w; it.name = name; it.abs = a; it.disabled = (st & 0x08) != 0; it.role = "list";
        it.label = WidgetTooltip(w);
        if (it.label.empty()) it.label = Pretty(it.name);
        int sel = ListSelected(w);
        it.value = sel >= 0 && sel < (int)rows.size() ? rows[sel].second : "nothing selected";
        it.value += Fmt(", %d rows", (int)rows.size());
        it.section = c.listSection ? c.listSection : (void*)((char*)P(w, 0x68) + (it.role == "button" ? 1 : 0)); c.items->push_back(it);
        return;
    }
    // A slider (the Options volumes: 4_slider_Bar with its 4_slider_Button beside it): one item, its value the
    // button's place along the bar.
    if (QI(w, 24) && name.find("slider_Bar") != std::string::npos) {
        Item it; it.w = w; it.name = name; it.abs = a; it.disabled = (st & 0x08) != 0; it.role = "slider"; it.generic = true;
        it.label = Pretty(name); it.sliderBar = w;
        std::string btnName = name.substr(0, name.find("slider_Bar")) + "slider_Button";
        void* parent = P(w, 0x68);
        if (parent) for (void* ch : Children(parent)) if (WidgetName(ch) == btnName && !(WidgetState(ch) & 0x10)) it.sliderButton = ch;
        if (it.sliderButton) {
            Rect bar = AbsRect(w), btn = AbsRect(it.sliderButton);
            float span = (bar.r - bar.l) - (btn.r - btn.l);
            float f = span > 0.0001f ? (btn.l - bar.l) / span : 0;
            int pct = (int)(std::max(0.0f, std::min(1.0f, f)) * 100 + 0.5f);
            it.value = Fmt("%d percent", pct);
            for (int p = 0; p <= 100; p += 10) it.choiceText.push_back(Fmt("%d percent", p));
            it.choiceSel = (pct + 5) / 10;
        }
        it.section = c.listSection ? c.listSection : P(w, 0x68); c.items->push_back(it);
        return;
    }
    std::string t = WidgetText(w);
    if (!t.empty()) c.texts->push_back({ a, t });
    bool layer = depth > 0 && QI(w, EXT_CHILDREN) && CoversScreen(a);
    size_t items0 = c.items->size(), texts0 = c.texts->size();
    for (void* ch : Children(w)) Walk(ch, a.l, a.t, depth + 1, c);
    if (layer && c.items->size() > items0 && (!c.layer || items0 >= c.layerItems)) {
        c.layer = true; c.layerItems = items0; c.layerItemsEnd = c.items->size(); c.layerTexts = texts0; c.layerTextsEnd = c.texts->size();
    }
}
static bool ReadingOrder(const Rect& x, const Rect& y) {
    // UI units run 0..1: rows whose tops are within half a row height of each other read left to right.
    float hx = x.b - x.t, hy = y.b - y.t; float tol = std::max(0.004f, std::min(hx, hy) * 0.5f);
    if (fabsf(x.t - y.t) > tol) return x.t < y.t;
    return x.l < y.l;
}
static Model Build(void* screen) {
    Model m; m.screen = screen; m.screenName = ScreenName(screen);
    void* root = P(screen, 0x48); if (!root) return m;
    RF(At(root, 0x48), m.root.l); RF(At(root, 0x4C), m.root.r); RF(At(root, 0x50), m.root.t); RF(At(root, 0x54), m.root.b);
    std::vector<std::pair<Rect, std::string>> texts; Collect c{ &m.items, &texts };
    { std::string low = m.screenName; for (auto& ch : low) ch = (char)tolower((unsigned char)ch); c.loadScreen = low.find("loadscreen") != std::string::npos; }
    // The root's own rect is the frame; its children are placed relative to its left/top.
    Walk(root, 0, 0, 0, c);
    if (c.layer) {
        m.items = std::vector<Item>(m.items.begin() + c.layerItems, m.items.begin() + c.layerItemsEnd);
        texts = std::vector<std::pair<Rect, std::string>>(texts.begin() + c.layerTexts, texts.begin() + c.layerTextsEnd);
    }
    // A control named only after its widget takes the text just left of it on its row (the options labels).
    for (auto& it : m.items) {
        if (!it.generic) continue;
        float cy = (it.abs.t + it.abs.b) / 2, best = 1e9f; const std::string* found = nullptr;
        for (auto& t : texts) {
            float ty = (t.first.t + t.first.b) / 2;
            if (fabsf(ty - cy) > std::max(0.012f, (it.abs.b - it.abs.t) * 0.6f)) continue;
            if (t.first.l >= it.abs.l) continue;
            float gap = it.abs.l - std::min(t.first.r, it.abs.l);
            if (gap < 0.25f && it.abs.l - t.first.l < best) { best = it.abs.l - t.first.l; found = &t.second; }
        }
        if (found) { it.label = *found; it.generic = false; }
    }
    for (auto& it : m.items) {
        // "Race, Race: Space Marines": the value already says it.
        std::string l = it.label, v = it.value; for (auto& ch : l) ch = (char)tolower((unsigned char)ch); for (auto& ch : v) ch = (char)tolower((unsigned char)ch);
        if (!l.empty() && v.rfind(l, 0) == 0) it.label.clear();
    }
    // Reading order by section: a group's items (a column of options, a list's rows) are read together, and
    // the groups follow one another by where their first item sits.
    std::map<void*, Rect> first;
    for (auto& it : m.items) { auto f = first.find(it.section); if (f == first.end() || ReadingOrder(it.abs, f->second)) first[it.section] = it.abs; }
    std::stable_sort(m.items.begin(), m.items.end(), [&](const Item& a, const Item& b) {
        if (a.section != b.section) {
            const Rect &fa = first[a.section], &fb = first[b.section];
            if (ReadingOrder(fa, fb)) return true;
            if (ReadingOrder(fb, fa)) return false;
            return a.section < b.section;
        }
        return ReadingOrder(a.abs, b.abs);
    });
    std::stable_sort(texts.begin(), texts.end(), [](const auto& a, const auto& b) { return ReadingOrder(a.first, b.first); });
    for (auto& t : texts) m.texts.push_back(t.second);
    return m;
}

// ---------- dump (log) ----------
static void DumpWidget(void* w, float pl, float pt, int depth, int& count, std::string& out) {
    if (!w || depth > 40 || ++count > 3000) return;
    Rect rel; RF(At(w, 0x48), rel.l); RF(At(w, 0x4C), rel.r); RF(At(w, 0x50), rel.t); RF(At(w, 0x54), rel.b);
    std::string ids; for (auto id : ExtIds(w)) ids += Fmt("%s%lu", ids.empty() ? "" : ",", id);
    std::string extra;
    if (void* e = QI(w, EXT_TOGGLE)) { BYTE on = 0; RB(At(e, 0x18), on); extra += Fmt(" checked=%d", on); }
    if (void* e = QI(w, EXT_EDIT)) { wchar_t b[512]; CopyWString(At(e, 0x28), b, 512); extra += " edit=\"" + Utf8(b) + "\""; }
    std::string tip = WidgetTooltip(w); if (!tip.empty()) extra += " tip=\"" + tip + "\"";
    out += Fmt("%*s%s [%s] st=%X rel=(%.3f,%.3f,%.3f,%.3f) abs=(%.3f,%.3f) text=\"", depth * 2, "", WidgetName(w).c_str(), ids.c_str(),
               WidgetState(w), rel.l, rel.r, rel.t, rel.b, pl + rel.l, pt + rel.t) + WidgetText(w) + "\"" + extra + "\r\n";
    for (void* c : Children(w)) DumpWidget(c, pl + rel.l, pt + rel.t, depth + 1, count, out);
}
static void DumpAll(const char* why) {
    void* sm = Manager(); DWORD state = 0; if (sm) RU(At(sm, 0x30), state);
    std::string out = Fmt("==== DUMP (%s) manager %p state %u\r\n", why, sm, state);
    auto screens = ActiveScreens();
    for (size_t i = 0; i < screens.size(); i++) {
        void* s = screens[i]; int count = 0;
        out += Fmt("== screen %d/%d \"%s\" %p\r\n", (int)i + 1, (int)screens.size(), ScreenName(s).c_str(), s);
        DumpWidget(P(s, 0x48), 0, 0, 1, count, out);
    }
    Log(out + "==== END DUMP");
}

// ---------- navigation ----------
static HWND gameWnd;
static Model cur;
static int focus = -1;
static std::map<std::string, std::string> rememberedFocus;   // screen name -> item key
static std::set<std::string> lastKeys;
static std::vector<std::string> focusStack;   // items that opened the panels now showing, innermost last
static DWORD respeakAt, lastBuild;
static std::string focusSpoken;
static int clickStage = -1; static POINT clickAt;
static bool clickHere, clickRight;   // [ and ]: click where the mouse is, left or right
static void* listOpen; static int listRow;   // a list opened with Enter, and the row being read
static bool choiceOpen; static std::string choiceKey; static int choiceRow;   // a setting's choices, opened with Enter
static std::string choiceSaid; static DWORD choiceSayAt;                      // say this setting again after a change

// Screens where the arrow keys belong to the game (a match in progress).
static std::string Lower(std::string s) { for (auto& c : s) c = (char)tolower((unsigned char)c); return s; }
static bool InGameScreen(const std::string& name) {
    std::string n = Lower(name);
    return n == "gamescreen" || n == "gamescreen2" || n == "subtitlescreen" || n == "quickchat";
}
static bool MovieScreen(const std::string& name) { return Lower(name).find("movie") != std::string::npos; }
static std::string Key(const Item& it) { return it.name + "|" + it.label + "|" + Fmt("%.3f,%.3f", it.abs.l, it.abs.t); }
static std::string ScreenTitle(const std::string& n) {
    static const std::map<std::string, std::string> names = {
        { "mainmenu", "Main menu" }, { "skirmishgamesetup", "Skirmish setup" }, { "optionspopup", "Options" },
        { "multiplayermenu", "Multiplayer" }, { "langamesetup", "LAN game setup" }, { "lanjoinmenu", "Join LAN game" },
        { "playerprofile", "Player profile" }, { "quitpopup", "Quit" }, { "quitconfirmpopup", "Quit" },
        { "exittowindows", "Exit to Windows" }, { "areyousurepopup", "Are you sure" }, { "messagebox", "Message" },
        { "loadgamepopup", "Load game" }, { "pausedialog", "Game menu" }, { "campaignselection", "Campaign selection" },
        { "wxpcampaignmenu", "Campaign" }, { "wxpcampaignmenupopup", "Campaign" }, { "modmenu", "Mods" },
        { "unitcustomization", "Army painter" }, { "armynew", "New army" }, { "armysave", "Save army" },
        { "armydelete", "Delete army" }, { "postgamesummaryscreen", "Game summary" }, { "playerstats", "Player stats" },
        { "objectivespopup", "Objectives" }, { "briefingscreen", "Briefing" }, { "creategamebox", "Create game" },
        { "directconnectiongamesetup", "Direct connection setup" }, { "credits", "Credits" },
        { "playtutorialbox", "Play tutorial" }, { "medalspopup", "Medals" }, { "allies", "Allies" },
        { "gameloadscreen", "Loading complete" },   // navigable only once its Start Mission button shows
    };
    auto f = names.find(Lower(n)); return f != names.end() ? f->second : Pretty(n);
}
static bool IsDialog(const std::string& name) {
    std::string n = Lower(name);
    return n.find("popup") != std::string::npos || n.find("box") != std::string::npos || n.find("confirm") != std::string::npos ||
           n == "exittowindows" || n == "pausedialog";
}
static std::string Describe(const Item& it, int index, int count) {
    std::string s = it.label;
    if (!it.value.empty()) s += (s.empty() ? "" : ", ") + it.value;
    // A setting ("Model Detail, HIGH") says no role; Enter opens its choices.
    if ((it.role != "button" && it.role != "choice") || s.empty()) s += (s.empty() ? "" : ", ") + it.role;
    if (it.disabled) s += ", unavailable";
    s += Fmt(", %d of %d", index + 1, count);
    return s;
}

// UI coordinates run 0..1 over a 4:3 area (the screen's aspect ratio, Screen +58) centred in the window:
// on a wider window the art reaches past 0 and 1 into the sides (the main menu background spans -0.375 to
// 1.375, which is 21:9), on a narrower one the area is letterboxed.
static float ScreenAspect() {
    float a = 0; if (cur.screen) RF(At(cur.screen, 0x58), a);
    return (a > 0.5f && a < 4.0f) ? a : 4.0f / 3.0f;
}
static POINT ToClient(float x, float y) {
    RECT cr{}; GetClientRect(gameWnd, &cr);
    float cw = (float)cr.right, ch = (float)cr.bottom, a = ScreenAspect();
    float w = ch * a, h = ch;
    if (w > cw) { w = cw; h = cw / a; }
    float ox = (cw - w) / 2, oy = (ch - h) / 2;
    POINT p{ (LONG)(ox + x * w), (LONG)(oy + y * h) };
    return p;
}
static void* hoverCheckWidget; static DWORD hoverCheckAt;
static void MoveMouseTo(const Item& it) {
    POINT p = ToClient((it.abs.l + it.abs.r) / 2, (it.abs.t + it.abs.b) / 2);
    ClientToScreen(gameWnd, &p); SetCursorPos(p.x, p.y);
}
static std::string lastGroup;
static void SpeakFocus(bool interrupt, bool withGroup = false) {
    if (focus < 0 || focus >= (int)cur.items.size()) return;
    const Item& it = cur.items[focus];
    focusSpoken = Describe(it, focus, (int)cur.items.size());
    // Entering another player's row names the player first.
    std::string prefix = !it.group.empty() && (withGroup || it.group != lastGroup) ? it.group + ". " : "";
    lastGroup = it.group;
    Speak(prefix + focusSpoken, interrupt);
}
static void SetFocus(int i, bool speak = true) {
    if (cur.items.empty()) { focus = -1; return; }
    int n = (int)cur.items.size();
    focus = ((i % n) + n) % n;
    rememberedFocus[cur.screenName] = Key(cur.items[focus]);
    MoveMouseTo(cur.items[focus]);
    if (speak) SpeakFocus(true);
}
static void Click() {
    if (focus < 0 || focus >= (int)cur.items.size()) return;
    const Item& it = cur.items[focus];
    if (it.disabled) { Speak("unavailable"); return; }
    clickAt = ToClient((it.abs.l + it.abs.r) / 2, (it.abs.t + it.abs.b) / 2);
    clickStage = 0;
    Log(Fmt("CLICK \"%s\" (%s) at client %d,%d", it.label.c_str(), it.name.c_str(), clickAt.x, clickAt.y));
}
static void ClickStep() {
    if (clickStage < 0) return;
    // The pointer is already on the item (moving the focus put it there), so press at once and release on the
    // next tick: the game sees the press and the release in different frames.
    POINT pt = clickAt; ClientToScreen(gameWnd, &pt);
    INPUT in{}; in.type = INPUT_MOUSE;
    if (clickStage == 0) {
        if (!clickHere) SetCursorPos(pt.x, pt.y);
        in.mi.dwFlags = clickRight ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_LEFTDOWN; SendInput(1, &in, sizeof in); clickStage = 1;
    } else {
        in.mi.dwFlags = clickRight ? MOUSEEVENTF_RIGHTUP : MOUSEEVENTF_LEFTUP; SendInput(1, &in, sizeof in);
        if (!clickHere) respeakAt = GetTickCount() + 200;
        clickStage = -1; lastBuild = 0; clickHere = clickRight = false;
    }
}

// The screen the keys work on: the topmost active screen with something to press, unless it is a match or
// a movie.
static bool movieShowing;
static DWORD screenShownAt;   // when the current menu screen came up
static void* NavScreen(std::vector<void*>& screens, Model& out) {
    movieShowing = false;
    for (int i = (int)screens.size() - 1; i >= 0; i--) {
        std::string n = ScreenName(screens[i]);
        if (MovieScreen(n)) { movieShowing = true; return nullptr; }
        if (InGameScreen(n)) return nullptr;
        Model m = Build(screens[i]);
        if (!m.items.empty()) { out = std::move(m); return screens[i]; }
    }
    return nullptr;
}

// ---------- widgets by name, the help panel ----------
// A widget's place on the screen: its rect plus every parent's left/top.
static Rect AbsRect(void* w) {
    Rect r; RF(At(w, 0x48), r.l); RF(At(w, 0x4C), r.r); RF(At(w, 0x50), r.t); RF(At(w, 0x54), r.b);
    for (void* p = P(w, 0x68); p; p = P(p, 0x68)) { float l = 0, t = 0; RF(At(p, 0x48), l); RF(At(p, 0x50), t); r.l += l; r.r += l; r.t += t; r.b += t; }
    return r;
}
// Shown: neither it nor any parent is hidden.
static bool Shown(void* w) { for (int i = 0; w && i < 60; i++, w = P(w, 0x68)) if (WidgetState(w) & 0x10) return false; return true; }
static void* FindWidgetIn(void* w, const char* name, int depth) {
    if (!w || depth > 40 || (WidgetState(w) & 0x10)) return nullptr;
    if (WidgetName(w) == name) return w;
    for (void* c : Children(w)) if (void* f = FindWidgetIn(c, name, depth + 1)) return f;
    return nullptr;
}
static void* FindVisibleWidget(const char* name) {
    auto screens = ActiveScreens();
    for (int i = (int)screens.size() - 1; i >= 0; i--) if (void* w = FindWidgetIn(P(screens[i], 0x48), name, 0)) return w;
    return nullptr;
}
// Every shown text whose widget name starts with the prefix, in tree order, as name=text.
static void CollectTexts(void* w, const char* prefix, int depth, std::vector<std::pair<std::string, std::string>>& out) {
    if (!w || depth > 40 || (WidgetState(w) & 0x10)) return;
    std::string n = WidgetName(w);
    if (n.rfind(prefix, 0) == 0) { std::string t = WidgetText(w); if (!t.empty()) out.push_back({ n, t }); }
    if (void* e = QI(w, EXT_LIST)) { (void)e; if (n.rfind("listHelp", 0) == 0) for (auto& r : ListRows(w)) if (!r.second.empty()) out.push_back({ n, r.second }); }
    for (void* c : Children(w)) CollectTexts(c, prefix, depth + 1, out);
}
// The help panel the game shows for what the mouse is over (GameScreen grpAllHelpText: txtHelpTitle..., cost,
// requirements, description, hotkey).
static std::string HelpText() {
    std::vector<std::pair<std::string, std::string>> t;
    for (void* s : ActiveScreens()) CollectTexts(P(s, 0x48), "txtHelp", 0, t);   // the listHelp rows come with it
    std::string out; for (auto& p : t) out += p.first + "=" + p.second + " | ";
    return out;
}

// ---------- command file (development) ----------
// %LOCALAPPDATA%\DoW Access\cmd.txt, if it exists, is read and deleted; its lines run one after another:
//   key <name or hex vk>   the key goes to the game window as a real key press (through the key hook)
//   wait <ms>              pause
//   focus <text>           move the focus to the first item whose label or name contains the text
//   dump                   write the screens to the log
static bool OnKey(WPARAM vk);
static bool PickByText(bool scan, const std::string& text);
static bool keyLog;   // development: log every key the hook sees ("keylog on" in the command file)
static std::vector<std::string> cmds;
static DWORD cmdWaitUntil, cmdCheckAt;
static WPARAM KeyCode(std::string s) {
    static const std::map<std::string, WPARAM> names = {
        { "up", VK_UP }, { "down", VK_DOWN }, { "left", VK_LEFT }, { "right", VK_RIGHT }, { "enter", VK_RETURN },
        { "escape", VK_ESCAPE }, { "space", VK_SPACE }, { "tab", VK_TAB }, { "home", VK_HOME }, { "end", VK_END },
        { "pgup", VK_PRIOR }, { "pgdn", VK_NEXT }, { "f1", VK_F1 }, { "f2", VK_F2 }, { "f3", VK_F3 }, { "f4", VK_F4 },
        { "lbracket", VK_OEM_4 }, { "rbracket", VK_OEM_6 }, { "comma", VK_OEM_COMMA }, { "period", VK_OEM_PERIOD } };
    for (auto& c : s) c = (char)tolower((unsigned char)c);
    auto f = names.find(s); return f != names.end() ? f->second : (WPARAM)strtoul(s.c_str(), nullptr, 16);
}
static void RunCommands() {
    DWORD now = GetTickCount();
    if (cmds.empty() && now >= cmdCheckAt) {
        cmdCheckAt = now + 300;
        std::wstring path = dataDir + L"cmd.txt";
        HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (f != INVALID_HANDLE_VALUE) {
            char buf[8192]; DWORD n = 0; ReadFile(f, buf, sizeof buf - 1, &n, nullptr); buf[n] = 0; CloseHandle(f); DeleteFileW(path.c_str());
            std::string s(buf), line;
            for (char c : s) { if (c == '\n') { if (!line.empty()) cmds.push_back(line); line.clear(); } else if (c != '\r') line += c; }
            if (!line.empty()) cmds.push_back(line);
        }
    }
    if (cmds.empty() || now < cmdWaitUntil || clickStage >= 0) return;
    std::string c = cmds.front(); cmds.erase(cmds.begin());
    Log("CMD " + c);
    std::string verb = c.substr(0, c.find(' ')), arg = c.find(' ') == std::string::npos ? "" : c.substr(c.find(' ') + 1);
    if (verb == "key") {
        WPARAM vk = KeyCode(arg); UINT sc = MapVirtualKeyW((UINT)vk, MAPVK_VK_TO_VSC);
        PostMessageW(gameWnd, WM_KEYDOWN, vk, 1 | (sc << 16)); PostMessageW(gameWnd, WM_KEYUP, vk, 1 | (sc << 16) | 0xC0000000);
        cmdWaitUntil = now + 120;
    } else if (verb == "wait") cmdWaitUntil = now + (DWORD)atoi(arg.c_str());
    else if (verb == "dump") DumpAll("cmd");
    else if (verb == "hover") {   // put the mouse on the named visible widget
        void* w = FindVisibleWidget(arg.c_str());
        if (!w) Log("HOVER: no visible " + arg);
        else { Rect a = AbsRect(w); POINT p = ToClient((a.l + a.r) / 2, (a.t + a.b) / 2); ClientToScreen(gameWnd, &p); SetCursorPos(p.x, p.y); Log(Fmt("HOVER %s at %d,%d", arg.c_str(), p.x, p.y)); }
    }
    else if (verb == "help") Log("HELP " + HelpText());
    else if (verb == "keylog") keyLog = arg == "on";
    else if (verb == "send" || verb == "ctrlsend") {   // a real key press (SendInput), with Ctrl held for ctrlsend
        WPARAM vk = KeyCode(arg); std::vector<INPUT> in;
        auto key = [&](WORD v, bool up) { INPUT i{}; i.type = INPUT_KEYBOARD; i.ki.wVk = v; i.ki.wScan = (WORD)MapVirtualKeyW(v, MAPVK_VK_TO_VSC); i.ki.dwFlags = up ? KEYEVENTF_KEYUP : 0; in.push_back(i); };
        if (verb == "ctrlsend") key(VK_CONTROL, false);
        key((WORD)vk, false); key((WORD)vk, true);
        if (verb == "ctrlsend") key(VK_CONTROL, true);
        SendInput((UINT)in.size(), in.data(), sizeof(INPUT));
        cmdWaitUntil = now + 150;
    }
    else if (verb == "scanpick" || verb == "menupick") { if (!PickByText(verb == "scanpick", arg)) Log("PICK: nothing like " + arg); }
    else if (verb == "items") {   // what the reader finds on every active screen, with tooltips
        for (void* s : ActiveScreens()) {
            Model mm = Build(s); Log(Fmt("ITEMS %s: %d", mm.screenName.c_str(), (int)mm.items.size()));
            for (auto& it : mm.items) Log(Fmt("  %s | %s | %s | %s%s | at %.3f,%.3f | tip: %s", it.name.c_str(), it.label.c_str(), it.role.c_str(), it.value.c_str(),
                                           it.disabled ? " | disabled" : "", it.abs.l, it.abs.t, it.w ? WidgetTooltip(it.w).c_str() : ""));
        }
    }
    else if (verb == "scar") { bool ok = false; auto out = Scar(arg, &ok); Log(Fmt("SCAR %s, %d lines", ok ? "ok" : "failed", (int)out.size())); for (auto& l : out) Log("  > " + l); }
    else if (verb == "ctrlkey" || verb == "shiftkey") {   // a key with Ctrl (or Shift) held, straight to the mod's key handler
        int mod = verb == "ctrlkey" ? VK_CONTROL : VK_SHIFT;
        BYTE ks[256]; GetKeyboardState(ks); BYTE old = ks[mod]; ks[mod] = 0x80; SetKeyboardState(ks);
        OnKey(KeyCode(arg)); ks[mod] = old; SetKeyboardState(ks);
    }
    else if (verb == "focus") {
        std::string want = arg; for (auto& ch : want) ch = (char)tolower((unsigned char)ch);
        for (int i = 0; i < (int)cur.items.size(); i++) {
            std::string l = cur.items[i].label + " " + cur.items[i].name; for (auto& ch : l) ch = (char)tolower((unsigned char)ch);
            if (l.find(want) != std::string::npos) { SetFocus(i); break; }
        }
        cmdWaitUntil = now + 120;
    }
}
// The match loading screen: "Loading. Team 1: seanslayer1187, Space Marines. Team 2: Computer 1, Random."
// Each team is a list of rows (a team name row, then one row per player: name and race), one list per side.
static void CollectLists(void* w, float pl, int depth, std::vector<std::pair<float, void*>>& out) {
    if (!w || depth > 30 || (WidgetState(w) & 0x10)) return;
    float l = 0; RF(At(w, 0x48), l);
    if (QI(w, EXT_LIST)) { out.push_back({ pl + l, w }); return; }
    for (void* c : Children(w)) CollectLists(c, pl + l, depth + 1, out);
}
static std::string LoadingText(void* screen) {
    std::vector<std::pair<float, void*>> lists; CollectLists(P(screen, 0x48), 0, 0, lists);
    std::stable_sort(lists.begin(), lists.end(), [](auto& a, auto& b) { return a.first < b.first; });
    std::string s = "Loading";
    for (auto& l : lists) {
        for (auto& r : ListRows(l.second)) {
            if (WidgetState(r.first) & 0x10) continue;
            std::string name = FindNamedText(r.first, "PlayerName", 0), race = FindNamedText(r.first, "PlayerRace", 0), t = FindNamedText(r.first, "TeamName", 0);
            if (!t.empty() && name.empty()) { s += ". " + t + ":"; continue; }
            if (!name.empty()) s += " " + name + (race.empty() ? "" : ", " + race);
        }
    }
    return s + ".";
}
static std::string lastScreenSet;
// A match is on screen (not its loading screen): the scanner and the selection may ask SCAR.
static bool InMatch() {
    std::string low = lastScreenSet; for (auto& ch : low) ch = (char)tolower((unsigned char)ch);
    return low.find("gamescreen") != std::string::npos && low.find("loadscreen") == std::string::npos;
}
static bool loadingSpoken;
static void CalibrationStep();
static void SelectionTick();
static void RunJobs();
static void PlaceTick();
static void Tick() {
    ClickStep();
    RunJobs();
    CalibrationStep();
    SelectionTick();
    PlaceTick();
    DWORD now = GetTickCount();
    if (hoverCheckWidget && now >= hoverCheckAt) {
        POINT c; GetCursorPos(&c); ScreenToClient(gameWnd, &c);
        Log(Fmt("HOVER %s state=%X cursor client %d,%d", WidgetName(hoverCheckWidget).c_str(), WidgetState(hoverCheckWidget), c.x, c.y));
        hoverCheckWidget = nullptr;
    }
    RunCommands();
    if (now - lastBuild < 60) return;
    lastBuild = now;
    auto screens = ActiveScreens();
    std::string set; for (void* s : screens) set += ScreenName(s) + " ";
    if (set != lastScreenSet) {
        Log("SCREENS " + set);
        std::string low = set; for (auto& ch : low) ch = (char)tolower((unsigned char)ch);
        bool loading = low.find("gameloadscreen") != std::string::npos;
        if (loading && !loadingSpoken && !screens.empty()) { loadingSpoken = true; Speak(LoadingText(screens.back()), true); }
        // From the loading screen into the match.
        if (!loading && loadingSpoken && low.find("gamescreen") != std::string::npos) { loadingSpoken = false; Speak("Match started", true); }
        if (!loading && low.find("gamescreen") == std::string::npos) loadingSpoken = false;
        lastScreenSet = set; DumpAll("screens changed");
    }
    Model m;
    void* s = NavScreen(screens, m);
    if (!s) { if (cur.screen) { cur = Model(); focus = -1; lastKeys.clear(); listOpen = nullptr; focusStack.clear(); } return; }
    std::set<std::string> keys; for (auto& it : m.items) keys.insert(Key(it));
    bool newScreen = s != cur.screen || m.screenName != cur.screenName;
    std::string oldFocusKey = focus >= 0 && focus < (int)cur.items.size() ? Key(cur.items[focus]) : "";
    std::string oldFocusText = focusSpoken;
    std::set<std::string> oldKeys = lastKeys;
    std::vector<std::pair<void*, std::string>> oldItemsW; std::vector<std::string> oldNames;
    for (auto& it : cur.items) { oldItemsW.push_back({ it.w, it.label }); oldNames.push_back(it.name); }
    cur = m; lastKeys = keys;
    if (newScreen) {
        focus = -1; focusStack.clear(); listOpen = nullptr; lastGroup.clear();
        std::string intro = ScreenTitle(m.screenName);
        // A dialog reads its message first; a big popup full of settings (Options) does not read every name.
        if (IsDialog(m.screenName) && m.items.size() <= 6) for (auto& t : m.texts) intro += ". " + t;
        // Start on the screen's main menu: the first item of the biggest group of buttons sharing a parent
        // (the main menu's buttons, not the profile name above them), unless the screen was visited before.
        int start = 0;
        { std::map<void*, int> per; for (auto& it : m.items) if (it.w) per[P(it.w, 0x68)]++;
          void* best = nullptr; int most = 0; for (auto& kv : per) if (kv.second > most) { most = kv.second; best = kv.first; }
          for (int i = 0; i < (int)m.items.size(); i++) if (m.items[i].w && P(m.items[i].w, 0x68) == best && !m.items[i].disabled) { start = i; break; }
          // A screen built around a list (the skirmish map list) starts on the list.
          for (int i = 0; i < (int)m.items.size(); i++) if (m.items[i].role == "list" && !m.items[i].disabled) { start = i; break; } }
        auto r = rememberedFocus.find(m.screenName);
        if (r != rememberedFocus.end()) for (int i = 0; i < (int)m.items.size(); i++) if (Key(m.items[i]) == r->second) { start = i; break; }
        Log(Fmt("SCREEN %s: %d items, %d texts", m.screenName.c_str(), (int)m.items.size(), (int)m.texts.size()));
        screenShownAt = GetTickCount();
        Speak(intro, true);
        focus = std::min(start, (int)m.items.size() - 1);
        rememberedFocus[cur.screenName] = Key(cur.items[focus]);
        MoveMouseTo(cur.items[focus]);
        SpeakFocus(false);
        return;
    }
    // Same screen: keep the focus on the same item when it is still there.
    int idx = -1;
    for (int i = 0; i < (int)m.items.size(); i++) if (Key(m.items[i]) == oldFocusKey) { idx = i; break; }
    // An item that only moved (an animated button) is still the same item: same widget, same label.
    // So is one the game made again with the same name and label, or the same widget with a new label.
    bool loose = false;
    if (idx < 0 && focus >= 0 && focus < (int)oldItemsW.size()) {
        std::string oldName = oldNames.size() > (size_t)focus ? oldNames[focus] : "";
        for (int i = 0; i < (int)m.items.size() && idx < 0; i++)
            if ((m.items[i].w && m.items[i].w == oldItemsW[focus].first) ||
                (!oldName.empty() && m.items[i].name == oldName && m.items[i].label == oldItemsW[focus].second)) { idx = i; loose = true; }
    }
    if (loose) {
        focus = idx;
        std::string nowText = Describe(m.items[idx], idx, (int)m.items.size());
        if (nowText != focusSpoken) { focusSpoken = nowText; Speak(nowText, true); }   // only when what it says changed
    }
    if (idx >= 0) {
        // Keep the remembered keys in step with where things are now, so a moving item is not "new".
        for (auto& k : focusStack) if (k == oldFocusKey) k = Key(m.items[idx]);
        rememberedFocus[m.screenName] = Key(m.items[idx]);
    }
    // New entries appeared (a sub-menu opened inside the screen): go to the first one.
    int firstNew = -1;
    for (int i = 0; i < (int)m.items.size(); i++) if (!oldKeys.count(Key(m.items[i]))) { firstNew = i; break; }
    // A panel closed: back to the item that opened it.
    if (idx < 0) {
        for (int j = (int)focusStack.size() - 1; j >= 0 && idx < 0; j--) {
            for (int i = 0; i < (int)m.items.size(); i++) if (Key(m.items[i]) == focusStack[j]) { idx = i; break; }
            if (idx >= 0) { focusStack.resize(j); Log(Fmt("BACK on %s to %s", m.screenName.c_str(), m.items[idx].label.c_str())); SetFocus(idx); return; }
        }
    }
    if (firstNew >= 0 && idx < 0) {
        Log(Fmt("SUBMENU on %s: %d items now", m.screenName.c_str(), (int)m.items.size()));
        if (!oldFocusKey.empty()) focusStack.push_back(oldFocusKey);
        if (focusStack.size() > 16) focusStack.erase(focusStack.begin());
        // A panel's first control, or the first new entry of a sub-menu.
        SetFocus(firstNew);
        return;
    }
    if (idx < 0) {
        // The focused item went away (its label changed, or the menu changed): nearest index.
        if (m.items.empty()) { focus = -1; return; }
        focus = std::max(0, std::min(focus, (int)m.items.size() - 1));
        SetFocus(focus, false);
        SpeakFocus(true);
        return;
    }
    focus = idx;
    // A setting just changed from its choices: say it as it is now ("Model Detail, MED").
    if (choiceSayAt && now >= choiceSayAt) {
        choiceSayAt = 0;
        for (int i = 0; i < (int)m.items.size(); i++) if (m.items[i].label == choiceSaid) {
            focus = i; focusSpoken = Describe(m.items[i], i, (int)m.items.size()); Speak(focusSpoken, true); break;
        }
    }
    // After a click, say the item again if what it says changed (a check box, a setting's value).
    if (respeakAt && now >= respeakAt) {
        respeakAt = 0;
        std::string nowText = Describe(m.items[focus], focus, (int)m.items.size());
        if (nowText != oldFocusText) { focusSpoken = nowText; Speak(nowText, true); }
    }
}

// ---------- scanner (in a match) ----------
// Ctrl+Page Up / Page Down pick a category, Page Up / Page Down step through what it found (closest to your
// base first), End moves the camera there and puts the mouse in the middle of the screen. The lists are
// made by SCAR code; the entities found are kept in the SCAR table __dowa_ents so End can find them again.
struct ScanItem { std::string kind, owner, key, extra, bp, sub; float x = 0, y = 0, z = 0, dist = 0; int ent = 0; };
static const char* kCategories[] = { "Resources", "Buildings", "Units", "Enemies" };
static const int kCategoryCount = 4;
static int scanCat = 0, scanIndex = -1;
static std::vector<ScanItem> scanItems;   // what Page Up / Page Down go through: the category, or its subcategory
static std::vector<ScanItem> scanAll;     // the whole category
static std::string scanSub;               // the subcategory (Shift+Page Up / Page Down); empty: all
static DWORD scanAt;
static float baseX, baseZ; static bool haveBase;
// Every category reports lines I|index|kind of object (e entity, s squad)|blueprint|owner|x|y|z|key|extra.
// owner: w world, m you, a ally, e enemy. Enemy things are listed only while you can see them.
static const char* kScanCommon =
    "local function xyz(p) if p.x then return p.x, p.y, p.z end return p[1], p[2], p[3] end "
    "local me = Misc_GetLocalPlayerID() local mePl = nil local np = World_GetPlayerCount() "
    "for i = 0, np - 1 do local p = World_GetPlayerAt(i) if Player_GetID(p) == me then mePl = p end end "
    // Your main base: your HQ building (any race's *_hq), or your starting position when there is none.
    "if mePl then local bx, by, bz = xyz(Player_GetStartPosition(mePl)) local g = Player_GetEntities(mePl) "
    "for j = 1, EGroup_CountSpawned(g) do local e = EGroup_GetSpawnedEntityAt(g, j) "
    "if Entity_IsBuilding(e) and string.find(string.lower(Entity_GetBlueprintName(e)), 'hq') then bx, by, bz = xyz(Entity_GetPosition(e)) break end end "
    "DOWA_Out('B|' .. bx .. '|' .. by .. '|' .. bz) end "
    "__dowa_ents = {} __dowa_kind = {} "
    "local function powner(p) if Player_GetID(p) == me then return 'm' end if mePl and Player_GetRelationship(p, mePl) == R_ALLY then return 'a' end return 'e' end "
    "local function owner(e) if World_OwnsEntity(e) then return 'w' end return powner(Entity_GetPlayerOwner(e)) end "
    "local function out(o, k, bp, ow, x, y, z, key, extra, sub) table.insert(__dowa_ents, o) table.insert(__dowa_kind, k) "
    "DOWA_Out('I|' .. table.getn(__dowa_ents) .. '|' .. k .. '|' .. bp .. '|' .. ow .. '|' .. x .. '|' .. y .. '|' .. z .. '|' .. key .. '|' .. extra .. '|' .. (sub or '')) end "
    // A squad's kind, from the game's own armour types (type_armour, Squad_HasArmourType on its base trooper):
    // tp_air_* exist from Soulstorm on; an unknown name only fails its pcall.
    "local classes = { {'tp_commander','Commanders'}, {'tp_builder','Builders'}, {'tp_air_low','Aircraft'}, {'tp_air_med','Aircraft'}, {'tp_air_high','Aircraft'}, "
    "{'tp_vehicle_low','Vehicles'}, {'tp_vehicle_med','Vehicles'}, {'tp_vehicle_high','Vehicles'}, {'tp_monster_med','Monsters'}, {'tp_monster_high','Monsters'}, "
    "{'tp_infantry_heavy_med','Heavy infantry'}, {'tp_infantry_heavy_high','Heavy infantry'}, {'tp_infantry_low','Infantry'}, {'tp_infantry_med','Infantry'}, {'tp_infantry_high','Infantry'} } "
    "local function uclass(s) for _, c in ipairs(classes) do local ok, has = pcall(Squad_HasArmourType, s, c[1]) if ok and has then return c[2] end end return 'Other units' end "
    // An infiltrated enemy squad is hidden from sighted players unless detected, which SCAR cannot tell:
    // such squads are left out.
    "local function hidden(s) local ok, inf = pcall(Squad_IsInfiltrated, s) return ok and inf end "
    "local function pct(a, b) if b and b > 0 then return math.floor(a * 100 / b + 0.5) end return 100 end "
    "local eg if EGroup_Exists('__dowa_scan') then eg = EGroup_FromName('__dowa_scan') else eg = EGroup_Create('__dowa_scan') end ";
// Resources: strategic points, critical locations and relics, whoever holds them.
static const char* kScanResources =
    "local seen = {} "
    "local function add() for i = 1, EGroup_CountSpawned(eg) do local e = EGroup_GetSpawnedEntityAt(eg, i) "
    "local x, y, z = xyz(Entity_GetPosition(e)) local key = x .. ',' .. z "
    "if not seen[key] then seen[key] = true "
    "local st = '' local ok, has = pcall(Entity_StrategicPointHasStructure, e) if ok and has and (owner(e) ~= 'e' or not mePl or Player_CanSeePosition(mePl, Entity_GetPosition(e))) then st = 'built on' end "
    "out(e, 'e', Entity_GetBlueprintName(e), owner(e), x, y, z, key, st) end end end "
    "EGroup_Clear(eg) World_GetStrategicPoints(eg) add() "
    "for i = 0, np - 1 do EGroup_Clear(eg) Player_GetStrategicPoints(World_GetPlayerAt(i), eg) add() end";
// Buildings: every player's buildings (enemy ones while seen), with health and, while going up, progress.
static const char* kScanBuildings =
    "for i = 0, np - 1 do local p = World_GetPlayerAt(i) local ow = powner(p) local g = Player_GetEntities(p) "
    "for j = 1, EGroup_CountSpawned(g) do local e = EGroup_GetSpawnedEntityAt(g, j) "
    "if Entity_IsBuilding(e) and (ow ~= 'e' or not mePl or Player_CanSeeEntity(mePl, e)) then "
    "local x, y, z = xyz(Entity_GetPosition(e)) local extra = '' "
    "local okp, prog = pcall(Entity_GetBuildingProgress, e) if okp and prog and prog < 0.999 then extra = 'building ' .. math.floor(prog * 100) .. ' percent' "
    "else local okh, h = pcall(Entity_GetHealth, e) local okm, hm = pcall(Entity_GetHealthMax, e) if okh and okm then local q = pct(h, hm) if q < 100 then extra = q .. ' percent health' end end end "
    "out(e, 'e', Entity_GetBlueprintName(e), ow, x, y, z, x .. ',' .. z, extra) end end end";
// Units: every player's squads (enemy ones while any of them is seen), with size and health.
static const char* kScanUnits =
    "for i = 0, np - 1 do local p = World_GetPlayerAt(i) local ow = powner(p) local g = Player_GetSquads(p) "
    "for j = 1, SGroup_CountSpawned(g) do local s = SGroup_GetSpawnedSquadAt(g, j) "
    "if ow ~= 'e' or not mePl or (Player_CanSeeSquad(mePl, s, false) and not hidden(s)) then "
    "local x, y, z = xyz(Squad_GetPosition(s)) local n = Squad_Count(s) local extra = '' if n > 1 then extra = n .. ' models' end "
    "local okh, h = pcall(Squad_GetHealth, s) local okm, hm = pcall(Squad_GetHealthMax, s) "
    "if okh and okm then local q = pct(h, hm) if q < 100 then if extra ~= '' then extra = extra .. ', ' end extra = extra .. q .. ' percent health' end end "
    "local okid, id = pcall(Squad_GetGameID, s) if not okid then id = x .. ',' .. z end "
    "out(s, 's', Squad_GetBlueprintName(s), ow, x, y, z, id, extra, uclass(s)) end end end";

// Enemies: enemy buildings and squads together, only what you can see right now.
static const char* kScanEnemies =
    "for i = 0, np - 1 do local p = World_GetPlayerAt(i) if powner(p) == 'e' then "
    "local g = Player_GetEntities(p) "
    "for j = 1, EGroup_CountSpawned(g) do local e = EGroup_GetSpawnedEntityAt(g, j) "
    "if Entity_IsBuilding(e) and (not mePl or Player_CanSeeEntity(mePl, e)) then "
    "local x, y, z = xyz(Entity_GetPosition(e)) local extra = 'building' "
    "local okh, h = pcall(Entity_GetHealth, e) local okm, hm = pcall(Entity_GetHealthMax, e) "
    "if okh and okm then local q = pct(h, hm) if q < 100 then extra = extra .. ', ' .. q .. ' percent health' end end "
    "out(e, 'e', Entity_GetBlueprintName(e), 'e', x, y, z, x .. ',' .. z, extra) end end "
    "local sg = Player_GetSquads(p) "
    "for j = 1, SGroup_CountSpawned(sg) do local s = SGroup_GetSpawnedSquadAt(sg, j) "
    "if not mePl or (Player_CanSeeSquad(mePl, s, false) and not hidden(s)) then "
    "local x, y, z = xyz(Squad_GetPosition(s)) local n = Squad_Count(s) local extra = '' if n > 1 then extra = n .. ' models' end "
    "local okh, h = pcall(Squad_GetHealth, s) local okm, hm = pcall(Squad_GetHealthMax, s) "
    "if okh and okm then local q = pct(h, hm) if q < 100 then if extra ~= '' then extra = extra .. ', ' end extra = extra .. q .. ' percent health' end end "
    "local okid, id = pcall(Squad_GetGameID, s) if not okid then id = x .. ',' .. z end "
    "out(s, 's', Squad_GetBlueprintName(s), 'e', x, y, z, id, extra, uclass(s)) end end end end";

// A readable name from a blueprint name, until the game's own names are known (see SelectionNames).
static std::map<std::string, std::string> uiNames;   // blueprint -> the name the game shows for it
// The names learned are kept in %LOCALAPPDATA%\DoW Access\names.txt (blueprint=name lines), so they carry over
// to the next game: a squad selected once is named right from then on.
static void SaveNames() {
    std::string s; for (auto& kv : uiNames) s += kv.first + "=" + kv.second + "\r\n";
    HANDLE f = CreateFileW((dataDir + L"names.txt").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return; DWORD w; WriteFile(f, s.data(), (DWORD)s.size(), &w, nullptr); CloseHandle(f);
}
static void LoadNames() {
    HANDLE f = CreateFileW((dataDir + L"names.txt").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    std::string s(1 << 20, '\0'); DWORD n = 0; ReadFile(f, &s[0], (DWORD)s.size(), &n, nullptr); CloseHandle(f); s.resize(n);
    size_t a = 0;
    while (a < s.size()) {
        size_t e = s.find('\n', a); if (e == std::string::npos) e = s.size();
        std::string line = s.substr(a, e - a); if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t eq = line.find('='); if (eq != std::string::npos && eq > 0) uiNames[line.substr(0, eq)] = line.substr(eq + 1);
        a = e + 1;
    }
    Log(Fmt("Loaded %d unit names", (int)uiNames.size()));
}
static std::string KindName(const std::string& bp) {
    auto u = uiNames.find(bp); if (u != uiNames.end()) return u->second;
    std::string b = bp; for (auto& ch : b) ch = (char)tolower((unsigned char)ch);
    if (b.find("relic") != std::string::npos && b.find("strategic") == std::string::npos) return "Relic";
    if (b.find("objective") != std::string::npos || b.find("critical") != std::string::npos) return "Critical location";
    if (b.find("slag") != std::string::npos) return "Slag deposit";
    if (b.find("strategic_point") != std::string::npos || b == "flag" ) return "Strategic point";
    std::string o; bool cap = true;
    for (char ch : bp) { if (ch == '_') { o += ' '; cap = false; continue; } o += cap ? (char)toupper((unsigned char)ch) : ch; cap = false; }
    for (const char* drop : { " squad", "Squad " }) { size_t p = o.find(drop); if (p != std::string::npos) o.erase(p, strlen(drop)); }
    return o;
}
static std::vector<std::string> SplitBar(const std::string& s) {
    std::vector<std::string> out; size_t a = 0;
    for (size_t b; (b = s.find('|', a)) != std::string::npos; a = b + 1) out.push_back(s.substr(a, b - a));
    out.push_back(s.substr(a)); return out;
}
// Builder squads, from the game's data: servitors (Space Marines, Sisters), chaos_squad_slave,
// dark_eldar_squad_slave, ork_squad_grot, eldar_squad_bonesinger, guard_squad_enginseer,
// necron_builder_scarab_squad (not necron_scarab_squad, which fights), tau_builder_squad.
static bool IsBuilderBlueprint(const std::string& bp) {
    std::string b = bp; for (auto& ch : b) ch = (char)tolower((unsigned char)ch);
    for (const char* w : { "servitor", "_slave", "squad_grot", "bonesinger", "enginseer", "builder" }) if (b.find(w) != std::string::npos) return true;
    return false;
}
// What a building is for, from its blueprint. The names are every race's structures in the game's data
// (attrib\ebps\races\*\structures), e.g. space_marine_barracks, ork_boy_hut, eldar_aspect_portal,
// dark_eldar_hall_of_blood, chaos_sacrificial_circle, guard_infantry, necron_summoning_core, tau_kroot_nest.
static std::string BuildingKind(const std::string& bp) {
    std::string b = bp; for (auto& ch : b) ch = (char)tolower((unsigned char)ch);
    auto any = [&](std::initializer_list<const char*> words) { for (auto w : words) if (b.find(w) != std::string::npos) return true; return false; };
    if (any({ "_hq", "monolith" })) return "Headquarters";
    if (any({ "listening_post" })) return "Listening posts";
    if (any({ "turret", "mine", "support_platform" })) return "Defenses";
    if (any({ "generator", "thermo" })) return "Power";
    if (any({ "barracks", "boy_hut", "aspect_portal", "hall_of_blood", "sacrificial_circle", "guard_infantry", "mechanized", "vehicle_building",
              "machine_pit", "mek_shop", "support_portal", "skimmer_shop", "summoning_core", "kroot_nest", "sisters_infantry", "drop_pod",
              "wych_cult_arena", "slave_caravel" })) return "Production";
    if (any({ "armoury", "armory", "temple", "soul_shrine", "tactica", "mars_pattern", "forbidden_archive", "research", "shrine", "reliquary",
              "sanctuary", "laboratory", "relay", "ability_building", "pile_o_guns", "gork_totem", "soul_cage", "energy_core" })) return "Research";
    return "Other";
}
// Each category's subcategories, in the order Shift+Page Down goes through them.
static std::vector<std::string> SubOrder() {
    switch (scanCat) {
    case 0: return { "Strategic points", "Critical locations", "Relics", "Other" };
    case 1: return { "Headquarters", "Production", "Research", "Power", "Defenses", "Listening posts", "Other" };
    default: return { "Buildings", "Infantry", "Heavy infantry", "Commanders", "Vehicles", "Aircraft", "Monsters", "Builders", "Other units" };
    }
}
// Only the subcategories that have something in them; "All" first.
static std::vector<std::string> SubList() {
    std::vector<std::string> out{ "All" };
    for (auto& s : SubOrder()) for (auto& it : scanAll) if (it.sub == s) { out.push_back(s); break; }
    return out;
}
static void ApplySub() {
    if (scanSub.empty()) { scanItems = scanAll; return; }
    scanItems.clear(); for (auto& it : scanAll) if (it.sub == scanSub) scanItems.push_back(it);
    if (scanItems.empty()) { scanSub.clear(); scanItems = scanAll; }   // it emptied: back to all
}
static bool ScanRefresh() {
    bool ok = false;
    const char* cat = scanCat == 0 ? kScanResources : scanCat == 1 ? kScanBuildings : scanCat == 2 ? kScanUnits : kScanEnemies;
    auto lines = Scar(std::string(kScanCommon) + cat, &ok);
    if (!ok) return false;
    std::vector<ScanItem> items; haveBase = false;
    for (auto& l : lines) {
        auto f = SplitBar(l);
        if (f.size() == 4 && f[0] == "B") { baseX = (float)atof(f[1].c_str()); baseZ = (float)atof(f[3].c_str()); haveBase = true; }
        else if (f.size() == 11 && f[0] == "I") {
            ScanItem it; it.ent = atoi(f[1].c_str()); it.bp = f[3]; it.kind = KindName(f[3]); it.owner = f[4];
            it.x = (float)atof(f[5].c_str()); it.y = (float)atof(f[6].c_str()); it.z = (float)atof(f[7].c_str()); it.key = f[8]; it.extra = f[9];
            it.sub = f[10];
            // Builders wear ordinary infantry armour in the game's data, so they are known by blueprint (the same
            // list Ctrl+F3 leaves out).
            if (f[2] == "s" && IsBuilderBlueprint(f[3])) it.sub = "Builders";
            if (f[2] == "e" && scanCat == 0) it.sub = it.kind == "Strategic point" ? "Strategic points" : it.kind == "Critical location" ? "Critical locations" : it.kind == "Relic" ? "Relics" : "Other";
            else if (f[2] == "e") it.sub = scanCat == 3 ? "Buildings" : BuildingKind(f[3]);
            items.push_back(it);
        }
    }
    for (auto& it : items) it.dist = haveBase ? sqrtf((it.x - baseX) * (it.x - baseX) + (it.z - baseZ) * (it.z - baseZ)) : 0;
    std::stable_sort(items.begin(), items.end(), [](const ScanItem& a, const ScanItem& b) { return a.dist < b.dist; });
    // Stay on the same thing when the list is made again (a squad by its id, anything else by its place).
    std::string keepKey = scanIndex >= 0 && scanIndex < (int)scanItems.size() ? scanItems[scanIndex].key : "";
    scanAll = items; ApplySub();
    scanIndex = -1;
    if (!keepKey.empty()) for (int i = 0; i < (int)scanItems.size(); i++) if (scanItems[i].key == keepKey) { scanIndex = i; break; }
    scanAt = GetTickCount();
    Log(Fmt("SCAN %s: %d found (base %s)", kCategories[scanCat], (int)items.size(), haveBase ? "known" : "unknown"));
    for (auto& it : scanAll) Log(Fmt("  %s [%s] owner=%s at %.1f,%.1f,%.1f dist %.0f %s", it.kind.c_str(), it.sub.c_str(), it.owner.c_str(), it.x, it.y, it.z, it.dist, it.extra.c_str()));
    return true;
}
// Directions follow the screen as the camera shows it: "north" is up on the screen. The camera is turned
// (in the first test match, up on the screen was north-west in world x/z), so the mod measures it: it puts
// the mouse in the middle of the view, a little right of it and a little above it, and asks the game for the
// terrain under each (Misc_GetMouseOnTerrain). Until that is done, x is east and z is north.
static float scrUpX = 0, scrUpZ = 1, scrRightX = 1, scrRightZ = 0;
static int calStage = -1; static DWORD calAt; static POINT calRestore, calCenter; static bool calKeepCenter;
static float calC[2], calR[2];
static bool TerrainUnderMouse(float* xz) {
    bool ok = false; auto out = Scar("local p = Misc_GetMouseOnTerrain() DOWA_Out(p.x .. '|' .. p.z)", &ok);
    if (!ok || out.empty()) return false;
    auto f = SplitBar(out[0]); if (f.size() != 2) return false;
    xz[0] = (float)atof(f[0].c_str()); xz[1] = (float)atof(f[1].c_str()); return true;
}
static bool JobsBusy();
static void StartCalibration(bool keepCenter) {
    if (JobsBusy()) return;   // the mouse is busy with a menu's steps
    if (calStage >= 0) { calKeepCenter = calKeepCenter || keepCenter; return; }
    GetCursorPos(&calRestore); calKeepCenter = keepCenter;
    RECT cr{}; GetClientRect(gameWnd, &cr); calCenter = { cr.right / 2, cr.bottom / 2 }; ClientToScreen(gameWnd, &calCenter);
    SetCursorPos(calCenter.x, calCenter.y); calStage = 0; calAt = GetTickCount();
}
static void CalibrationStep() {
    if (calStage < 0 || GetTickCount() - calAt < 90) return;
    calAt = GetTickCount();
    int step = 150;
    float p[2];
    if (calStage == 0) { if (TerrainUnderMouse(calC)) { SetCursorPos(calCenter.x + step, calCenter.y); calStage = 1; } else calStage = 9; }
    else if (calStage == 1) { if (TerrainUnderMouse(calR)) { SetCursorPos(calCenter.x, calCenter.y - step); calStage = 2; } else calStage = 9; }
    else if (calStage == 2) {
        if (TerrainUnderMouse(p)) {
            float rx = calR[0] - calC[0], rz = calR[1] - calC[1], ux = p[0] - calC[0], uz = p[1] - calC[1];
            float rl = sqrtf(rx * rx + rz * rz), ul = sqrtf(ux * ux + uz * uz);
            if (rl > 0.01f && ul > 0.01f) {
                scrRightX = rx / rl; scrRightZ = rz / rl; scrUpX = ux / ul; scrUpZ = uz / ul;
                Log(Fmt("CALIBRATED screen up = %.2f,%.2f right = %.2f,%.2f", scrUpX, scrUpZ, scrRightX, scrRightZ));
            }
        }
        calStage = 9;
    }
    if (calStage == 9) {
        if (calKeepCenter) SetCursorPos(calCenter.x, calCenter.y); else SetCursorPos(calRestore.x, calRestore.y);
        calStage = -1;
    }
}
static std::string Compass(float dx, float dz) {
    if (fabsf(dx) < 3 && fabsf(dz) < 3) return "at your base";
    static const char* names[] = { "north", "north east", "east", "south east", "south", "south west", "west", "north west" };
    float up = dx * scrUpX + dz * scrUpZ, right = dx * scrRightX + dz * scrRightZ;
    double a = atan2((double)right, (double)up) * 180.0 / 3.14159265358979; if (a < 0) a += 360;
    return names[(int)((a + 22.5) / 45.0) % 8];
}
static std::string DescribeScan(const ScanItem& it, int i, int n) {
    static const std::map<std::string, std::string> owners = { { "w", "unclaimed" }, { "m", "yours" }, { "a", "allied" }, { "e", "enemy" } };
    auto o = owners.find(it.owner);
    // In the Enemies category everything is an enemy: no need to say so.
    std::string s = scanCat == 3 ? it.kind : it.kind + ", " + (o != owners.end() ? o->second : it.owner);
    if (!it.extra.empty()) s += ", " + it.extra;
    if (haveBase) { std::string c = Compass(it.x - baseX, it.z - baseZ); s += c == "at your base" ? ", " + c : Fmt(", %d ", (int)(it.dist + 0.5f)) + c; }
    return s + Fmt(", %d of %d", i + 1, n);
}
// Moves the camera onto a scanner result: where it is now (a squad may have moved), as long as you can still
// see it. An enemy that went into the fog, or a thing that is gone, is shown where the scan found it.
// 0 failed, 1 on it now, 2 on the place the scan found it.
static int FocusOn(const ScanItem& it) {
    bool ok = false;
    Scar(Fmt("local o = __dowa_ents and __dowa_ents[%d] local squad = __dowa_kind and __dowa_kind[%d] == 's' "
             "local f = Entity_GetPosition if squad then f = Squad_GetPosition end "
             "local ok, p = pcall(f, o) if not ok then p = nil end "
             "if p and %d == 1 then local me = Misc_GetLocalPlayerID() local mePl "
             "for i = 0, World_GetPlayerCount() - 1 do local pl = World_GetPlayerAt(i) if Player_GetID(pl) == me then mePl = pl end end "
             "if mePl then local okv, vis if squad then okv, vis = pcall(Player_CanSeeSquad, mePl, o, false) else okv, vis = pcall(Player_CanSeeEntity, mePl, o) end "
             "if not (okv and vis) then p = nil end end end "
             "if p then Camera_FocusOnTargetPos(p, 0) DOWA_Out('ok') end", it.ent, it.ent, it.owner == "e" ? 1 : 0), &ok);
    if (ok && !scarOut.empty()) return 1;
    ok = false; Scar(Fmt("Camera_FocusOnTargetPos(World_Pos(%.2f, %.2f, %.2f), 0)", it.x, it.y, it.z), &ok);
    return ok ? 2 : 0;
}
// Fog of war: lists that can hold enemies (Buildings, Units, Enemies) are made again on every key, so what you
// hear is what you can see now. Resources (which the game shows through the fog) may wait 3 seconds.
static bool ScanStale() {
    if (scanAll.empty()) return true;
    if (scanCat != 0) return true;
    return GetTickCount() - scanAt > 3000;
}
static bool ScannerKey(WPARAM vk, bool ctrl) {
    if (vk != VK_PRIOR && vk != VK_NEXT && vk != VK_END) return false;
    if (!InMatch() || !ScarState()) return false;
    bool shift = GetKeyState(VK_SHIFT) < 0;
    if (ctrl && vk != VK_END) {
        // The next category that has something in it; empty ones are skipped.
        int dir = vk == VK_NEXT ? 1 : -1, tried = 0;
        do {
            scanCat = (scanCat + dir + kCategoryCount) % kCategoryCount;
            scanIndex = -1; scanSub.clear();
            if (!ScanRefresh()) { Speak("Scanner unavailable"); return true; }
        } while (scanAll.empty() && ++tried < kCategoryCount);
        if (scanAll.empty()) { Speak("Nothing found", true); return true; }
        StartCalibration(false);
        Speak(Fmt("%s, %d", kCategories[scanCat], (int)scanItems.size()), true);
        return true;
    }
    if (shift && vk != VK_END) {
        // Subcategories of this category (only those with something in them).
        if (ScanStale()) { if (!ScanRefresh()) { Speak("Scanner unavailable"); return true; } }
        auto subs = SubList();
        if (subs.size() <= 2) { Speak(std::string(kCategories[scanCat]) + (subs.size() == 2 ? ", only " + subs[1] : ", nothing found"), true); return true; }
        int at = 0; for (int i = 0; i < (int)subs.size(); i++) if ((i == 0 && scanSub.empty()) || subs[i] == scanSub) at = i;
        at = (at + (vk == VK_NEXT ? 1 : -1) + (int)subs.size()) % (int)subs.size();
        scanSub = at == 0 ? "" : subs[at];
        ApplySub(); scanIndex = -1;
        Speak(Fmt("%s, %d", at == 0 ? (std::string("All ") + kCategories[scanCat]).c_str() : subs[at].c_str(), (int)scanItems.size()), true);
        return true;
    }
    if (vk == VK_END) {
        if (scanIndex < 0 || scanIndex >= (int)scanItems.size()) { Speak("Nothing picked. Page Down to pick something."); return true; }
        const ScanItem& it = scanItems[scanIndex];
        int f = FocusOn(it); bool ok = f != 0, lastSeen = f == 2 && it.owner == "e";
        RECT cr{}; GetClientRect(gameWnd, &cr); POINT pt{ cr.right / 2, cr.bottom / 2 }; ClientToScreen(gameWnd, &pt); SetCursorPos(pt.x, pt.y);
        StartCalibration(true);   // ends with the mouse back in the middle
        Log(Fmt("CAMERA on %s at %.1f,%.1f %s", it.kind.c_str(), it.x, it.z, ok ? "ok" : "failed"));
        Speak(!ok ? "Could not move the camera to " + it.kind : lastSeen ? "Camera on " + it.kind + ", where it was last seen" : "Camera on " + it.kind, true);
        return true;
    }
    if (scanItems.empty() || ScanStale()) {
        bool first = scanItems.empty() && scanAt == 0;
        if (!ScanRefresh()) { Speak("Scanner unavailable"); return true; }
        if (first) StartCalibration(false);
    }
    int n = (int)scanItems.size();
    if (!n) { Speak(std::string("No ") + kCategories[scanCat]); return true; }
    std::string edge;
    int to = scanIndex < 0 ? 0 : scanIndex + (vk == VK_NEXT ? 1 : -1);
    if (to < 0) { to = 0; edge = "closest, "; }
    if (to >= n) { to = n - 1; edge = "farthest, "; }
    scanIndex = to;
    Speak(edge + DescribeScan(scanItems[to], to, n), true);
    return true;
}

// ---------- selection (in a match) ----------
// Every quarter second the mod asks SCAR what is selected (Misc_GetSelectedSquads / Misc_GetSelectedEntities)
// and says it when it changes: "Tactical Marine Squad", "2 Tactical Marine Squad, Force Commander".
static std::string lastSelSig;
static DWORD selCheckAt;
static std::string selPrefix;   // said before the next selection ("Army, 3 squads: ")
static std::string lastSelName; // what the selection was last said as ("2 Scout Marine Squad")
static DWORD selQuietUntil;     // the mod selected something itself and says it another way
static void SelectionChanged(); // closes an action menu that belonged to the old selection
static bool selForce;           // say the next selection even if it did not change
static std::string DescribeSelection(const std::vector<std::string>& lines);
static const char* kSelection =
    "local sg if SGroup_Exists('__dowa_sel') then sg = SGroup_FromName('__dowa_sel') else sg = SGroup_Create('__dowa_sel') end "
    "Misc_GetSelectedSquads(sg) local n = SGroup_CountSpawned(sg) "
    "for i = 1, n do local s = SGroup_GetSpawnedSquadAt(sg, i) DOWA_Out('S|' .. Squad_GetBlueprintName(s) .. '|' .. Squad_Count(s)) end "
    "if n == 0 then local eg if EGroup_Exists('__dowa_sele') then eg = EGroup_FromName('__dowa_sele') else eg = EGroup_Create('__dowa_sele') end "
    "Misc_GetSelectedEntities(eg) for i = 1, EGroup_CountSpawned(eg) do DOWA_Out('E|' .. Entity_GetBlueprintName(EGroup_GetSpawnedEntityAt(eg, i))) end end";
// The selection panel's name label (GameScreen, txtSquadName) shows the game's own name for what is selected:
// "Servitor" for space_marine_squad_servitor. The mod reads it and remembers it for that blueprint, so the
// scanner says the same names.
static std::string FindWidgetText(void* w, const char* name, int depth) {
    if (!w || depth > 40 || (WidgetState(w) & 0x10)) return "";
    if (WidgetName(w) == name) return WidgetText(w);
    for (void* c : Children(w)) { std::string t = FindWidgetText(c, name, depth + 1); if (!t.empty()) return t; }
    return "";
}
static std::string PanelName() {
    for (void* s : ActiveScreens()) { std::string t = FindWidgetText(P(s, 0x48), "txtSquadName", 0); if (!t.empty()) return t; }
    return "";
}
static std::vector<std::string> pendingSel; static DWORD pendingSelAt; static std::string lastPanelName;
static void AnnounceSelection(const std::vector<std::string>& lines);
static void SelectionTick() {
    DWORD now = GetTickCount();
    if (!pendingSel.empty() && now >= pendingSelAt) { auto l = pendingSel; pendingSel.clear(); AnnounceSelection(l); }
    if (now < selCheckAt || clickStage >= 0 || calStage >= 0) return;
    selCheckAt = now + 250;
    if (cur.screen || movieShowing || !InMatch() || !ScarState()) { lastSelSig.clear(); return; }
    bool ok = false; auto lines = Scar(kSelection, &ok); if (!ok) return;
    // "-" stands for an empty selection, so an empty selection compares equal to the last empty one.
    std::string sig = "-"; for (auto& l : lines) sig += l + ";";
    bool force = selForce; selForce = false;   // a group key, [ or Ctrl+F3: say it even if it is the same
    if (sig == lastSelSig && !force) return;
    bool first = lastSelSig.empty() && lines.empty() && !force;   // the start of a match: nothing selected yet, say nothing
    bool wasKnown = !lastSelSig.empty();
    bool changed = sig != lastSelSig;
    lastSelSig = sig;
    if (first) return;
    if (wasKnown && changed && now >= selQuietUntil) SelectionChanged();
    if (lines.empty()) lastSelName.clear();
    if (lines.empty()) { pendingSel.clear(); Speak(selPrefix + "Nothing selected", true); selPrefix.clear(); return; }
    // The panel catches up a frame or two later: say it after a short wait.
    pendingSel = lines; pendingSelAt = now + 120;
}
static void AnnounceSelection(const std::vector<std::string>& lines) {
    // One kind selected: the panel names it. Learn that name unless the panel still shows the last one.
    std::string bp0; bool oneKind = true;
    for (auto& l : lines) { auto f = SplitBar(l); if (f.size() < 2) continue; if (bp0.empty()) bp0 = f[1]; else if (f[1] != bp0) oneKind = false; }
    std::string panel = PanelName();
    if (oneKind && !bp0.empty() && !panel.empty()) {
        auto known = uiNames.find(bp0);
        bool stale = panel == lastPanelName && (known == uiNames.end() || known->second != panel);
        if (!stale) {
            if (known == uiNames.end() || known->second != panel) { Log("NAME " + bp0 + " = " + panel); uiNames[bp0] = panel; SaveNames(); }
        }
    }
    lastPanelName = panel;
    std::string s = DescribeSelection(lines);
    Log("SELECTED " + s + " (panel \"" + panel + "\")");
    lastSelName = s;
    if (GetTickCount() < selQuietUntil && selPrefix.empty()) return;   // the menu that follows names it
    Speak(selPrefix + s, true); selPrefix.clear();
}
// Same kinds together, in the order first selected: "2 Tactical Marine Squad, Force Commander".
static std::string DescribeSelection(const std::vector<std::string>& lines) {
    std::vector<std::pair<std::string, int>> kinds;
    for (auto& l : lines) {
        auto f = SplitBar(l); if (f.size() < 2) continue;
        std::string name = KindName(f[1]);
        auto k = std::find_if(kinds.begin(), kinds.end(), [&](auto& p) { return p.first == name; });
        if (k == kinds.end()) kinds.push_back({ name, 1 }); else k->second++;
    }
    std::string s;
    for (auto& k : kinds) s += (s.empty() ? "" : ", ") + (k.second > 1 ? Fmt("%d ", k.second) : std::string()) + k.first;
    if (lines.size() == 1) { auto f = SplitBar(lines[0]); if (f[0] == "S" && f.size() >= 3 && atoi(f[2].c_str()) > 1) s += Fmt(", %s models", f[2].c_str()); }
    return s;
}
// Ctrl+1 to Ctrl+0: the game puts the selection in that group. Say what went in, read fresh from the game.
static void GroupAssigned(int group) {
    bool ok = false; auto lines = Scar(kSelection, &ok);
    std::string what = !ok ? "" : lines.empty() ? "nothing selected" : DescribeSelection(lines);
    Log(Fmt("GROUP %d set: ", group) + what);
    if (ok) Speak(Fmt("Group %d set: ", group) + what, true);
}
// 1 to 0: the game selects that group. Say it with its number, even if it was already selected or is empty.
static void GroupRecalled(int group) {
    selPrefix = Fmt("Group %d: ", group); selForce = true; selCheckAt = GetTickCount() + 80;
}

// ---------- resources (Ctrl+F2 in a match) ----------
// The resource bar at the top of the match screen, as the game shows it: GameScreen txtReq "1256/+20" (amount,
// income), txtPower, and the race resources that only show for their race (grpOrks, grpFaith, grpSouls),
// then the caps txtTroopsCap "1/10" and txtVehicleCap. F2 itself is a stance key in the game's classic keys
// (and idle military in the modern ones), so the mod takes Ctrl+F2, which no key set uses.
static void FirstText(void* w, int depth, std::string& out) {
    if (!w || depth > 12 || !out.empty() || (WidgetState(w) & 0x10)) return;
    // "1067/+20", or a plain amount such as the Dark Eldar's soul essence "50"
    std::string t = WidgetText(w); if (!t.empty() && t.find_first_of("0123456789") != std::string::npos) { out = t; return; }
    for (void* c : Children(w)) FirstText(c, depth + 1, out);
}
static std::string Amount(const std::string& t, bool cap) {
    // "1256/+20" -> "1256, plus 20"; "1/10" -> "1 of 10"
    size_t s = t.find('/'); if (s == std::string::npos) return t;
    std::string a = t.substr(0, s), b = t.substr(s + 1);
    auto trim0 = [](std::string x) {
        size_t i = 0; bool neg = false; if (!x.empty() && (x[0] == '+' || x[0] == '-')) { neg = x[0] == '-'; i = 1; }
        while (i + 1 < x.size() && x[i] == '0' && x[i + 1] != '.') i++;
        std::string v = x.substr(i); if (!v.empty() && v[0] == '.') v = "0" + v;   // faith income ".8" is 0.8
        return (neg ? "minus " : "") + v;
    };
    if (cap) return trim0(a) + " of " + trim0(b);
    return trim0(a) + ", " + (b.size() && b[0] == '-' ? "" : "plus ") + trim0(b);
}
// One resource's text. The skirmish bar keeps each in a group of its own (grpReq, grpPower ...); the campaign's
// bar (grpResourceInfo) has just the texts, txtRequisition and txtPower.
static std::string ResourceAmount(const char* group, const char* text) {
    std::string t; void* w = FindVisibleWidget(group); if (w && Shown(w)) FirstText(w, 0, t);
    if (t.empty() && text) { w = FindVisibleWidget(text); if (w && Shown(w)) t = WidgetText(w); }
    return t;
}
static std::string ResourcesText() {
    std::string s;
    struct R { const char* group; const char* text; const char* name; };
    for (R r : { R{ "grpReq", "txtRequisition", "Requisition" }, R{ "grpPower", "txtPower", "Power" }, R{ "grpOrks", nullptr, "Ork resource" }, R{ "grpFaith", nullptr, "Faith" }, R{ "grpSouls", nullptr, "Soul essence" } }) {
        std::string t = ResourceAmount(r.group, r.text); if (t.empty()) continue;
        s += std::string(s.empty() ? "" : ". ") + r.name + " " + Amount(t, false);
    }
    return s.empty() ? "Resources not shown" : s;
}
// Ctrl+F4: the unit caps from the same bar, "Squads 1 of 10. Vehicles 0 of 3".
static std::string CapsText() {
    std::string s;
    struct R { const char* group; const char* name; };
    // For Orks the first cap is the game's "Ork Cap" (its help says so), not a squad cap.
    void* orks = FindVisibleWidget("grpOrks"); bool ork = orks && Shown(orks);
    for (R r : { R{ "txtTroopsCap", ork ? "Ork cap" : "Squads" }, R{ "txtVehicleCap", "Vehicles" } }) {
        void* w = FindVisibleWidget(r.group); if (!w || !Shown(w)) continue;
        std::string t = WidgetText(w); if (t.empty()) continue;
        s += std::string(s.empty() ? "" : ". ") + r.name + " " + Amount(t, true);
    }
    return s.empty() ? "Caps not shown" : s;
}

// ---------- select all army (Ctrl+F3 in a match) ----------
// The game has no key for this. Every squad of yours except the builders is selected with W40k_SelectSGroup;
// the selection is then said as usual. Builders by blueprint, from the game's data: space_marine/sisters
// *_servitor*, chaos_squad_slave, dark_eldar_squad_slave*, ork_squad_grot, eldar_squad_bonesinger*,
// guard_squad_enginseer*, necron_builder_scarab_squad* (not necron_scarab_squad, which fights),
// tau_builder_squad*. Ctrl+F3 is in none of the game's key sets.
static const char* kSelectArmy =
    "local me = Misc_GetLocalPlayerID() local mePl "
    "for i = 0, World_GetPlayerCount() - 1 do local p = World_GetPlayerAt(i) if Player_GetID(p) == me then mePl = p end end "
    "if not mePl then DOWA_Out('-1') return end "
    "local function builder(bp) bp = string.lower(bp) "
    "return string.find(bp, 'servitor', 1, true) or string.find(bp, '_slave', 1, true) or string.find(bp, 'squad_grot', 1, true) "
    "or string.find(bp, 'bonesinger', 1, true) or string.find(bp, 'enginseer', 1, true) or string.find(bp, 'builder', 1, true) end "
    "local g if SGroup_Exists('__dowa_army') then g = SGroup_FromName('__dowa_army') else g = SGroup_Create('__dowa_army') end "
    "SGroup_Clear(g) local n = 0 local sg = Player_GetSquads(mePl) "
    "for j = 1, SGroup_CountSpawned(sg) do local s = SGroup_GetSpawnedSquadAt(sg, j) "
    "if not builder(Squad_GetBlueprintName(s)) then SGroup_Add(g, s) n = n + 1 end end "
    "if n > 0 then W40k_SelectSGroup(g) end DOWA_Out(tostring(n))";
static void SelectArmy() {
    bool ok = false; auto out = Scar(kSelectArmy, &ok);
    int n = ok && !out.empty() ? atoi(out[0].c_str()) : -1;
    Log(Fmt("SELECT ARMY: %d squads", n));
    if (n < 0) { Speak("Could not select the army", true); return; }
    if (n == 0) { Speak("No army units, only builders", true); return; }
    // The selection is said next, even if it was already the same, after "Army, 3 squads".
    SelectionChanged();
    selForce = true; selCheckAt = GetTickCount() + 100; selPrefix = Fmt(n == 1 ? "Army, %d squad: " : "Army, %d squads: ", n);
}

// ---------- smart Enter: action menus (in a match) ----------
// The command panel (GameScreen grpCommandIcons, grpUpgrades, grpBuildQueue, grpMultipage) is a grid of
// slots whose own text is only a placeholder ("move", "stop"): the game sets each slot's picture and its help.
// So the mod learns what each shown slot does the way a sighted player does: it points at it and reads the
// help panel (title, cost, shortcut, what it requires). That is right for every race and every unit.
// A menu opens as soon as its first entry is known and fills in while you listen; the mouse visits one slot
// every few frames.
struct Help { std::string title, req, power, hotkey, requires, desc, ork, souls, faith, squad, vehicle; };
static void* helpRoot;   // GameScreen grpAllHelpText, found once per reading
static Help ReadHelp() {
    std::vector<std::pair<std::string, std::string>> t;
    if (helpRoot) CollectTexts(helpRoot, "txtHelp", 0, t);
    else for (void* s : ActiveScreens()) CollectTexts(P(s, 0x48), "txtHelp", 0, t);
    Help h;
    for (auto& p : t) {
        const std::string& n = p.first;
        if (n.rfind("txtHelpTitle", 0) == 0) { if (h.title.empty()) h.title = p.second; }
        else if (n.rfind("txtHelpRequire", 0) == 0 || (n.rfind("txtHelpAlert", 0) == 0 && (n.find("Cost") != std::string::npos || n.find("Simple") != std::string::npos))) { if (h.requires.empty()) h.requires = p.second; }
        else if (n.rfind("txtHelpReq", 0) == 0) { if (h.req.empty()) h.req = p.second; }
        else if (n.rfind("txtHelpPower", 0) == 0) { if (h.power.empty()) h.power = p.second; }
        else if (n.rfind("txtHelpOrk", 0) == 0) { if (h.ork.empty()) h.ork = p.second; }
        else if (n.rfind("txtHelpSouls", 0) == 0) { if (h.souls.empty()) h.souls = p.second; }
        else if (n.rfind("txtHelpFaith", 0) == 0) { if (h.faith.empty()) h.faith = p.second; }
        else if (n.rfind("txtHelpSquad", 0) == 0) { if (h.squad.empty()) h.squad = p.second; }
        else if (n.rfind("txtHelpVehicle", 0) == 0) { if (h.vehicle.empty()) h.vehicle = p.second; }
        else if (n.rfind("txtHelpHotkey", 0) == 0) { if (h.hotkey.empty()) h.hotkey = p.second; }
        else if (n.rfind("txtHelpDesc", 0) == 0 || n.rfind("listHelp", 0) == 0) { if (h.desc.find(p.second) == std::string::npos) h.desc += (h.desc.empty() ? "" : " ") + p.second; }
    }
    return h;
}
struct Slot { void* w; Rect a; bool disabled; int group = 0; };   // group: 0 commands, 1 settings, 2 queue, 3 pages
static void CollectSlots(void* w, int depth, std::vector<Slot>& out) {
    if (!w || depth > 12 || (WidgetState(w) & 0x10)) return;
    if (QI(w, EXT_BUTTON) && !QI(w, EXT_CHILDREN)) {
        Rect a = AbsRect(w);
        if (a.r - a.l > 0.001f && a.b - a.t > 0.001f) out.push_back({ w, a, (WidgetState(w) & 0x08) != 0 });
        return;
    }
    for (void* c : Children(w)) CollectSlots(c, depth + 1, out);
}
// The shown slots: commands first, then the building's own settings and its queue, then the page buttons.
static std::vector<Slot> PanelSlots() {
    std::vector<Slot> all;
    const char* groups[] = { "grpCommandIcons", "grpUpgrades", "grpBuildQueue", "grpMultipage" };
    for (int gi = 0; gi < 4; gi++) {
        void* w = FindVisibleWidget(groups[gi]); if (!w || !Shown(w)) continue;
        std::vector<Slot> s; CollectSlots(w, 0, s);
        for (auto& x : s) x.group = gi;
        std::stable_sort(s.begin(), s.end(), [](const Slot& a, const Slot& b) { return ReadingOrder(a.a, b.a); });
        all.insert(all.end(), s.begin(), s.end());
    }
    return all;
}
// What a panel looks like, to tell whether a press changed it: the shown slots of a group and their states.
static std::string PanelShape(int group, bool states = true) {
    std::string s; for (auto& x : PanelSlots()) if (group < 0 || x.group == group) s += states ? Fmt("%p%c;", x.w, x.disabled ? 'd' : 'e') : Fmt("%p;", x.w);
    return s;
}
// What an action costs and needs, from its help: resources, the unit caps it takes, and the game's own
// "Requires: ..." when it is locked.
struct Cost { int req = 0, power = 0, ork = 0, souls = 0, faith = 0, squad = 0, vehicle = 0; std::string requires; };
// kind 0 slot, 1 default order, 2 page; on a strategic point: 3 build a point building with the nearest builder,
// 4 capture with your nearest squad, 5 learn what can be built on points, 6 a note (nothing to press)
struct Action { std::string label, desc, title, builder, menuName; Rect a; void* w = nullptr; bool disabled = false; int kind = 0, group = 0; Cost cost; };
static std::vector<Action> menuActs;
static int menuIdx = -1, menuExpected = 0, menuGen = 0;
static int menuUnitStart = -1;   // in a point's menu, where your selection's own orders begin (said with its name)
static bool menuWantNext;        // Down was pressed past what is read so far: say the next entry when it comes
static std::string menuUnitName; // a unit's menu that starts with the point it stands on: the unit's name
// Strategic points, relics and critical locations show through the fog: they never go out of sight.
static bool IsPointItem(const std::string& kind) { return kind == "Strategic point" || kind == "Relic" || kind == "Critical location"; }
static bool menuOpen, menuTarget, menuLoading, menuAnnounced, menuRefreshing;
static ScanItem menuItem;
static std::string menuTitle;
static std::string menuShape;   // which command slots the menu was read from: if the game's panel moved on, it is read again
static std::string menuNote;    // said once before the next menu's title ("Menu changed")
static bool awaitTarget; static DWORD awaitUntil;   // a slot was pressed that wants a place or a target
static void* placeBp;          // the building being placed (its blueprint), as the game's placement mode last showed it
static DWORD placeSeenAt;      // the last frame the game checked the building's ghost (every frame while placing)
static int enterContext;   // what Enter works on: 1 the scanner's result, 2 your selection (after 1-0, [, Ctrl+F3 ...)
// Mouse work runs as a chain of steps a few frames apart, so the game sees each move and press.
static std::deque<std::pair<DWORD, std::function<void()>>> jobs;
static DWORD jobAt;
static void Later(DWORD ms, std::function<void()> f) { jobs.push_back({ ms, std::move(f) }); }
static void Sooner(DWORD ms, std::function<void()> f) { jobs.push_front({ ms, std::move(f) }); jobAt = 0; }
static bool JobsBusy() { return !jobs.empty(); }
static void StopJobs() { jobs.clear(); jobAt = 0; menuLoading = false; menuRefreshing = false; }
static void RunJobs() {
    while (!jobs.empty()) {
        DWORD now = GetTickCount();
        if (!jobAt) jobAt = now + jobs.front().first;
        if (now < jobAt) return;
        auto f = std::move(jobs.front().second); jobs.pop_front(); jobAt = 0; f();
    }
}
static void MoveToUi(const Rect& a) { POINT p = ToClient((a.l + a.r) / 2, (a.t + a.b) / 2); ClientToScreen(gameWnd, &p); SetCursorPos(p.x, p.y); }
static void MoveToCenter() { RECT cr{}; GetClientRect(gameWnd, &cr); POINT p{ cr.right / 2, cr.bottom / 2 }; ClientToScreen(gameWnd, &p); SetCursorPos(p.x, p.y); }
static void Mouse(DWORD flags) { INPUT in{}; in.type = INPUT_MOUSE; in.mi.dwFlags = flags; SendInput(1, &in, sizeof in); }
static void ClickSteps(bool right) {
    Later(35, [right] { Mouse(right ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_LEFTDOWN); });
    Later(35, [right] { Mouse(right ? MOUSEEVENTF_RIGHTUP : MOUSEEVENTF_LEFTUP); });
}
// What you have now, from the resource bar (the same widgets Ctrl+F2 and Ctrl+F4 read). -1: not shown.
struct Have { int req = -1, power = -1, ork = -1, souls = -1, faith = -1, squadUsed = -1, squadMax = -1, vehUsed = -1, vehMax = -1; bool orks = false; };
static int FirstNumber(const std::string& t) { size_t i = t.find_first_of("0123456789"); return i == std::string::npos ? -1 : atoi(t.c_str() + i); }
static int SecondNumber(const std::string& t) { size_t s = t.find('/'); return s == std::string::npos ? -1 : FirstNumber(t.substr(s + 1)); }
static Have CurrentHave() {
    Have h;
    auto text = [](const char* n) { void* w = FindVisibleWidget(n); return w && Shown(w) ? WidgetText(w) : std::string(); };
    std::string t;
    if (!(t = ResourceAmount("grpReq", "txtRequisition")).empty()) h.req = FirstNumber(t);
    if (!(t = ResourceAmount("grpPower", "txtPower")).empty()) h.power = FirstNumber(t);
    if (!(t = ResourceAmount("grpOrks", nullptr)).empty()) { h.ork = FirstNumber(t); h.orks = true; }
    if (!(t = ResourceAmount("grpSouls", nullptr)).empty()) h.souls = FirstNumber(t);
    if (!(t = ResourceAmount("grpFaith", nullptr)).empty()) h.faith = FirstNumber(t);
    if (!(t = text("txtTroopsCap")).empty()) { h.squadUsed = FirstNumber(t); h.squadMax = SecondNumber(t); }
    if (!(t = text("txtVehicleCap")).empty()) { h.vehUsed = FirstNumber(t); h.vehMax = SecondNumber(t); }
    return h;
}
// Why an action cannot be used now: what it requires (the game's own text), what it costs beyond what you
// have, and a full unit cap. Empty when nothing stands in the way that the mod can see.
static std::string BlockReason(const Action& a, const Have& h) {
    if ((a.kind != 0 && a.kind != 3) || a.group == 2) return "";
    std::vector<std::string> why;
    if (a.disabled && !a.cost.requires.empty()) why.push_back(a.cost.requires);
    auto need = [&](int cost, int have, const char* what) { if (cost > 0 && have >= 0 && have < cost) why.push_back(Fmt("needs %d more %s", cost - have, what)); };
    need(a.cost.req, h.req, "requisition");
    need(a.cost.power, h.power, "power");
    need(a.cost.ork, h.ork, "Ork resource");
    need(a.cost.souls, h.souls, "soul essence");
    need(a.cost.faith, h.faith, "faith");
    if (a.cost.squad > 0 && h.squadMax >= 0 && h.squadUsed + a.cost.squad > h.squadMax)
        why.push_back(Fmt("%s full, %d of %d", h.orks ? "Ork cap" : "squad cap", h.squadUsed, h.squadMax));
    if (a.cost.vehicle > 0 && h.vehMax >= 0 && h.vehUsed + a.cost.vehicle > h.vehMax)
        why.push_back(Fmt("vehicle cap full, %d of %d", h.vehUsed, h.vehMax));
    if (why.empty() && a.disabled) why.push_back("not available now");
    std::string s; for (auto& w : why) s += (s.empty() ? "" : "; ") + w;
    return s;
}
// What an entry does, from its help, said right after its name: the game's "- Produces: ... - Allows ..." lines
// as plain sentences. Help that only says how to use a button with the mouse ("Left-click on this button and
// then ...", as for Move or Stop) is left out; F1 still reads the whole help.
static std::string WhatItDoes(const Action& a) {
    if (a.kind != 0 || a.group == 2 || a.desc.empty() || setDescriptions == 2) return "";
    std::string d = a.desc;
    std::string low = Lower(d.substr(0, 12));
    if (low.rfind("left-click", 0) == 0 || low.rfind("right-click", 0) == 0 || low.rfind("click", 0) == 0) return "";
    // " - " starts each line of the game's help: make each a sentence.
    std::string out; size_t p = 0;
    auto add = [&](std::string s) {
        while (!s.empty() && (s.back() == ' ' || s.back() == '-')) s.pop_back();
        size_t b = s.find_first_not_of(" -"); if (b == std::string::npos) return; s = s.substr(b);
        if (s.back() != '.' && s.back() != '!' && s.back() != '?' && s.back() != ':') s += '.';
        out += (out.empty() ? "" : " ") + s;
    };
    for (;;) {
        size_t q = d.find(" - ", p);
        if (q == std::string::npos) { add(d.substr(p)); break; }
        add(d.substr(p, q - p)); p = q + 3;
    }
    if (setDescriptions == 1) {   // short: the first sentence
        size_t e = out.find(". "); if (e != std::string::npos) out = out.substr(0, e + 1);
    }
    return out;
}
static std::string DescribeAction(int i) {
    const Action& a = menuActs[i];
    int n = menuLoading ? std::max(menuExpected, (int)menuActs.size()) : (int)menuActs.size();
    std::string why = BlockReason(a, CurrentHave());
    std::string head = i == menuUnitStart ? (!menuUnitName.empty() ? menuUnitName : lastSelName.empty() ? std::string("Your units") : lastSelName) + " orders: " : "";
    if (a.kind == 6) return a.label + Fmt(", %d of %d", i + 1, n);
    // The name, what it does, then its cost and shortcut: "Armory. Allows weapon upgrades .... 175 requisition, ..."
    std::string label = a.label, does = WhatItDoes(a);
    if (!does.empty() && !a.title.empty() && label.rfind(a.title, 0) == 0) {
        std::string rest = label.substr(a.title.size());
        if (rest.rfind(", ", 0) == 0) rest = rest.substr(2);
        label = a.title + ". " + does + (rest.empty() ? "" : " " + rest);
    }
    return head + label + (why.empty() ? (a.disabled ? std::string(", unavailable") : std::string()) : ", unavailable: " + why) + Fmt(", %d of %d", i + 1, n);
}
// One slot's entry from the help the game shows for it.
static bool SlotAction(const Slot& s, const Help& h, Action& a) {
    std::string name = WidgetName(s.w);
    a.w = s.w; a.a = s.a; a.disabled = s.disabled; a.group = s.group;
    if (name == "btnNextMultiPage" || name == "btnPreviousMultiPage") { a.kind = 2; a.label = name == "btnNextMultiPage" ? "Next page" : "Previous page"; return true; }
    if (h.title.empty()) return false;
    a.label = h.title; a.title = h.title;
    // The build queue: the one being made, and the ones waiting (pressing one cancels it, as in the game).
    if (s.group == 2) a.label = (name == "currentBuildQueue" ? "Building now: " : "Queued: ") + h.title + ", press to cancel";
    if (!h.req.empty() && h.req != "0" && s.group != 2) a.label += ", " + h.req + " requisition";
    if (!h.power.empty() && h.power != "0" && s.group != 2) a.label += ", " + h.power + " power";
    if (!h.hotkey.empty()) { std::string k = h.hotkey; size_t c = k.find(": "); a.label += ", shortcut " + (c != std::string::npos ? k.substr(c + 2) : k); }
    // The costs and needs, kept apart from the label: whether they stand in the way is worked out each time it
    // is said, from what you have then.
    a.cost.req = FirstNumber(h.req); a.cost.power = FirstNumber(h.power); a.cost.ork = FirstNumber(h.ork);
    a.cost.souls = FirstNumber(h.souls); a.cost.faith = FirstNumber(h.faith); a.cost.squad = FirstNumber(h.squad); a.cost.vehicle = FirstNumber(h.vehicle);
    a.cost.requires = h.requires;
    a.desc = h.desc;
    return true;
}
// Points at every shown slot in turn (a few frames each) and hands each entry to got as soon as it is read;
// done runs after the last one. A slot whose help has not changed yet gets one more look.
static const DWORD kHoverMs = 45;
static void ReadPanel(std::function<void(const Action&)> got, std::function<void()> done, const std::string& first = "") {
    auto slots = PanelSlots();
    // A slot known to come first in the menu (a builder's build menu) is read first, so it is said first.
    if (!first.empty())
        std::stable_partition(slots.begin(), slots.end(), [&](const Slot& s) { return s.group == 0 && WidgetName(s.w) == first; });
    helpRoot = FindVisibleWidget("grpAllHelpText");
    auto last = std::make_shared<std::string>();
    for (auto& s : slots) {
        Later(0, [s] { MoveToUi(s.a); });
        auto read = std::make_shared<std::function<void(bool)>>();
        *read = [s, got, last, read](bool second) {
            Help h = ReadHelp();
            if (!second && (h.title.empty() || h.title == *last)) { Sooner(kHoverMs, [read] { (*read)(true); }); return; }
            Action a;
            if (!SlotAction(s, h, a)) { Log("SLOT " + WidgetName(s.w) + ": no help"); return; }
            *last = h.title;
            Log("SLOT " + WidgetName(s.w) + ": " + a.label + " || " + a.desc);
            got(a);
        };
        Later(kHoverMs, [read] { (*read)(false); });
    }
    Later(0, [done] { done(); });
}
// Which command button opens each kind of builder's build menu ("Servitor" -> "CommandIcon05"), kept in
// buildslots.txt, so the build menu is read and said first.
static std::map<std::string, std::string> buildSlots;
static std::string BuildSlotKey(std::string t) {
    size_t i = 0; while (i < t.size() && isdigit((unsigned char)t[i])) i++;   // "2 Servitor" is a Servitor
    if (i > 0 && i < t.size() && t[i] == ' ') t = t.substr(i + 1);
    return t;
}
static void SaveBuildSlots() {
    std::string s; for (auto& kv : buildSlots) s += kv.first + "=" + kv.second + "\r\n";
    HANDLE f = CreateFileW((dataDir + L"buildslots.txt").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return; DWORD w; WriteFile(f, s.data(), (DWORD)s.size(), &w, nullptr); CloseHandle(f);
}
static void LoadBuildSlots() {
    HANDLE f = CreateFileW((dataDir + L"buildslots.txt").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    std::string s(1 << 16, '\0'); DWORD n = 0; ReadFile(f, &s[0], (DWORD)s.size(), &n, nullptr); CloseHandle(f); s.resize(n);
    size_t a = 0;
    while (a < s.size()) {
        size_t e = s.find('\n', a); if (e == std::string::npos) e = s.size();
        std::string line = s.substr(a, e - a); a = e + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        size_t eq = line.rfind('='); if (eq == std::string::npos || eq == 0) continue;
        buildSlots[line.substr(0, eq)] = line.substr(eq + 1);
    }
}
// A menu that fills in while it is read. A target menu starts with the default order, said at once. A point's
// menu starts with the point's own options (pre); with nothing selected it has only those (readPanel false).
static void StartMenu(const std::string& title, bool target, const ScanItem& item, const std::string& defaultOrder,
                      const std::vector<Action>& pre = {}, bool readPanel = true) {
    int gen = ++menuGen;
    menuActs = pre; menuTitle = title; menuTarget = target; menuItem = item;
    menuOpen = true; menuLoading = true; menuAnnounced = false; menuIdx = 0; menuWantNext = false;
    menuExpected = (int)pre.size(); if (readPanel) for (auto& s : PanelSlots()) (void)s, menuExpected++;
    menuShape = readPanel ? PanelShape(0, false) : "";
    menuUnitStart = !pre.empty() && readPanel ? (int)pre.size() : -1;
    if (target && !defaultOrder.empty()) { Action d; d.kind = 1; d.label = defaultOrder; menuActs.push_back(d); menuExpected++; }
    if (!menuActs.empty()) { menuAnnounced = true; Speak(menuNote + title + ". " + DescribeAction(0), true); menuNote.clear(); }
    if (!readPanel) {
        menuLoading = false; menuNote.clear();
        if (menuActs.empty()) { menuOpen = false; Speak(title + ", no actions", true); }
        return;
    }
    // A builder's build menu comes first among its own orders. Which button it is (its help says "build menu") is
    // remembered per kind of unit, so from the second time on it is read, and said, first.
    std::string key = BuildSlotKey(menuUnitName.empty() ? title : menuUnitName);
    auto known = buildSlots.find(key);
    ReadPanel([gen, key](const Action& a) {
        if (gen != menuGen) return;
        if (a.kind == 0 && a.group == 0 && Lower(a.desc).find("build menu") != std::string::npos) {
            std::string w = WidgetName(a.w);
            if (buildSlots[key] != w) { buildSlots[key] = w; SaveBuildSlots(); }
            int pos = 0; while (pos < (int)menuActs.size() && menuActs[pos].kind != 0) pos++;   // after a point's options and the default order
            menuActs.insert(menuActs.begin() + pos, a);
            // Still on the entry it took the top from (nobody moved yet): go to the build menu and say it.
            // Further down: stay on the same entry.
            if (menuAnnounced && menuIdx > pos) menuIdx++;
            else if (menuAnnounced && menuIdx == pos) Speak(DescribeAction(pos), true);
        } else menuActs.push_back(a);
        if (!menuAnnounced) { menuAnnounced = true; Speak(menuNote + menuTitle + ". " + DescribeAction(0), true); menuNote.clear(); }
        else if (menuWantNext && menuIdx + 1 < (int)menuActs.size()) { menuWantNext = false; menuIdx++; Speak(DescribeAction(menuIdx), true); }
    }, [gen, target, item] {
        if (gen != menuGen) return;
        menuLoading = false; menuNote.clear();
        if (menuWantNext && !menuActs.empty()) { menuWantNext = false; menuIdx = (menuIdx + 1) % (int)menuActs.size(); Speak(DescribeAction(menuIdx), true); }
        if (target) { FocusOn(item); }
        MoveToCenter();
        if (menuActs.empty()) { menuOpen = false; Speak(menuTitle + ", no actions", true); return; }
        // Start on the first entry that can be used, if nobody has moved yet.
        if (menuIdx == 0 && menuActs[0].disabled)
            for (int i = 0; i < (int)menuActs.size(); i++) if (!menuActs[i].disabled) { menuIdx = i; Speak(DescribeAction(i), false); break; }
    }, known != buildSlots.end() ? known->second : std::string());
}
static bool SelectionEmpty() { return lastSelSig.empty() || lastSelSig == "-"; }
// Clicks on the target of a target menu (an enemy only while you can still see it). False when it is gone.
static bool ClickTarget(const ScanItem& t, bool right, const std::string& label) {
    int f = FocusOn(t);
    if (f == 0 || (t.owner == "e" && f != 1 && !IsPointItem(t.kind))) { Speak(t.kind + " is not visible any more", true); return false; }
    Later(20, [] { MoveToCenter(); }); ClickSteps(right);
    Later(30, [label, t] { Log("ORDER " + label + " on " + t.kind); Speak(label + ", " + t.kind, true); });
    return true;
}

// ---------- strategic points: the point's own options first ----------
// Enter on a strategic point, relic or critical location in the scanner opens its orders: first what the point
// itself offers (capture it, or on a point of yours the buildings that go on points, such as the Listening Post,
// which your nearest builder goes and builds), then your selection's own orders. Which buildings go on points is
// read from the game's own help ("Place on Strategic Points and Relics") the first time, for each kind of
// builder, and kept in points.txt.
struct PointBuild { std::string menu, title, label; Cost cost; };
static std::map<std::string, std::vector<PointBuild>> pointBuilds;   // builder blueprint (lower case) -> its point buildings
static bool IsPointBuilding(const std::string& desc) {
    std::string d = Lower(desc); size_t p = d.find("strategic point"); if (p == std::string::npos) return false;
    for (const char* w : { "place on", "placed on", "built on", "build on", "only on", "constructed on", "placed at", "built at" }) {
        size_t q = d.find(w); if (q != std::string::npos && q < p && p - q < 40) return true;
    }
    return false;
}
static void SavePoints() {
    std::string s;
    for (auto& kv : pointBuilds) {
        s += kv.first + "\r\n";
        for (auto& b : kv.second) {
            const Cost& c = b.cost;
            s += kv.first + "|" + b.menu + "|" + b.title + "|" + b.label;
            for (int v : { c.req, c.power, c.ork, c.souls, c.faith }) s += "|" + std::to_string(v);
            s += "\r\n";
        }
    }
    HANDLE f = CreateFileW((dataDir + L"points.txt").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return; DWORD w; WriteFile(f, s.data(), (DWORD)s.size(), &w, nullptr); CloseHandle(f);
}
static void LoadPoints() {
    HANDLE f = CreateFileW((dataDir + L"points.txt").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    std::string s(1 << 18, '\0'); DWORD n = 0; ReadFile(f, &s[0], (DWORD)s.size(), &n, nullptr); CloseHandle(f); s.resize(n);
    size_t a = 0;
    while (a < s.size()) {
        size_t e = s.find('\n', a); if (e == std::string::npos) e = s.size();
        std::string line = s.substr(a, e - a); a = e + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.empty()) continue;
        auto fl = SplitBar(line);
        if (fl.size() == 1) { pointBuilds[fl[0]]; continue; }
        if (fl.size() < 9) continue;
        PointBuild b; b.menu = fl[1]; b.title = fl[2]; b.label = fl[3];
        b.cost.req = atoi(fl[4].c_str()); b.cost.power = atoi(fl[5].c_str()); b.cost.ork = atoi(fl[6].c_str());
        b.cost.souls = atoi(fl[7].c_str()); b.cost.faith = atoi(fl[8].c_str());
        pointBuilds[fl[0]].push_back(b);
    }
}
// Your squad nearest to a place: a builder, or (builder false) any squad that is not one. "" when there is none.
// With select, it is selected, and what was selected before is kept so RestoreSelection can put it back.
static std::string NearestSquad(float x, float z, bool builder, bool select, int* dist) {
    bool ok = false;
    auto out = Scar(Fmt(
        "local me = Misc_GetLocalPlayerID() local mePl "
        "for i = 0, World_GetPlayerCount() - 1 do local p = World_GetPlayerAt(i) if Player_GetID(p) == me then mePl = p end end "
        "if not mePl then return end "
        "local function builder(bp) bp = string.lower(bp) "
        "return string.find(bp, 'servitor', 1, true) or string.find(bp, '_slave', 1, true) or string.find(bp, 'squad_grot', 1, true) "
        "or string.find(bp, 'bonesinger', 1, true) or string.find(bp, 'enginseer', 1, true) or string.find(bp, 'builder', 1, true) end "
        "local want = %s local best, bd local sg = Player_GetSquads(mePl) "
        "for j = 1, SGroup_CountSpawned(sg) do local s = SGroup_GetSpawnedSquadAt(sg, j) "
        "if (builder(Squad_GetBlueprintName(s)) and true or false) == want then local p = Squad_GetPosition(s) "
        "local x, z = p.x or p[1], p.z or p[3] local d = (x - %.2f) * (x - %.2f) + (z - %.2f) * (z - %.2f) "
        "if not bd or d < bd then best, bd = s, d end end end "
        "if not best then return end "
        "if %d == 1 then "
        "local prev if SGroup_Exists('__dowa_prev') then prev = SGroup_FromName('__dowa_prev') else prev = SGroup_Create('__dowa_prev') end "
        "SGroup_Clear(prev) Misc_GetSelectedSquads(prev) "
        "local preve if EGroup_Exists('__dowa_preve') then preve = EGroup_FromName('__dowa_preve') else preve = EGroup_Create('__dowa_preve') end "
        "EGroup_Clear(preve) if SGroup_CountSpawned(prev) == 0 then Misc_GetSelectedEntities(preve) end "
        "local g if SGroup_Exists('__dowa_pick') then g = SGroup_FromName('__dowa_pick') else g = SGroup_Create('__dowa_pick') end "
        "SGroup_Clear(g) SGroup_Add(g, best) W40k_SelectSGroup(g) end "
        "DOWA_Out(Squad_GetBlueprintName(best) .. '|' .. math.floor(math.sqrt(bd) + 0.5))",
        builder ? "true" : "false", x, x, z, z, select ? 1 : 0), &ok);
    if (!ok || out.empty()) return "";
    auto f = SplitBar(out[0]); if (f.size() != 2) return "";
    if (dist) *dist = atoi(f[1].c_str());
    return f[0];
}
// Puts back what was selected before NearestSquad selected a builder (if anything was).
static void RestoreSelection() {
    Scar("if SGroup_Exists('__dowa_prev') and SGroup_CountSpawned(SGroup_FromName('__dowa_prev')) > 0 then W40k_SelectSGroup(SGroup_FromName('__dowa_prev')) "
         "elseif EGroup_Exists('__dowa_preve') and EGroup_CountSpawned(EGroup_FromName('__dowa_preve')) > 0 then W40k_SelectEGroup(EGroup_FromName('__dowa_preve')) end");
}
static void PressSlot(const Rect& r) { Later(0, [r] { MoveToUi(r); }); ClickSteps(false); }
// After a press: then(true) once the command panel changed and held still, then(false) after a second without change.
static void WaitPanel(const std::string& before, std::function<void(bool)> then) {
    struct W { DWORD start = 0; std::string seen; int still = 0; };
    auto w = std::make_shared<W>();
    auto f = std::make_shared<std::function<void()>>();
    std::weak_ptr<std::function<void()>> weak = f;
    *f = [w, weak, before, then] {
        auto self = weak.lock(); if (!self) return;
        DWORD now = GetTickCount(); if (!w->start) w->start = now;
        DWORD waited = now - w->start;
        std::string shape = PanelShape(0);
        if (shape != before) {
            if (shape != w->seen) { w->seen = shape; w->still = 0; }
            if (++w->still < 3 && waited < 1500) { Later(30, [self] { (*self)(); }); return; }
            then(true); return;
        }
        if (waited < 1000) { Later(30, [self] { (*self)(); }); return; }
        then(false);
    };
    Later(40, [f] { (*f)(); });
}
// Points at the shown command slots in turn until one's help passes the test: found(slot, help), or
// found(nullptr, ...) when none does.
static void FindSlot(std::function<bool(const Help&)> test, std::function<void(const Slot*, const Help&)> found) {
    auto slots = std::make_shared<std::vector<Slot>>(); for (auto& s : PanelSlots()) if (s.group == 0) slots->push_back(s);
    helpRoot = FindVisibleWidget("grpAllHelpText");
    auto i = std::make_shared<int>(0); auto last = std::make_shared<std::string>();
    auto step = std::make_shared<std::function<void(int)>>();
    std::weak_ptr<std::function<void(int)>> weak = step;
    *step = [slots, i, last, weak, test, found](int mode) {   // mode 0 point at it, 1 look, 2 look again
        auto self = weak.lock(); if (!self) return;
        if (*i >= (int)slots->size()) { found(nullptr, Help()); return; }
        Slot s = (*slots)[*i];
        if (mode == 0) { MoveToUi(s.a); Later(kHoverMs, [self] { (*self)(1); }); return; }
        Help h = ReadHelp();
        if (mode == 1 && (h.title.empty() || h.title == *last)) { Later(kHoverMs, [self] { (*self)(2); }); return; }
        *last = h.title;
        if (!h.title.empty() && test(h)) { found(&s, h); return; }
        ++*i; Later(0, [self] { (*self)(0); });
    };
    Later(0, [step] { (*step)(0); });
}
static void PointMenu(const ScanItem& it);
static void FinishPointOrder(const std::string& say);
// The builder (selected) is asked what it can build: each of its build menus is opened and read, and the
// buildings whose help says they go on strategic points are kept for that kind of builder.
static void LearnPointBuilds(const std::string& bp, std::function<void()> then, bool retried = false) {
    auto menus = std::make_shared<std::vector<Action>>();
    auto found = std::make_shared<std::vector<PointBuild>>();
    auto backTop = std::make_shared<Action>();
    ReadPanel([menus, backTop](const Action& a) {
        if (a.group == 0 && Lower(a.desc).find("build menu") != std::string::npos) menus->push_back(a);
        if (a.title == "Back" || a.title == "Cancel") *backTop = a;
    },
    [menus, found, bp, then, backTop, retried] {
        if (menus->empty()) {
            // The builder's panel was still in one of its menus (the game remembers it): Back, and read again.
            // Nothing is remembered from a read that never saw the builder's own commands.
            if (backTop->w && !retried) {
                std::string before = PanelShape(0); PressSlot(backTop->a);
                WaitPanel(before, [bp, then](bool) { LearnPointBuilds(bp, then, true); });
                return;
            }
            Log("POINT BUILDINGS for " + bp + ": no build menu found");
            FinishPointOrder("Could not find the " + KindName(bp) + "'s build menu");
            return;
        }
        auto idx = std::make_shared<size_t>(0);
        auto next = std::make_shared<std::function<void()>>();
        std::weak_ptr<std::function<void()>> weak = next;
        *next = [menus, found, bp, then, idx, weak] {
            auto self = weak.lock(); if (!self) return;
            if (*idx >= menus->size()) {
                pointBuilds[Lower(bp)] = *found; SavePoints();
                std::string names; for (auto& b : *found) names += (names.empty() ? "" : ", ") + b.title;
                Log("POINT BUILDINGS for " + bp + ": " + (names.empty() ? "none" : names));
                then(); return;
            }
            Action m = (*menus)[(*idx)++];
            std::string before = PanelShape(0);
            PressSlot(m.a);
            WaitPanel(before, [self, m, found](bool changed) {
                if (!changed) { (*self)(); return; }
                auto back = std::make_shared<Action>();
                ReadPanel([back, found, m](const Action& a) {
                    if (a.title == "Back" || a.title == "Cancel") *back = a;
                    else if (IsPointBuilding(a.desc)) {
                        PointBuild b; b.menu = m.title; b.title = a.title; b.cost = a.cost;
                        b.label = a.label.substr(0, a.label.find(", shortcut")); found->push_back(b);
                    }
                }, [self, back] {
                    if (!back->w) { (*self)(); return; }
                    std::string b2 = PanelShape(0); PressSlot(back->a);
                    WaitPanel(b2, [self](bool) { (*self)(); });
                });
            });
        };
        (*next)();
    });
}
static void FinishPointOrder(const std::string& say) {
    RestoreSelection(); selQuietUntil = GetTickCount() + 800; MoveToCenter();
    Speak(say, true);
}
// The builder (selected) opens its build menu, picks the building and puts it on the point.
static void BuildOnPoint(const std::string& bp, const PointBuild& b, const ScanItem& pt) {
    std::string who = KindName(bp);
    auto tries = std::make_shared<int>(0);
    auto step = std::make_shared<std::function<void()>>();
    std::weak_ptr<std::function<void()>> weak = step;
    *step = [weak, tries, b, pt, who] {
        auto self = weak.lock(); if (!self) return;
        FindSlot([b](const Help& h) { return h.title == b.title || h.title == b.menu || h.title == "Back"; },
        [self, tries, b, pt, who](const Slot* s, const Help& h) {
            if (!s) { FinishPointOrder("Could not find " + b.title + " in the " + who + "'s build menu"); return; }
            Slot c = *s;
            if (h.title != b.title) {   // its build menu (or Back, out of another menu) first
                if (++*tries > 3) { FinishPointOrder("Could not find " + b.title + " in the " + who + "'s build menu"); return; }
                std::string before = PanelShape(0); PressSlot(c.a);
                WaitPanel(before, [self](bool) { (*self)(); });
                return;
            }
            if (c.disabled) { FinishPointOrder("Can't build " + b.title + (h.requires.empty() ? std::string(", not available now") : ": " + h.requires)); return; }
            std::string before = PanelShape(0); PressSlot(c.a);
            WaitPanel(before, [b, pt, who](bool changed) {
                std::vector<Slot> cmds; for (auto& x : PanelSlots()) if (x.group == 0) cmds.push_back(x);
                if (!changed || cmds.size() != 1) { FinishPointOrder("Could not start " + b.title); return; }
                // It waits for a place: the point.
                if (!FocusOn(pt)) { PressSlot(cmds[0].a); Later(60, [pt] { FinishPointOrder("Could not find the " + Lower(pt.kind)); }); return; }
                std::string placing = PanelShape(0);
                Later(30, [] { MoveToCenter(); }); ClickSteps(false);
                WaitPanel(placing, [b, pt, who](bool placed) {
                    if (!placed) {   // the point would not take it: cancel with Back
                        std::vector<Slot> c2; for (auto& x : PanelSlots()) if (x.group == 0) c2.push_back(x);
                        if (c2.size() == 1) PressSlot(c2[0].a);
                        Later(60, [b, pt] { FinishPointOrder("Could not place " + b.title + " on the " + Lower(pt.kind)); });
                        return;
                    }
                    Log("POINT BUILD " + b.title + " by " + who + " on " + pt.kind);
                    FinishPointOrder(who + " is going to build " + b.title + " on the " + Lower(pt.kind));
                });
            });
        });
    };
    (*step)();
}
// Your nearest squad that is not a builder goes and captures the point (nothing that can capture was selected).
static void CaptureWithNearest(const ScanItem& pt) {
    int d = 0; std::string bp = NearestSquad(pt.x, pt.z, false, true, &d);
    if (bp.empty()) { Speak("No squads to capture with", true); return; }
    selQuietUntil = GetTickCount() + 1000;
    std::string who = KindName(bp);
    bool attack = pt.owner == "e" && pt.extra == "built on";
    Later(150, [pt, who, attack] { ClickTarget(pt, true, who + (attack ? " goes to attack it" : " goes to capture")); });
}
// Whether the selection has a squad that can capture (builders cannot), from the last selection read.
static bool SelectionCanCapture() {
    std::string s = lastSelSig; size_t a = 0;
    while (a < s.size()) {
        size_t e = s.find(';', a); if (e == std::string::npos) e = s.size();
        std::string part = s.substr(a, e - a); a = e + 1;
        if (!part.empty() && part[0] == '-') part.erase(0, 1);
        auto f = SplitBar(part);
        if (f.size() >= 2 && f[0] == "S" && !IsBuilderBlueprint(f[1])) return true;
    }
    return false;
}
static const char* OwnerWord(const std::string& o) { return o == "w" ? "unclaimed" : o == "m" ? "yours" : o == "a" ? "allied" : o == "e" ? "enemy" : ""; }
// A point's own options: on a point of yours, the buildings that go on points (your nearest builder builds
// them); on any other, capture it (or attack what the enemy built on it). def: the default order that heads
// your selection's own orders, if any.
static std::vector<Action> PointActions(const ScanItem& it, bool sel, bool canCapture, std::string& def) {
    std::vector<Action> pre; def.clear();
    auto note = [&](const std::string& s) { Action a; a.kind = 6; a.label = s; a.disabled = true; pre.push_back(a); };
    if (it.owner == "m") {
        if (it.extra == "built on") note("Already built on");
        else {
            int d = 0; std::string bp = NearestSquad(it.x, it.z, true, false, &d);
            std::string who = KindName(bp);
            auto k = bp.empty() ? pointBuilds.end() : pointBuilds.find(Lower(bp));
            if (bp.empty()) note("No builder to build here");
            else if (k == pointBuilds.end()) { Action a; a.kind = 5; a.builder = bp; a.label = Fmt("Build here, with %s, %d away", who.c_str(), d); pre.push_back(a); }
            else if (k->second.empty()) note("Nothing to build on points for " + who);
            else for (auto& b : k->second) {
                Action a; a.kind = 3; a.builder = bp; a.title = b.title; a.menuName = b.menu; a.cost = b.cost;
                a.label = Fmt("Build %s, by %s, %d away", b.label.c_str(), who.c_str(), d);
                pre.push_back(a);
            }
        }
        if (sel) def = "Move here, the default order";
    } else if (it.owner == "a") { if (sel) def = "Move here, the default order"; }
    else {
        // Enemy buildings on a point have to go before it can be taken: the right click attacks them.
        std::string what = it.owner == "e" && it.extra == "built on" ? "Attack the enemy building on it" : "Capture";
        Action a;
        if (sel && canCapture) { a.kind = 1; a.label = what + ", with your selection"; }
        else { a.kind = 4; a.label = what + ", with your nearest squad"; }
        pre.push_back(a);
    }
    return pre;
}
// Enter on a point in the scanner: the point's options, then your selection's orders.
static void PointMenu(const ScanItem& it) {
    // Only squads take orders on a point: with a building selected (your Stronghold), the point's own options alone.
    bool sel = lastSelSig.find("S|") != std::string::npos;
    std::string def; auto pre = PointActions(it, sel, SelectionCanCapture(), def);
    menuUnitName.clear();
    std::string o = OwnerWord(it.owner);
    StartMenu(it.kind + (o.empty() ? std::string() : ", " + o), true, it, def, pre, sel);
}
// The point your selected squads stand on (near enough to capture it), from SCAR, as a scanner item with no
// scanner entity (it is found by its place). canCapture: a selected squad is not a builder.
static bool PointUnderSelection(ScanItem& out, bool& canCapture) {
    bool ok = false;
    auto lines = Scar(
        "local me = Misc_GetLocalPlayerID() local mePl local np = World_GetPlayerCount() "
        "for i = 0, np - 1 do local p = World_GetPlayerAt(i) if Player_GetID(p) == me then mePl = p end end "
        "if not mePl then return end "
        "local sg if SGroup_Exists('__dowa_onpt') then sg = SGroup_FromName('__dowa_onpt') else sg = SGroup_Create('__dowa_onpt') end "
        "SGroup_Clear(sg) Misc_GetSelectedSquads(sg) local n = SGroup_CountSpawned(sg) if n == 0 then return end "
        "local function builder(bp) bp = string.lower(bp) "
        "return string.find(bp, 'servitor', 1, true) or string.find(bp, '_slave', 1, true) or string.find(bp, 'squad_grot', 1, true) "
        "or string.find(bp, 'bonesinger', 1, true) or string.find(bp, 'enginseer', 1, true) or string.find(bp, 'builder', 1, true) end "
        "local pos, cap = {}, 0 for i = 1, n do local s = SGroup_GetSpawnedSquadAt(sg, i) local p = Squad_GetPosition(s) "
        "table.insert(pos, { p.x or p[1], p.z or p[3] }) if not builder(Squad_GetBlueprintName(s)) then cap = 1 end end "
        "local eg if EGroup_Exists('__dowa_pts') then eg = EGroup_FromName('__dowa_pts') else eg = EGroup_Create('__dowa_pts') end "
        "local best, bd "
        "local function look() for i = 1, EGroup_CountSpawned(eg) do local e = EGroup_GetSpawnedEntityAt(eg, i) local p = Entity_GetPosition(e) "
        "local x, z = p.x or p[1], p.z or p[3] for _, q in ipairs(pos) do local d = (x - q[1]) * (x - q[1]) + (z - q[2]) * (z - q[2]) "
        "if not bd or d < bd then best, bd = e, d end end end end "
        "EGroup_Clear(eg) World_GetStrategicPoints(eg) look() "
        "for i = 0, np - 1 do EGroup_Clear(eg) Player_GetStrategicPoints(World_GetPlayerAt(i), eg) look() end "
        "if not best or bd > 144 then return end "
        "local ow = 'e' if World_OwnsEntity(best) then ow = 'w' else local pl = Entity_GetPlayerOwner(best) "
        "if Player_GetID(pl) == me then ow = 'm' elseif Player_GetRelationship(pl, mePl) == R_ALLY then ow = 'a' end end "
        "local p = Entity_GetPosition(best) local x, y, z = p.x or p[1], p.y or p[2], p.z or p[3] "
        "local st = '' local okh, has = pcall(Entity_StrategicPointHasStructure, best) if okh and has then st = 'built on' end "
        "DOWA_Out(Entity_GetBlueprintName(best) .. '|' .. ow .. '|' .. x .. '|' .. y .. '|' .. z .. '|' .. st .. '|' .. cap)", &ok);
    if (!ok || lines.empty()) return false;
    auto f = SplitBar(lines[0]); if (f.size() != 7) return false;
    out = ScanItem(); out.bp = f[0]; out.kind = KindName(f[0]); out.owner = f[1];
    out.x = (float)atof(f[2].c_str()); out.y = (float)atof(f[3].c_str()); out.z = (float)atof(f[4].c_str());
    out.extra = f[5]; out.ent = 0; out.key = f[2] + "," + f[4];
    canCapture = f[6] == "1";
    return true;
}
// The orders of what you selected (title: its name). Squads standing on a strategic point, relic or critical
// location get the point's options first, then their own.
static void UnitMenu(const std::string& title) {
    ScanItem pt; bool canCapture = false;
    if (PointUnderSelection(pt, canCapture)) {
        std::string def; auto pre = PointActions(pt, true, canCapture, def);
        menuUnitName = title;
        std::string o = OwnerWord(pt.owner);
        Log("MENU " + title + " on a " + pt.kind + " (" + o + ")");
        StartMenu(title + ", on " + (o == "yours" ? std::string("your ") : o == "" ? std::string("a ") : "an " + o + " ") + Lower(pt.kind), false, pt, "", pre, true);
        return;
    }
    menuUnitName.clear();
    StartMenu(title, false, ScanItem(), "");
}
static void ExecuteAction() {
    if (menuIdx < 0 || menuIdx >= (int)menuActs.size()) return;
    Action a = menuActs[menuIdx];
    // A point's own options: a building your nearest builder puts on it, a capture, or learning what can go on it.
    if (a.kind >= 3) {
        if (a.kind == 6) { Speak(a.label, true); return; }
        if (a.kind == 3) { std::string why = BlockReason(a, CurrentHave()); if (!why.empty()) { Log("BLOCKED " + a.title + ": " + why); Speak("Can't build " + a.title + ": " + why, true); return; } }
        if (menuLoading || menuRefreshing) StopJobs();
        ++menuGen; menuOpen = false;
        ScanItem pt = menuItem;
        if (a.kind == 4) { CaptureWithNearest(pt); return; }
        int d = 0; std::string bp = NearestSquad(pt.x, pt.z, true, true, &d);
        if (bp.empty()) { Speak("No builder to build here", true); return; }
        selQuietUntil = GetTickCount() + 15000;   // the mod is selecting and pressing for you; it says what happened
        if (a.kind == 3) {
            PointBuild b; b.menu = a.menuName; b.title = a.title; b.cost = a.cost;
            Speak(KindName(bp) + ", " + a.title, true);
            Later(150, [bp, b, pt] { BuildOnPoint(bp, b, pt); });
        } else {
            Speak("Reading what " + KindName(bp) + " can build on points", true);
            std::string unit = menuUnitName;   // reopen the same menu: the unit's, or the point's
            Later(150, [bp, pt, unit] {
                LearnPointBuilds(bp, [pt, unit] {
                    RestoreSelection(); selQuietUntil = GetTickCount() + 800; MoveToCenter();
                    Later(400, [pt, unit] { menuNote = "Learned. "; if (unit.empty()) PointMenu(pt); else UnitMenu(unit); });
                });
            });
        }
        return;
    }
    // The game's panel is no longer the one this menu was read from (the game answered an earlier press late, or
    // the unit's commands changed): pressing a slot now would press something else. Read it again instead.
    if (!menuLoading && !menuRefreshing && (a.kind == 0 || a.kind == 2) && !menuShape.empty() && PanelShape(0, false) != menuShape) {
        Log("MENU stale: the panel changed, reading it again");
        std::string def = !menuActs.empty() && menuActs[0].kind == 1 ? menuActs[0].label : "";
        menuNote = "Menu changed. ";
        // A menu that starts with a point's options is made again whole; any other is named after the selection
        // (whatever the game shows now belongs to it), not "Build Buildings".
        if (menuUnitStart >= 0) { if (menuUnitName.empty()) PointMenu(menuItem); else UnitMenu(menuUnitName); }
        else StartMenu(menuTarget || lastSelName.empty() ? menuTitle : lastSelName, menuTarget, menuItem, def);
        return;
    }
    {   // Locked, too dear or no room in the cap: say why instead of pressing (the game would refuse it).
        std::string why = BlockReason(a, CurrentHave());
        std::string name = a.label.substr(0, a.label.find(','));
        if (!why.empty()) { Log("BLOCKED " + name + ": " + why); Speak("Can't use " + name + ": " + why, true); return; }
        if (a.disabled) { Speak(name + " is unavailable", true); return; }
    }
    if (menuLoading || menuRefreshing) { StopJobs(); ++menuGen; }   // no need to read the rest: this is the one
    std::string label = a.kind == 2 ? a.label : a.label.substr(0, a.label.find(','));
    bool target = menuTarget; ScanItem t = menuItem;
    if (a.kind == 1) { menuOpen = false; ClickTarget(t, true, a.label.substr(0, a.label.find(','))); return; }   // the game's right click
    if (target) {   // before pressing anything: is the target still there to be seen?
        int f = FocusOn(t);
        if (f == 0 || (t.owner == "e" && f != 1 && !IsPointItem(t.kind))) { menuOpen = false; Speak(t.kind + " is not visible any more", true); return; }
    }
    // Press the slot, then look at the panel:
    // - only one command slot left (the game's Back): it waits for a place or a target (building placement,
    //   move, attack, an ability). In an orders menu that is the target; otherwise pick one with the scanner.
    // - the commands changed (Build Buildings, another page): a sub-menu, read like any menu.
    // - otherwise (production, research, stop) it is done; the menu stays.
    std::string before = PanelShape(0), beforeQueue = PanelShape(2);
    Speak(label, true);
    Later(0, [a] { MoveToUi(a.a); }); ClickSteps(false);
    // The game answers a press a frame or several later; on a busy campaign map that can take a few hundred
    // milliseconds. So the panel is watched until it changes and then holds still (a new set of slots is laid
    // out over more than one frame), or until a second has passed with no change (stop, a stance ...).
    auto decide = [label, before, target, t] {
        auto now = PanelSlots(); std::vector<Slot> cmds; for (auto& s : now) if (s.group == 0) cmds.push_back(s);
        std::string after = PanelShape(0);
        auto waiting = [label, target, t] {
            menuOpen = false;
            Log("WAITING for a target after " + label);
            if (target) { ClickTarget(t, false, label); return; }
            awaitTarget = true; awaitUntil = GetTickCount() + 30000; MoveToCenter();
            // A building (the game starts checking its ghost once the mouse is on the ground): Ctrl+Down picks a
            // clear spot in your base.
            Later(120, [label] {
                bool building = placeBp && GetTickCount() - placeSeenAt < 400;
                Speak(label + (building ? ". Control Down for a clear spot, then Enter to place" : ". Pick a place with the scanner and press Enter, or Escape to cancel"), true);
            });
        };
        if (cmds.size() == 1 && after != before) {
            // One slot: is it Back? A quick look at its help says.
            Slot only = cmds[0];
            helpRoot = FindVisibleWidget("grpAllHelpText");
            Later(0, [only] { MoveToUi(only.a); });
            Later(kHoverMs, [only, waiting, label, target, t] {
                std::string title = ReadHelp().title;
                if (title == "Back" || title == "Cancel") { waiting(); return; }
                StartMenu(label == "Back" ? (lastSelName.empty() ? std::string("Menu") : lastSelName) : label, target, t, "Default order");
            });
            return;
        }
        if (after != before) {
            // How much changed: a research that went away is not a sub-menu; a new set of commands is.
            int same = 0, total = 0; size_t p = 0;
            while ((p = before.find(';', p)) != std::string::npos) { total++; p++; }
            for (auto& s : cmds) if (before.find(Fmt("%p", s.w)) != std::string::npos && WidgetName(s.w) != "CommandIcon12") same++;
            Log(Fmt("PANEL after %s: %d of %d slots, %d stayed", label.c_str(), (int)cmds.size(), total, same));
            // Back from a sub-menu is named after the selection again.
            std::string sub = label == "Back" ? (lastSelName.empty() ? std::string("Menu") : lastSelName) : label;
            if (same * 2 < (int)cmds.size() || std::abs((int)cmds.size() - total) >= 3 || target) { StartMenu(sub, target, t, "Default order"); return; }
        }
        if (target) { menuOpen = false; MoveToCenter(); return; }   // an order with no target, given: done
        MoveToCenter();
        // The menu stays. Re-read it quietly if the panel changed (a research gone, the queue grew).
        if (after != before || PanelShape(2) != "") {
            int gen = ++menuGen; auto fresh = std::make_shared<std::vector<Action>>();
            menuRefreshing = true;
            ReadPanel([fresh](const Action& x) { fresh->push_back(x); }, [gen, fresh] {
                menuRefreshing = false;
                if (gen != menuGen || !menuOpen) return;
                MoveToCenter();
                std::string keep = menuIdx >= 0 && menuIdx < (int)menuActs.size() ? menuActs[menuIdx].label.substr(0, menuActs[menuIdx].label.find(',')) : "";
                // A point's options and the default order stay at the top; the panel's slots are new.
                std::vector<Action> top; for (auto& x : menuActs) if (x.kind == 1 || x.kind >= 3) top.push_back(x);
                top.insert(top.end(), fresh->begin(), fresh->end());
                menuActs = top; menuIdx = 0; menuShape = PanelShape(0, false);
                for (int i = 0; i < (int)menuActs.size(); i++) if (menuActs[i].label.rfind(keep, 0) == 0) { menuIdx = i; break; }
                if (menuActs.empty()) menuOpen = false;
            });
        }
    };
    struct Watch { DWORD start = 0; std::string seen; int still = 0; };
    auto w = std::make_shared<Watch>();
    auto watch = std::make_shared<std::function<void()>>();
    std::weak_ptr<std::function<void()>> weak = watch;
    *watch = [w, weak, before, beforeQueue, decide, label] {
        DWORD now = GetTickCount(); if (!w->start) w->start = now;
        DWORD waited = now - w->start;
        std::string shape = PanelShape(0);
        bool changed = shape != before, queued = PanelShape(2) != beforeQueue;
        auto again = [weak] { if (auto self = weak.lock()) Later(30, [self] { (*self)(); }); };
        if (changed) {   // wait until it holds still for a few looks
            if (shape != w->seen) { w->seen = shape; w->still = 0; }
            if (++w->still < 3 && waited < 1500) { again(); return; }
        } else if (!queued && waited < 1000) { again(); return; }
        Log(Fmt("PRESSED %s: the game answered after %d ms%s", label.c_str(), (int)waited, changed ? "" : queued ? " (queue)" : " (no change)"));
        decide();
    };
    Later(40, [watch] { (*watch)(); });
}
// The selection's own actions (after you selected with 1-0, [, Ctrl+F3 or the game's cycle keys).
static void SelectionMenu() {
    std::string title = "Selection";
    if (!lastSelName.empty()) title = lastSelName;
    UnitMenu(title);   // squads on a strategic point: the point's options come first
}
// Selects a scanner result of yours the way mission scripts do (W40k_SelectSGroup / W40k_SelectEGroup); a
// click on a spread-out squad can miss it.
static bool SelectScanItem(const ScanItem& it) {
    bool ok = false;
    Scar(Fmt("local o = __dowa_ents[%d] if __dowa_kind[%d] == 's' then "
             "local g if SGroup_Exists('__dowa_pick') then g = SGroup_FromName('__dowa_pick') else g = SGroup_Create('__dowa_pick') end "
             "SGroup_Clear(g) SGroup_Add(g, o) W40k_SelectSGroup(g) else "
             "local g if EGroup_Exists('__dowa_pick') then g = EGroup_FromName('__dowa_pick') else g = EGroup_Create('__dowa_pick') end "
             "EGroup_Clear(g) EGroup_Add(g, o) W40k_SelectEGroup(g) end", it.ent, it.ent), &ok);
    return ok;
}
// Ctrl+1 to Ctrl+0 right after picking your unit or building in the scanner: it is selected first, so the
// group the game makes is that one.
static bool ScannerPickForGroup() {
    if (enterContext != 1 || scanIndex < 0 || scanIndex >= (int)scanItems.size()) return false;
    const ScanItem& it = scanItems[scanIndex];
    if (it.owner != "m" || (scanCat != 1 && scanCat != 2)) return false;
    if (!SelectScanItem(it)) return false;
    selQuietUntil = GetTickCount() + 600;   // "Group 2 set: ..." says it
    return true;
}
// The selection changed by other means (a click, a group key): a menu of the old selection's actions would act
// on the new one, so it closes.
static void SelectionChanged() {
    if (!menuOpen || JobsBusy()) return;
    ++menuGen; menuOpen = false; Log("MENU closed: the selection changed");
}
// Enter on the scanner's result.
static bool SmartEnter() {
    if (scanIndex < 0 || scanIndex >= (int)scanItems.size()) return false;
    ScanItem it = scanItems[scanIndex];
    if (awaitTarget && GetTickCount() < awaitUntil) {
        // The pressed slot wants a place or a target: click there.
        int f = FocusOn(it);
        if (f == 0 || (it.owner == "e" && f != 1 && !IsPointItem(it.kind))) { Speak(it.kind + " is not visible any more", true); return true; }
        awaitTarget = false;
        Later(20, [] { MoveToCenter(); }); ClickSteps(false);
        Later(30, [it] { Log("PLACED on " + it.kind); Speak("On " + it.kind, true); });
        return true;
    }
    awaitTarget = false;
    bool own = it.owner == "m" && (scanCat == 1 || scanCat == 2);
    if (own) {
        // Your unit or building: select it, then read its actions.
        if (!FocusOn(it)) { Speak("Could not find " + it.kind, true); return true; }
        if (!SelectScanItem(it)) { Later(20, [] { MoveToCenter(); }); ClickSteps(false); }   // the script could not: click it
        selQuietUntil = GetTickCount() + 600;   // the menu says what it is; no separate "selected" message
        // The panel shows the new selection a frame or two later.
        // A unit standing on a strategic point gets the point's options first.
        bool unit = scanCat == 2;
        Later(60, [it, unit] { if (unit) UnitMenu(KindName(it.bp)); else StartMenu(KindName(it.bp), false, it, ""); });
        return true;
    }
    // A strategic point, relic or critical location: its own options first, then your selection's.
    if (scanCat == 0) { PointMenu(it); return true; }
    // Anything else is a target for what you have selected.
    if (SelectionEmpty()) { Speak("Nothing selected. Select your units first, then press Enter on a target", true); return true; }
    int f = FocusOn(it);
    if (f == 0 || (it.owner == "e" && f != 1)) { Speak(it.kind + " is not visible any more", true); return true; }
    std::string d = it.owner == "e" ? "Attack, the default order" : (scanCat == 0 && it.owner != "m" && it.owner != "a") ? "Capture or move, the default order" : "Move here, the default order";
    StartMenu("Orders for " + it.kind, true, it, d);
    return true;
}
// Development: pick the scanner result or menu entry whose text contains the given text.
static bool PickByText(bool scan, const std::string& text) {
    std::string want = text; for (auto& c : want) c = (char)tolower((unsigned char)c);
    auto has = [&](std::string s) { for (auto& c : s) c = (char)tolower((unsigned char)c); return s.find(want) != std::string::npos; };
    if (!scan && listOpen) {   // an open list (a combo box's choices)
        auto rows = ListRows(listOpen);
        for (int i = 0; i < (int)rows.size(); i++) if (has(rows[i].second)) { listRow = i; Speak(rows[i].second, true); return true; }
        return false;
    }
    if (scan) { for (int i = 0; i < (int)scanItems.size(); i++) if (has(scanItems[i].kind)) { scanIndex = i; enterContext = 1; Speak(DescribeScan(scanItems[i], i, (int)scanItems.size()), true); return true; } return false; }
    for (int i = 0; i < (int)menuActs.size(); i++) if (has(menuActs[i].label)) { menuIdx = i; Speak(DescribeAction(i), true); return true; }
    return false;
}
static bool MenuKey(WPARAM vk) {
    if (!menuOpen) return false;
    if (vk != VK_DOWN) menuWantNext = false;
    int n = (int)menuActs.size();
    if (n == 0) { if (vk == VK_ESCAPE) { StopJobs(); menuOpen = false; MoveToCenter(); Speak("Closed", true); return true; } if (vk == VK_UP || vk == VK_DOWN || vk == VK_RETURN) { Speak("Reading", true); return true; } return false; }
    switch (vk) {
    case VK_UP: menuIdx = (menuIdx - 1 + n) % n; Speak(DescribeAction(menuIdx), true); return true;
    case VK_DOWN:
        // The rest is still being read: the next entry is said as soon as it is read.
        if (menuLoading && menuIdx == n - 1) { menuWantNext = true; return true; }
        menuIdx = (menuIdx + 1) % n; Speak(DescribeAction(menuIdx), true); return true;
    case VK_HOME: menuIdx = 0; Speak(DescribeAction(menuIdx), true); return true;
    case VK_END: menuIdx = n - 1; Speak(DescribeAction(menuIdx), true); return true;
    case VK_RETURN: case VK_SPACE:
        if (JobsBusy() && !menuLoading && !menuRefreshing) { Speak("One moment", true); return true; }   // the last order is still being given
        ExecuteAction(); return true;
    case VK_ESCAPE: StopJobs(); ++menuGen; menuOpen = false; MoveToCenter(); Speak("Closed", true); return true;
    case VK_F1: Speak(menuActs[menuIdx].desc.empty() ? "No description" : menuActs[menuIdx].desc, true); return true;
    case VK_F3: Speak(menuTitle + ". " + DescribeAction(menuIdx), true); return true;
    }
    // Page keys go back to the scanner and close the menu.
    if (vk == VK_PRIOR || vk == VK_NEXT) { StopJobs(); ++menuGen; menuOpen = false; MoveToCenter(); }
    return false;
}

// ---------- building placement: clear spots (Ctrl+Up / Ctrl+Down while placing a building) ----------
// While a building waits to be placed, the game asks every frame whether the spot under the mouse is good: the
// taskbar's placement mode (class ModTB::BindingBuildStructureButton::Modal, method 3 of its vtable) calls the
// mod DLL's placement check with the world, the building's blueprint, your player and the spot. The mod puts
// itself in that vtable slot, so it learns which building you are placing, and asks the same check about spots
// around your buildings: the spots offered are the ones the game itself would take (green ghost), for every
// race. The game keeps this in its mod DLL (W40kMod, WXPMod, DXP2Mod or DXP3Mod, by campaign); all four have
// the same code, which the mod checks byte by byte before it touches anything. If anything differs, the keys
// say "not available".
struct PlaceMod {
    const char* dll; HMODULE mod = nullptr; bool tried = false;
    void** slot = nullptr; void* orig = nullptr; void* check = nullptr; void** world = nullptr; const float* defaultMatrix = nullptr;
};
static PlaceMod placeMods[4] = { { "DXP3Mod.dll" }, { "DXP2Mod.dll" }, { "WXPMod.dll" }, { "W40kMod.dll" } };
static int placeModIdx = -1;               // the module whose placement mode reported last
static void* placePlayer;
static bool placeOkHere;                   // whether the ghost's spot was good then
static DWORD placeClickCheckAt;            // [ was pressed while placing: see whether the building went down
static bool placeSpotChosen;               // Ctrl+Up / Down chose a spot in this placement: Enter places it there
static void PlaceSeen(int idx, void* self, const unsigned char* out) {
    __try {
        if (GetTickCount() - placeSeenAt > 1000) placeSpotChosen = false;   // a new placement
        placeBp = *(void**)((char*)self + 0x10); placePlayer = *(void**)((char*)self + 8);
        placeOkHere = out && out[0] != 0; placeModIdx = idx; placeSeenAt = GetTickCount();
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
template <int N> static void* PlaceValidateHook(void* self, unsigned char* out, const float* pos) {
    void* r = ((void* (*)(void*, unsigned char*, const float*))placeMods[N].orig)(self, out, pos);
    PlaceSeen(N, self, out);
    return r;
}
static void* const placeHooks[4] = { (void*)&PlaceValidateHook<0>, (void*)&PlaceValidateHook<1>, (void*)&PlaceValidateHook<2>, (void*)&PlaceValidateHook<3> };
static const unsigned char* FindIn(const unsigned char* from, const unsigned char* end, const void* pat, size_t n, size_t align) {
    for (const unsigned char* p = from; p + n <= end; p += align) if (memcmp(p, pat, n) == 0) return p;
    return nullptr;
}
// Finds the placement method and the check in a mod DLL and takes the vtable slot. 0 done; otherwise why not.
static int HookPlaceModRaw(PlaceMod& m, int idx) {
    __try {
        const unsigned char* base = (const unsigned char*)m.mod;
        auto nt = (const IMAGE_NT_HEADERS*)(base + ((const IMAGE_DOS_HEADER*)base)->e_lfanew);
        const unsigned char* end = base + nt->OptionalHeader.SizeOfImage;
        static const char name[] = ".?AVModal@BindingBuildStructureButton@ModTB@@";
        const unsigned char* s = FindIn(base, end, name, sizeof name, 1);   // with its terminating zero
        if (!s) return 1;
        DWORD td = (DWORD)(s - 0x10 - base);
        const unsigned char* col = nullptr;
        for (const unsigned char* p = FindIn(base, end, &td, 4, 4); p; p = FindIn(p + 4, end, &td, 4, 4))
            if (p - 12 >= base && *(const DWORD*)(p - 12) == 1) { col = p - 12; break; }
        if (!col) return 2;
        unsigned long long colVa = (unsigned long long)col;
        const unsigned char* ref = FindIn(base, end, &colVa, 8, 8);
        if (!ref) return 3;
        void** vt = (void**)(ref + 8);
        const unsigned char* f = (const unsigned char*)vt[3];
        if (f < base || f + 0x90 > end) return 4;
        // The method as it is in all four DLLs: call DefaultMatrix; mov r8,[rbx+8]; mov rdx,[rbx+10h];
        // mov rcx,[rip+world]; ...; call PlacementCheck.
        static const unsigned char r8p[] = { 0x4C, 0x8B, 0x43, 0x08 }, rdxp[] = { 0x48, 0x8B, 0x53, 0x10 }, rcxp[] = { 0x48, 0x8B, 0x0D };
        if (f[0x26] != 0xE8 || memcmp(f + 0x60, r8p, 4) || memcmp(f + 0x64, rdxp, 4) || memcmp(f + 0x68, rcxp, 3) || f[0x81] != 0xE8) return 5;
        const unsigned char* dm = f + 0x26 + 5 + *(const int*)(f + 0x27);
        if (dm < base || dm + 8 > end || dm[0] != 0x48 || dm[1] != 0x8D || dm[2] != 0x05 || dm[7] != 0xC3) return 6;
        const unsigned char* check = f + 0x81 + 5 + *(const int*)(f + 0x82);
        if (check < base || check >= end) return 7;
        m.defaultMatrix = (const float*)(dm + 7 + *(const int*)(dm + 3));
        m.world = (void**)(f + 0x68 + 7 + *(const int*)(f + 0x6B));
        m.check = (void*)check;
        m.orig = vt[3];
        DWORD old;
        if (!VirtualProtect(&vt[3], sizeof(void*), PAGE_READWRITE, &old)) return 8;
        vt[3] = placeHooks[idx];
        VirtualProtect(&vt[3], sizeof(void*), old, &old);
        m.slot = &vt[3];
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 9; }
}
static bool HookPlaceMod(PlaceMod& m, int idx) {
    static const char* why[] = { "", "placement mode class not found", "class locator not found", "vtable not found", "method out of the module",
                                 "the placement method is not the expected code", "default matrix not as expected", "check out of the module",
                                 "cannot write the vtable", "fault while looking" };
    int r = HookPlaceModRaw(m, idx);
    if (r) { Log(Fmt("PLACE %s: %s; clear spots are off", m.dll, why[r])); return false; }
    Log(Fmt("PLACE %s: hooked (check at +%llX)", m.dll, (unsigned long long)((const char*)m.check - (const char*)m.mod)));
    return true;
}
static void InstallPlaceHooks() {
    static DWORD nextTry;
    if (GetTickCount() < nextTry) return;
    nextTry = GetTickCount() + 3000;
    for (int i = 0; i < 4; i++) {
        PlaceMod& m = placeMods[i];
        HMODULE h = GetModuleHandleA(m.dll);
        if (!h || (m.tried && m.mod == h)) continue;
        m.mod = h; m.tried = true; m.slot = nullptr;
        HookPlaceMod(m, i);
    }
}
// Placing a building right now: the game checked its ghost a moment ago.
static bool PlacingNow() { return placeModIdx >= 0 && placeBp && GetTickCount() - placeSeenAt < 400; }
// The game's own placement check for the building being placed at a spot: 0 means it can go there. The spot is
// moved the way the game snaps it. -1: the check could not be made.
static int PlaceCheck(float& x, float& y, float& z) {
    if (placeModIdx < 0 || !placeBp) return -1;
    PlaceMod& m = placeMods[placeModIdx];
    if (!m.check || !m.world) return -1;
    float mx[12];
    int r = -1;
    __try {
        memcpy(mx, m.defaultMatrix, sizeof mx);
        mx[9] = x; mx[10] = y; mx[11] = z;
        r = ((int (*)(void*, void*, void*, float*, unsigned char, unsigned char, int))m.check)(*m.world, placeBp, placePlayer, mx, 1, 0, 0);
        x = mx[9]; y = mx[10]; z = mx[11];
    } __except (EXCEPTION_EXECUTE_HANDLER) { r = -1; }
    return r;
}
// The clear spots: rings around each of your buildings (your bases), nearest ring first, each one checked by
// the game; spots too close to one already taken are left out. Ordered by distance from your main base.
struct Spot { float x, y, z, dist; };
static std::vector<Spot> spots; static int spotIdx = -1; static void* spotsBp; static DWORD spotsAt;
static float spotBaseX, spotBaseZ;
static bool BuildSpots() {
    bool ok = false;
    auto lines = Scar(
        "local me = Misc_GetLocalPlayerID() local mePl "
        "for i = 0, World_GetPlayerCount() - 1 do local p = World_GetPlayerAt(i) if Player_GetID(p) == me then mePl = p end end "
        "if not mePl then return end local g = Player_GetEntities(mePl) "
        "for j = 1, EGroup_CountSpawned(g) do local e = EGroup_GetSpawnedEntityAt(g, j) if Entity_IsBuilding(e) then "
        "local p = Entity_GetPosition(e) local hq = 0 if string.find(string.lower(Entity_GetBlueprintName(e)), 'hq') then hq = 1 end "
        "DOWA_Out((p.x or p[1]) .. '|' .. (p.y or p[2]) .. '|' .. (p.z or p[3]) .. '|' .. hq) end end", &ok);
    spots.clear(); spotIdx = -1;
    if (!ok || lines.empty()) return false;
    struct C { float x, y, z; bool hq; };
    std::vector<C> centers;
    for (auto& l : lines) { auto f = SplitBar(l); if (f.size() == 4) centers.push_back({ (float)atof(f[0].c_str()), (float)atof(f[1].c_str()), (float)atof(f[2].c_str()), f[3] == "1" }); }
    if (centers.empty()) return false;
    spotBaseX = centers[0].x; spotBaseZ = centers[0].z;
    for (auto& c : centers) if (c.hq) { spotBaseX = c.x; spotBaseZ = c.z; break; }
    const float spacing = 9.0f;
    std::set<long long> tried;
    int checks = 0;
    for (float r = 8.0f; r <= 64.0f && spots.size() < 40; r += 5.0f) {
        int n = std::max(8, (int)(6.2832f * r / 6.0f));
        for (auto& c : centers) for (int k = 0; k < n; k++) {
            float a = 6.2832f * k / n, x = c.x + r * cosf(a), z = c.z + r * sinf(a), y = c.y;
            long long cell = ((long long)(int)floorf(x / 3.0f) << 32) ^ (unsigned)(int)floorf(z / 3.0f);
            if (!tried.insert(cell).second) continue;
            checks++;
            if (PlaceCheck(x, y, z) != 0) continue;
            bool tooClose = false; for (auto& s : spots) if ((s.x - x) * (s.x - x) + (s.z - z) * (s.z - z) < spacing * spacing) { tooClose = true; break; }
            if (tooClose) continue;
            spots.push_back({ x, y, z, sqrtf((x - spotBaseX) * (x - spotBaseX) + (z - spotBaseZ) * (z - spotBaseZ)) });
        }
    }
    std::stable_sort(spots.begin(), spots.end(), [](const Spot& a, const Spot& b) { return a.dist < b.dist; });
    spotsBp = placeBp; spotsAt = GetTickCount();
    Log(Fmt("SPOTS %d clear of %d checked around %d buildings", (int)spots.size(), checks, (int)centers.size()));
    return true;
}
// Ctrl+Down / Ctrl+Up while placing: the next / previous clear spot. The camera goes there and the mouse to the
// middle of the screen, so the ghost stands on it; [ places it.
static void SpotKey(bool next) {
    if (spots.empty() || spotsBp != placeBp || GetTickCount() - spotsAt > 15000) {
        int keep = spotsBp == placeBp ? spotIdx : -1;
        if (!BuildSpots()) { Speak("Clear spots unavailable", true); return; }
        spotIdx = keep < (int)spots.size() ? keep : -1;
    }
    int n = (int)spots.size();
    if (!n) { Speak("No clear spots near your bases", true); return; }
    // The next one that is still clear (a unit may stand there now).
    for (int tries = 0; tries < n; tries++) {
        spotIdx = spotIdx < 0 ? (next ? 0 : n - 1) : (spotIdx + (next ? 1 : -1) + n) % n;
        Spot& s = spots[spotIdx];
        float x = s.x, y = s.y, z = s.z;
        if (PlaceCheck(x, y, z) != 0) continue;
        bool ok = false; Scar(Fmt("Camera_FocusOnTargetPos(World_Pos(%.2f, %.2f, %.2f), 0)", x, y, z), &ok);
        RECT cr{}; GetClientRect(gameWnd, &cr); POINT pt{ cr.right / 2, cr.bottom / 2 }; ClientToScreen(gameWnd, &pt); SetCursorPos(pt.x, pt.y);
        float dx = x - spotBaseX, dz = z - spotBaseZ;
        std::string where = Compass(dx, dz);
        Log(Fmt("SPOT %d of %d at %.1f,%.1f", spotIdx + 1, n, x, z));
        placeSpotChosen = true;
        Speak(Fmt("Spot %d of %d, ", spotIdx + 1, n) + (where == "at your base" ? where : Fmt("%d ", (int)(sqrtf(dx * dx + dz * dz) + 0.5f)) + where), true);
        return;
    }
    Speak("No clear spots near your bases now", true);
}
// After [ while placing: the game stops checking the ghost once the building is down.
static void PlaceTick() {
    InstallPlaceHooks();
    if (placeClickCheckAt && GetTickCount() >= placeClickCheckAt) {
        placeClickCheckAt = 0;
        if (GetTickCount() - placeSeenAt > 150) { awaitTarget = false; spots.clear(); spotIdx = -1; placeSpotChosen = false; Log("PLACED on the chosen spot"); Speak("Placed", true); }
        else Speak(placeOkHere ? "Not placed" : "Can't place it here", true);
    }
}

// ---------- settings menu (Ctrl+F1, anywhere) ----------
// Up / Down pick a setting, Left / Right change it at once, Enter lists its choices (Up / Down, Enter sets it,
// Escape leaves it as it was), Escape or Ctrl+F1 closes. A speed or volume is heard at that speed or volume.
// Ctrl+F1 is free in the classic and modern key sets (the grid key set uses it for Unload).
static bool settingsOpen, settingsChoosing;
static int settingsRow, settingsChoice, settingsBefore;
static const int kSettingCount = 3;
static const char* SettingName(int row) { return row == 0 ? "Speech speed" : row == 1 ? "Speech volume" : "Descriptions in menus"; }
static volatile int& SettingValue(int row) { return row == 0 ? setRate : row == 1 ? setVolume : setDescriptions; }
static std::vector<int> SettingChoices(int row) {
    std::vector<int> v;
    if (row == 0) for (int i = 50; i <= 300; i += 10) v.push_back(i);
    else if (row == 1) for (int i = 10; i <= 100; i += 10) v.push_back(i);
    else v = { 0, 1, 2 };
    return v;
}
static std::string SettingText(int row, int v) {
    if (row == 2) return v == 0 ? "full" : v == 1 ? "short, the first sentence" : "off";
    return Fmt("%d percent", v) + (v == 100 ? std::string(", as NVDA") : std::string());
}
static int ChoiceIndex(int row, int v) { auto c = SettingChoices(row); for (int i = 0; i < (int)c.size(); i++) if (c[i] == v) return i; return 0; }
static std::string SettingLine(int row) { return std::string(SettingName(row)) + ", " + SettingText(row, SettingValue(row)) + Fmt(", %d of %d", row + 1, kSettingCount); }
static bool SettingsKey(WPARAM vk, bool ctrl) {
    if (vk == VK_F1 && ctrl) {
        if (settingsOpen) {
            if (settingsChoosing) SettingValue(settingsRow) = settingsBefore;
            settingsOpen = settingsChoosing = false; SaveSettings(); Speak("Settings closed", true); return true;
        }
        settingsOpen = true; settingsChoosing = false; Log("SETTINGS opened");
        Speak("Settings. " + SettingLine(settingsRow), true); return true;
    }
    if (!settingsOpen) return false;
    if (settingsChoosing) {
        auto c = SettingChoices(settingsRow); int n = (int)c.size();
        switch (vk) {
        case VK_UP: case VK_DOWN: case VK_HOME: case VK_END:
            settingsChoice = vk == VK_HOME ? 0 : vk == VK_END ? n - 1 : (settingsChoice + (vk == VK_DOWN ? 1 : -1) + n) % n;
            if (settingsRow != 2) SettingValue(settingsRow) = c[settingsChoice];   // heard at that speed or volume
            Speak(SettingText(settingsRow, c[settingsChoice]) + Fmt(", %d of %d", settingsChoice + 1, n) + (c[settingsChoice] == settingsBefore ? ", current" : ""), true);
            return true;
        case VK_RETURN: case VK_SPACE:
            SettingValue(settingsRow) = c[settingsChoice]; settingsChoosing = false; SaveSettings();
            Log(Fmt("SETTINGS %s = %d", SettingName(settingsRow), c[settingsChoice]));
            Speak(SettingLine(settingsRow), true); return true;
        case VK_ESCAPE:
            SettingValue(settingsRow) = settingsBefore; settingsChoosing = false;
            Speak("Unchanged. " + SettingLine(settingsRow), true); return true;
        }
        return vk == VK_LEFT || vk == VK_RIGHT || vk == VK_TAB;
    }
    switch (vk) {
    case VK_UP: case VK_DOWN: case VK_HOME: case VK_END:
        settingsRow = vk == VK_HOME ? 0 : vk == VK_END ? kSettingCount - 1 : (settingsRow + (vk == VK_DOWN ? 1 : -1) + kSettingCount) % kSettingCount;
        Speak(SettingLine(settingsRow), true); return true;
    case VK_LEFT: case VK_RIGHT: {
        auto c = SettingChoices(settingsRow); int i = ChoiceIndex(settingsRow, SettingValue(settingsRow));
        i = std::max(0, std::min((int)c.size() - 1, i + (vk == VK_RIGHT ? 1 : -1)));
        SettingValue(settingsRow) = c[i]; SaveSettings();
        Log(Fmt("SETTINGS %s = %d", SettingName(settingsRow), c[i]));
        Speak(SettingText(settingsRow, c[i]), true); return true;
    }
    case VK_RETURN: case VK_SPACE: {
        auto c = SettingChoices(settingsRow);
        settingsChoosing = true; settingsBefore = SettingValue(settingsRow); settingsChoice = ChoiceIndex(settingsRow, settingsBefore);
        Speak(std::string(SettingName(settingsRow)) + Fmt(", %d choices. ", (int)c.size()) + SettingText(settingsRow, settingsBefore) +
              Fmt(", %d of %d, current", settingsChoice + 1, (int)c.size()), true);
        return true;
    }
    case VK_ESCAPE:
        settingsOpen = false; SaveSettings(); Speak("Settings closed", true); return true;
    }
    return false;   // other keys go on to the game
}

static bool OnKey(WPARAM vk) {
    bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0, alt = GetKeyState(VK_MENU) < 0;
    if (vk == VK_F12 && ctrl) { DumpAll("Ctrl+F12"); Speak("Screen written to the log"); return true; }
    if (!alt && SettingsKey(vk, ctrl)) return true;
    // [ left click, ] right click, where the mouse is (not while typing in an edit box).
    if ((vk == VK_OEM_4 || vk == VK_OEM_6) && !ctrl && !alt && !shift && clickStage < 0 &&
        !(cur.screen && focus >= 0 && focus < (int)cur.items.size() && cur.items[focus].role == "edit")) {
        clickHere = true; clickRight = vk == VK_OEM_6; clickStage = 0;
        bool placing = !clickRight && PlacingNow();
        Log(clickRight ? "RIGHT CLICK" : placing ? "LEFT CLICK placing a building" : "LEFT CLICK");
        if (placing) { placeClickCheckAt = GetTickCount() + 300; return true; }   // placing a building: say whether it went down
        if (!clickRight) { SelectionChanged(); selForce = true; selCheckAt = GetTickCount() + 150; enterContext = 2; }   // say the selection even if it is the same one
        return true;
    }
    if (!cur.screen && !movieShowing && !alt && InMatch()) {
        if (vk == VK_F2 && ctrl && !shift) { std::string r = ResourcesText(); Log("RESOURCES " + r); Speak(r, true); return true; }
        if (vk == VK_F4 && ctrl && !shift) { std::string r = CapsText(); Log("CAPS " + r); Speak(r, true); return true; }
        if (vk == VK_F3 && ctrl && !shift) { SelectArmy(); enterContext = 2; return true; }
        // Placing a building: Ctrl+Down / Ctrl+Up go through the clear spots in your bases.
        if ((vk == VK_DOWN || vk == VK_UP) && ctrl && !shift && placeBp && (PlacingNow() || (awaitTarget && GetTickCount() < awaitUntil))) {
            if (JobsBusy()) { Speak("One moment", true); return true; }
            SpotKey(vk == VK_DOWN); return true;
        }
        // Enter after Ctrl+Up / Down: place it on that spot (the mouse is on it), as [ does.
        if (vk == VK_RETURN && !ctrl && !shift && placeSpotChosen && PlacingNow() && clickStage < 0 && !JobsBusy()) {
            clickHere = true; clickRight = false; clickStage = 0; placeClickCheckAt = GetTickCount() + 300;
            Log("LEFT CLICK placing a building (Enter on the chosen spot)");
            return true;
        }
        // A menu reads while you move in it; Enter in it while it reads stops the reading and uses that entry.
        if (MenuKey(vk)) return true;
        // Otherwise, while the mod is pointing at the panel or giving an order, the scanner keys wait.
        if (JobsBusy()) {
            if (vk == VK_ESCAPE) { StopJobs(); ++menuGen; menuOpen = false; selQuietUntil = 0; MoveToCenter(); Speak("Stopped", true); return true; }
            if (vk == VK_RETURN || vk == VK_PRIOR || vk == VK_NEXT || vk == VK_END) { Speak("One moment", true); return true; }
        }
        // Selecting with the game's own keys: the group keys 1 to 0, and its cycle keys (Comma military, Period
        // builders, Home HQ in the classic keys). Enter then works on what they selected. The key goes on to the game.
        if (!ctrl && ((vk >= '0' && vk <= '9') || vk == VK_OEM_COMMA || vk == VK_OEM_PERIOD || vk == VK_HOME || vk == VK_TAB)) enterContext = 2;
        // The group keys: Ctrl+number puts the selection in that group, the number alone selects it. Both go on
        // to the game; the mod says what happened.
        if (vk >= '0' && vk <= '9' && !shift) {
            int group = (int)(vk - '0');
            if (ctrl) { ScannerPickForGroup(); GroupAssigned(group); enterContext = 2; } else GroupRecalled(group);
        }
        if (vk == VK_RETURN && !ctrl && !shift) {
            if (awaitTarget && GetTickCount() < awaitUntil && SmartEnter()) return true;   // placing what was pressed
            if (enterContext == 2 && !SelectionEmpty()) { SelectionMenu(); return true; }
            if (SmartEnter()) return true;
            if (!SelectionEmpty() && enterContext != 1) { SelectionMenu(); return true; }
        }
        if (vk == VK_ESCAPE && (awaitTarget || PlacingNow())) {   // also a placement started with the game's own keys
            // The game's Escape opens its pause menu, even while it waits for a place: cancel with the panel's
            // own Back (the one command slot shown then) instead.
            awaitTarget = false; placeSpotChosen = false;
            std::vector<Slot> cmds; for (auto& s : PanelSlots()) if (s.group == 0) cmds.push_back(s);
            if (cmds.size() == 1) { Rect r = cmds[0].a; Later(0, [r] { MoveToUi(r); }); ClickSteps(false); Later(30, [] { MoveToCenter(); }); }
            Log(Fmt("CANCEL target (%d slots)", (int)cmds.size()));
            Speak("Cancelled", true); return true;
        }
    }
    if (!cur.screen && !movieShowing && !alt && ScannerKey(vk, ctrl)) { enterContext = 1; return true; }
    if (!cur.screen || cur.items.empty() || alt) return false;
    // An Escape meant for the intro movies that lands just after the main menu came up would open its "quit?"
    // box: the first second and a half of the main menu ignores Escape.
    if (vk == VK_ESCAPE && Lower(cur.screenName) == "mainmenu" && GetTickCount() - screenShownAt < 1500) { Log("ESCAPE ignored: the main menu just came up"); return true; }
    // A setting's choices (radio buttons merged into one item, or a slider's steps), opened with Enter.
    if (choiceOpen && (focus < 0 || focus >= (int)cur.items.size() || Key(cur.items[focus]) != choiceKey)) choiceOpen = false;
    if (choiceOpen) {
        const Item& it = cur.items[focus]; int n = (int)it.choiceText.size();
        auto say = [&]() { Speak(it.choiceText[choiceRow] + Fmt(", %d of %d", choiceRow + 1, n) + (choiceRow == it.choiceSel ? ", current" : ""), true); };
        switch (vk) {
        case VK_UP: choiceRow = std::max(0, choiceRow - 1); say(); return true;
        case VK_DOWN: choiceRow = std::min(n - 1, choiceRow + 1); say(); return true;
        case VK_HOME: choiceRow = 0; say(); return true;
        case VK_END: choiceRow = n - 1; say(); return true;
        case VK_RETURN: case VK_SPACE: {
            choiceOpen = false;
            if (choiceRow == it.choiceSel) { Speak(it.choiceText[choiceRow] + ", unchanged", true); return true; }
            // A radio button is clicked; a slider is clicked at that point along its bar.
            if (!it.choiceW.empty()) { Rect r = AbsRect(it.choiceW[choiceRow]); clickAt = ToClient((r.l + r.r) / 2, (r.t + r.b) / 2); }
            else if (it.sliderBar) {
                Rect bar = AbsRect(it.sliderBar); float bw = 0; if (it.sliderButton) { Rect b = AbsRect(it.sliderButton); bw = b.r - b.l; }
                float f = choiceRow / 10.0f, x = bar.l + bw / 2 + f * ((bar.r - bar.l) - bw);
                clickAt = ToClient(x, (bar.t + bar.b) / 2);
            } else return true;
            clickStage = 0; respeakAt = 0;
            Log(Fmt("CHOICE %s = %s at %d,%d", it.label.c_str(), it.choiceText[choiceRow].c_str(), clickAt.x, clickAt.y));
            // The setting is said again as it is now once the click lands (the same re-reading as after any click).
            return true;
        }
        case VK_ESCAPE: case VK_TAB: choiceOpen = false; Speak("Unchanged", true); SpeakFocus(false); return true;
        }
        return true;   // other keys do nothing while the choices are open
    }
    if (listOpen && (focus < 0 || focus >= (int)cur.items.size() || cur.items[focus].list != listOpen)) listOpen = nullptr;
    if (listOpen) {
        auto rows = ListRows(listOpen); int n = (int)rows.size();
        auto say = [&]() { if (n) Speak(rows[listRow].second + Fmt(", %d of %d", listRow + 1, n) + (listRow == ListSelected(listOpen) ? ", selected" : ""), true); };
        if (!n) { listOpen = nullptr; Speak("Empty list"); return true; }
        listRow = std::max(0, std::min(listRow, n - 1));
        switch (vk) {
        case VK_UP: listRow = std::max(0, listRow - 1); say(); return true;
        case VK_DOWN: listRow = std::min(n - 1, listRow + 1); say(); return true;
        case VK_PRIOR: listRow = std::max(0, listRow - 10); say(); return true;
        case VK_NEXT: listRow = std::min(n - 1, listRow + 10); say(); return true;
        case VK_HOME: listRow = 0; say(); return true;
        case VK_END: listRow = n - 1; say(); return true;
        case VK_RETURN: case VK_SPACE: {
            bool ok = CallSelect(listOpen, listRow);
            Log(Fmt("LIST select %d \"%s\" in %s: %s", listRow, rows[listRow].second.c_str(), WidgetName(listOpen).c_str(), ok ? "ok" : "failed"));
            listOpen = nullptr;
            Speak(ok ? rows[listRow].second + ", selected" : "Could not select", true);
            respeakAt = 0;
            return true;
        }
        case VK_ESCAPE: case VK_TAB: listOpen = nullptr; Speak("Closed list"); SpeakFocus(false); return true;
        case VK_F3: say(); return true;
        }
        return true;   // other keys do nothing while the list is open
    }
    switch (vk) {
    case VK_UP: SetFocus(focus - 1); return true;
    case VK_DOWN: SetFocus(focus + 1); return true;
    case VK_HOME: SetFocus(0); return true;
    case VK_END: SetFocus((int)cur.items.size() - 1); return true;
    case VK_TAB: if (ctrl) return false; SetFocus(focus + (shift ? -1 : 1)); return true;
    case VK_RETURN: case VK_SPACE:
        if (focus >= 0 && cur.items[focus].role == "edit" && vk == VK_SPACE) return false;   // typing a space
        if (focus >= 0 && !cur.items[focus].choiceText.empty()) {
            const Item& it = cur.items[focus];
            if (it.disabled) { Speak("unavailable"); return true; }
            choiceOpen = true; choiceKey = Key(it); choiceRow = it.choiceSel >= 0 ? it.choiceSel : 0;
            Speak(it.label + Fmt(", %d choices. ", (int)it.choiceText.size()) + it.choiceText[choiceRow] + Fmt(", %d of %d", choiceRow + 1, (int)it.choiceText.size()) +
                  (choiceRow == it.choiceSel ? ", current" : ""), true);
            return true;
        }
        if (focus >= 0 && cur.items[focus].list) {
            if (cur.items[focus].disabled) { Speak("unavailable"); return true; }
            listOpen = cur.items[focus].list; int sel = ListSelected(listOpen); auto rows = ListRows(listOpen);
            listRow = sel >= 0 && sel < (int)rows.size() ? sel : 0;
            if (rows.empty()) { listOpen = nullptr; Speak("Empty list"); return true; }
            Speak(Fmt("List, %d rows. ", (int)rows.size()) + rows[listRow].second + Fmt(", %d of %d", listRow + 1, (int)rows.size()) +
                  (listRow == sel ? ", selected" : ""), true);
            return true;
        }
        Click(); return true;
    case VK_F2: {
        std::string all = ScreenTitle(cur.screenName);
        for (auto& t : cur.texts) all += ". " + t;
        Speak(all, true); return true;
    }
    case VK_F3: Speak(ScreenTitle(cur.screenName), true); SpeakFocus(false); return true;
    case VK_F1: {   // the item's tooltip (what it does)
        std::string tip = focus >= 0 && cur.items[focus].w ? WidgetTooltip(cur.items[focus].w) : "";
        Speak(tip.empty() ? "No description" : tip, true); return true;
    }
    }
    return false;
}

// Keys are read with a message hook on the game's window thread. A key the mod takes is kept from the game
// whole: its down, the character it typed, and its up (each turned into WM_NULL). The hook also starts a
// thread timer there, so Tick runs on the game's own thread (DispatchMessage calls it).
static HHOOK msgHook;
static UINT_PTR timerId;
// "Ctrl+Page Down", "Shift+Tab", "[": a key as the activity log writes it.
static std::string KeyName(WPARAM vk, LPARAM lp) {
    std::string mods;
    if (GetKeyState(VK_CONTROL) < 0 && vk != VK_CONTROL) mods += "Ctrl+";
    if (GetKeyState(VK_MENU) < 0 && vk != VK_MENU) mods += "Alt+";
    if (GetKeyState(VK_SHIFT) < 0 && vk != VK_SHIFT) mods += "Shift+";
    char name[64] = "";
    // The arrows, Page Up/Down, Home, End, Insert and Delete need the extended bit, or they are named as the number pad's.
    LONG scan = (LONG)(lp & 0x01FF0000);
    if (vk == VK_PRIOR || vk == VK_NEXT || vk == VK_END || vk == VK_HOME || vk == VK_LEFT || vk == VK_UP || vk == VK_RIGHT || vk == VK_DOWN || vk == VK_INSERT || vk == VK_DELETE)
        scan |= 0x01000000;
    if (!(scan & 0x00FF0000)) scan |= (LONG)MapVirtualKeyW((UINT)vk, MAPVK_VK_TO_VSC) << 16;
    if (!GetKeyNameTextA(scan, name, sizeof name) || !name[0]) wsprintfA(name, "key %02X", (unsigned)vk);
    return mods + name;
}
static void CALLBACK TimerProc(HWND, UINT, UINT_PTR, DWORD) { Tick(); }
static LRESULT CALLBACK GetMsgHook(int code, WPARAM removed, LPARAM lp) {
    MSG* m = (MSG*)lp;
    if (!timerId) { timerId = SetTimer(nullptr, 0, 30, TimerProc); Log(Fmt("Timer started on thread %u", GetCurrentThreadId())); }
    if (code == HC_ACTION && removed == PM_REMOVE && m) {
        static WPARAM takenKey; static bool takenChar;
        // Movies: the movie screen's own input handler skips on Escape (W40k.exe 00C6DDA0, key 0x1B). Escape
        // goes to the game untouched; Enter and Space are turned into Escape so they skip too.
        static WPARAM movieKey;
        if (m->message == WM_KEYDOWN && movieShowing && (m->wParam == VK_ESCAPE || m->wParam == VK_RETURN || m->wParam == VK_SPACE)) {
            Log(Fmt("SKIP movie (key %02X sent to the game as Escape)", (unsigned)m->wParam));
            movieKey = m->wParam;
            m->wParam = VK_ESCAPE; m->lParam = (m->lParam & ~0x01FF0000) | (0x01 << 16);
            return CallNextHookEx(msgHook, code, removed, lp);
        }
        if (movieKey && (m->message == WM_KEYUP && m->wParam == movieKey)) {
            m->wParam = VK_ESCAPE; m->lParam = (m->lParam & ~0x01FF0000) | (0x01 << 16); movieKey = 0;
            return CallNextHookEx(msgHook, code, removed, lp);
        }
        if (movieKey && m->message == WM_CHAR && (m->wParam == L'\r' || m->wParam == L' ')) { m->message = WM_NULL; return CallNextHookEx(msgHook, code, removed, lp); }
        if (m->message == WM_KEYDOWN || m->message == WM_SYSKEYDOWN) {
            if (keyLog) Log(Fmt("KEY %02X lp=%08X ctrl=%d", (unsigned)m->wParam, (unsigned)m->lParam, GetKeyState(VK_CONTROL) < 0));
            // Not the repeats of a held key, nor Ctrl, Shift, Alt and Windows alone (they show with the key they go with).
            bool modifier = m->wParam == VK_CONTROL || m->wParam == VK_SHIFT || m->wParam == VK_MENU || m->wParam == VK_LWIN || m->wParam == VK_RWIN;
            if (!(m->lParam & 0x40000000) && !modifier) Activity("KEY    " + KeyName(m->wParam, m->lParam));
            if (OnKey(m->wParam)) { takenKey = m->wParam; takenChar = m->wParam == VK_RETURN || m->wParam == VK_SPACE || m->wParam == VK_TAB; m->message = WM_NULL; }
        } else if (m->message == WM_CHAR && takenChar) { takenChar = false; m->message = WM_NULL; }
        else if ((m->message == WM_KEYUP || m->message == WM_SYSKEYUP) && takenKey && m->wParam == takenKey) { takenKey = 0; m->message = WM_NULL; }
    }
    return CallNextHookEx(msgHook, code, removed, lp);
}

static BOOL CALLBACK FindWnd(HWND h, LPARAM lp) {
    DWORD pid = 0; GetWindowThreadProcessId(h, &pid);
    if (pid != GetCurrentProcessId() || !IsWindowVisible(h) || GetWindow(h, GW_OWNER)) return TRUE;
    RECT r; GetClientRect(h, &r);
    if (r.right * r.bottom < 640 * 400) return TRUE;
    *(HWND*)lp = h; return FALSE;
}
static bool ResolveGame() {
    HMODULE ui = GetModuleHandleW(L"UserInterface.dll"), loc = GetModuleHandleW(L"Localizer.dll");
    if (!ui || !loc) return false;
    pQI = (QIFn)GetProcAddress(ui, "?QI@Widget@UI@@QEAAPEAVWidgetExtension@2@K@Z");
    pManager = (InstanceFn)GetProcAddress(ui, "?i@ScreenManager@UI@@SAPEAV12@XZ");
    pCStr = (CStrFn)GetProcAddress(loc, "?c_str@LocString@@QEBAPEB_WXZ");
    pSelectItem = (SelectItemFn)GetProcAddress(ui, "?SelectItem@TextListBox@UI@@QEAAXJ@Z");
    if (pQI && pManager && pCStr) ResolveScar();
    LoadNames(); LoadPoints(); LoadBuildSlots();
    auto dos = (IMAGE_DOS_HEADER*)ui; auto nt = (IMAGE_NT_HEADERS*)((char*)ui + dos->e_lfanew);
    DWORD stamp = nt->FileHeader.TimeDateStamp;
    Log(Fmt("UserInterface.dll at %p stamp %08X%s; QI %p, ScreenManager::i %p, LocString::c_str %p", ui, stamp,
            stamp == kUiStamp ? "" : " (not the build this mod was made for: it may misread the menus)", pQI, pManager, pCStr));
    return pQI && pManager && pCStr;
}
static DWORD WINAPI Watcher(void*) {
    while (!ResolveGame()) Sleep(500);
    for (;;) {
        if (!gameWnd || !IsWindow(gameWnd)) {
            HWND h = nullptr; EnumWindows(FindWnd, (LPARAM)&h);
            if (h) {
                DWORD tid = GetWindowThreadProcessId(h, nullptr);
                if (msgHook) UnhookWindowsHookEx(msgHook);
                timerId = 0;
                msgHook = SetWindowsHookExW(WH_GETMESSAGE, GetMsgHook, nullptr, tid);
                char cls[128] = ""; GetClassNameA(h, cls, sizeof cls);
                gameWnd = h; cur = Model(); focus = -1;
                Log(Fmt("Game window %p class '%s' thread %u, key hook %s", h, cls, tid, msgHook ? "ok" : "failed"));
                PostMessageW(h, WM_NULL, 0, 0);
            }
        }
        Sleep(500);
    }
}

static DWORD WINAPI Start(void*) {
    RotateLogs();
    Log("DoW Access " VERSION " started");
    wchar_t ini[MAX_PATH]; lstrcpyW(ini, (dllDir + L"dowaccess.ini").c_str());
    if (!GetPrivateProfileIntW(L"General", L"Enabled", 1, ini)) { Log("Disabled in dowaccess.ini"); return 0; }
    LoadSettings();
    Log(Fmt("Settings: speech speed %d%%, volume %d%%, descriptions %d", setRate, setVolume, setDescriptions));
    speechWake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    CreateThread(nullptr, 0, SpeechWorker, nullptr, 0, nullptr);
    CreateThread(nullptr, 0, Watcher, nullptr, 0, nullptr);
    Speak("Dawn of War access loaded");
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH) {
        self = h; DisableThreadLibraryCalls(h);
        wchar_t p[MAX_PATH]; GetModuleFileNameW(h, p, MAX_PATH);
        dllDir = p; dllDir = dllDir.substr(0, dllDir.find_last_of(L'\\') + 1);
        wchar_t la[MAX_PATH]; GetEnvironmentVariableW(L"LOCALAPPDATA", la, MAX_PATH);
        dataDir = std::wstring(la) + L"\\DoW Access\\"; CreateDirectoryW(dataDir.c_str(), nullptr);
        LPTOP_LEVEL_EXCEPTION_FILTER prev = SetUnhandledExceptionFilter(CrashFilter); if (prev != CrashFilter) previousFilter = prev;
        CreateThread(nullptr, 0, Start, nullptr, 0, nullptr);
    }
    return TRUE;
}
