/*
 * winmm_dll.cpp — RA3 BattleNet proxy DLL
 *
 * Loads as winmm.dll in RA3 Data/ directory.
 * Forwards all winmm calls to real System32 winmm.dll.
 * Loads RA3 BattleNet's NativeDll.dll into the game process.
 *
 * Requires: ra3bn.ini next to the game exe (E:\RA3\RA3\ra3bn.ini)
 *   [ra3bn]
 *   path=Z:\path\to\RA3BattleNet\contents\NativeDll.dll
 */

#include <windows.h>
#include <cstdio>
#include <cstdint>

// ===================================================================
// Default path (used if ra3bn.ini not found)
// ===================================================================
static const wchar_t* DEFAULT_PATH =
    L"Z:\\mnt\\game_disk\\battlenet\\RA3BattleNet\\contents\\NativeDll.dll";

static const DWORD GAME_WINDOW_TIMEOUT = 120; // seconds

static const wchar_t* WINDOW_CLASSES[] = {
    L"41DAF790-16F5-4881-8754-59FD8CF3B8D2",
    L"71DAF790-16F5-4881-8754-59FD8CF3B8D2"
};

// ===================================================================
// Forward from forwarders.c
// ===================================================================
extern "C" void init_winmm_forwarders(void);

// ===================================================================
// Debug
// ===================================================================
static void dbg(const char* msg) { OutputDebugStringA(msg); }

// ===================================================================
// Simple INI reader — just reads [ra3bn] path=...
// ===================================================================
static bool ReadConfig(wchar_t* out, size_t outLen) {
    // Only check 2 locations: current dir + parent dir (game root)
    wchar_t paths[2][MAX_PATH];
    int nPaths = 0;

    // 1. Current directory (Data\)
    if (GetCurrentDirectoryW(MAX_PATH, paths[nPaths]) && paths[nPaths][0]) {
        wcscat(paths[nPaths], L"\\ra3bn.ini");
        nPaths++;
    }

    // 2. Parent directory (game root E:\RA3\RA3\)
    if (GetCurrentDirectoryW(MAX_PATH, paths[nPaths]) && paths[nPaths][0]) {
        // Strip last component
        wchar_t* p = paths[nPaths] + wcslen(paths[nPaths]) - 1;
        while (p > paths[nPaths] && *p != L'\\' && *p != L'/') p--;
        if (p > paths[nPaths]) {
            *p = 0;
            wcscat(paths[nPaths], L"\\ra3bn.ini");
            nPaths++;
        }
    }

    for (int i = 0; i < nPaths; i++) {
        HANDLE h = CreateFileW(paths[i], GENERIC_READ, FILE_SHARE_READ,
                               NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h == INVALID_HANDLE_VALUE) continue;

        char buf[1024];
        DWORD read = 0;
        ReadFile(h, buf, sizeof(buf) - 1, &read, NULL);
        CloseHandle(h);
        if (read == 0) continue;
        buf[read] = 0;

        char* pathLine = strstr(buf, "path=");
        if (!pathLine) continue;
        pathLine += 5;
        while (*pathLine == ' ' || *pathLine == '\t') pathLine++;
        char* end = pathLine;
        while (*end && *end != '\r' && *end != '\n') end++;

        int wlen = MultiByteToWideChar(CP_UTF8, 0, pathLine,
                                        (int)(end - pathLine), out, (int)outLen - 1);
        if (wlen > 0) { out[wlen] = 0; return true; }
    }

    dbg("ra3bn.ini not found, using default");
    return false;
}

