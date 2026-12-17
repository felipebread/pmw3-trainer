#pragma once

#include "attach.hpp"
#include <iosfwd>
#include <string_view>

namespace pmw3_trainer::launcher {
inline constexpr int kExitOk = 0;
inline constexpr int kExitError = 1;
inline constexpr int kExitUsage = 2;
inline constexpr int kExitNoProcess = 3;
inline constexpr int kExitSelectionRequired = 4;
inline constexpr int kExitOutcomeBase = 10;

constexpr int ExitCode(attach::Outcome outcome) {
    return outcome == attach::Outcome::Ready ? kExitOk : kExitOutcomeBase + static_cast<int>(outcome);
}

std::string FormatUtc(std::uint64_t file_time);
void PrintStatus(std::ostream& out, const protocol::RuntimeStatus& status);
void PrintReport(std::ostream& out, const attach::Report& report);

// Return the inspection result on success, or kExitError if the new file could not be written.
int ExportDiagnostics(const std::wstring& path, int result, std::string_view details,
                      std::ostream& out, std::ostream& err);
}
