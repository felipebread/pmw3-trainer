#include "attach.hpp"


#include <Psapi.h>
#include <TlHelp32.h>

#include <cstdio>
#include <cstring>
#include <functional>

namespace pmw3_trainer::attach {
namespace {

using namespace protocol;

// ----- Small helpers ------------------------------------------------------

struct HandleCloser {
    void operator()(void* handle) const noexcept {
        if (handle != nullptr && handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
    }
};
using UniqueHandle = std::unique_ptr<void, HandleCloser>;

// Bounded wait used to tell a terminating process from a live failure.
constexpr DWORD kExitSettleMs = 3000;

std::uint64_t FileTimeValue(const FILETIME& time) {
    return (static_cast<std::uint64_t>(time.dwHighDateTime) << 32) | time.dwLowDateTime;
}

std::string Narrow(const std::wstring& text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0,
                                         nullptr, nullptr);
    std::string result(static_cast<std::size_t>(size > 0 ? size : 0), '\0');
    if (size > 0) {
        WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), result.data(), size, nullptr,
                            nullptr);
    }
    return result;
}

std::string Hex32(std::uint32_t value) {
    char text[16]{};
    std::snprintf(text, sizeof(text), "0x%08X", value);
    return text;
}

std::string Hex64(std::uint64_t value) {
    char text[24]{};
    std::snprintf(text, sizeof(text), "%016llx", static_cast<unsigned long long>(value));
    return text;
}

std::string BytesText(const std::vector<std::uint8_t>& bytes) {
    std::string text;
    char item[4]{};
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        std::snprintf(item, sizeof(item), i == 0 ? "%02X" : " %02X", bytes[i]);
        text += item;
    }
    return text.empty() ? "(unreadable)" : text;
}

std::wstring FileName(const std::wstring& path) {
    const auto slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

bool SameText(const std::wstring& a, const std::wstring& b) {
    return CompareStringOrdinal(a.c_str(), static_cast<int>(a.size()), b.c_str(), static_cast<int>(b.size()),
                                TRUE) == CSTR_EQUAL;
}

bool EndsWith(const std::wstring& text, const wchar_t* suffix) {
    const std::size_t length = wcslen(suffix);
    return text.size() >= length && SameText(text.substr(text.size() - length), suffix);
}

std::wstring FullPath(const std::wstring& path) {
    std::wstring buffer(32768, L'\0');
    const DWORD length = GetFullPathNameW(path.c_str(), static_cast<DWORD>(buffer.size()), buffer.data(), nullptr);
    if (length == 0 || length >= buffer.size()) return path;
    buffer.resize(length);
    std::wstring long_path(32768, L'\0');
    const DWORD long_length = GetLongPathNameW(buffer.c_str(), long_path.data(), static_cast<DWORD>(long_path.size()));
    if (long_length == 0 || long_length >= long_path.size()) return buffer;
    long_path.resize(long_length);
    return long_path;
}

bool ProcessExited(HANDLE process) { return WaitForSingleObject(process, 0) == WAIT_OBJECT_0; }

ImageReader RemoteReader(HANDLE process, std::uint32_t base) {
    return [process, base](std::uint32_t rva, void* output, std::size_t size) {
        SIZE_T read = 0;
        return ReadProcessMemory(process, reinterpret_cast<const void*>(std::uintptr_t{base} + rva), output, size,
                                 &read) && read == size;
    };
}

// ----- Process identity --------------------------------------------------

bool QueryImagePath(HANDLE process, std::wstring& path) {
    std::wstring buffer(32768, L'\0');
    DWORD length = static_cast<DWORD>(buffer.size());
    if (!QueryFullProcessImageNameW(process, 0, buffer.data(), &length)) return false;
    buffer.resize(length);
    path = std::move(buffer);
    return true;
}

bool QueryCreationTime(HANDLE process, std::uint64_t& creation) {
    FILETIME created{}, exited{}, kernel{}, user{};
    if (!GetProcessTimes(process, &created, &exited, &kernel, &user)) return false;
    creation = FileTimeValue(created);
    return true;
}

// True when the target runs x86 code: WOW64 on 64-bit Windows, or native on x86 Windows.
bool IsX86Process(HANDLE process, std::string& description) {
    using IsWow64Process2Fn = BOOL(WINAPI*)(HANDLE, USHORT*, USHORT*);
    const auto query = reinterpret_cast<IsWow64Process2Fn>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "IsWow64Process2")));
    if (query != nullptr) {
        USHORT process_machine = 0, native_machine = 0;
        if (query(process, &process_machine, &native_machine)) {
            const USHORT effective =
                process_machine == IMAGE_FILE_MACHINE_UNKNOWN ? native_machine : process_machine;
            char text[64]{};
            std::snprintf(text, sizeof(text), "process machine 0x%04X, native 0x%04X", process_machine,
                          native_machine);
            description = text;
            return effective == IMAGE_FILE_MACHINE_I386;
        }
    }
    BOOL self_wow = FALSE, target_wow = FALSE;
    if (!IsWow64Process(GetCurrentProcess(), &self_wow) || !IsWow64Process(process, &target_wow)) {
        description = "architecture query failed";
        return false;
    }
    description = target_wow ? "WOW64 x86 process" : (self_wow ? "native 64-bit process" : "native x86 process");
    return self_wow ? target_wow != FALSE : true;
}

DWORD IntegrityRid(HANDLE process) {
    HANDLE token = nullptr;
    if (!OpenProcessToken(process, TOKEN_QUERY, &token)) return 0;
    alignas(8) std::uint8_t buffer[64]{};
    DWORD needed = 0;
    DWORD rid = 0;
    if (GetTokenInformation(token, TokenIntegrityLevel, buffer, sizeof(buffer), &needed)) {
        const auto* label = reinterpret_cast<TOKEN_MANDATORY_LABEL*>(buffer);
        const UCHAR count = *GetSidSubAuthorityCount(label->Label.Sid);
        if (count > 0) rid = *GetSidSubAuthority(label->Label.Sid, count - 1u);
    }
    CloseHandle(token);
    return rid;
}

// ----- Modules ------------------------------------------------------------

struct ModuleInfo {
    std::wstring name;
    std::wstring path;
    std::uint32_t base = 0;
    std::uint32_t size = 0;
};

// Reads the target's loader list through the caller's handle, which needs
// only PROCESS_QUERY_INFORMATION and PROCESS_VM_READ. Toolhelp module
// snapshots are not used: they open the target internally with full access,
// including write and thread-creation rights.
bool EnumerateModules(HANDLE process, std::vector<ModuleInfo>& modules, DWORD& error) {
    modules.clear();
    for (int attempt = 0; attempt < 20; ++attempt) {
        std::vector<HMODULE> handles(256);
        DWORD needed = 0;
        if (!EnumProcessModulesEx(process, handles.data(), static_cast<DWORD>(handles.size() * sizeof(HMODULE)),
                                  &needed, LIST_MODULES_32BIT)) {
            error = GetLastError();
            // The loader list can be mid-update while the process starts.
            if (error == ERROR_PARTIAL_COPY || error == ERROR_BAD_LENGTH) {
                Sleep(25);
                continue;
            }
            return false;
        }
        if (needed > handles.size() * sizeof(HMODULE)) {
            handles.resize(needed / sizeof(HMODULE));
            if (!EnumProcessModulesEx(process, handles.data(), static_cast<DWORD>(handles.size() * sizeof(HMODULE)),
                                      &needed, LIST_MODULES_32BIT) ||
                needed > handles.size() * sizeof(HMODULE)) {
                Sleep(25);
                continue;
            }
        }
        handles.resize(needed / sizeof(HMODULE));
        bool complete = true;
        for (HMODULE handle : handles) {
            MODULEINFO info{};
            wchar_t name[MAX_PATH]{}, path[MAX_PATH]{};
            if (!GetModuleInformation(process, handle, &info, sizeof(info)) ||
                GetModuleBaseNameW(process, handle, name, MAX_PATH) == 0 ||
                GetModuleFileNameExW(process, handle, path, MAX_PATH) == 0) {
                error = GetLastError();
                complete = false;
                break;
            }
            modules.push_back({name, path,
                               static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(info.lpBaseOfDll)),
                               info.SizeOfImage});
        }
        if (!complete) {
            // A module unloaded between the list and the query.
            modules.clear();
            Sleep(25);
            continue;
        }
        error = modules.empty() ? ERROR_NOT_FOUND : ERROR_SUCCESS;
        return !modules.empty();
    }
    return false;
}

const ModuleInfo* FindModule(const std::vector<ModuleInfo>& modules, const std::wstring& name) {
    for (const auto& module : modules) {
        if (SameText(module.name, name)) return &module;
    }
    return nullptr;
}

bool IsDispatcherJumpIntoModule(const GameProfile& profile, std::uint32_t module_base,
                                const SpanMismatch& mismatch, const ModuleInfo& destination,
                                const ImageReader& read) {
    constexpr std::uint64_t address_limit = std::uint64_t{1} << 32;
    const auto size = mismatch.expected.size();
    if (size == 0 || mismatch.actual.size() != size || size > address_limit - mismatch.rva ||
        std::uint64_t{module_base} + mismatch.rva + size > address_limit || destination.size == 0 ||
        std::uint64_t{destination.base} + destination.size > address_limit) return false;
    const std::uint64_t span_end = std::uint64_t{mismatch.rva} + size;
    auto patched_expected = mismatch.expected;
    bool matched = false;
    for (const std::uint32_t rva : profile.dispatcher_rvas) {
        const std::uint64_t patch_end = std::uint64_t{rva} + 5;
        if (patch_end > address_limit || mismatch.rva >= patch_end || rva >= span_end) continue;
        if (std::uint64_t{module_base} + patch_end > address_limit) return false;
        std::uint8_t patch[5]{};
        if (!read(rva, patch, sizeof(patch)) || patch[0] != 0xE9) return false;
        std::int32_t displacement = 0;
        std::memcpy(&displacement, patch + 1, sizeof(displacement));
        const std::uint32_t target = module_base + rva + 5 + static_cast<std::uint32_t>(displacement);
        if (target < destination.base || target - destination.base >= destination.size) return false;
        matched = true;
        const auto overlap_begin = mismatch.rva > rva ? mismatch.rva : rva;
        const auto overlap_end = span_end < patch_end ? span_end : patch_end;
        for (std::uint64_t current = overlap_begin; current < overlap_end; ++current) {
            patched_expected[static_cast<std::size_t>(current - mismatch.rva)] =
                patch[static_cast<std::size_t>(current - rva)];
        }
    }
    // Only registered five-byte transfers are deferred. Every other byte in
    // the complete original span, including its prefix and tail, stays stock.
    return matched && mismatch.actual == patched_expected;
}

