#include "identity.hpp"
#include "feature_sites.hpp"

#include "profiles/pmw3_pal.hpp"

#include <bcrypt.h>
#include <sddl.h>

#include <cstring>
#include <cwchar>
#include <stdexcept>

namespace pmw3_trainer {
namespace {

class Handle {
public:
    explicit Handle(HANDLE handle) noexcept : handle_(handle) {}
    ~Handle() {
        if (handle_ != INVALID_HANDLE_VALUE && handle_ != nullptr) {
            CloseHandle(handle_);
        }
    }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    HANDLE Get() const noexcept { return handle_; }
    bool Valid() const noexcept { return handle_ != INVALID_HANDLE_VALUE && handle_ != nullptr; }

private:
    HANDLE handle_;
};

int HexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

template <typename T>
bool ReadValue(const ImageReader& read, std::uint32_t rva, T& value) {
    return read(rva, &value, sizeof(value));
}

bool InImage(const ImageInfo& info, std::uint32_t rva, std::uint32_t size) {
    return rva <= info.size_of_image && size <= info.size_of_image - rva;
}

}  // namespace

bool HashFile(const std::wstring& path, Sha256& digest, std::uint64_t& file_size, DWORD& error) noexcept {
    error = ERROR_SUCCESS;
    file_size = 0;
    // A running image permits shared reads; FILE_SHARE_DELETE tolerates renames.
    const Handle file(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
                                  OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    if (!file.Valid()) {
        error = GetLastError();
        return false;
    }
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    bool ok = false;
    std::vector<std::uint8_t> object;
    std::vector<std::uint8_t> buffer(64 * 1024);
    do {
        if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0))) break;
        DWORD object_size = 0, written = 0;
        if (!BCRYPT_SUCCESS(BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH,
                                              reinterpret_cast<PUCHAR>(&object_size), sizeof(object_size),
                                              &written, 0))) break;
        object.resize(object_size);
        if (!BCRYPT_SUCCESS(BCryptCreateHash(algorithm, &hash, object.data(), object_size, nullptr, 0, 0))) break;
        bool reads = true;
        for (;;) {
            DWORD count = 0;
            if (!ReadFile(file.Get(), buffer.data(), static_cast<DWORD>(buffer.size()), &count, nullptr)) {
                error = GetLastError();
                reads = false;
                break;
            }
            if (count == 0) break;
            file_size += count;
            if (!BCRYPT_SUCCESS(BCryptHashData(hash, buffer.data(), count, 0))) {
                reads = false;
                break;
            }
        }
        if (!reads) break;
        if (!BCRYPT_SUCCESS(BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0))) break;
        ok = true;
    } while (false);
    if (hash != nullptr) BCryptDestroyHash(hash);
    if (algorithm != nullptr) BCryptCloseAlgorithmProvider(algorithm, 0);
    if (!ok && error == ERROR_SUCCESS) error = ERROR_INVALID_DATA;
    return ok;
}

std::string ToHex(const std::uint8_t* data, std::size_t size) {
    static constexpr char digits[] = "0123456789abcdef";
    std::string text;
    text.reserve(size * 2);
    for (std::size_t i = 0; i < size; ++i) {
        text.push_back(digits[data[i] >> 4]);
        text.push_back(digits[data[i] & 0xF]);
    }
    return text;
}

bool ParseHexBytes(const char* text, std::vector<std::uint8_t>& bytes) {
    bytes.clear();
    if (text == nullptr) return false;
    for (const char* p = text; *p != '\0';) {
        if (*p == ' ') {
            ++p;
            continue;
        }
        const int high = HexValue(p[0]);
        const int low = high < 0 ? -1 : HexValue(p[1]);
        if (high < 0 || low < 0 || (p[2] != ' ' && p[2] != '\0')) return false;
        bytes.push_back(static_cast<std::uint8_t>(high * 16 + low));
        p += 2;
    }
    return !bytes.empty();
}

bool ParseSha256(const std::string& text, Sha256& digest) {
    if (text.size() != digest.size() * 2) return false;
    for (std::size_t i = 0; i < digest.size(); ++i) {
        const int high = HexValue(text[2 * i]);
        const int low = HexValue(text[2 * i + 1]);
        if (high < 0 || low < 0) return false;
        digest[i] = static_cast<std::uint8_t>(high * 16 + low);
    }
    return true;
}

