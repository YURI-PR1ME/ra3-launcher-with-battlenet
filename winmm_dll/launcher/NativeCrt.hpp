#pragma once
#include "WindowsWrapper.hpp"
#include <tlhelp32.h>
#include <wincrypt.h>

// Standalone launch path. Scope the Wine preference to RA3 1.12 only.
// No DLL replacement in the game tree or Wine system directories.
namespace NativeCrt {
constexpr auto appKey = L"Software\\Wine\\AppDefaults\\ra3_1.12.game\\DllOverrides";
constexpr wchar_t native[] = L"native";
constexpr char expectedHash[] = "0c11873eb674c72e41c9e89c42f5e45bb905bb4417ebbd1b3507355c4042acc6";
constexpr DWORD microsoftSize = 0x9b000; // SizeOfImage, not file length, of this x86 6229 build.
constexpr DWORD wineSize = 0xa9000;     // CrossOver 26.3 x86 builtin, on this computer.

inline bool applies(const std::wstring& game) {
    const auto name = game.substr(game.find_last_of(L"\\/") + 1);
    return !_wcsicmp(name.c_str(), L"RA3_1.12.game") &&
           GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version") != nullptr;
}

class Trial {
    struct Value {
        const wchar_t* name;
        bool existed = false, written = false;
        DWORD type = 0;
        std::vector<BYTE> bytes;
        explicit Value(const wchar_t* n) : name(n) {}
    };
    Windows::RegistryKey key;
    Windows::Handle log;
    Value values[2] = {Value(L"msvcr80"), Value(L"*msvcr80")};

    static void check(LONG result) {
        if (result != ERROR_SUCCESS)
            throw std::runtime_error("Cannot configure RA3 1.12 native MSVCR80 (Wine registry error " +
                                     std::to_string(result) + ").");
    }
    void line(const std::string& msg) const {
        if (!log) return;
        DWORD n;
        WriteFile(log.get(), msg.data(), DWORD(msg.size()), &n, nullptr);
        WriteFile(log.get(), "\r\n", 2, &n, nullptr);
    }
    void write(Value& v) {
        DWORD n = 0;
        LONG r = RegQueryValueExW(key.get(), v.name, nullptr, &v.type, nullptr, &n);
        if (r != ERROR_FILE_NOT_FOUND) {
            check(r);
            v.existed = true;
            v.bytes.resize(n);
            check(RegQueryValueExW(key.get(), v.name, nullptr, &v.type, v.bytes.data(), &n));
            if (n != v.bytes.size()) throw std::runtime_error("Wine DLL setting changed during startup.");
        }
        check(RegSetValueExW(key.get(), v.name, 0, REG_SZ,
                             reinterpret_cast<const BYTE*>(native), sizeof(native)));
        v.written = true;
    }
    void restore() noexcept {
        // Leave changes made independently by the user in place.
        for (auto& v : values) {
            if (!v.written) continue;
            DWORD type = 0, n = sizeof(native);
            BYTE data[sizeof(native)] = {};
            LONG rc = RegQueryValueExW(key.get(), v.name, nullptr, &type, data, &n);
            if (rc == ERROR_SUCCESS && type == REG_SZ && n == sizeof(native) &&
                !std::memcmp(data, native, n)) {
                rc = v.existed ? RegSetValueExW(key.get(), v.name, 0, v.type, v.bytes.data(), DWORD(v.bytes.size()))
                               : RegDeleteValueW(key.get(), v.name);
                if (rc != ERROR_SUCCESS) {
                    constexpr char warning[] = "WARNING: Failed to restore the Wine app preference.\r\n";
                    DWORD size;
                    if (log) WriteFile(log.get(), warning, sizeof(warning)-1, &size, nullptr);
                    continue; // destructor retries if the early restoration failed
                }
            }
            v.written = false;
        }
    }
    static std::string fileHash(LPCWSTR path) {
        HANDLE raw = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                 nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (raw == INVALID_HANDLE_VALUE) return {};
        Windows::Handle f(raw);
        HCRYPTPROV provider = 0;
        HCRYPTHASH hash = 0;
        if (!CryptAcquireContextW(&provider, nullptr, nullptr, PROV_RSA_AES, CRYPT_VERIFYCONTEXT)) return {};
        BYTE digest[32] = {}, block[16384];
        DWORD size = sizeof(digest), got = 0;
        bool ok = CryptCreateHash(provider, CALG_SHA_256, 0, 0, &hash) != 0;
        while (ok) {
            ok = ReadFile(f.get(), block, sizeof(block), &got, nullptr) != 0;
            if (!ok || !got) break;
            ok = CryptHashData(hash, block, got, 0) != 0;
        }
        ok = ok && CryptGetHashParam(hash, HP_HASHVAL, digest, &size, 0) && size == sizeof(digest);
        if (hash) CryptDestroyHash(hash);
        CryptReleaseContext(provider, 0);
        if (!ok) return {};
        std::string out;
        for (BYTE b : digest) {
            out += "0123456789abcdef"[b >> 4];
            out += "0123456789abcdef"[b & 15];
        }
        return out;
    }

public:
    Trial() = default;
    Trial(const Trial&) = delete;
    Trial& operator=(const Trial&) = delete;
    ~Trial() { restore(); }