std::string DescribeAddress(HANDLE process, std::uint32_t address, const std::vector<ModuleInfo>& modules) {
    for (const auto& module : modules) {
        if (address >= module.base && address - module.base < module.size) {
            return Narrow(module.name) + "+" + Hex32(address - module.base);
        }
    }
    MEMORY_BASIC_INFORMATION memory{};
    if (VirtualQueryEx(process, reinterpret_cast<const void*>(std::uintptr_t{address}), &memory, sizeof(memory)) ==
            sizeof(memory) && memory.State == MEM_COMMIT) {
        const char* type = memory.Type == MEM_PRIVATE ? "private" : memory.Type == MEM_MAPPED ? "mapped" : "image";
        return std::string(type) + " memory at " + Hex32(address) +
               " outside any module (typical of Cheat Engine or another code-injection tool)";
    }
    return "unmapped address " + Hex32(address);
}

// Describes a foreign change to stock bytes, following a leading jump/call.
std::string DescribePatch(HANDLE process, std::uint32_t module_base, const SpanMismatch& mismatch,
                          const std::vector<ModuleInfo>& modules) {
    std::string text = mismatch.owner + " at RVA " + Hex32(mismatch.rva) + ": expected " +
                       BytesText(mismatch.expected) + ", found " + BytesText(mismatch.actual);
    const auto& actual = mismatch.actual;
    const std::uint32_t site = module_base + mismatch.rva;
    if (actual.size() >= 5 && (actual[0] == 0xE9 || actual[0] == 0xE8)) {
        std::int32_t relative = 0;
        std::memcpy(&relative, actual.data() + 1, sizeof(relative));
        const std::uint32_t target = site + 5 + static_cast<std::uint32_t>(relative);
        text += "; redirects to " + DescribeAddress(process, target, modules);
    } else if (actual.size() >= 6 && actual[0] == 0xFF && actual[1] == 0x25) {
        std::uint32_t slot = 0, target = 0;
        std::memcpy(&slot, actual.data() + 2, sizeof(slot));
        SIZE_T read = 0;
        if (ReadProcessMemory(process, reinterpret_cast<const void*>(std::uintptr_t{slot}), &target, sizeof(target),
                              &read) && read == sizeof(target)) {
            text += "; indirect jump to " + DescribeAddress(process, target, modules);
        }
    }
    return text;
}

// Modules that own hooks overlapping the trainer's sites.
bool IsConflictingModule(const std::wstring& name) {
    static constexpr const wchar_t* names[] = {
        L"pmw3_full_level_v2.dll", L"pmw3_full_level_memory.dll", L"pmw3_full_level_pool.dll",
        L"pmw3_full_level_collision.dll", L"pmw3_sector_residency.dll",
    };
    for (const auto* candidate : names) {
        if (SameText(name, candidate)) return true;
    }
    return false;
}

const char* ForeignModuleKind(const std::wstring& name) {
    static constexpr const wchar_t* cheat_engine[] = {
        L"speedhack-i386.dll", L"vehdebug-i386.dll", L"luaclient-i386.dll", L"winhook-i386.dll",
        L"allochook-i386.dll",
    };
    for (const auto* candidate : cheat_engine) {
        if (SameText(name, candidate)) return "Cheat Engine helper";
    }
    if (EndsWith(name, L".asi")) return "ASI plugin";
    if (name.find(L"frida") != std::wstring::npos) return "Frida agent";
    return nullptr;
}

// ----- Remote export resolution ---------------------------------------------

bool ResolveRemoteExport(HANDLE process, const std::vector<ModuleInfo>& modules, const std::wstring& module_name,
                         const std::string& export_name, std::uint32_t& address, std::string& error, int depth = 0) {
    const ModuleInfo* module = FindModule(modules, module_name);
    if (module == nullptr) {
        error = "module " + Narrow(module_name) + " is not loaded in the target";
        return false;
    }
    const auto read = RemoteReader(process, module->base);
    ImageInfo info;
    if (!ReadImageInfo(read, info)) {
        error = "cannot read the PE headers of " + Narrow(module_name) + " in the target";
        return false;
    }
    const ExportLookup lookup = FindExport(read, info, export_name.c_str());
    if (lookup.kind == ExportLookup::Kind::Address) {
        address = module->base + lookup.rva;
        return true;
    }
    if (lookup.kind == ExportLookup::Kind::Forwarder && depth < 4) {
        const auto dot = lookup.forwarder.find('.');
        if (dot == std::string::npos || dot + 1 >= lookup.forwarder.size() || lookup.forwarder[dot + 1] == '#') {
            error = "unsupported forwarder " + lookup.forwarder;
            return false;
        }
        std::wstring next(lookup.forwarder.begin(), lookup.forwarder.begin() + static_cast<std::ptrdiff_t>(dot));
        // API-set contracts resolve to KernelBase for the loader functions used here.
        if (next.rfind(L"api-ms-", 0) == 0 || next.rfind(L"ext-ms-", 0) == 0) next = L"kernelbase";
        return ResolveRemoteExport(process, modules, next + L".dll", lookup.forwarder.substr(dot + 1), address,
                                   error, depth + 1);
    }
    error = "export " + export_name + " was not found in " + Narrow(module_name);
    return false;
}

bool IsExecutableImageAddress(HANDLE process, std::uint32_t address) {
    MEMORY_BASIC_INFORMATION memory{};
    if (VirtualQueryEx(process, reinterpret_cast<const void*>(std::uintptr_t{address}), &memory, sizeof(memory)) !=
        sizeof(memory)) {
        return false;
    }
    const DWORD executable = PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    return memory.State == MEM_COMMIT && memory.Type == MEM_IMAGE && (memory.Protect & executable) != 0;
}

// ----- Local runtime file -------------------------------------------------

struct RuntimeFile {
    ImageInfo info;
    std::uint32_t initialize_rva = 0;
    std::uint32_t beacon_rva = 0;
};

// Maps the DLL as an image resource: no code runs and nothing is resolved.
bool InspectRuntimeFile(const std::wstring& path, RuntimeFile& file, std::string& error) {
    const HMODULE mapped = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (mapped == nullptr) {
        error = "cannot map " + Narrow(path) + " (Win32 error " + std::to_string(GetLastError()) + ")";
        return false;
    }
    const auto base = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(mapped) & ~std::uintptr_t{3});
    const ImageReader read = [base](std::uint32_t rva, void* output, std::size_t size) {
        SIZE_T count = 0;
        return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(std::uintptr_t{base} + rva),
                                 output, size, &count) && count == size;
    };
    bool ok = ReadImageInfo(read, file.info) && file.info.machine == IMAGE_FILE_MACHINE_I386 &&
              (file.info.characteristics & IMAGE_FILE_DLL) != 0;
    if (!ok) {
        error = "the runtime file is not an x86 DLL";
    } else {
        const auto initialize = FindExport(read, file.info, kInitializeExport);
        const auto beacon = FindExport(read, file.info, kBeaconExport);
        ok = initialize.kind == ExportLookup::Kind::Address && beacon.kind == ExportLookup::Kind::Address;
        file.initialize_rva = initialize.rva;
        file.beacon_rva = beacon.rva;
        if (!ok) error = "the runtime file lacks the Initialize or RuntimeBeacon export";
    }
    if (ok) {
        // The beacon is constant-initialized data, so the file image carries the
        // build's protocol and runtime versions. Check them before any load.
        RuntimeBeacon constant{};
        ok = read(file.beacon_rva, &constant, sizeof(constant)) &&
             std::memcmp(constant.magic, kBeaconMagic, sizeof(kBeaconMagic)) == 0 &&
             constant.size == sizeof(RuntimeBeacon) && constant.layout == kBeaconLayout &&
             constant.stage == Stage::Dormant && constant.sequence == 0 && constant.session_id == 0;
        if (!ok) {
            error = "the runtime file's beacon is missing or malformed";
        } else if (constant.protocol_version != kVersion || constant.runtime_version != kRuntimeVersion) {
            ok = false;
            error = "the runtime file reports protocol " + std::to_string(constant.protocol_version) +
                    ", version " + Hex32(constant.runtime_version) + "; this launcher requires protocol " +
                    std::to_string(kVersion) + ", version " + Hex32(kRuntimeVersion);
        }
    }
    FreeLibrary(mapped);
    return ok;
}

// ----- Beacon -------------------------------------------------------------

bool ReadBeacon(HANDLE process, std::uint32_t address, RuntimeBeacon& beacon) {
    for (int attempt = 0; attempt < 100; ++attempt) {
        RuntimeBeacon first{}, second{};
        SIZE_T read = 0;
        const void* source = reinterpret_cast<const void*>(std::uintptr_t{address});
        if (!ReadProcessMemory(process, source, &first, sizeof(first), &read) || read != sizeof(first)) return false;
        if ((first.sequence & 1) != 0) {
            Sleep(1);
            continue;
        }
        if (!ReadProcessMemory(process, source, &second, sizeof(second), &read) || read != sizeof(second)) {
            return false;
        }
        if (std::memcmp(&first, &second, sizeof(first)) == 0) {
            std::memcpy(&beacon, &first, sizeof(beacon));
            return true;
        }
    }
    return false;
}