// ===================================================================
// Check if this is RA3 1.12
// ===================================================================
static bool IsRA3_1_12() {
    wchar_t path[MAX_PATH];
    if (!GetModuleFileNameW(NULL, path, MAX_PATH)) return false;

    DWORD handle; DWORD size = GetFileVersionInfoSizeW(path, &handle);
    if (!size) return false;

    BYTE* data = new BYTE[size];
    if (!GetFileVersionInfoW(path, 0, size, data)) { delete[] data; return false; }

    VS_FIXEDFILEINFO* info = nullptr; UINT len = 0;
    bool ok = VerQueryValueW(data, L"\\", (LPVOID*)&info, &len) && len;
    int major = ok ? HIWORD(info->dwFileVersionMS) : 0;
    int minor = ok ? LOWORD(info->dwFileVersionMS) : 0;
    delete[] data;
    if (!ok) return false;

    wchar_t name[MAX_PATH];
    if (!GetModuleFileNameW(NULL, name, MAX_PATH)) return false;
    wchar_t* last = name;
    for (wchar_t* p = name; *p; p++)
        if (*p == L'\\' || *p == L'/') last = p + 1;
    bool isRA3 = (wcsncmp(last, L"ra3_", 4) == 0 ||
                  wcsncmp(last, L"RA3_", 4) == 0);

    return isRA3 && major == 1 && minor == 12;
}

// ===================================================================
// Wait for game window
// ===================================================================
static bool WaitForGameWindow(DWORD timeoutSec) {
    DWORD pid = GetCurrentProcessId();
    DWORD deadline = GetTickCount() + timeoutSec * 1000;
    for (;;) {
        for (auto* cls : WINDOW_CLASSES) {
            HWND w = nullptr;
            while ((w = FindWindowExW(nullptr, w, cls, nullptr)) != nullptr) {
                DWORD wpid = 0;
                GetWindowThreadProcessId(w, &wpid);
                if (wpid == pid) return true;
            }
        }
        if ((LONG)(GetTickCount() - deadline) >= 0) return false;
        Sleep(250);
    }
}

// ===================================================================
// Delegate Worker
// ===================================================================
#pragma pack(push, 1)
struct RemoteEntryInfo {
    uint32_t host_pid;
    const char* user_data;
    uint32_t user_data_size;
};
#pragma pack(pop)

static DWORD WINAPI DelegateWorker(LPVOID) {
    dbg("Delegate worker started");
    Sleep(2000);  // small delay to let game init

    // Skip IsRA3_1_12() — GetFileVersionInfo crashes under CrossOver.
    // The launcher already ensures correct game version.

    dbg("Waiting for game window...");
    if (!WaitForGameWindow(GAME_WINDOW_TIMEOUT)) { dbg("Window timeout"); return 1; }
    dbg("Game window found");

    // Read config or use default
    wchar_t dllPath[MAX_PATH];
    if (!ReadConfig(dllPath, MAX_PATH)) {
        wcscpy(dllPath, DEFAULT_PATH);
        dbg("Using default NativeDll path");
    } else {
        dbg("Using path from ra3bn.ini");
    }

    {
        char buf[520];
        int n = WideCharToMultiByte(CP_ACP, 0, dllPath, -1, buf, sizeof(buf)-1, NULL, NULL);
        if (n > 0) { buf[n-1] = 0; dbg(buf); }
    }

    HMODULE mod = LoadLibraryW(dllPath);
    if (!mod) {
        char buf[64];
        wsprintfA(buf, "LoadLibrary failed: err=%d", GetLastError());
        dbg(buf);
        return 1;
    }
    dbg("NativeDll loaded");

    auto entryCdecl = (void(__cdecl*)(void*))
        GetProcAddress(mod, "native_invoke_entry_point");
    auto entryStdcall = (void(__stdcall*)(void*))
        GetProcAddress(mod, "_NativeInjectionEntryPoint@4");

    if (!entryCdecl && !entryStdcall) { dbg("No entry point"); return 1; }
    dbg("Entry point found");

    RemoteEntryInfo info = {};
    info.host_pid = GetCurrentProcessId();

    dbg("Invoking entry point...");
    // stdcall first — same order as the verified-good dsound proxy
    // (native_invoke_entry_point merely forwards to the stdcall entry).
    if (entryStdcall) entryStdcall(&info);
    else if (entryCdecl) entryCdecl(&info);

    dbg("Delegate done — NativeDll invoked");
    return 0;
}