    void enable(const std::wstring& folder) {
        auto file = CreateFileW((folder + L"RA3-MSVCR80.log").c_str(), GENERIC_WRITE,
                                FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file != INVALID_HANDLE_VALUE) log.reset(file);
        line("ra3btlc | RA3_1.12.game | MSVCR80 native-only");
        HKEY raw = nullptr;
        // Volatile for new keys. Preserve and restore individual values on pre-existing keys.
        check(RegCreateKeyExW(HKEY_CURRENT_USER, appKey, 0, nullptr, REG_OPTION_VOLATILE,
                              KEY_QUERY_VALUE | KEY_SET_VALUE, nullptr, &raw, nullptr));
        key.reset(raw);
        for (auto& v : values) write(v);
        line("Wine AppDefaults: msvcr80=native, *msvcr80=native");
    }

    void observe(HANDLE game) {
        if (!key) return;
        const DWORD pid = GetProcessId(game);
        line("Game PID: " + std::to_string(pid));
        // MSVCR80 is a static import. Check the child, never the launcher's own CRT.
        for (int attempt = 0; pid && attempt < 120; ++attempt) {
            if (WaitForSingleObject(game, 100) != WAIT_TIMEOUT) break;
            HANDLE raw = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, pid);
            if (raw == INVALID_HANDLE_VALUE) continue;
            Windows::Handle snapshot(raw);
            MODULEENTRY32W entry{};
            entry.dwSize = sizeof(entry);
            for (BOOL more = Module32FirstW(raw, &entry); more; more = Module32NextW(raw, &entry)) {
                if (_wcsicmp(entry.szModule, L"msvcr80.dll") != 0) continue;
                restore();
                const auto digest = fileHash(entry.szExePath);
                line("DLL: " + Windows::toBytes(entry.szExePath));
                line("SizeOfImage: " + std::to_string(entry.modBaseSize));
                line("File SHA-256: " + (digest.empty() ? std::string("unavailable") : digest));
                if (digest == expectedHash && entry.modBaseSize == microsoftSize)
                    line("VERIFIED: Microsoft MSVCR80 8.0.50727.6229 x86");
                else if (entry.modBaseSize == wineSize)
                    line("NOT VERIFIED: matches the image size of the local Wine builtin.");
                else
                    line("NOT VERIFIED: unexpected image size, different DLL or unavailable file hash.");
                return;
            }
        }
        // If the loader is still busy, keep the override until the child exits.
        line("NOT VERIFIED: MSVCR80 was not observed within the startup check.");
    }
};
} // namespace NativeCrt