const char* StageName(Stage stage) {
    switch (stage) {
        case Stage::Dormant: return "Dormant";
        case Stage::LocalReady: return "LocalReady";
        case Stage::Initializing: return "Initializing";
        case Stage::GameReady: return "GameReady";
        case Stage::Faulted: return "Faulted";
    }
    return "Unknown";
}

const char* FailureName(Failure failure) {
    switch (failure) {
        case Failure::None: return "none";
        case Failure::HostNameMismatch: return "host executable name mismatch";
        case Failure::HostBaseMismatch: return "host image base mismatch";
        case Failure::HostHeaderMismatch: return "host PE header mismatch";
        case Failure::HostHashMismatch: return "host executable hash mismatch";
        case Failure::HostHashUnavailable: return "host executable could not be hashed";
        case Failure::LiveBytesMismatch: return "live code bytes differ from stock";
        case Failure::TokenUnavailable: return "random session token unavailable";
        case Failure::EndpointCreateFailed: return "endpoint pipe creation failed";
        case Failure::EndpointThreadFailed: return "endpoint thread creation failed";
        case Failure::InternalError: return "internal error during initialization";
        case Failure::HookConflict: return "dispatcher entry already modified";
        case Failure::HookInitializeFailed: return "hook library initialization failed";
        case Failure::HookCreateFailed: return "dispatcher trampoline creation failed";
        case Failure::HookEnableFailed: return "dispatcher activation failed";
    }
    return "unknown failure";
}

// ----- Bootstrap ledger ------------------------------------------------------
//
// A named section records remote bootstrap threads for one game process
// (PID + creation time). A handle is duplicated into the game so the record
// outlives a launcher that exits or crashes mid-bootstrap. A named mutex
// serializes launchers; an abandoned mutex marks an interrupted bootstrap.

using detail::kLedgerLayout;
using detail::kLedgerMagic;
using detail::Ledger;
using detail::LedgerName;
using detail::LedgerState;

// Security attributes for the per-session ledger and lock: the token user
// only, with a medium mandatory label. With default security an elevated
// launcher would create them admin-only, and the ledger handle duplicated into
// the game would keep that copy alive, locking out later unelevated launchers.
class SessionObjectSecurity {
public:
    SessionObjectSecurity() {
        if (pmw3_trainer::BuildUserOnlySecurity(descriptor_, true)) attributes_.lpSecurityDescriptor = descriptor_;
    }
    ~SessionObjectSecurity() {
        if (descriptor_ != nullptr) LocalFree(descriptor_);
    }
    SessionObjectSecurity(const SessionObjectSecurity&) = delete;
    SessionObjectSecurity& operator=(const SessionObjectSecurity&) = delete;
    // nullptr when the descriptor could not be built; creation then fails closed.
    SECURITY_ATTRIBUTES* get() { return descriptor_ != nullptr ? &attributes_ : nullptr; }

private:
    PSECURITY_DESCRIPTOR descriptor_ = nullptr;
    SECURITY_ATTRIBUTES attributes_{sizeof(SECURITY_ATTRIBUTES), nullptr, FALSE};
};

class LedgerView {
public:
    ~LedgerView() {
        if (view_ != nullptr) UnmapViewOfFile(view_);
    }

    // create == false opens only an existing record (status-only queries).
    bool Open(DWORD pid, std::uint64_t creation, bool create) {
        const auto name = LedgerName(L"bootstrap", pid, creation);
        if (create) {
            SessionObjectSecurity security;
            if (security.get() == nullptr) return false;
            mapping_.reset(CreateFileMappingW(INVALID_HANDLE_VALUE, security.get(), PAGE_READWRITE, 0, 4096,
                                              name.c_str()));
        } else {
            mapping_.reset(OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, name.c_str()));
        }
        if (mapping_ == nullptr) return false;
        view_ = static_cast<Ledger*>(MapViewOfFile(mapping_.get(), FILE_MAP_READ | FILE_MAP_WRITE, 0, 0,
                                                   sizeof(Ledger)));
        if (view_ == nullptr) return false;
        if (create && view_->layout == 0) {
            std::memcpy(view_->magic, kLedgerMagic, sizeof(kLedgerMagic));
            view_->layout = kLedgerLayout;
        }
        return std::memcmp(view_->magic, kLedgerMagic, sizeof(kLedgerMagic)) == 0 && view_->layout == kLedgerLayout;
    }

    Ledger* operator->() const { return view_; }
    LedgerState State() const { return static_cast<LedgerState>(view_->state); }
    void SetState(LedgerState state) { InterlockedExchange(&view_->state, static_cast<LONG>(state)); }

    bool PinInto(HANDLE process) {
        if (view_->pinned_in_target != 0) return true;
        HANDLE remote = nullptr;
        if (!DuplicateHandle(GetCurrentProcess(), mapping_.get(), process, &remote, 0, FALSE,
                             DUPLICATE_SAME_ACCESS)) {
            return false;
        }
        view_->pinned_in_target = 1;
        return true;
    }

private:
    UniqueHandle mapping_;
    Ledger* view_ = nullptr;
};

class BootstrapLock {
public:
    enum class Result { Acquired, Abandoned, Busy, Failed };
    ~BootstrapLock() {
        if (owned_) ReleaseMutex(mutex_.get());
    }
    Result Acquire(DWORD pid, std::uint64_t creation, DWORD wait_ms) {
        SessionObjectSecurity security;
        if (security.get() == nullptr) return Result::Failed;
        mutex_.reset(CreateMutexW(security.get(), FALSE, LedgerName(L"bootstrap-lock", pid, creation).c_str()));
        if (mutex_ == nullptr) return Result::Failed;
        const DWORD wait = WaitForSingleObject(mutex_.get(), wait_ms);
        owned_ = wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
        if (wait == WAIT_OBJECT_0) return Result::Acquired;
        if (wait == WAIT_ABANDONED) return Result::Abandoned;
        return wait == WAIT_TIMEOUT ? Result::Busy : Result::Failed;
    }

private:
    UniqueHandle mutex_;
    bool owned_ = false;
};

enum class ThreadState { Running, Exited, Unknown };

// Identifies a recorded remote thread by ID, owning process and creation time,
// so a reused thread ID is not mistaken for the original thread. A recorded
// creation time of 0 means it could not be read; then any live thread with
// that ID in the game is treated as the original, never as exited. A query
// that fails is Unknown, never Exited.
ThreadState CheckRemoteThread(DWORD thread_id, std::uint64_t creation, DWORD pid) {
    if (thread_id == 0) return ThreadState::Exited;
    const UniqueHandle thread(OpenThread(SYNCHRONIZE | THREAD_QUERY_LIMITED_INFORMATION, FALSE, thread_id));
    if (thread == nullptr) {
        return GetLastError() == ERROR_INVALID_PARAMETER ? ThreadState::Exited : ThreadState::Unknown;
    }
    const DWORD owner = GetProcessIdOfThread(thread.get());
    if (owner == 0) return ThreadState::Unknown;
    if (owner != pid) return ThreadState::Exited;
    FILETIME created{}, exited{}, kernel{}, user{};
    if (!GetThreadTimes(thread.get(), &created, &exited, &kernel, &user)) return ThreadState::Unknown;
    if (creation != 0 && FileTimeValue(created) != creation) return ThreadState::Exited;
    return WaitForSingleObject(thread.get(), 0) == WAIT_OBJECT_0 ? ThreadState::Exited : ThreadState::Running;
}

enum class Reconcile { Clear, Pending, Unrecoverable };

// Pending while a recorded, resumed thread may still use its argument buffer.
// A thread that is still alive but was never confirmed as resumed has an
// unknown execution history: a suspend count cannot show whether it ran, so
// it is never suspended, resumed or terminated here. Its thread and buffer
// are preserved and the game must be restarted unless it exits on its own.
// may_free == false (status-only) observes without changing anything.
Reconcile ReconcileCall(HANDLE process, DWORD pid, LedgerView& ledger, bool may_free, const char* name,
                        std::uint32_t& thread_id, std::uint64_t creation, std::uint32_t& argument,
                        std::uint32_t resumed, LedgerState finished, std::vector<std::string>& notes) {
    const ThreadState state = CheckRemoteThread(thread_id, creation, pid);
    if (state != ThreadState::Exited && resumed == 0) {
        notes.push_back(std::string("An earlier ") + name +
                        " bootstrap thread is still present but was never confirmed as started. It was left "
                        "untouched. Restart the game before attaching again.");
        return Reconcile::Unrecoverable;
    }
    if (state != ThreadState::Exited) {
        notes.push_back(std::string("An earlier ") + name + " bootstrap thread is still running in the game.");
        return Reconcile::Pending;
    }
    if (may_free) {
        if (argument != 0) {
            // Clear the record first: a crash in between leaks the buffer
            // instead of letting a later attempt free a reused address.
            const std::uint32_t address = argument;
            InterlockedExchange(reinterpret_cast<volatile LONG*>(&argument), 0);
            VirtualFreeEx(process, reinterpret_cast<void*>(std::uintptr_t{address}), 0, MEM_RELEASE);
            notes.push_back(std::string("Reconciled an earlier timed-out ") + name +
                            " request; its argument buffer was released.");
        }
        thread_id = 0;
        ledger.SetState(finished);
    }
    return Reconcile::Clear;
}