// ===================================================================
// FPU precision mode — runtime-selectable via env var RA3BN_FPU:
//   off | 53 | 80   (default: 53)
//
//   off : don't touch FPU/SSE at all — identical to the loaders that
//         never desync (dsound proxy / Tacitus / cnc_game_proxy),
//         which all do zero FPU work and disable thread callbacks.
//   53  : force x87 PC=53-bit double on every thread — the REAL
//         Windows default control word 0x027F.  Wine already sets
//         0x027F in RtlUserThreadStart, so this is a no-op there and
//         only acts as a safety net elsewhere.
//   80  : old behavior (PC=11, 80-bit extended) — kept only for A/B
//         comparison; NOT the Windows default.
//
// History: the old code forced PC=11 (80-bit) claiming that was the
// "Windows default" — that premise was inverted (the Windows default
// is 0x027F = 53-bit).  80-vs-53-bit divergence between players
// accumulates over lockstep play and causes 失去同步 (out of sync).
//
// Compile-time default override: -DRA3BN_FPU_DEFAULT=0|1|2.
// ===================================================================
enum FpuMode { FPU_OFF = 0, FPU_53 = 1, FPU_80 = 2 };

#ifndef RA3BN_FPU_DEFAULT
#define RA3BN_FPU_DEFAULT FPU_53
#endif

static int g_fpu_mode = RA3BN_FPU_DEFAULT;

// RA3BN_FPU_LOG=1 → append per-thread CW/MXCSR before/after values
// to %TEMP%\ra3bn_fpu.log (first 32 lines only).
static int g_fpu_log_enabled = 0;
static volatile long g_fpu_log_count = 0;
static const long FPU_LOG_MAX = 32;
static HANDLE g_fpu_log_file = INVALID_HANDLE_VALUE;
static const char* const FPU_MODE_NAMES[] = { "off", "53", "80" };

// Manual compare — no CRT helpers (DllMain must stay loader-lock
// friendly; GetEnvironmentVariableA is a pure PEB read).
static int FpuModeFromEnv(void) {
    char buf[16] = {0};
    DWORD n = GetEnvironmentVariableA("RA3BN_FPU", buf, sizeof(buf));
    if (n == 0 || n >= sizeof(buf)) return RA3BN_FPU_DEFAULT;
    for (char* p = buf; *p; p++)
        if (*p >= 'A' && *p <= 'Z') *p += 32;
    if (buf[0]=='o' && buf[1]=='f' && buf[2]=='f' && buf[3]==0) return FPU_OFF;
    if (buf[0]=='8' && buf[1]=='0' && buf[2]==0)               return FPU_80;
    if (buf[0]=='5' && buf[1]=='3' && buf[2]==0)               return FPU_53;
    return RA3BN_FPU_DEFAULT;
}

static int FpuLogFromEnv(void) {
    char buf[8] = {0};
    DWORD n = GetEnvironmentVariableA("RA3BN_FPU_LOG", buf, sizeof(buf));
    return (n == 1 && buf[0] == '1');
}

// ---- optional diagnostics (kernel32 only, no CRT, no allocations) ----
// 日志目录：游戏 exe 所在目录（与 RA3.exe 同级）→ 当前目录 → %TEMP%
static void LogPathFor(wchar_t* path, const wchar_t* name) {
    wchar_t exe[MAX_PATH];
    if (GetModuleFileNameW(NULL, exe, MAX_PATH) && exe[0]) {
        wchar_t* p = exe + wcslen(exe) - 1;
        while (p > exe && *p != L'\\' && *p != L'/') p--;
        if (p > exe && (DWORD)(p - exe) + wcslen(name) + 2 < MAX_PATH) {
            *(p + 1) = 0;
            wcscat(exe, name);
            wcscpy(path, exe);
            return;
        }
    }
    if (GetCurrentDirectoryW(MAX_PATH, path) && path[0]) {
        wcscat(path, L"\\");
        wcscat(path, name);
        return;
    }
    if (GetTempPathW(MAX_PATH, path) && path[0]) {
        wcscat(path, name);
        return;
    }
    path[0] = 0;
}

