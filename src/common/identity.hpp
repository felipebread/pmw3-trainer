#pragma once

// Build identity, PE parsing and live-byte verification shared by the launcher
// (reading another process) and the runtime (reading its host process).

#include <Windows.h>

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace pmw3_trainer {

using Sha256 = std::array<std::uint8_t, 32>;

// Reads `size` bytes at `rva` from an image laid out in memory. Returns false
// instead of faulting when the range is unreadable.
using ImageReader = std::function<bool(std::uint32_t rva, void* output, std::size_t size)>;

bool HashFile(const std::wstring& path, Sha256& digest, std::uint64_t& file_size, DWORD& error) noexcept;
std::string ToHex(const std::uint8_t* data, std::size_t size);
bool ParseHexBytes(const char* text, std::vector<std::uint8_t>& bytes);
bool ParseSha256(const std::string& text, Sha256& digest);

struct ImageInfo {
    std::uint16_t machine = 0;
    std::uint16_t characteristics = 0;
    std::uint32_t time_date_stamp = 0;
    std::uint32_t image_base = 0;
    std::uint32_t size_of_image = 0;
    std::uint32_t size_of_headers = 0;
    std::uint32_t checksum = 0;
    std::uint32_t export_rva = 0;
    std::uint32_t export_size = 0;
};

// Validates DOS/NT/optional headers for a 32-bit PE image and fills `info`.
bool ReadImageInfo(const ImageReader& read, ImageInfo& info);

struct ExportLookup {
    enum class Kind { Missing, Address, Forwarder, Invalid } kind = Kind::Missing;
    std::uint32_t rva = 0;
    std::string forwarder;  // "Module.Function" when kind == Forwarder.
};

// Finds a named export by walking the export directory with bounds checks.
ExportLookup FindExport(const ImageReader& read, const ImageInfo& info, const char* name);

// Returns the RVA of the first section with the exact 8-byte-padded name, or 0.
std::uint32_t FindSectionRva(const ImageReader& read, const char* name);

struct ByteSpan {
    std::uint32_t rva = 0;
    std::string owner;
    std::vector<std::uint8_t> expected;
};

struct GameProfile {
    struct NamedSite { std::string name; std::uint32_t rva; };
    std::wstring executable_name;
    Sha256 sha256{};
    bool require_hash = true;
    std::uint64_t file_size = 0;
    std::uint16_t machine = IMAGE_FILE_MACHINE_I386;
    std::uint32_t required_base = 0;
    std::uint32_t size_of_image = 0;
    std::vector<std::uint32_t> dispatcher_rvas;  // Allowlist: engine dispatchers and persistent feature hooks.
    std::vector<NamedSite> hook_sites;
    void AddHookSite(const char* name,std::uint32_t rva) { hook_sites.push_back({name,rva}); dispatcher_rvas.push_back(rva); }
    std::uint32_t HookRva(std::string_view name) const {
        for (const auto& site : hook_sites) if (site.name == name) return site.rva;
        return 0;
    }
    std::vector<ByteSpan> owned_spans;     // Must match exactly before attaching.
    std::vector<ByteSpan> external_sites;  // Differences are reported only.
};

// The supported PAL game profile.
const GameProfile& SupportedProfile();

struct SpanMismatch {
    std::uint32_t rva = 0;
    std::string owner;
    std::vector<std::uint8_t> expected;
    std::vector<std::uint8_t> actual;  // Empty when unreadable.
};

struct SpanReport {
    std::uint32_t checked = 0;
    std::vector<SpanMismatch> mismatches;
};

SpanReport VerifySpans(const std::vector<ByteSpan>& spans, const ImageReader& read);

// A security descriptor granting full access to the current token's user only.
// With medium_label, it also carries a medium mandatory label, so an object
// created by an elevated process stays usable by the same user unelevated.
// Free the result with LocalFree.
bool BuildUserOnlySecurity(PSECURITY_DESCRIPTOR& descriptor, bool medium_label) noexcept;

}  // namespace pmw3_trainer