Reconcile ReconcileLedger(HANDLE process, DWORD pid, LedgerView& ledger, bool may_free,
                          std::vector<std::string>& notes) {
    if (ledger.State() == LedgerState::LoadRequested) {
        const Reconcile result = ReconcileCall(process, pid, ledger, may_free, "LoadLibraryW", ledger->load_thread_id,
                                               ledger->load_thread_creation, ledger->load_argument,
                                               ledger->load_resumed, LedgerState::LoadFinished, notes);
        if (result != Reconcile::Clear) return result;
    }
    if (ledger.State() == LedgerState::InitRequested) {
        return ReconcileCall(process, pid, ledger, may_free, "Initialize", ledger->init_thread_id,
                             ledger->init_thread_creation, ledger->init_argument, ledger->init_resumed,
                             LedgerState::InitFinished, notes);
    }
    return Reconcile::Clear;
}

enum class RemoteCall { Finished, TimedOut, Failed };

// Runs one bounded bootstrap call. The thread is created suspended so its
// identity is recorded before it can execute. On timeout the argument stays
// allocated; ReconcileLedger frees it once the thread is proven to have exited.
// `record` is called with Created (before resuming), Resumed (after
// ResumeThread succeeds) and Freed (argument released; address is 0).
enum class CallPhase { Created, Resumed, Freed };
using RecordCall = std::function<void(CallPhase phase, std::uint32_t thread_id, std::uint64_t creation,
                                      std::uint32_t argument)>;

RemoteCall CallRemote(HANDLE process, std::uint32_t function, const void* argument, std::size_t size,
                      DWORD timeout_ms, const RecordCall& record, DWORD& exit_code, DWORD& error) {
    void* remote = VirtualAllocEx(process, nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (remote == nullptr) {
        error = GetLastError();
        return RemoteCall::Failed;
    }
    SIZE_T written = 0;
    if (!WriteProcessMemory(process, remote, argument, size, &written) || written != size) {
        error = GetLastError();
        VirtualFreeEx(process, remote, 0, MEM_RELEASE);
        return RemoteCall::Failed;
    }
    DWORD thread_id = 0;
    const UniqueHandle thread(CreateRemoteThread(process, nullptr, 0,
                                                 reinterpret_cast<LPTHREAD_START_ROUTINE>(std::uintptr_t{function}),
                                                 remote, CREATE_SUSPENDED, &thread_id));
    if (thread == nullptr) {
        error = GetLastError();
        VirtualFreeEx(process, remote, 0, MEM_RELEASE);
        return RemoteCall::Failed;
    }
    FILETIME created{}, exited{}, kernel{}, user{};
    const bool timed = GetThreadTimes(thread.get(), &created, &exited, &kernel, &user) != 0;
    const auto remote_address = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(remote));
    const std::uint64_t creation = timed ? FileTimeValue(created) : 0;
    record(CallPhase::Created, thread_id, creation, remote_address);
    if (!timed || creation == 0) {
        // Without a creation time the thread cannot be identified later. Leave
        // it suspended and unconfirmed (never terminated): the next attempt
        // reports RestartRequired while it exists.
        error = timed ? ERROR_INVALID_DATA : GetLastError();
        return RemoteCall::Failed;
    }
    if (ResumeThread(thread.get()) == static_cast<DWORD>(-1)) {
        // Never terminate a bootstrap thread. The record stays unconfirmed, so
        // the next attempt reports RestartRequired unless the thread exits.
        error = GetLastError();
        return RemoteCall::Failed;
    }
    record(CallPhase::Resumed, thread_id, creation, remote_address);
    const DWORD wait = WaitForSingleObject(thread.get(), timeout_ms);
    if (wait != WAIT_OBJECT_0) {
        error = ERROR_TIMEOUT;
        return RemoteCall::TimedOut;
    }
    GetExitCodeThread(thread.get(), &exit_code);
    // Clear the record first: a crash in between leaks the buffer instead of
    // letting a later attempt free a reused address.
    record(CallPhase::Freed, thread_id, creation, 0);
    VirtualFreeEx(process, remote, 0, MEM_RELEASE);
    return RemoteCall::Finished;
}

// ----- Attachment steps ---------------------------------------------------

struct Context {
    const Options& options;
    Report& report;
    HANDLE process = nullptr;
    std::vector<ModuleInfo> modules;
    LedgerView ledger;
    bool owned_conflict = false;
    bool deferred_dispatcher_spans = false;
    bool can_bootstrap = false;  // process carries write and thread rights.
};

Report& Finish(Report& report, Outcome outcome, const std::string& note = {}, DWORD error = ERROR_SUCCESS) {
    report.outcome = outcome;
    if (!note.empty()) report.notes.push_back(note);
    if (error != ERROR_SUCCESS) report.win32_error = error;
    return report;
}

bool RefreshModules(Context& context) {
    DWORD error = 0;
    if (!EnumerateModules(context.process, context.modules, error)) {
        Finish(context.report, ProcessExited(context.process) ? Outcome::ProcessExited : Outcome::NotReadyYet,
               "Module enumeration failed.", error);
        return false;
    }
    return true;
}

std::vector<const ModuleInfo*> RuntimeModules(const Context& context) {
    std::vector<const ModuleInfo*> result;
    for (const auto& module : context.modules) {
        if (SameText(module.name, kRuntimeFilename)) result.push_back(&module);
    }
    return result;
}

void ConnectEndpoint(Context& context, const RuntimeBeacon& beacon) {
    Session& session = context.report.session;
    session.session_id = beacon.session_id;
    std::memcpy(session.token, beacon.token, sizeof(session.token));
    std::string error;
    if (!QueryEndpoint(session, context.report.status, error)) {
        Finish(context.report,
               WaitForSingleObject(context.process, kExitSettleMs) == WAIT_OBJECT_0 ? Outcome::ProcessExited
                                                                                     : Outcome::EndpointFailed,
               "Endpoint query failed: " + error);
        return;
    }
    context.report.has_status = true;
    if (context.deferred_dispatcher_spans &&
        (context.report.status.hooks_expected != context.options.profile->dispatcher_rvas.size() ||
         context.report.status.hooks_installed != context.options.profile->dispatcher_rvas.size() ||
         context.report.status.hooks_mismatched != 0)) {
        context.owned_conflict = true;
        context.report.conflicts.push_back(
            "The loaded runtime does not own all expected persistent hook jumps exactly.");
    }
    if (context.report.status.live_spans_mismatched != 0 || context.report.status.hooks_mismatched != 0) {
        context.owned_conflict = true;
    }
    if (context.owned_conflict) {
        Finish(context.report, Outcome::ConflictingModification,
               "The runtime answered, but trainer-owned code has been modified by another tool.");
        return;
    }
    Finish(context.report, Outcome::Ready);
}

bool RunInitialize(Context& context, std::uint32_t runtime_base, std::uint32_t initialize_rva) {
    Report& report = context.report;
    const std::uint32_t function = runtime_base + initialize_rva;
    if (!IsExecutableImageAddress(context.process, function)) {
        Finish(report, Outcome::IncompatibleRuntime, "The runtime Initialize export is not executable image code.");
        return false;
    }
    const InitializeRequest request{sizeof(InitializeRequest), kVersion, Mode::Game, GetCurrentProcessId(),
                                    kRequestFlagsNone, 0};
    if (!context.ledger.PinInto(context.process)) {
        Finish(report, Outcome::Failed, "Could not record the bootstrap ledger in the game.", GetLastError());
        return false;
    }
    LedgerView& ledger = context.ledger;
    const RecordCall record = [&ledger](CallPhase phase, std::uint32_t thread_id, std::uint64_t creation,
                                        std::uint32_t argument) {
        if (phase == CallPhase::Created) {
            ledger->init_thread_id = thread_id;
            ledger->init_thread_creation = creation;
            ledger->init_argument = argument;
            ledger->init_resumed = 0;
            ledger.SetState(LedgerState::InitRequested);
        } else if (phase == CallPhase::Resumed) {
            InterlockedExchange(reinterpret_cast<volatile LONG*>(&ledger->init_resumed), 1);
        } else {
            ledger->init_argument = 0;
        }
    };
    DWORD exit_code = 0, error = 0;
    const RemoteCall call = CallRemote(context.process, function, &request, sizeof(request),
                                       context.options.init_timeout_ms, record, exit_code, error);
    if (call == RemoteCall::TimedOut) {
        Finish(report, Outcome::BootstrapPending,
               "Initialize did not finish within " + std::to_string(context.options.init_timeout_ms) +
                   " ms. It was not repeated; attach again to reconcile.", error);
        return false;
    }
    // A failed call whose thread could not be confirmed gone keeps its record.
    if (ledger->init_argument == 0) context.ledger.SetState(LedgerState::InitFinished);
    if (call == RemoteCall::Failed) {
        Finish(report, Outcome::BootstrapFailed, "Could not start the Initialize bootstrap thread.", error);
        return false;
    }
    const auto result = static_cast<Result>(exit_code);
    if (result == Result::Ok) {
        report.initialized = true;
        report.notes.push_back("Runtime initialized in the game process.");
    } else if (result == Result::AlreadyInitialized) {
        report.notes.push_back("Runtime was already initialized by another caller.");
    } else if (result == Result::UnsupportedHost || result == Result::EndpointFailed ||
               result == Result::InternalError || result == Result::HookFailed) {
        report.notes.push_back("Runtime rejected initialization; reading its failure.");
    } else {
        Finish(report, Outcome::BootstrapFailed,
               "Initialize returned protocol result " + std::to_string(exit_code) + ".");
        return false;
    }
    return true;
}