static void FpuLogOpen(void) {
    wchar_t path[MAX_PATH];
    LogPathFor(path, L"ra3bn_fpu.log");
    if (!path[0]) return;
    g_fpu_log_file = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ,
                                 NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
}

static void FpuHex16(char* out, unsigned short v) {
    static const char h[] = "0123456789ABCDEF";
    out[0] = '0'; out[1] = 'x';
    for (int i = 0; i < 4; i++) out[2 + i] = h[(v >> (12 - 4 * i)) & 0xF];
    out[6] = 0;
}

static void FpuHex32(char* out, unsigned int v) {
    static const char h[] = "0123456789ABCDEF";
    out[0] = '0'; out[1] = 'x';
    for (int i = 0; i < 8; i++) out[2 + i] = h[(v >> (28 - 4 * i)) & 0xF];
    out[10] = 0;
}

static void FpuLog(const char* tag,
                   unsigned short preCW, unsigned short postCW,
                   unsigned int preMX, unsigned int postMX) {
    if (g_fpu_log_file == INVALID_HANDLE_VALUE) return;
    if (InterlockedIncrement(&g_fpu_log_count) > FPU_LOG_MAX) return;
    char line[160], *p = line;
    while (*tag) *p++ = *tag++;
    *p++ = ' ';
    const char* m = FPU_MODE_NAMES[g_fpu_mode];
    while (*m) *p++ = *m++;
    *p++ = ' '; *p++ = 'p'; *p++ = 'r'; *p++ = 'e'; *p++ = 'C'; *p++ = 'W'; *p++ = '=';
    FpuHex16(p, preCW);  p += 6;
    *p++ = ' '; *p++ = 'p'; *p++ = 'o'; *p++ = 's'; *p++ = 't'; *p++ = 'C'; *p++ = 'W'; *p++ = '=';
    FpuHex16(p, postCW); p += 6;
    *p++ = ' '; *p++ = 'p'; *p++ = 'r'; *p++ = 'e'; *p++ = 'M'; *p++ = 'X'; *p++ = '=';
    FpuHex32(p, preMX);  p += 10;
    *p++ = ' '; *p++ = 'p'; *p++ = 'o'; *p++ = 's'; *p++ = 't'; *p++ = 'M'; *p++ = 'X'; *p++ = '=';
    FpuHex32(p, postMX); p += 10;
    *p++ = '\r'; *p++ = '\n';
    DWORD written = 0;
    WriteFile(g_fpu_log_file, line, (DWORD)(p - line), &written, NULL);
}

// 16-byte-aligned static buffer: stmxcsr/ldmxcsr fault on unaligned
// addresses; a static sidesteps 32-bit stack-alignment pitfalls.
static __attribute__((aligned(16))) unsigned int fpu_mxcsr_buf = 0x1F80;

// ===================================================================
// Set FPU+SSE to the selected mode — called once per game thread
// ===================================================================
static void fix_float_precision(void) {
    if (g_fpu_mode == FPU_OFF) return;

    unsigned short preCW;
    __asm__ volatile("fnstcw %0" : "=m"(preCW));
    unsigned int preMX;
    __asm__ volatile("stmxcsr %0" : "=m"(fpu_mxcsr_buf));
    preMX = fpu_mxcsr_buf;

    // Set only the PC (precision-control) bits 8-9; preserve RC
    // (rounding) and exception masks.  53-bit → 0x0200 (real Windows
    // default 0x027F); 80-bit → 0x0300 (old behavior, comparison only).
    unsigned short cw = (unsigned short)((preCW & 0xFCFF) |
                          (g_fpu_mode == FPU_80 ? 0x0300 : 0x0200));
    __asm__ volatile("fldcw %0" : : "m"(cw));

    // SSE MXCSR: Windows default = 0x1F80 (round-nearest, all
    // exceptions masked, no FTZ/DAZ).  Already correct — unchanged.
    fpu_mxcsr_buf = 0x1F80;
    __asm__ volatile("ldmxcsr %0" : : "m"(fpu_mxcsr_buf));

    if (g_fpu_log_enabled) {
        unsigned short postCW;
        unsigned int postMX;
        __asm__ volatile("fnstcw %0" : "=m"(postCW));
        __asm__ volatile("stmxcsr %0" : "=m"(fpu_mxcsr_buf));
        postMX = fpu_mxcsr_buf;
        FpuLog("thread", preCW, postCW, preMX, postMX);
    }
}

