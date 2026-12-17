#include "hook_registry.hpp"

#include "MinHook.h"

#include <cstring>
#include <limits>

namespace pmw3_trainer::hooks {

long MinHookBackend::Initialize() { return MH_Initialize(); }
long MinHookBackend::Create(void* target, void* detour, void** original) { return MH_CreateHook(target, detour, original); }
long MinHookBackend::QueueEnable(void* target) { return MH_QueueEnableHook(target); }
long MinHookBackend::QueueDisable(void* target) { return MH_QueueDisableHook(target); }
long MinHookBackend::ApplyQueued() { return MH_ApplyQueued(); }
long MinHookBackend::Remove(void* target) { return MH_RemoveHook(target); }
long MinHookBackend::Uninitialize() { return MH_Uninitialize(); }
bool MinHookBackend::Succeeded(long status) const { return status == MH_OK; }

bool ReadLocalMemory(const void* address, void* output, std::size_t size) {
    SIZE_T read = 0;
    return ReadProcessMemory(GetCurrentProcess(), address, output, size, &read) && read == size;
}

Registry::Registry(Backend& backend) : backend_(backend) {}

InstallReport Registry::Install(const std::vector<HookSpec>& specs, const MemoryReader& read) {
    InstallReport report;
    if (!specs_.empty() || specs.empty()) {
        report.failure = InstallFailure::InvalidSpec;
        return report;
    }
    for (std::size_t i = 0; i < specs.size(); ++i) {
        const auto& spec = specs[i];
        if (spec.id == nullptr || spec.owner == nullptr || spec.target == nullptr || spec.detour == nullptr ||
            spec.original == nullptr || spec.expected.size() < 5) {
            report.failure = InstallFailure::InvalidSpec;
            report.failure_rva = spec.rva;
            return report;
        }
        const auto begin = reinterpret_cast<std::uintptr_t>(spec.target);
        const auto end = begin + spec.expected.size();
        for (std::size_t j = 0; j < i; ++j) {
            const auto other_begin = reinterpret_cast<std::uintptr_t>(specs[j].target);
            const auto other_end = other_begin + specs[j].expected.size();
            if (begin < other_end && other_begin < end) {
                report.failure = InstallFailure::InvalidSpec;
                report.failure_rva = spec.rva;
                return report;
            }
        }
        std::vector<std::uint8_t> actual(spec.expected.size());
        if (!read(spec.target, actual.data(), actual.size()) || actual != spec.expected) {
            report.failure = InstallFailure::Conflict;
            report.failure_rva = spec.rva;
            return report;
        }
    }

    const long initialize = backend_.Initialize();
    if (!backend_.Succeeded(initialize)) {
        report.failure = InstallFailure::Initialize;
        report.backend_status = initialize;
        return report;
    }
    backend_initialized_ = true;
    specs_ = specs;

    for (std::size_t i = 0; i < specs_.size(); ++i) {
        const long status = backend_.Create(specs_[i].target, specs_[i].detour, specs_[i].original);
        if (!backend_.Succeeded(status)) {
            report.failure = InstallFailure::Create;
            report.failure_rva = specs_[i].rva;
            report.backend_status = status;
            ReleasePrepared(i);
            return report;
        }
        ++report.created;
    }
    for (const auto& spec : specs_) {
        const long status = backend_.QueueEnable(spec.target);
        if (!backend_.Succeeded(status)) {
            report.failure = InstallFailure::Enable;
            report.failure_rva = spec.rva;
            report.backend_status = status;
            ReleasePrepared(specs_.size());
            return report;
        }
    }
    // From this point onward hook/trampoline storage is process-lifetime
    // storage. MH_ApplyQueued can fail after changing a subset of entries, so
    // no caller can prove that it is safe to remove or uninitialize them.
    activation_attempted_ = true;
    report.retained_until_exit = true;
    const long apply = backend_.ApplyQueued();
    if (!backend_.Succeeded(apply)) {
        report.failure = InstallFailure::Enable;
        report.backend_status = apply;
        return report;
    }
    report.enabled = static_cast<std::uint32_t>(specs_.size());
    installed_ = true;
    return report;
}

OwnershipReport Registry::VerifyOwned(const MemoryReader& read) const {
    OwnershipReport report;
    if (!installed_) return report;
    for (const auto& spec : specs_) {
        ++report.checked;
        const bool owned = VerifyOwnedSpan(spec.rva, spec.expected.data(), spec.expected.size(), read);
        if (!owned) {
            ++report.mismatched;
            if (report.first_mismatch_rva == 0) report.first_mismatch_rva = spec.rva;
        }
    }
    return report;
}

bool Registry::VerifyOwnedSpan(std::uint32_t rva, const std::uint8_t* expected,
                               std::size_t size, const MemoryReader& read) const {
    constexpr std::uint64_t address_limit = std::uint64_t{1} << 32;
    if (!installed_ || expected == nullptr || size == 0 || size > address_limit - rva ||
        size > std::numeric_limits<std::uintptr_t>::max() - reinterpret_cast<std::uintptr_t>(expected)) return false;
    const std::uint64_t span_end = std::uint64_t{rva} + size;
    std::vector<std::uint8_t> patched_expected(expected, expected + size);
    std::uintptr_t module_base = 0;
    bool matched = false;
    for (const auto& spec : specs_) {
        const std::uint64_t patch_end = std::uint64_t{spec.rva} + 5;
        if (patch_end > address_limit || rva >= patch_end || spec.rva >= span_end) continue;
        const auto target = reinterpret_cast<std::uintptr_t>(spec.target);
        if (target < spec.rva || std::uint64_t{target} + 5 > address_limit || spec.expected.size() < 5 ||
            spec.expected.size() > address_limit - spec.rva) return false;
        const auto base = target - spec.rva;
        if (matched && base != module_base) return false;
        module_base = base;
        matched = true;

        // The requested stock assertion must agree with the registry's stock
        // record wherever their original ranges overlap, not just under E9.
        const auto stock_begin = rva > spec.rva ? rva : spec.rva;
        const std::uint64_t stock_end = std::uint64_t{spec.rva} + spec.expected.size();
        const auto stock_overlap_end = span_end < stock_end ? span_end : stock_end;
        for (std::uint64_t current = stock_begin; current < stock_overlap_end; ++current) {
            if (expected[static_cast<std::size_t>(current - rva)] !=
                spec.expected[static_cast<std::size_t>(current - spec.rva)]) return false;
        }

        std::uint8_t patch[5]{};
        if (!read(spec.target, patch, sizeof(patch)) || patch[0] != 0xE9) return false;
        std::int32_t displacement = 0;
        std::memcpy(&displacement, patch + 1, sizeof(displacement));
        // EIP-relative destinations use the native x86 modulo-2^32 sum.
        const std::uint32_t destination = static_cast<std::uint32_t>(target) + 5 +
                                          static_cast<std::uint32_t>(displacement);
        if (destination != reinterpret_cast<std::uintptr_t>(spec.detour)) return false;
        const auto overlap_begin = rva > spec.rva ? rva : spec.rva;
        const auto overlap_end = span_end < patch_end ? span_end : patch_end;
        for (std::uint64_t current = overlap_begin; current < overlap_end; ++current) {
            const auto span_offset = static_cast<std::size_t>(current - rva);
            const auto patch_offset = static_cast<std::size_t>(current - spec.rva);
            patched_expected[span_offset] = patch[patch_offset];
        }
    }
    if (!matched || std::uint64_t{module_base} + rva + size > address_limit) return false;
    std::vector<std::uint8_t> actual(size);
    const auto address = module_base + rva;
    return read(reinterpret_cast<const void*>(address), actual.data(), actual.size()) && actual == patched_expected;
}

void Registry::ReleasePrepared(std::size_t count) noexcept {
    if (activation_attempted_) return;
    if (count != 0) {
        for (std::size_t i = 0; i < count; ++i) backend_.QueueDisable(specs_[i].target);
        backend_.ApplyQueued();
        for (std::size_t i = count; i != 0; --i) backend_.Remove(specs_[i - 1].target);
    }
    if (backend_initialized_) backend_.Uninitialize();
    backend_initialized_ = false;
    installed_ = false;
    specs_.clear();
}

bool Registry::OwnsRva(std::uint32_t rva) const noexcept {
    if (!installed_) return false;
    for (const auto& spec : specs_) {
        if (spec.rva == rva) return true;
    }
    return false;
}

bool Registry::OwnsSpan(std::uint32_t rva, std::size_t size) const noexcept {
    constexpr std::uint64_t address_limit = std::uint64_t{1} << 32;
    if (!installed_ || size == 0 || size > address_limit - rva) return false;
    const std::uint64_t span_end = std::uint64_t{rva} + size;
    std::uintptr_t module_base = 0;
    bool matched = false;
    for (const auto& spec : specs_) {
        const std::uint64_t patch_end = std::uint64_t{spec.rva} + 5;
        if (patch_end > address_limit || rva >= patch_end || spec.rva >= span_end) continue;
        const auto target = reinterpret_cast<std::uintptr_t>(spec.target);
        if (target < spec.rva || std::uint64_t{target} + 5 > address_limit) return false;
        const auto base = target - spec.rva;
        if ((matched && base != module_base) || std::uint64_t{base} + rva + size > address_limit) return false;
        module_base = base;
        matched = true;
    }
    return matched;
}

}  // namespace pmw3_trainer::hooks