void ConnectRuntime(Context& context, const ModuleInfo& module) {
    Report& report = context.report;
    Session& session = report.session;
    session.runtime_base = module.base;
    report.notes.push_back("Runtime module at " + Hex32(module.base) + ": " + Narrow(module.path));

    const auto read = RemoteReader(context.process, module.base);
    ImageInfo remote;
    if (!ReadImageInfo(read, remote)) {
        Finish(report, Outcome::IncompatibleRuntime, "Cannot read the loaded runtime's PE headers.");
        return;
    }
    const auto beacon_export = FindExport(read, remote, kBeaconExport);
    const auto initialize_export = FindExport(read, remote, kInitializeExport);
    if (beacon_export.kind != ExportLookup::Kind::Address || initialize_export.kind != ExportLookup::Kind::Address) {
        Finish(report, Outcome::IncompatibleRuntime,
               "A module named " + Narrow(kRuntimeFilename) + " lacks the required protocol exports. Restart the game.");
        return;
    }
    // Fail closed: the expected build identity comes from the launcher's own
    // verified runtime file. Without it the loaded module cannot be trusted.
    RuntimeFile local;
    std::string file_error = "no runtime path was supplied";
    if (context.options.runtime_path.empty() ||
        !InspectRuntimeFile(FullPath(context.options.runtime_path), local, file_error)) {
        Finish(report, Outcome::RuntimeFileInvalid,
               "Cannot verify the loaded runtime: the launcher's own runtime file is unusable (" + file_error +
                   "). Keep pmw3-trainer.Runtime.dll beside pmw3-trainer.exe.");
        return;
    }
    if (local.info.time_date_stamp != remote.time_date_stamp || local.info.size_of_image != remote.size_of_image ||
        local.beacon_rva != beacon_export.rva || local.initialize_rva != initialize_export.rva) {
        Finish(report, Outcome::IncompatibleRuntime,
               "A different runtime build is loaded in the game. Restart the game to use this launcher's runtime.");
        return;
    }

    RuntimeBeacon beacon{};
    const std::uint32_t beacon_address = module.base + beacon_export.rva;
    if (!ReadBeacon(context.process, beacon_address, beacon) ||
        std::memcmp(beacon.magic, kBeaconMagic, sizeof(kBeaconMagic)) != 0 || beacon.size != sizeof(beacon) ||
        beacon.layout != kBeaconLayout) {
        Finish(report, Outcome::IncompatibleRuntime, "The loaded runtime's beacon is unreadable or unrecognized.");
        return;
    }
    if (beacon.protocol_version != kVersion || beacon.runtime_version != kRuntimeVersion) {
        Finish(report, Outcome::IncompatibleRuntime,
               "Loaded runtime reports protocol " + std::to_string(beacon.protocol_version) + ", version " +
                   Hex32(beacon.runtime_version) + "; this launcher requires protocol " + std::to_string(kVersion) +
                   ", version " + Hex32(kRuntimeVersion) + ". Restart the game.");
        return;
    }

    if (beacon.stage == Stage::Dormant) {
        if (!context.options.allow_injection) {
            Finish(report, Outcome::BootstrapPending,
                   "The runtime is loaded but not initialized. Run the launcher without --status to initialize it.");
            return;
        }
        if (!context.can_bootstrap) {
            // The read-only probe could not read the stage earlier. Never
            // initialize through a handle opened without bootstrap rights.
            Finish(report, Outcome::BootstrapPending,
                   "The runtime is loaded but not initialized, and this attempt opened the game read-only. "
                   "Attach again to initialize it.");
            return;
        }
        if (!RunInitialize(context, module.base, initialize_export.rva)) return;
        if (!ReadBeacon(context.process, beacon_address, beacon)) {
            Finish(report, Outcome::Failed, "Cannot reread the runtime beacon after initialization.");
            return;
        }
    }
    if (beacon.stage == Stage::Initializing) {
        const ULONGLONG deadline = GetTickCount64() + context.options.init_timeout_ms;
        while (beacon.stage == Stage::Initializing && GetTickCount64() < deadline) {
            Sleep(50);
            if (!ReadBeacon(context.process, beacon_address, beacon)) break;
        }
        if (beacon.stage == Stage::Initializing) {
            Finish(report, Outcome::BootstrapPending, "The runtime is still initializing.");
            return;
        }
    }
    switch (beacon.stage) {
        case Stage::GameReady: break;
        case Stage::Faulted:
            Finish(report, Outcome::RuntimeFaulted,
                   std::string("The runtime refused this game process: ") + FailureName(beacon.failure) +
                       ". Restart the game after resolving it.");
            return;
        case Stage::LocalReady:
            Finish(report, Outcome::IncompatibleRuntime, "The loaded runtime was initialized in local mode.");
            return;
        default:
            Finish(report, Outcome::IncompatibleRuntime,
                   std::string("Unexpected runtime stage ") + StageName(beacon.stage) + ".");
            return;
    }
    if (beacon.host_pid != session.pid || beacon.host_creation_time != session.creation_time || beacon.session_id == 0) {
        Finish(report, Outcome::IncompatibleRuntime, "The runtime beacon describes a different process session.");
        return;
    }
    report.reconnected = !report.initialized;
    if (report.reconnected) report.notes.push_back("Reconnected to the existing runtime session.");
    ConnectEndpoint(context, beacon);
}

void LoadRuntime(Context& context) {
    Report& report = context.report;
    const Options& options = context.options;
    const std::wstring path = FullPath(options.runtime_path);
    if (path.empty() || path.size() < 3 || path[1] != L':' || GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        Finish(report, Outcome::RuntimeFileInvalid, "The runtime DLL must exist at an absolute local path.");
        return;
    }
    RuntimeFile file;
    std::string error_text;
    if (!InspectRuntimeFile(path, file, error_text)) {
        Finish(report, Outcome::RuntimeFileInvalid, error_text);
        return;
    }
    std::uint32_t load_library = 0;
    if (!ResolveRemoteExport(context.process, context.modules, L"kernel32.dll", "LoadLibraryW", load_library,
                             error_text)) {
        Finish(report, Outcome::NotReadyYet, "Cannot resolve LoadLibraryW in the game: " + error_text);
        return;
    }
    if (!IsExecutableImageAddress(context.process, load_library)) {
        Finish(report, Outcome::Failed, "The resolved remote LoadLibraryW is not executable image code.");
        return;
    }
    if (!context.ledger.PinInto(context.process)) {
        Finish(report, Outcome::Failed, "Could not record the bootstrap ledger in the game.", GetLastError());
        return;
    }
    ++context.ledger->load_attempts;
    const std::size_t bytes = (path.size() + 1) * sizeof(wchar_t);
    LedgerView& ledger = context.ledger;
    const RecordCall record = [&ledger](CallPhase phase, std::uint32_t thread_id, std::uint64_t creation,
                                        std::uint32_t argument) {
        if (phase == CallPhase::Created) {
            ledger->load_thread_id = thread_id;
            ledger->load_thread_creation = creation;
            ledger->load_argument = argument;
            ledger->load_resumed = 0;
            ledger.SetState(LedgerState::LoadRequested);
        } else if (phase == CallPhase::Resumed) {
            InterlockedExchange(reinterpret_cast<volatile LONG*>(&ledger->load_resumed), 1);
        } else {
            ledger->load_argument = 0;
        }
    };
    DWORD exit_code = 0, error = 0;
    const RemoteCall call = CallRemote(context.process, load_library, path.c_str(), bytes, options.load_timeout_ms,
                                       record, exit_code, error);
    if (call == RemoteCall::TimedOut) {
        report.injected = true;
        Finish(report, Outcome::BootstrapPending,
               "LoadLibraryW did not finish within " + std::to_string(options.load_timeout_ms) +
                   " ms. It was not repeated; attach again to reconcile.", error);
        return;
    }
    if (call == RemoteCall::Failed) {
        // A failed call whose thread could not be confirmed gone keeps its record.
        if (ledger->load_argument == 0) context.ledger.SetState(LedgerState::LoadFailed);
        Finish(report, Outcome::BootstrapFailed, "Could not start the LoadLibraryW bootstrap thread.", error);
        return;
    }
    if (!RefreshModules(context)) return;
    const ModuleInfo* loaded = nullptr;
    for (const ModuleInfo* module : RuntimeModules(context)) {
        if (SameText(FullPath(module->path), path)) loaded = module;
    }
    if (loaded == nullptr) {
        context.ledger.SetState(LedgerState::LoadFailed);
        Finish(report, Outcome::BootstrapFailed,
               "LoadLibraryW returned " + Hex32(exit_code) + " and the runtime module is not present in the game.");
        return;
    }
    context.ledger.SetState(LedgerState::LoadFinished);
    report.injected = true;
    if (exit_code != loaded->base) {
        report.notes.push_back("LoadLibraryW returned " + Hex32(exit_code) + ", enumerated base is " +
                               Hex32(loaded->base) + "; using the enumerated module.");
    }
    ConnectRuntime(context, *loaded);
}

constexpr DWORD kReadAccess = PROCESS_QUERY_INFORMATION | PROCESS_VM_READ | SYNCHRONIZE;
constexpr DWORD kBootstrapAccess =
    kReadAccess | PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_CREATE_THREAD | PROCESS_DUP_HANDLE;

// Reads a loaded runtime's stage through any readable handle.
bool PeekRuntimeStage(HANDLE process, const ModuleInfo& module, Stage& stage) {
    const auto read = RemoteReader(process, module.base);
    ImageInfo info;
    if (!ReadImageInfo(read, info)) return false;
    const auto beacon_export = FindExport(read, info, kBeaconExport);
    if (beacon_export.kind != ExportLookup::Kind::Address) return false;
    RuntimeBeacon beacon{};
    if (!ReadBeacon(process, module.base + beacon_export.rva, beacon) ||
        std::memcmp(beacon.magic, kBeaconMagic, sizeof(kBeaconMagic)) != 0) {
        return false;
    }
    stage = beacon.stage;
    return true;
}