bool ReadImageInfo(const ImageReader& read, ImageInfo& info) {
    IMAGE_DOS_HEADER dos{};
    if (!ReadValue(read, 0, dos) || dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew <= 0 ||
        dos.e_lfanew > 0x1000 - static_cast<LONG>(sizeof(IMAGE_NT_HEADERS32))) {
        return false;
    }
    IMAGE_NT_HEADERS32 nt{};
    const auto nt_rva = static_cast<std::uint32_t>(dos.e_lfanew);
    if (!ReadValue(read, nt_rva, nt) || nt.Signature != IMAGE_NT_SIGNATURE ||
        nt.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC ||
        nt.FileHeader.SizeOfOptionalHeader < sizeof(IMAGE_OPTIONAL_HEADER32)) {
        return false;
    }
    info.machine = nt.FileHeader.Machine;
    info.characteristics = nt.FileHeader.Characteristics;
    info.time_date_stamp = nt.FileHeader.TimeDateStamp;
    info.image_base = nt.OptionalHeader.ImageBase;
    info.size_of_image = nt.OptionalHeader.SizeOfImage;
    info.size_of_headers = nt.OptionalHeader.SizeOfHeaders;
    info.checksum = nt.OptionalHeader.CheckSum;
    if (nt.OptionalHeader.NumberOfRvaAndSizes > IMAGE_DIRECTORY_ENTRY_EXPORT) {
        info.export_rva = nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress;
        info.export_size = nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].Size;
    }
    return info.size_of_image != 0 && info.size_of_headers != 0 && info.size_of_headers <= info.size_of_image;
}

ExportLookup FindExport(const ImageReader& read, const ImageInfo& info, const char* name) {
    ExportLookup result;
    if (info.export_rva == 0 || info.export_size < sizeof(IMAGE_EXPORT_DIRECTORY) ||
        !InImage(info, info.export_rva, info.export_size)) {
        return result;
    }
    IMAGE_EXPORT_DIRECTORY directory{};
    if (!ReadValue(read, info.export_rva, directory) || directory.NumberOfNames > 0x10000 ||
        directory.NumberOfFunctions > 0x10000 ||
        !InImage(info, directory.AddressOfNames, directory.NumberOfNames * 4) ||
        !InImage(info, directory.AddressOfNameOrdinals, directory.NumberOfNames * 2) ||
        !InImage(info, directory.AddressOfFunctions, directory.NumberOfFunctions * 4)) {
        result.kind = ExportLookup::Kind::Invalid;
        return result;
    }
    const std::size_t length = std::strlen(name);
    std::vector<char> candidate(length + 1);
    for (DWORD i = 0; i < directory.NumberOfNames; ++i) {
        std::uint32_t name_rva = 0;
        if (!ReadValue(read, directory.AddressOfNames + i * 4, name_rva) ||
            !InImage(info, name_rva, static_cast<std::uint32_t>(length + 1)) ||
            !read(name_rva, candidate.data(), length + 1)) {
            continue;
        }
        if (std::memcmp(candidate.data(), name, length + 1) != 0) continue;
        std::uint16_t ordinal = 0;
        std::uint32_t function_rva = 0;
        if (!ReadValue(read, directory.AddressOfNameOrdinals + i * 2, ordinal) ||
            ordinal >= directory.NumberOfFunctions ||
            !ReadValue(read, directory.AddressOfFunctions + ordinal * 4u, function_rva) ||
            function_rva == 0 || function_rva >= info.size_of_image) {
            result.kind = ExportLookup::Kind::Invalid;
            return result;
        }
        if (function_rva >= info.export_rva && function_rva < info.export_rva + info.export_size) {
            char text[256]{};
            const std::uint32_t available = info.export_rva + info.export_size - function_rva;
            const std::uint32_t count = available < sizeof(text) - 1 ? available : sizeof(text) - 1;
            if (!read(function_rva, text, count)) {
                result.kind = ExportLookup::Kind::Invalid;
                return result;
            }
            result.kind = ExportLookup::Kind::Forwarder;
            result.forwarder.assign(text, strnlen(text, count));
            return result;
        }
        result.kind = ExportLookup::Kind::Address;
        result.rva = function_rva;
        return result;
    }
    return result;
}