// One snapshot line for process attach (works in off mode too).
static void FpuLogSnapshot(const char* tag) {
    if (!g_fpu_log_enabled) return;
    unsigned short cw;
    __asm__ volatile("fnstcw %0" : "=m"(cw));
    __asm__ volatile("stmxcsr %0" : "=m"(fpu_mxcsr_buf));
    unsigned int mx = fpu_mxcsr_buf;
    FpuLog(tag, cw, cw, mx, mx);
}

// ===================================================================
// Desync diagnostics (RA3BN_DESYNC_LOG=1 / RA3BN_DESYNC_CONTINUE=1)
//
// Hooks the game's HandleDesync (0x4e95b0, RA3 1.12) — the function
// that shows 失去同步, writes DESYNC-*.txt dumps, disconnects and
// terminates the match.  Located by reverse-engineering ra3_1.12.game
// (SAGE engine; same structure as CnC3's GameLogic::HandleDesync,
// cross-checked against NativeDll's address resolver key 0xB9DF3B3A).
//
//   RA3BN_DESYNC_LOG=1      : observer — logs the frame number and
//                             every player's CRC from the CRC list,
//                             then calls the original handler.
//   RA3BN_DESYNC_CONTINUE=1 : diagnostic-only — sets the desync flag
//                             and returns WITHOUT calling the original,
//                             so the game keeps running with diverged
//                             state (both clients live in separate
//                             worlds — for inspection only).
// ===================================================================

// RA3 1.12 HandleDesync prologue (version guard):
//   81 EC 1C 01 00 00   sub  esp,0x11c
//   53                 push ebx
//   57                 push edi
//   33 DB              xor  ebx,ebx
//   53                 push ebx
//   8B F9              mov  edi,ecx
static const unsigned char HANDLE_DESYNC_PROLOGUE[13] = {
    0x81, 0xEC, 0x1C, 0x01, 0x00, 0x00,
    0x53, 0x57, 0x33, 0xDB, 0x53, 0x8B, 0xF9,
};
static const unsigned char* HANDLE_DESYNC_ADDR =
    reinterpret_cast<const unsigned char*>(0x4e95b0);

static int g_desync_log_enabled = 0;
static int g_desync_continue_enabled = 0;
static volatile long g_desync_log_count = 0;
static const long DESYNC_LOG_MAX = 8;
static HANDLE g_desync_log_file = INVALID_HANDLE_VALUE;
static void* g_handle_desync_trampoline = nullptr;

// CRC list entry (GameLogic+0x84 linked list):
//   +0x00 frameNumber, +0x04 crcValue, +0x08 playerCount,
//   +0x0c playerBitmask, +0x10 binaryCRCData, +0x14 next
static void DesyncLogWrite(const char* text) {
    if (g_desync_log_file == INVALID_HANDLE_VALUE) return;
    DWORD len = 0;
    while (text[len]) len++;
    DWORD written = 0;
    WriteFile(g_desync_log_file, text, len, &written, NULL);
}

static void DesyncLogOpen(void) {
    wchar_t path[MAX_PATH];
    LogPathFor(path, L"ra3bn_desync.log");
    if (!path[0]) return;
    g_desync_log_file = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ,
                                    NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (g_desync_log_file != INVALID_HANDLE_VALUE) {
        char line[128];
        wsprintfA(line, "ra3bn_desync.log opened: log=%d continue=%d\r\n",
                  g_desync_log_enabled, g_desync_continue_enabled);
        DesyncLogWrite(line);
    }
}