// Decides, from read-only observations, whether this attempt may have to
// load, initialize or reconcile, which needs write and thread rights. A single
// runtime past Dormant with no recorded call in flight is reconnected through
// the read-only handle. Anything uncertain takes the bootstrap path, where the
// lock and ledger reconciliation re-check it.
//
// A ledger this launcher may not open (for example one an elevated launcher of
// an older build created) is unknowable, but a runtime already past Dormant
// needs no bootstrap, so it is still reconnected read-only. Reconnection
// frees, creates and resumes nothing.
bool NeedsBootstrapRights(Context& context) {
    const Session& session = context.report.session;
    bool ledger_denied = false;
    {
        const UniqueHandle mapping(OpenFileMappingW(FILE_MAP_READ, FALSE,
                                                    LedgerName(L"bootstrap", session.pid, session.creation_time).c_str()));
        if (mapping == nullptr) {
            const DWORD error = GetLastError();
            if (error == ERROR_ACCESS_DENIED) {
                ledger_denied = true;
            } else if (error != ERROR_FILE_NOT_FOUND) {
                return true;
            }
        } else {
            const auto* view = static_cast<const Ledger*>(MapViewOfFile(mapping.get(), FILE_MAP_READ, 0, 0,
                                                                        sizeof(Ledger)));
            if (view == nullptr) return true;
            const bool valid = std::memcmp(view->magic, kLedgerMagic, sizeof(kLedgerMagic)) == 0 &&
                               view->layout == kLedgerLayout;
            const auto state = static_cast<LedgerState>(view->state);
            UnmapViewOfFile(view);
            if (!valid || state == LedgerState::LoadRequested || state == LedgerState::InitRequested) return true;
        }
    }
    const auto runtimes = RuntimeModules(context);
    if (runtimes.empty()) return true;
    if (runtimes.size() > 1) return false;  // Reported as IncompatibleRuntime without bootstrap rights.
    Stage stage = Stage::Dormant;
    if (!PeekRuntimeStage(context.process, *runtimes.front(), stage)) return false;  // ConnectRuntime reports it.
    if (stage == Stage::Dormant) return true;
    if (ledger_denied) {
        context.report.notes.push_back(
            "The bootstrap ledger for this game session is not accessible to this launcher (an elevated launcher "
            "may have created it). The runtime is already initialized, so it is reconnected read-only.");
    }
    return false;
}

// Reopens the game with bootstrap rights and confirms it is the same process.
bool OpenBootstrapHandle(Context& context) {
    Report& report = context.report;
    HANDLE raw = OpenProcess(kBootstrapAccess, FALSE, report.session.pid);
    if (raw == nullptr) {
        const DWORD error = GetLastError();
        Finish(report, error == ERROR_ACCESS_DENIED ? Outcome::AccessDenied : Outcome::Failed,
               "Cannot open the game with the rights needed to load or initialize the runtime.", error);
        return false;
    }
    report.session.process.reset(raw, HandleCloser{});
    context.process = raw;
    std::uint64_t creation = 0;
    if (!QueryCreationTime(raw, creation) || creation != report.session.creation_time) {
        Finish(report, Outcome::ProcessExited, "The PID now belongs to a different process.");
        return false;
    }
    context.can_bootstrap = true;
    report.bootstrap_access = true;
    report.notes.push_back("Opened the game with write and thread rights to bootstrap the runtime.");
    return true;
}

// The returned session keeps only what exit detection needs.
void ReduceSessionHandle(Session& session) {
    if (!session.process) return;
    HANDLE reduced = nullptr;
    if (DuplicateHandle(GetCurrentProcess(), session.process.get(), GetCurrentProcess(), &reduced,
                        SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, 0)) {
        session.process.reset(reduced, HandleCloser{});
    }
}

}  // namespace

const char* OutcomeName(Outcome outcome) {
    switch (outcome) {
        case Outcome::Ready: return "Ready";
        case Outcome::NotAttached: return "NotAttached";
        case Outcome::ProcessExited: return "ProcessExited";
        case Outcome::AccessDenied: return "AccessDenied";
        case Outcome::WrongExecutable: return "WrongExecutable";
        case Outcome::WrongArchitecture: return "WrongArchitecture";
        case Outcome::WrongHash: return "WrongHash";
        case Outcome::WrongImage: return "WrongImage";
        case Outcome::NotReadyYet: return "NotReadyYet";
        case Outcome::ConflictingModification: return "ConflictingModification";
        case Outcome::ConflictingModule: return "ConflictingModule";
        case Outcome::IncompatibleRuntime: return "IncompatibleRuntime";
        case Outcome::RuntimeFaulted: return "RuntimeFaulted";
        case Outcome::BootstrapPending: return "BootstrapPending";
        case Outcome::BootstrapBusy: return "BootstrapBusy";
        case Outcome::BootstrapFailed: return "BootstrapFailed";
        case Outcome::EndpointFailed: return "EndpointFailed";
        case Outcome::RuntimeFileInvalid: return "RuntimeFileInvalid";
        case Outcome::Failed: return "Failed";
        case Outcome::RestartRequired: return "RestartRequired";
    }
    return "Unknown";
}

std::vector<Candidate> FindCandidates(const std::wstring& executable_name) {
    std::vector<Candidate> result;
    const UniqueHandle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (snapshot.get() == INVALID_HANDLE_VALUE) return result;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (!Process32FirstW(snapshot.get(), &entry)) return result;
    do {
        if (!SameText(entry.szExeFile, executable_name)) continue;
        Candidate candidate;
        candidate.pid = entry.th32ProcessID;
        const UniqueHandle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID));
        if (process == nullptr || !QueryImagePath(process.get(), candidate.path) ||
            !QueryCreationTime(process.get(), candidate.creation_time)) {
            candidate.error = GetLastError();
        }
        result.push_back(std::move(candidate));
    } while (Process32NextW(snapshot.get(), &entry));
    return result;
}

Selection SelectCandidate(const std::vector<Candidate>& candidates, DWORD requested_pid, Candidate& chosen) {
    if (requested_pid != 0) {
        for (const auto& candidate : candidates) {
            if (candidate.pid == requested_pid) {
                chosen = candidate;
                return Selection::One;
            }
        }
        return Selection::NotFound;
    }
    if (candidates.empty()) return Selection::None;
    if (candidates.size() > 1) return Selection::Multiple;
    chosen = candidates.front();
    return Selection::One;
}

namespace {

Report AttachImpl(DWORD pid, const Options& options) {
    Report report;
    report.session.pid = pid;
    if (options.profile == nullptr || pid == 0) {
        return Finish(report, Outcome::Failed, "No profile or process was supplied.");
    }
    const GameProfile& profile = *options.profile;

    // 1. Identity through a limited handle; this works across integrity levels.
    const UniqueHandle limited(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid));
    if (limited == nullptr) {
        const DWORD error = GetLastError();
        if (error == ERROR_INVALID_PARAMETER) {
            return Finish(report, Outcome::ProcessExited, "No process has this PID.", error);
        }
        return Finish(report, error == ERROR_ACCESS_DENIED ? Outcome::AccessDenied : Outcome::Failed,
                      "Cannot query the process.", error);
    }
    if (ProcessExited(limited.get())) return Finish(report, Outcome::ProcessExited, "The process has exited.");
    if (!QueryImagePath(limited.get(), report.session.image_path) ||
        !QueryCreationTime(limited.get(), report.session.creation_time)) {
        const DWORD error = GetLastError();
        // A process being torn down can no longer report its image path.
        if (WaitForSingleObject(limited.get(), kExitSettleMs) == WAIT_OBJECT_0) {
            return Finish(report, Outcome::ProcessExited, "The process exited while it was being identified.");
        }
        return Finish(report, Outcome::Failed, "Cannot read the process path or creation time.", error);
    }
    report.notes.push_back("Process " + std::to_string(pid) + ": " + Narrow(report.session.image_path));
    if (!SameText(FileName(report.session.image_path), profile.executable_name)) {
        return Finish(report, Outcome::WrongExecutable,
                      "The process is not " + Narrow(profile.executable_name) + ".");
    }
    std::string architecture;
    if (!IsX86Process(limited.get(), architecture)) {
        return Finish(report, Outcome::WrongArchitecture, "The process is not x86 (" + architecture + ").");
    }
    FILETIME now_time{};
    GetSystemTimeAsFileTime(&now_time);
    const std::uint64_t now = FileTimeValue(now_time);
    const std::uint64_t age_ms = now > report.session.creation_time ? (now - report.session.creation_time) / 10000 : 0;
    if (age_ms < options.min_process_age_ms) {
        return Finish(report, Outcome::NotReadyYet,
                      "The process started " + std::to_string(age_ms) + " ms ago; waiting for startup to settle.");
    }
    const DWORD own_rid = IntegrityRid(GetCurrentProcess());
    const DWORD game_rid = IntegrityRid(limited.get());
    if (game_rid != 0 && own_rid != game_rid) {
        report.notes.push_back("Integrity levels differ (launcher " + Hex32(own_rid) + ", game " + Hex32(game_rid) +
                               "). Run the launcher at the game's level.");
    }

    // 2. File identity.
    Sha256 digest{};
    std::uint64_t file_size = 0;
    DWORD hash_error = 0;
    if (!HashFile(report.session.image_path, digest, file_size, hash_error)) {
        return Finish(report, Outcome::Failed, "Cannot hash the game executable.", hash_error);
    }
    if (profile.require_hash && (digest != profile.sha256 || (profile.file_size != 0 && file_size != profile.file_size))) {
        return Finish(report, Outcome::WrongHash,
                      "Unsupported executable: SHA-256 " + ToHex(digest.data(), digest.size()) + ", " +
                          std::to_string(file_size) + " bytes. Nothing was loaded.");
    }
    std::vector<std::uint8_t> file_headers(0x1000);
    {
        const UniqueHandle file(CreateFileW(report.session.image_path.c_str(), GENERIC_READ,
                                            FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr));
        DWORD read = 0;
        if (file.get() == INVALID_HANDLE_VALUE ||
            !ReadFile(file.get(), file_headers.data(), static_cast<DWORD>(file_headers.size()), &read, nullptr)) {
            return Finish(report, Outcome::Failed, "Cannot read the executable headers.", GetLastError());
        }
        file_headers.resize(read);
    }
    const ImageReader file_reader = [&file_headers](std::uint32_t rva, void* output, std::size_t size) {
        if (rva > file_headers.size() || size > file_headers.size() - rva) return false;
        std::memcpy(output, file_headers.data() + rva, size);
        return true;
    };
    ImageInfo file_info;
    if (!ReadImageInfo(file_reader, file_info) || file_info.machine != profile.machine ||
        file_info.image_base != profile.required_base ||
        (profile.size_of_image != 0 && file_info.size_of_image != profile.size_of_image) ||
        file_info.size_of_headers > file_headers.size()) {
        return Finish(report, Outcome::WrongImage, "The executable's PE headers do not match the profile.");
    }

