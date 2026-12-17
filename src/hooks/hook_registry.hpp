#pragma once

#include <Windows.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace pmw3_trainer::hooks {

enum class InstallFailure : std::uint32_t { None, InvalidSpec, Conflict, Initialize, Create, Enable };

struct HookSpec {
    const char* id = nullptr;
    const char* owner = nullptr;
    std::uint32_t rva = 0;
    void* target = nullptr;
    void* detour = nullptr;
    void** original = nullptr;
    std::vector<std::uint8_t> expected;
};

struct InstallReport {
    InstallFailure failure = InstallFailure::None;
    std::uint32_t failure_rva = 0;
    long backend_status = 0;
    std::uint32_t created = 0;
    std::uint32_t enabled = 0;
    bool retained_until_exit = false;
};

struct OwnershipReport {
    std::uint32_t checked = 0;
    std::uint32_t mismatched = 0;
    std::uint32_t first_mismatch_rva = 0;
};

using MemoryReader = std::function<bool(const void*, void*, std::size_t)>;

class Backend {
public:
    virtual ~Backend() = default;
    virtual long Initialize() = 0;
    virtual long Create(void* target, void* detour, void** original) = 0;
    virtual long QueueEnable(void* target) = 0;
    virtual long QueueDisable(void* target) = 0;
    virtual long ApplyQueued() = 0;
    virtual long Remove(void* target) = 0;
    virtual long Uninitialize() = 0;
    virtual bool Succeeded(long status) const = 0;
};

class MinHookBackend final : public Backend {
public:
    long Initialize() override;
    long Create(void* target, void* detour, void** original) override;
    long QueueEnable(void* target) override;
    long QueueDisable(void* target) override;
    long ApplyQueued() override;
    long Remove(void* target) override;
    long Uninitialize() override;
    bool Succeeded(long status) const override;
};

class Registry {
public:
    explicit Registry(Backend& backend);
    InstallReport Install(const std::vector<HookSpec>& specs, const MemoryReader& read);
    OwnershipReport VerifyOwned(const MemoryReader& read) const;
    bool VerifyOwnedSpan(std::uint32_t rva, const std::uint8_t* expected,
                         std::size_t size, const MemoryReader& read) const;
    bool Installed() const noexcept { return installed_; }
    bool RetainedUntilExit() const noexcept { return activation_attempted_; }
    std::uint32_t Count() const noexcept { return static_cast<std::uint32_t>(specs_.size()); }
    bool OwnsRva(std::uint32_t rva) const noexcept;
    // Ownership covers only the five-byte entry transfer, not the rest of an
    // instruction/assertion. A stock span may start before or inside it.
    bool OwnsSpan(std::uint32_t rva, std::size_t size) const noexcept;

private:
    // This is legal only before MH_ApplyQueued has ever been attempted. Once
    // activation starts, another thread may already be inside a trampoline.
    void ReleasePrepared(std::size_t count) noexcept;

    Backend& backend_;
    std::vector<HookSpec> specs_;
    bool backend_initialized_ = false;
    bool installed_ = false;
    bool activation_attempted_ = false;
};

bool ReadLocalMemory(const void* address, void* output, std::size_t size);

}  // namespace pmw3_trainer::hooks