static void LogDesync(void* gameLogic, unsigned int argFrame,
                      unsigned int playerSlot) {
    if (g_desync_log_file == INVALID_HANDLE_VALUE) return;
    if (InterlockedIncrement(&g_desync_log_count) > DESYNC_LOG_MAX) return;

    char line[256];
    unsigned int gameFrame = *(unsigned int*)((char*)gameLogic + 0x50);
    wsprintfA(line, "desync: gameFrame=%u argFrame=%u slot=%u\r\n",
              gameFrame, argFrame, playerSlot);
    DesyncLogWrite(line);

    void* entry = *(void**)((char*)gameLogic + 0x84);
    int count = 0;
    while (entry && count < 6) {
        unsigned int f    = *(unsigned int*)((char*)entry + 0x00);
        unsigned int crc  = *(unsigned int*)((char*)entry + 0x04);
        unsigned int n    = *(unsigned int*)((char*)entry + 0x08);
        unsigned int mask = *(unsigned int*)((char*)entry + 0x0c);
        unsigned int bin  = *(unsigned int*)((char*)entry + 0x10);
        wsprintfA(line, "  crc entry: frame=%u crc=%08X players=%u mask=%02X bin=%08X\r\n",
                  f, crc, n, mask, bin);
        DesyncLogWrite(line);
        entry = *(void**)((char*)entry + 0x14);
        count++;
    }
}

// Called from the naked hook entry.  Returns 1 to run the original
// handler, 0 to skip it (continue mode).
static int DesyncHookHandler(void* gameLogic, void* /*frameData*/,
                             unsigned int argFrame, unsigned int playerSlot) {
    if (g_desync_log_enabled) {
        LogDesync(gameLogic, argFrame, playerSlot);
    }
    if (g_desync_continue_enabled) {
        // 诊断专用：置失步标志 [GameLogic+0xa2]=1 后直接返回 —
        // 跳过 CNSD/KWTN 断开、转储与 0xd1 终止命令。
        __asm__ volatile("movb $1, 0xa2(%0)" : : "r"(gameLogic) : "memory");
        return 0;
    }
    return 1;
}

// Function-pointer slot for the naked stub (indirect call through
// memory avoids assembler issues with direct call syntax).
typedef int (*DesyncHandlerFn)(void*, void*, unsigned int, unsigned int);
static DesyncHandlerFn g_desync_handler = &DesyncHookHandler;

// Naked entry: entered via the E9 jump with the original state —
// ecx=this, [esp]=return addr, [esp+4..]=3 args.  After the helper
// returns, either jump to the trampoline (run original) or ret 0xC
// directly (skip original).
__attribute__((naked, used)) static void DesyncHookEntry(void) {
    __asm__ volatile(
        "pushl %%ebp\n\t"
        "movl %%esp, %%ebp\n\t"
        "pushl %%ecx\n\t"
        "movl 8(%%ebp), %%eax\n\t"
        "pushl %%eax\n\t"
        "movl 12(%%ebp), %%eax\n\t"
        "pushl %%eax\n\t"
        "movl 16(%%ebp), %%eax\n\t"
        "pushl %%eax\n\t"
        "call *%0\n\t"
        "addl $16, %%esp\n\t"
        "testl %%eax, %%eax\n\t"
        "jz   1f\n\t"
        "popl %%ebp\n\t"
        "jmp  *%1\n\t"
        "1:\n\t"
        "popl %%ebp\n\t"
        "ret  $12\n\t"
        :
        : "m"(g_desync_handler), "m"(g_handle_desync_trampoline)
        : "eax", "ecx", "memory");
}