    // 3. Read-only working handle. Write and thread rights are requested later,
    //    only when this attempt has to bootstrap (step 6).
    HANDLE raw = OpenProcess(kReadAccess, FALSE, pid);
    if (raw == nullptr) {
        const DWORD error = GetLastError();
        return Finish(report, error == ERROR_ACCESS_DENIED ? Outcome::AccessDenied : Outcome::Failed,
                      "Cannot open the game with the access needed for attachment.", error);
    }
    report.session.process.reset(raw, HandleCloser{});
    std::uint64_t creation = 0;
    if (!QueryCreationTime(raw, creation) || creation != report.session.creation_time) {
        return Finish(report, Outcome::ProcessExited, "The PID now belongs to a different process.");
    }
    Context context{options, report, raw};

    // 4. Modules, image base and in-memory headers.
    if (!RefreshModules(context)) return report;
    const ModuleInfo& main = context.modules.front();
    if (!SameText(main.name, profile.executable_name) || main.base != profile.required_base ||
        main.size != file_info.size_of_image) {
        return Finish(report, Outcome::WrongImage,
                      "Main module " + Narrow(main.name) + " at " + Hex32(main.base) + ", size " + Hex32(main.size) +
                          " does not match the required base " + Hex32(profile.required_base) + ".");
    }
    report.session.module_base = main.base;
    if (FindModule(context.modules, L"kernel32.dll") == nullptr) {
        return Finish(report, Outcome::NotReadyYet, "kernel32.dll is not loaded in the game yet.");
    }
    std::vector<std::uint8_t> live_headers(file_info.size_of_headers);
    if (!RemoteReader(raw, main.base)(0, live_headers.data(), live_headers.size()) ||
        std::memcmp(live_headers.data(), file_headers.data(), live_headers.size()) != 0) {
        return Finish(report, Outcome::WrongImage, "The in-memory PE headers differ from the executable file.");
    }

    // 5. Loaded modules and live bytes.
    bool module_conflict = false;
    for (const auto& module : context.modules) {
        if (IsConflictingModule(module.name)) {
            module_conflict = true;
            report.conflicts.push_back("Module " + Narrow(module.name) + " owns overlapping hooks: " +
                                       Narrow(module.path));
        } else if (const char* kind = ForeignModuleKind(module.name)) {
            report.foreign.push_back(std::string(kind) + " loaded: " + Narrow(module.path));
        }
    }
    const auto reader = RemoteReader(raw, main.base);
    const SpanReport owned = VerifySpans(profile.owned_spans, reader);
    const auto loaded_runtimes = RuntimeModules(context);
    std::uint32_t deferred = 0;
    for (const auto& mismatch : owned.mismatches) {
        if (loaded_runtimes.size() == 1 &&
            IsDispatcherJumpIntoModule(profile, main.base, mismatch, *loaded_runtimes.front(), reader)) {
            context.deferred_dispatcher_spans = true;
            ++deferred;
            continue;
        }
        report.conflicts.push_back(DescribePatch(raw, main.base, mismatch, context.modules));
    }
    context.owned_conflict = owned.mismatches.size() != deferred;
    const SpanReport external = VerifySpans(profile.external_sites, reader);
    for (const auto& mismatch : external.mismatches) {
        report.foreign.push_back("Known external site changed (not trainer-owned): " +
                                 DescribePatch(raw, main.base, mismatch, context.modules));
    }
    report.notes.push_back("Verified hash, x86 image at " + Hex32(main.base) + ", headers, and " +
                           std::to_string(owned.checked - owned.mismatches.size() + deferred) + "/" +
                           std::to_string(owned.checked) + " owned live spans.");
    if (deferred != 0) {
        report.notes.push_back("Deferred " + std::to_string(deferred) +
                               " dispatcher span(s) to the compatible runtime's exact ownership report.");
    }
    if (module_conflict) {
        return Finish(report, Outcome::ConflictingModule,
                      "Unload the conflicting module by restarting the game without it.");
    }

    // 6. Decide whether bootstrap rights are needed. If so, serialize launchers
    //    and reconcile earlier bootstrap calls through the reopened handle.
    const bool bootstrap = options.allow_injection && NeedsBootstrapRights(context);
    if (options.allow_injection && !bootstrap) {
        report.notes.push_back("Opened the game read-only; no write or thread rights were requested.");
    }
    BootstrapLock lock;
    if (bootstrap) {
        if (!OpenBootstrapHandle(context)) return report;
        raw = context.process;
        switch (lock.Acquire(pid, report.session.creation_time, options.busy_wait_ms)) {
            case BootstrapLock::Result::Busy:
                return Finish(report, Outcome::BootstrapBusy, "Another launcher is attaching to this game.");
            case BootstrapLock::Result::Failed:
                return Finish(report, Outcome::Failed, "Cannot create the bootstrap lock.", GetLastError());
            case BootstrapLock::Result::Abandoned:
                report.notes.push_back("A previous launcher exited during bootstrap; reconciling its record.");
                break;
            case BootstrapLock::Result::Acquired: break;
        }
        if (!context.ledger.Open(pid, report.session.creation_time, true)) {
            const DWORD error = GetLastError();
            return Finish(report, Outcome::Failed,
                          error == ERROR_ACCESS_DENIED
                              ? "The bootstrap ledger for this game session is not accessible to this launcher (an "
                                "elevated launcher may have created it). Nothing was loaded. Run the launcher "
                                "elevated, or restart the game."
                              : "Cannot open the bootstrap ledger.",
                          error);
        }
        const Reconcile reconcile = ReconcileLedger(raw, pid, context.ledger, true, report.notes);
        if (reconcile == Reconcile::Unrecoverable) {
            return Finish(report, Outcome::RestartRequired, "No new bootstrap call was made.");
        }
        if (reconcile == Reconcile::Pending) {
            return Finish(report, Outcome::BootstrapPending, "No new bootstrap call was made.");
        }
        if (!RefreshModules(context)) return report;
    } else if (!options.allow_injection && context.ledger.Open(pid, report.session.creation_time, false)) {
        const Reconcile reconcile = ReconcileLedger(raw, pid, context.ledger, false, report.notes);
        if (reconcile == Reconcile::Unrecoverable) return Finish(report, Outcome::RestartRequired);
        if (reconcile == Reconcile::Pending) {
            return Finish(report, Outcome::BootstrapPending, "A bootstrap call is still running.");
        }
    }

    // 7. Reconnect to an existing runtime, or load one.
    const auto runtimes = RuntimeModules(context);
    if (runtimes.size() > 1) {
        return Finish(report, Outcome::IncompatibleRuntime, "Several runtime modules are loaded. Restart the game.");
    }
    if (runtimes.size() == 1) {
        ConnectRuntime(context, *runtimes.front());
        return report;
    }
    if (!options.allow_injection) {
        return Finish(report, context.owned_conflict ? Outcome::ConflictingModification : Outcome::NotAttached,
                      "No runtime is loaded in this game process.");
    }
    if (context.owned_conflict) {
        return Finish(report, Outcome::ConflictingModification,
                      "Trainer-owned code is already modified; nothing was loaded. Disable the other tool's patches "
                      "or restart the game.");
    }
    if (!context.can_bootstrap) {
        return Finish(report, Outcome::Failed, "Internal error: no bootstrap handle for loading the runtime.");
    }
    LoadRuntime(context);
    return report;
}

}  // namespace

Report Attach(DWORD pid, const Options& options) {
    Report report = AttachImpl(pid, options);
    ReduceSessionHandle(report.session);
    return report;
}

Refresh RefreshStatus(const Session& session, RuntimeStatus& status, std::string& detail) {
    if (!session.process || ProcessExited(session.process.get())) {
        detail = "The game process has exited.";
        return Refresh::Exited;
    }
    if (!QueryEndpoint(session, status, detail)) {
        // The endpoint can disappear slightly before the process handle is signaled.
        if (WaitForSingleObject(session.process.get(), kExitSettleMs) == WAIT_OBJECT_0) {
            detail = "The game process has exited.";
            return Refresh::Exited;
        }
        return Refresh::EndpointFailed;
    }
    return Refresh::Ready;
}

std::wstring detail::LedgerName(const wchar_t* kind, DWORD pid, std::uint64_t creation) {
    wchar_t text[96]{};
    std::swprintf(text, 96, L"Local\\pmw3-trainer.%s.%lu.%016llx", kind, static_cast<unsigned long>(pid),
                  static_cast<unsigned long long>(creation));
    return text;
}

std::wstring PipeName(DWORD pid, std::uint64_t session_id) {
    wchar_t suffix[40]{};
    std::swprintf(suffix, 40, L"%lu.%016llx", static_cast<unsigned long>(pid),
                  static_cast<unsigned long long>(session_id));
    return std::wstring(kPipePrefix) + suffix;
}

EndpointClient::~EndpointClient() { Close(); }

void EndpointClient::Close() {
    if (pipe_ != INVALID_HANDLE_VALUE) CloseHandle(pipe_);
    if (event_ != nullptr) CloseHandle(event_);
    pipe_ = INVALID_HANDLE_VALUE;
    event_ = nullptr;
}

