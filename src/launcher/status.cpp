#include "diagnostics.hpp"
#include "logging.hpp"
#include "protocol/engine_commands.hpp"
#include "protocol/multipliers.hpp"
#include "version.hpp"

#include <algorithm>
#include <cstdio>
#include <ostream>

namespace pmw3_trainer::launcher {
using namespace protocol;

std::string FormatUtc(std::uint64_t value) {
    FILETIME utc{static_cast<DWORD>(value), static_cast<DWORD>(value >> 32)};
    SYSTEMTIME time{};
    if (value == 0 || !FileTimeToSystemTime(&utc, &time)) return "unknown";
    char text[32]{};
    std::snprintf(text, sizeof(text), "%04u-%02u-%02uT%02u:%02u:%02uZ", time.wYear, time.wMonth, time.wDay, time.wHour,
                  time.wMinute, time.wSecond);
    return text;
}

namespace {
const char* ApplyStateName(FeatureApplyState state) {
    switch (state) {
        case FeatureApplyState::Idle: return "idle";
        case FeatureApplyState::Pending: return "pending";
        case FeatureApplyState::Applied: return "applied";
        case FeatureApplyState::Rejected: return "rejected";
        case FeatureApplyState::Error: return "error";
        default: return "unknown";
    }
}

}  // namespace

void PrintStatus(std::ostream& out, const RuntimeStatus& status) {
    out << "  Runtime:   GameReady, " << build::kDisplayVersion << ", protocol " << status.version
        << ", runtime version 0x" << std::hex << status.runtime_version << std::dec << "\n"
        << "  Session:   " << std::hex << status.session_id << std::dec << ", game PID " << status.host_pid
        << ", started " << FormatUtc(status.host_creation_time) << "\n"
        << "  Verified:  mask 0x" << std::hex << status.verified_mask << std::dec << ", live spans "
        << (status.live_spans_checked - status.live_spans_mismatched) << "/" << status.live_spans_checked
        << " healthy, uptime " << status.uptime_ms / 1000 << " s\n"
        << "  Endpoint:  " << status.connections_served << " served, " << status.connections_rejected
        << " rejected\n"
        << "  Dispatch:  " << status.hooks_installed << "/" << status.hooks_expected
        << " hooks, game " << status.game_dispatch_calls << "/" << status.game_native_calls
        << ", player " << status.player_dispatch_calls << "/" << status.player_native_calls << "\n"
        << "  World:     epoch " << status.world_epoch << ", state " << status.game_state
        << ", level index " << status.current_level_index
        << ", gameplay " << (status.gameplay_active ? "active" : "inactive")
        << ", player " << (status.player_available ? "available" : "unavailable") << "\n"
        << "  Features:  " << status.feature_count << " features\n";
    for (std::uint32_t index = 0; index < status.feature_count && index < status.feature_capacity; ++index) {
        const auto& feature = status.features[index];
        out << "    " << FeatureName(feature.feature) << ": " << ApplyStateName(feature.apply_state)
            << ", availability " << static_cast<std::uint32_t>(feature.availability);
        if (IsMultiplierFeature(feature.feature)) {
            out << ", effective " << MultiplierFloat(static_cast<std::uint32_t>(feature.observed_value))
                << "x, requested " << MultiplierFloat(static_cast<std::uint32_t>(feature.requested_value)) << "x";
        } else {
            out << ", observed " << feature.observed_value << ", requested " << feature.requested_value;
        }
        if (IsEngineCommand(feature.feature)) {
            out << ", issued " << feature.applied_value;
        } else {
            out << ", enabled " << (feature.enabled_requested ? (feature.enabled_applied ? "applied" : "pending") : "off")
                << ", lock " << (feature.lock_requested ? (feature.lock_applied ? "applied" : "pending") : "off");
        }
        out << ", error " << static_cast<std::uint32_t>(feature.error)
            << ", last command " << feature.last_sequence
            << " outcome " << static_cast<std::uint32_t>(feature.last_outcome) << "\n";
        if (feature.enabled_requested != 0 && feature.enabled_applied == 0) {
            out << "      Request remains armed and may resume when gameplay/player access returns; "
                   "send disable (0) or --reset-features to cancel it.\n";
        }
        if (feature.feature == FeatureId::GivePowerUp && feature.error == FeatureError::NativeCallFailed) {
            out << "      Native activation faulted. Further power-up calls are blocked for this session; "
                   "restart the game before retrying. Reset does not clear this fault.\n";
        }
    }
    const auto& diagnostics = status.multiplier_diagnostics;
    const auto& renderer = status.renderer;
    constexpr const char* renderer_stages[]{"dormant", "waiting for device", "ready", "suspended", "device lost", "faulted", "unsupported device"};
    const auto renderer_stage = static_cast<std::uint32_t>(renderer.stage);
    out << "  Renderer:  " << (renderer_stage < std::size(renderer_stages) ? renderer_stages[renderer_stage] : "unknown")
        << ", error 0x" << std::hex << renderer.last_error << ", device 0x" << renderer.device
        << ", HWND 0x" << renderer.window << std::dec << ", thread " << renderer.thread
        << ", backbuffer " << renderer.width << "x" << renderer.height
        << ", client " << renderer.client_width << "x" << renderer.client_height
        << ", reported DPI " << renderer.reported_dpi << " (information only)"
        << ", UI size " << renderer.ui_size_percent << "%"
        << ", UI scale " << renderer.ui_scale_eighths/8.0 << "x"
        << ", drawn " << renderer.draws << "/" << renderer.frames << ", presents " << renderer.presents
        << ", resets " << renderer.reset_ok << "/" << renderer.resets << ", reset failures " << renderer.reset_failed
        << ", state failures " << renderer.state_failed << ", releases " << renderer.device_releases
        << ", release teardowns " << renderer.release_teardowns << ", release errors " << renderer.release_errors
        << ", font fallback mask 0x" << std::hex << renderer.font_fallbacks << std::dec;
    if (renderer.font_fallbacks & FontRegularBuiltin) out << " [built-in Regular]";
    if (renderer.font_fallbacks & FontBoldRegular) out << " [Bold uses Regular]";
    if (renderer.font_fallbacks & FontHeadingRegular) out << " [heading uses Regular]";
    out << "\n";
    const auto& render_profile = status.render_diagnostics;
    if (render_profile.enabled || render_profile.stages[0].samples) {
        out << "  Render profile: " << (render_profile.enabled ? "capturing" : "stopped")
            << ", generation " << render_profile.generation << ", dropped " << render_profile.dropped
            << (render_profile.coherent ? "" : " (cached)") << "\n";
        for (std::size_t i=0;i<render_profile.stages.size();++i) {
            const auto& stage = render_profile.stages[i];
            if (!stage.samples || !render_profile.frequency) continue;
            const double to_us = 1000000.0/static_cast<double>(render_profile.frequency);
            out << "    " << kRenderStageNames[i] << ": " << stage.samples << " samples, mean "
                << static_cast<double>(stage.total_ticks)*to_us/static_cast<double>(stage.samples)
                << " us, max " << static_cast<double>(stage.maximum_ticks)*to_us << " us\n";
        }
    }
    const auto& input = status.input;
    out << "  Input:     " << (input.installed ? (input.visible ? "open" : "hidden") : "dormant")
        << ", focused " << input.focused << ", blocking " << input.blocking
        << ", waiting for release " << input.waiting_release << ", polls " << input.polls
        << ", filtered " << input.filtered << ", messages consumed " << input.swallowed
        << ", error 0x" << std::hex << input.last_error << std::dec << "\n";
    if (diagnostics.qpc_frequency != 0) {
        constexpr const char* names[]{"Speed", "Jump", "Bounce launch", "Bounce update"};
        static_assert(std::size(names) == kMultiplierSiteCount);
        out << "  Multiplier diagnostics: " << (diagnostics.enabled ? "capturing" : "off")
            << " (session totals; QPC " << diagnostics.qpc_frequency
            << " Hz; concurrent samples may overlap)\n";
        for (std::size_t index = 0; index < kMultiplierSiteCount; ++index) {
            const auto& site = diagnostics.sites[index];
            out << "    " << names[index] << ": nonidentity " << site.nonidentity_calls
                << ", player matched " << site.player_matches << ", RPM reads " << site.read_attempts
                << ", filter ticks " << site.filter_qpc_ticks;
            if (site.timed_calls != 0) {
                const double mean_us = static_cast<double>(site.filter_qpc_ticks) * 1000000.0 /
                    static_cast<double>(diagnostics.qpc_frequency) / site.timed_calls;
                out << ", filter mean " << mean_us << " us (" << site.timed_calls << " timed calls)";
            }
            out << "\n";
        }
    }
    if (status.live_spans_mismatched != 0) {
        out << "  WARNING:   " << status.live_spans_mismatched << " owned span(s) changed since attachment; "
            << "first at RVA 0x" << std::hex << status.first_mismatch_rva << std::dec << ".\n";
    }
    if (status.hooks_mismatched != 0) {
        out << "  WARNING:   " << status.hooks_mismatched << " dispatcher hook(s) are no longer owned; "
            << "first at RVA 0x" << std::hex << status.first_hook_mismatch_rva << std::dec << ".\n";
    }
}

void PrintReport(std::ostream& out, const attach::Report& report) {
    out << "Attachment: " << attach::OutcomeName(report.outcome) << "\n";
    for (const auto& note : report.notes) out << "  " << note << "\n";
    for (const auto& item : report.conflicts) out << "  CONFLICT: " << item << "\n";
    for (const auto& item : report.foreign) out << "  Observed: " << item << "\n";
    if (report.win32_error != ERROR_SUCCESS) out << "  Win32 error " << report.win32_error << "\n";
    if (report.has_status) PrintStatus(out, report.status);
    std::string line = std::string("Attach outcome ") + attach::OutcomeName(report.outcome) + ", pid " +
                       std::to_string(report.session.pid);
    if (report.injected) line += ", runtime load requested";
    if (report.initialized) line += ", initialized";
    if (report.reconnected) line += ", reconnected";
    for (const auto& note : report.notes) line += "; " + note;
    for (const auto& item : report.conflicts) line += "; conflict: " + item;
    // Long paths can reach the log limit in the middle of a UTF-8 character.
    auto length = std::min(line.size(), std::size_t{4000});
    while (length && length < line.size() && (line[length] & 0xc0) == 0x80) --length;
    WriteLog(LogSource::Launcher, std::string_view(line).substr(0, length));
}

}  // namespace pmw3_trainer::launcher