// Installed at DLL_PROCESS_ATTACH (before NativeDll's Detours, which
// arrives after the game window appears) — Detours will chain through
// our jump, so the call path stays: game → NativeDll observer →
// Detours trampoline → our hook → original.
static void InstallDesyncHook(void) {
    for (int i = 0; i < (int)sizeof(HANDLE_DESYNC_PROLOGUE); i++) {
        if (HANDLE_DESYNC_ADDR[i] != HANDLE_DESYNC_PROLOGUE[i]) {
            dbg("Desync hook: prologue mismatch — not RA3 1.12? skipped");
            DesyncLogWrite("desync hook: prologue mismatch — not RA3 1.12? skipped\r\n");
            return;
        }
    }

    // Executable trampoline: original 6-byte prologue + jmp to +6.
    g_handle_desync_trampoline =
        VirtualAlloc(nullptr, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!g_handle_desync_trampoline) {
        dbg("Desync hook: VirtualAlloc failed");
        DesyncLogWrite("desync hook: VirtualAlloc failed\r\n");
        return;
    }
    unsigned char* tramp = (unsigned char*)g_handle_desync_trampoline;
    for (int i = 0; i < 6; i++) tramp[i] = HANDLE_DESYNC_PROLOGUE[i];
    tramp[6] = 0xE9;
    *(int*)(tramp + 7) = (int)(HANDLE_DESYNC_ADDR + 6 - (tramp + 11));

    DWORD oldProtect = 0;
    if (!VirtualProtect((void*)HANDLE_DESYNC_ADDR, 5, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        dbg("Desync hook: VirtualProtect failed");
        DesyncLogWrite("desync hook: VirtualProtect failed\r\n");
        return;
    }
    unsigned char patch[5];
    patch[0] = 0xE9;
    *(int*)(patch + 1) = (int)(reinterpret_cast<unsigned char*>(&DesyncHookEntry) -
                               (HANDLE_DESYNC_ADDR + 5));
    for (int i = 0; i < 5; i++)
        ((unsigned char*)HANDLE_DESYNC_ADDR)[i] = patch[i];
    VirtualProtect((void*)HANDLE_DESYNC_ADDR, 5, oldProtect, &oldProtect);

    dbg("Desync hook installed");
    DesyncLogWrite("desync hook: installed at 0x4e95b0\r\n");
}

static int EnvFlagOn(const char* name) {
    char buf[8] = {0};
    DWORD n = GetEnvironmentVariableA(name, buf, sizeof(buf));
    return (n == 1 && buf[0] == '1');
}

// ===================================================================
// DllMain
// ===================================================================
BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID) {
    switch (reason) {
    case DLL_PROCESS_ATTACH:
        dbg("DLL_PROCESS_ATTACH");

        // Read FPU mode once; the process environment is fixed from here on.
        g_fpu_mode = FpuModeFromEnv();
        if (FpuLogFromEnv()) { g_fpu_log_enabled = 1; FpuLogOpen(); }

        // Desync diagnostics (set by the launcher UI; off by default)
        g_desync_log_enabled = EnvFlagOn("RA3BN_DESYNC_LOG");
        g_desync_continue_enabled = EnvFlagOn("RA3BN_DESYNC_CONTINUE");
        if (g_desync_log_enabled || g_desync_continue_enabled) {
            DesyncLogOpen();
            InstallDesyncHook();
        }

        fix_float_precision();   // main thread
        FpuLogSnapshot("attach");

        if (g_fpu_mode == FPU_OFF) {
            // off mode: exactly like the loaders that never desync —
            // no per-thread FPU work at all, no thread callbacks.
            DisableThreadLibraryCalls(h);
        }
        // modes 53/80: keep DLL_THREAD_ATTACH so every game thread
        // gets Windows-default precision before its routine runs (if
        // the game sets its own CW later, the game wins — the same as
        // on real Windows).

        init_winmm_forwarders();
        {
            HANDLE t = CreateThread(nullptr, 0, DelegateWorker, nullptr, 0, nullptr);
            if (t) CloseHandle(t);
        }
        dbg("DllMain done");
        break;

    case DLL_THREAD_ATTACH:
        // Apply FPU mode to every new thread the game spawns
        // (no-op in off mode — callbacks are disabled there anyway).
        fix_float_precision();
        break;
    }
    return TRUE;
}