bool EndpointClient::Open(const std::wstring& name, DWORD timeout_ms, DWORD& error) {
    Close();
    const ULONGLONG deadline = GetTickCount64() + timeout_ms;
    for (;;) {
        // Identification-level QoS: the server cannot impersonate the launcher.
        pipe_ = CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                            FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
        if (pipe_ != INVALID_HANDLE_VALUE) break;
        error = GetLastError();
        const ULONGLONG now = GetTickCount64();
        if (error != ERROR_PIPE_BUSY || now >= deadline) return false;
        WaitNamedPipeW(name.c_str(), static_cast<DWORD>(deadline - now));
    }
    DWORD mode = PIPE_READMODE_MESSAGE;
    event_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (event_ == nullptr || !SetNamedPipeHandleState(pipe_, &mode, nullptr, nullptr)) {
        error = GetLastError();
        Close();
        return false;
    }
    return true;
}

ULONG EndpointClient::ServerPid() const {
    ULONG pid = 0;
    return pipe_ != INVALID_HANDLE_VALUE && GetNamedPipeServerProcessId(pipe_, &pid) ? pid : 0;
}

namespace {
bool CompleteIo(HANDLE pipe, OVERLAPPED& overlapped, BOOL started, DWORD timeout_ms, DWORD& bytes) {
    bytes = 0;
    if (!started && GetLastError() != ERROR_IO_PENDING) return false;
    if (WaitForSingleObject(overlapped.hEvent, timeout_ms) != WAIT_OBJECT_0) {
        CancelIoEx(pipe, &overlapped);
        GetOverlappedResult(pipe, &overlapped, &bytes, TRUE);
        return false;
    }
    return GetOverlappedResult(pipe, &overlapped, &bytes, FALSE) != 0;
}
}  // namespace

bool EndpointClient::Send(const void* message, DWORD size, DWORD timeout_ms) {
    if (pipe_ == INVALID_HANDLE_VALUE) return false;
    OVERLAPPED overlapped{};
    overlapped.hEvent = event_;
    ResetEvent(event_);
    DWORD bytes = 0;
    const BOOL started = WriteFile(pipe_, message, size, nullptr, &overlapped);
    return CompleteIo(pipe_, overlapped, started, timeout_ms, bytes) && bytes == size;
}

bool EndpointClient::Receive(void* buffer, DWORD capacity, DWORD& bytes, DWORD timeout_ms) {
    if (pipe_ == INVALID_HANDLE_VALUE) return false;
    OVERLAPPED overlapped{};
    overlapped.hEvent = event_;
    ResetEvent(event_);
    const BOOL started = ReadFile(pipe_, buffer, capacity, nullptr, &overlapped);
    return CompleteIo(pipe_, overlapped, started, timeout_ms, bytes);
}

bool QueryEndpoint(const Session& session, RuntimeStatus& status, std::string& error) {
    EndpointClient client;
    DWORD open_error = 0;
    if (!client.Open(PipeName(session.pid, session.session_id), kPipeIoTimeoutMs, open_error)) {
        error = "cannot open the runtime endpoint (Win32 error " + std::to_string(open_error) + ")";
        return false;
    }
    if (client.ServerPid() != session.pid) {
        error = "the endpoint is served by an unexpected process";
        return false;
    }
    HelloMessage hello{{sizeof(HelloMessage), kVersion, MessageType::Hello, 1}, GetCurrentProcessId(), 0, {}};
    std::memcpy(hello.token, session.token, sizeof(hello.token));
    alignas(8) std::uint8_t buffer[kMaxMessageSize]{};
    DWORD bytes = 0;
    if (!client.Send(&hello, sizeof(hello)) || !client.Receive(buffer, sizeof(buffer), bytes)) {
        error = "the endpoint did not answer Hello in time";
        return false;
    }
    HelloReplyMessage hello_reply{};
    if (bytes != sizeof(hello_reply)) {
        ErrorReplyMessage rejected{};
        if (bytes == sizeof(rejected)) std::memcpy(&rejected, buffer, sizeof(rejected));
        error = "the endpoint rejected Hello (result " + std::to_string(static_cast<std::uint32_t>(rejected.result)) +
                ")";
        return false;
    }
    std::memcpy(&hello_reply, buffer, sizeof(hello_reply));
    if (hello_reply.header.type != MessageType::HelloReply || hello_reply.header.version != kVersion ||
        hello_reply.header.size != sizeof(hello_reply) || hello_reply.header.sequence != 1 ||
        hello_reply.result != EndpointResult::Ok || hello_reply.server_pid != session.pid ||
        hello_reply.session_id != session.session_id) {
        error = "the endpoint's Hello reply does not match this session";
        return false;
    }
    const StatusRequestMessage request{{sizeof(StatusRequestMessage), kVersion, MessageType::StatusRequest, 2}};
    if (!client.Send(&request, sizeof(request)) || !client.Receive(buffer, sizeof(buffer), bytes)) {
        error = "the endpoint did not answer the status request in time";
        return false;
    }
    StatusReplyMessage reply{};
    if (bytes != sizeof(reply)) {
        error = "the endpoint returned a malformed status reply";
        return false;
    }
    std::memcpy(&reply, buffer, sizeof(reply));
    const RuntimeStatus& value = reply.status;
    if (reply.header.type != MessageType::StatusReply || reply.header.version != kVersion ||
        reply.header.size != sizeof(reply) ||
        reply.header.sequence != 2 || value.size != sizeof(RuntimeStatus) || value.version != kVersion ||
        value.stage != Stage::GameReady || value.host_pid != session.pid ||
        value.host_creation_time != session.creation_time || value.session_id != session.session_id ||
        value.feature_count != kFeatureStatusCount || value.feature_capacity != kFeatureStatusCount ||
        value.feature_reserved != 0 || value.multiplier_diagnostics.reserved != 0 ||
        value.multiplier_diagnostics.enabled > 1 || value.render_diagnostics.enabled > 1 ||
        value.render_diagnostics.coherent > 1 || value.renderer.reserved || value.renderer.release_reserved ||
        value.renderer.layout_reserved) {
        error = "the endpoint's status does not describe a ready session for this process";
        return false;
    }
    status = value;
    return true;
}

namespace {
bool OpenCommandClient(EndpointClient& client, const Session& session, std::string& error) {
    DWORD open_error = 0;
    if (!client.Open(PipeName(session.pid, session.session_id), kPipeIoTimeoutMs, open_error)) {
        error = "cannot open the runtime endpoint (Win32 error " + std::to_string(open_error) + ")";
        return false;
    }
    if (client.ServerPid() != session.pid) {
        error = "the endpoint is served by an unexpected process";
        return false;
    }
    HelloMessage hello{{sizeof(HelloMessage), kVersion, MessageType::Hello, 1}, GetCurrentProcessId(), 0, {}};
    std::memcpy(hello.token, session.token, sizeof(hello.token));
    alignas(8) std::uint8_t buffer[kMaxMessageSize]{};
    DWORD bytes = 0;
    if (!client.Send(&hello, sizeof(hello)) || !client.Receive(buffer, sizeof(buffer), bytes) ||
        bytes != sizeof(HelloReplyMessage)) {
        error = "the endpoint did not authenticate the command client";
        return false;
    }
    HelloReplyMessage hello_reply{};
    std::memcpy(&hello_reply, buffer, sizeof(hello_reply));
    if (hello_reply.header.type != MessageType::HelloReply || hello_reply.header.version != kVersion ||
        hello_reply.header.size != sizeof(hello_reply) || hello_reply.header.sequence != 1 ||
        hello_reply.result != EndpointResult::Ok || hello_reply.server_pid != session.pid ||
        hello_reply.session_id != session.session_id) {
        error = "the endpoint's Hello reply does not match this command session";
        return false;
    }
    return true;
}
}  // namespace

bool SendCommand(const Session& session, const CommandRequestMessage& request,
                 CommandReplyMessage& reply, std::string& error) {
    EndpointClient client;
    if (!OpenCommandClient(client, session, error)) return false;
    alignas(8) std::uint8_t buffer[kMaxMessageSize]{};
    DWORD bytes = 0;
    if (request.header.size != sizeof(request) || request.header.version != kVersion ||
        request.header.type != MessageType::CommandRequest ||
        !client.Send(&request, sizeof(request)) || !client.Receive(buffer, sizeof(buffer), bytes) ||
        bytes != sizeof(CommandReplyMessage)) {
        error = "the endpoint did not answer the command request";
        return false;
    }
    std::memcpy(&reply, buffer, sizeof(reply));
    if (reply.header.type != MessageType::CommandReply || reply.header.version != kVersion ||
        reply.header.size != sizeof(reply) || reply.header.sequence != request.header.sequence) {
        error = "the endpoint returned a malformed command reply";
        return false;
    }
    return true;
}

bool QueryCommandResult(const Session& session, std::uint32_t sequence,
                        CommandResultReplyMessage& reply, std::string& error) {
    EndpointClient client;
    if (!OpenCommandClient(client, session, error)) return false;
    const CommandResultRequestMessage request{
        {sizeof(CommandResultRequestMessage), kVersion, MessageType::CommandResultRequest, 2}, sequence, 0};
    alignas(8) std::uint8_t buffer[kMaxMessageSize]{};
    DWORD bytes = 0;
    if (!client.Send(&request, sizeof(request)) || !client.Receive(buffer, sizeof(buffer), bytes) ||
        bytes != sizeof(reply)) {
        error = "the endpoint did not answer the command receipt request";
        return false;
    }
    std::memcpy(&reply, buffer, sizeof(reply));
    if (reply.header.type != MessageType::CommandResultReply || reply.header.version != kVersion ||
        reply.header.size != sizeof(reply) || reply.header.sequence != request.header.sequence ||
        reply.command_sequence != sequence || reply.reserved != 0 ||
        static_cast<std::uint32_t>(reply.state) > static_cast<std::uint32_t>(CommandReceiptState::Contended)) {
        error = "the endpoint returned a malformed command receipt";
        return false;
    }
    return true;
}

}  // namespace pmw3_trainer::attach