std::uint32_t FindSectionRva(const ImageReader& read, const char* name) {
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS32 nt{};
    if (!ReadValue(read, 0, dos) || dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew <= 0 ||
        dos.e_lfanew > 0x1000 || !ReadValue(read, static_cast<std::uint32_t>(dos.e_lfanew), nt) ||
        nt.Signature != IMAGE_NT_SIGNATURE || nt.FileHeader.NumberOfSections > 96) {
        return 0;
    }
    char wanted[IMAGE_SIZEOF_SHORT_NAME]{};
    std::memcpy(wanted, name, strnlen(name, sizeof(wanted)));
    const std::uint32_t first = static_cast<std::uint32_t>(dos.e_lfanew) + 4 + sizeof(IMAGE_FILE_HEADER) +
                                nt.FileHeader.SizeOfOptionalHeader;
    for (WORD i = 0; i < nt.FileHeader.NumberOfSections; ++i) {
        IMAGE_SECTION_HEADER section{};
        if (!ReadValue(read, first + i * static_cast<std::uint32_t>(sizeof(section)), section)) return 0;
        if (std::memcmp(section.Name, wanted, sizeof(wanted)) == 0) return section.VirtualAddress;
    }
    return 0;
}

const GameProfile& SupportedProfile() {
    static const GameProfile profile = [] {
        namespace source = profiles::pmw3_pal;
        GameProfile value;
        value.executable_name = L"PMA_W32_M.exe";
        if (!ParseSha256(source::kSha256, value.sha256)) throw std::logic_error("Invalid profile hash.");
        value.file_size = source::kFileSize;
        value.machine = source::kMachine;
        value.required_base = source::kRequiredImageBase;
        value.size_of_image = source::kSizeOfImage;
        for (const auto& site : feature_sites::kHookSites) value.AddHookSite(site.name,site.rva);
        auto convert = [](const auto& rows, std::vector<ByteSpan>& out) {
            for (const auto& row : rows) {
                ByteSpan span;
                span.rva = row.rva;
                span.owner = row.owner;
                if (!ParseHexBytes(row.expected_hex, span.expected)) {
                    throw std::logic_error("Invalid profile span.");
                }
                out.push_back(std::move(span));
            }
        };
        convert(source::kOwnedLiveSpans, value.owned_spans);
        value.owned_spans.push_back({feature_sites::kDamageGuardRva, "Disable Damage guard and return path",
            {feature_sites::kDamageGuardBytes.begin(), feature_sites::kDamageGuardBytes.end()}});
        const auto ground = feature_sites::GroundExpiryBytes(value.required_base + feature_sites::kRollGroundRva,
                                                             value.required_base + feature_sites::kRollGroundStopRva);
        value.owned_spans.push_back({feature_sites::kRollGroundRva, "Infinite Rev Roll Time ground decision",
                                    {ground.begin(), ground.end()}});
        convert(source::kKnownExternalSites, value.external_sites);
        return value;
    }();
    return profile;
}

SpanReport VerifySpans(const std::vector<ByteSpan>& spans, const ImageReader& read) {
    SpanReport report;
    std::vector<std::uint8_t> actual;
    for (const auto& span : spans) {
        ++report.checked;
        actual.assign(span.expected.size(), 0);
        if (!read(span.rva, actual.data(), actual.size())) {
            report.mismatches.push_back({span.rva, span.owner, span.expected, {}});
        } else if (actual != span.expected) {
            report.mismatches.push_back({span.rva, span.owner, span.expected, actual});
        }
    }
    return report;
}

bool BuildUserOnlySecurity(PSECURITY_DESCRIPTOR& descriptor, bool medium_label) noexcept {
    descriptor = nullptr;
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    alignas(8) std::uint8_t buffer[256]{};
    DWORD needed = 0;
    const bool queried = GetTokenInformation(token, TokenUser, buffer, sizeof(buffer), &needed) != 0;
    CloseHandle(token);
    if (!queried) return false;
    wchar_t* sid = nullptr;
    if (!ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer)->User.Sid, &sid)) return false;
    wchar_t sddl[160]{};
    const int written = _snwprintf_s(sddl, _TRUNCATE, L"D:P(A;;GA;;;%s)%s", sid, medium_label ? L"S:(ML;;NW;;;ME)" : L"");
    LocalFree(sid);
    if (written < 0) return false;
    return ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, &descriptor, nullptr) != 0;
}

}  // namespace pmw3_trainer
