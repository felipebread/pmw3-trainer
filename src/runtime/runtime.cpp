#include "protocol/runtime.hpp"

#include "identity.hpp"
#include "logging.hpp"
#include "settings.hpp"
#include "settings_worker.hpp"
#include "hook_registry.hpp"
#include "runtime_spine.hpp"
#include "conditional_hooks.hpp"
#include "feature_sites.hpp"
#include "multiplier_hooks.hpp"
#include "ability_hooks.hpp"
#include "renderer.hpp"
#include "render_profile.hpp"
#include "render_hooks.hpp"
#include "input.hpp"
#include "input_hooks.hpp"
#include "profiles/pmw3_pal.hpp"
#ifdef PMW3_TRAINER_TEST_PROFILE
#include "tests/test_profile.hpp"
#endif

#include <bcrypt.h>
#include <sddl.h>

#include <cstdio>
#include <cstring>
#include <new>
#include <string>
#include <vector>

// The beacon is exported as data (see runtime.def). Constant initialization
// places it in .data, so it is valid before any code runs.
extern "C" pmw3_trainer::protocol::RuntimeBeacon pmw3_trainer_beacon = {
    {'P', 'M', 'W', '3', 'T', 'R', 'N', 'R'},
    sizeof(pmw3_trainer::protocol::RuntimeBeacon),
    pmw3_trainer::protocol::kBeaconLayout,
    pmw3_trainer::protocol::kVersion,
    pmw3_trainer::protocol::kRuntimeVersion,
    0,
    pmw3_trainer::protocol::Stage::Dormant,
    pmw3_trainer::protocol::Failure::None,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    {},
};

namespace {

using namespace pmw3_trainer::protocol;
using pmw3_trainer::ByteSpan;
using pmw3_trainer::GameProfile;

SRWLOCK status_lock = SRWLOCK_INIT;
RuntimeStatus status{sizeof(RuntimeStatus), kVersion, Stage::Dormant, LogState::NotAttempted, kRuntimeVersion};
Mode active_mode = Mode::Local;
Result first_result = Result::Ok;
std::uint8_t session_token[16]{};
ULONGLONG ready_tick = 0;
HANDLE endpoint_pipe = INVALID_HANDLE_VALUE;
pmw3_trainer::runtime::RuntimeSpine runtime_spine;
#ifndef PMW3_TRAINER_TEST_PROFILE
pmw3_trainer::PersistentSettings initial_settings;
pmw3_trainer::SettingsResult settings_load_result = pmw3_trainer::SettingsResult::Missing;
DWORD WINAPI SettingsThread(void*) {
    auto current = initial_settings;
    pmw3_trainer::runtime::SettingsWorker worker(pmw3_trainer::SettingsPath(),initial_settings,settings_load_result);
    bool reported = false;
    for (;;) {
        Sleep(250);
        pmw3_trainer::ui::SavedAppearance appearance{};
        if (pmw3_trainer::ui::TryAppearanceSnapshot(appearance)) {
            current.light = appearance.light; current.accent = appearance.accent;
            current.size_percent = appearance.size_percent; current.hotkey = appearance.shortcut;
        }
        const auto snapshot = runtime_spine.Snapshot();
        for (const auto& feature : kFeatures) if (IsMultiplierFeature(feature.id)) {
            const auto index = StatusIndex(feature.id);
            current.multiplier_bits[index] = static_cast<std::uint32_t>(snapshot.features[index].requested_value);
        }
        const auto result = worker.Poll(current);
        if (result == pmw3_trainer::SettingsResult::Ok) {
            reported = false;
        } else if (!reported) {
            pmw3_trainer::WriteLog(pmw3_trainer::LogSource::Runtime,
                settings_load_result == pmw3_trainer::SettingsResult::IoError ?
                "Settings could not be read at startup. Saving is disabled for this session; restart the game when the file is accessible." :
                result == pmw3_trainer::SettingsResult::UnsupportedVersion ?
                "Settings were written by an unsupported version. Saving is disabled for this session." :
                "Could not save user settings; retrying.");
            reported = true;
        }
    }
}
bool ReadUiFeatures(void*,pmw3_trainer::ui::FeatureSnapshot& copy) {
    const auto snapshot = runtime_spine.Snapshot();
    copy.session = snapshot.session_id; copy.epoch = snapshot.world_epoch; copy.features = snapshot.features;
    return copy.session != 0;
}
CommandOutcome SubmitUiFeature(void*,const CommandRequestMessage& request,std::uint64_t now) {
    return runtime_spine.Submit(request,now,true);
}
CommandResultReplyMessage UiFeatureReceipt(void*,std::uint32_t sequence) {
    const auto result = runtime_spine.CommandResult(sequence);
    CommandResultReplyMessage reply{};
    reply.command_sequence = sequence; reply.state = result.state; reply.outcome = result.outcome;
    return reply;
}
#endif
pmw3_trainer::hooks::MinHookBackend hook_backend;
pmw3_trainer::hooks::Registry hook_registry(hook_backend);

using UpdateFunction = void(__thiscall*)(void*);
UpdateFunction original_game_update = nullptr;
UpdateFunction original_player_update = nullptr;

void __fastcall GameUpdateDispatcher(void* game, void*) noexcept {
    runtime_spine.BeforeGameUpdate(game);
    original_game_update(game);
    runtime_spine.AfterGameUpdate(game);
}

void __fastcall PlayerUpdateDispatcher(void* player, void*) noexcept {
    runtime_spine.BeforePlayerUpdate(player);
    original_player_update(player);
    runtime_spine.AfterPlayerUpdate();
}

void Log(const std::string& message) noexcept {
    pmw3_trainer::WriteLog(pmw3_trainer::LogSource::Runtime, message);
}

// Seqlock writer for the beacon. Readers in other processes retry while odd.
template <typename Update>
void PublishBeacon(Update update) noexcept {
    InterlockedIncrement(&pmw3_trainer_beacon.sequence);
    MemoryBarrier();
    update(pmw3_trainer_beacon);
    MemoryBarrier();
    InterlockedIncrement(&pmw3_trainer_beacon.sequence);
}

std::uint64_t FileTimeValue(const FILETIME& time) {
    return (static_cast<std::uint64_t>(time.dwHighDateTime) << 32) | time.dwLowDateTime;
}

std::uint32_t HostBase() {
    return static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)));
}

pmw3_trainer::ImageReader SelfReader(std::uint32_t base) {
    return [base](std::uint32_t rva, void* output, std::size_t size) {
        SIZE_T read = 0;
        return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(std::uintptr_t{base} + rva),
                                 output, size, &read) && read == size;
    };
}

#ifdef PMW3_TRAINER_TEST_PROFILE
// Test-only build. It accepts tests/attach_target.exe instead of the game and
// does not check a file hash. The shipping runtime never compiles this branch.
const GameProfile& HostProfile() {
    static const GameProfile profile = [] {
        GameProfile value;
        value.executable_name = L"attach_target.exe";
        value.require_hash = false;
        value.required_base = 0x00400000;
        const std::uint32_t section = pmw3_trainer::FindSectionRva(SelfReader(HostBase()), ".pmw3t");
        if (section != 0) {
            value.owned_spans.push_back({section, "test owned marker", {'P', 'M', 'W', '3', 'T', 'E', 'S', 'T'}});
            value.external_sites.push_back(
                {section + 16, "test external marker", {'E', 'X', 'T', 'E', 'R', 'N', 'A', 'L'}});
        }
        const std::uint32_t base = HostBase();
        const HMODULE host = GetModuleHandleW(nullptr);
        const auto game = reinterpret_cast<std::uintptr_t>(GetProcAddress(host, "Pmw3TestGameUpdate"));
        const auto player = reinterpret_cast<std::uintptr_t>(GetProcAddress(host, "Pmw3TestPlayerUpdate"));
        if (game != 0) {
            const auto rva = static_cast<std::uint32_t>(game - base);
            value.owned_spans.push_back({rva, "test game dispatcher",
                std::vector<std::uint8_t>(pmw3_trainer::tests::kGameUpdateEntry.begin(),
                                          pmw3_trainer::tests::kGameUpdateEntry.end())});
        }
        if (player != 0) {
            const auto rva = static_cast<std::uint32_t>(player - base);
            value.owned_spans.push_back({rva, "test player dispatcher",
                std::vector<std::uint8_t>(pmw3_trainer::tests::kPlayerUpdateEntry.begin(),
                                          pmw3_trainer::tests::kPlayerUpdateEntry.end())});
        }
        const auto damage = reinterpret_cast<std::uintptr_t>(GetProcAddress(host, "Pmw3TestDamageSite"));
        const auto timer = reinterpret_cast<std::uintptr_t>(GetProcAddress(host, "Pmw3TestDurationSite"));
        if (damage != 0) {
            const auto rva = static_cast<std::uint32_t>(damage - base);
            value.owned_spans.push_back({rva, "test damage guard",
                {pmw3_trainer::feature_sites::kDamageGuardBytes.begin(),
                 pmw3_trainer::feature_sites::kDamageGuardBytes.begin() + pmw3_trainer::feature_sites::kDamageTestSize}});
        }
        if (timer != 0) {
            const auto rva = static_cast<std::uint32_t>(timer - base);
            value.owned_spans.push_back({rva, "test power-up timer",
                {pmw3_trainer::feature_sites::kPowerUpTimerBytes.begin(),
                 pmw3_trainer::feature_sites::kPowerUpTimerBytes.end()}});
        }
        const auto speed_operand = reinterpret_cast<std::uintptr_t>(GetProcAddress(host, "Pmw3TestSpeedBase"));
        const auto speed_bytes = pmw3_trainer::feature_sites::SpeedBytes(static_cast<std::uint32_t>(speed_operand));
        const std::pair<const char*, std::vector<std::uint8_t>> multiplier_sites[] = {
            {"Pmw3TestSpeedSite", {speed_bytes.begin(), speed_bytes.end()}},
            {"Pmw3TestJumpSite", {pmw3_trainer::feature_sites::kJumpBytes.begin(),
                                  pmw3_trainer::feature_sites::kJumpBytes.end()}},
            {"Pmw3TestBounceLaunchSite", {pmw3_trainer::feature_sites::kBounceLaunchBytes.begin(),
                                          pmw3_trainer::feature_sites::kBounceLaunchBytes.end()}},
            {"Pmw3TestBounceUpdateSite", {pmw3_trainer::feature_sites::kBounceUpdateBytes.begin(),
                                          pmw3_trainer::feature_sites::kBounceUpdateBytes.end()}},
        };
        for (const auto& site : multiplier_sites) {
            const auto address = reinterpret_cast<std::uintptr_t>(GetProcAddress(host, site.first));
            if (address != 0) {
                const auto rva = static_cast<std::uint32_t>(address - base);
                    value.owned_spans.push_back({rva, site.first, site.second});
            }
        }
        const auto charge_input = reinterpret_cast<std::uintptr_t>(GetProcAddress(host, "Pmw3TestChargeInput"));
        const auto air_gate = reinterpret_cast<std::uintptr_t>(GetProcAddress(host, "Pmw3TestAirGate"));
        const auto ground_site = reinterpret_cast<std::uintptr_t>(GetProcAddress(host, "Pmw3TestRollGroundSite"));
        const auto ground_stop = reinterpret_cast<std::uintptr_t>(GetProcAddress(host, "Pmw3TestRollGroundStop"));
        const auto charge = pmw3_trainer::feature_sites::AbsoluteEdxLoadBytes(static_cast<std::uint32_t>(charge_input));
        const auto ground = pmw3_trainer::feature_sites::GroundExpiryBytes(
            static_cast<std::uint32_t>(ground_site), static_cast<std::uint32_t>(ground_stop));
        const auto air = pmw3_trainer::feature_sites::AbsoluteEaxLoadBytes(static_cast<std::uint32_t>(air_gate));
        std::vector<std::uint8_t> air_span{air.begin(), air.end()};
        air_span.insert(air_span.end(), {0x85, 0xC0}); // Retain the native TEST after the five-byte hook.
        const std::pair<const char*, std::vector<std::uint8_t>> ability_sites[]{
            {"Pmw3TestBounceEntrySite", {pmw3_trainer::feature_sites::kBounceEntryBytes.begin(),
                                        pmw3_trainer::feature_sites::kBounceEntryBytes.end()}},
            {"Pmw3TestStrongestBounceSite", {pmw3_trainer::feature_sites::kStrongestBounceBytes.begin(),
                                            pmw3_trainer::feature_sites::kStrongestBounceBytes.end()}},
            {"Pmw3TestChargeSite", {charge.begin(), charge.end()}},
            {"Pmw3TestRollGroundSite", {ground.begin(), ground.end()}},
            {"Pmw3TestRollAirSite", std::move(air_span)},
        };
        for (const auto& site : ability_sites) {
            const auto address = reinterpret_cast<std::uintptr_t>(GetProcAddress(host, site.first));
            if (address != 0) {
                const auto rva = static_cast<std::uint32_t>(address - base);
                    value.owned_spans.push_back({rva, site.first, site.second});
            }
        }
        for (const auto& site : pmw3_trainer::feature_sites::kHookSites) if (site.test_export) {
            const auto address = reinterpret_cast<std::uintptr_t>(GetProcAddress(host,site.test_export));
            if (address) value.AddHookSite(site.name,static_cast<std::uint32_t>(address-base));
        }
        return value;
    }();
    return profile;
}
#else
const GameProfile& HostProfile() { return pmw3_trainer::SupportedProfile(); }
#endif

pmw3_trainer::runtime::GameLayout HostLayout() {
#ifdef PMW3_TRAINER_TEST_PROFILE
    const auto stats_root = reinterpret_cast<std::uintptr_t>(
        GetProcAddress(GetModuleHandleW(nullptr), "Pmw3TestStatsRoot"));
    const auto player_root = reinterpret_cast<std::uintptr_t>(
        GetProcAddress(GetModuleHandleW(nullptr), "Pmw3TestPlayerRoot"));
    const auto bounce_flag = reinterpret_cast<std::uintptr_t>(
        GetProcAddress(GetModuleHandleW(nullptr), "Pmw3TestInfiniteBounceFlag"));
    const auto rva = [](const char* name) {
        const auto address = reinterpret_cast<std::uintptr_t>(GetProcAddress(GetModuleHandleW(nullptr), name));
        return address == 0 ? 0u : static_cast<std::uint32_t>(address - HostBase());
    };
    return {rva("Pmw3TestGameSingleton"), static_cast<std::uint32_t>(player_root - HostBase()), 0x24, pmw3_trainer::tests::kGameStateOffset,
            pmw3_trainer::tests::kCurrentLevelIndexOffset, pmw3_trainer::tests::kActiveWorldOffset,
            pmw3_trainer::tests::kGameplayState,
            {static_cast<std::uint32_t>(stats_root - HostBase()),
             pmw3_trainer::tests::kHealthRootOffset, pmw3_trainer::tests::kHealthContainerOffset,
             pmw3_trainer::tests::kHpOffset, pmw3_trainer::tests::kLivesOffset},
            static_cast<std::uint32_t>(bounce_flag - HostBase()),
            {rva("Pmw3TestActivatePowerUp"), rva("Pmw3TestSetLevelIndex"), rva("Pmw3TestLevelTable"),
             0x7D4, 0x7E0, 0x19E8, 0x21C4, 26}};
#else
    namespace profile = pmw3_trainer::profiles::pmw3_pal;
    return {profile::kGameSingletonRva, profile::kPlayerRootRva, profile::kPlayerPointerOffset,
            profile::kGameStateOffset, profile::kCurrentLevelIndexOffset,
            profile::kActiveWorldOffset, profile::kGameplayState,
            {profile::kGameSingletonRva, profile::kHealthRootOffset,
             profile::kHealthContainerOffset, profile::kHpOffset, profile::kLivesOffset},
            pmw3_trainer::feature_sites::kInfiniteBounceFlagRva,
            {profile::kActivatePowerUpRva, profile::kSetLevelIndexRva, profile::kLevelTableRva,
             profile::kPlayerReadyOffset, profile::kPlayerPowerUpIdOffset,
             profile::kFrontendWorldOffset, profile::kWorldReadyOffset, profile::kFrontendState}};
#endif
}

std::vector<pmw3_trainer::hooks::HookSpec> DispatcherHooks() {
    using pmw3_trainer::hooks::HookSpec;
#ifdef PMW3_TRAINER_TEST_PROFILE
    const std::uint32_t base = HostBase();
    const HMODULE host = GetModuleHandleW(nullptr);
    void* game = reinterpret_cast<void*>(GetProcAddress(host, "Pmw3TestGameUpdate"));
    void* player = reinterpret_cast<void*>(GetProcAddress(host, "Pmw3TestPlayerUpdate"));
    return {
        HookSpec{"game-update", "GameUpdateDispatcher",
                 static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(game) - base), game,
                 reinterpret_cast<void*>(&GameUpdateDispatcher),
                 reinterpret_cast<void**>(&original_game_update),
                 std::vector<std::uint8_t>(pmw3_trainer::tests::kGameUpdateEntry.begin(),
                                           pmw3_trainer::tests::kGameUpdateEntry.end())},
        HookSpec{"player-update", "PlayerUpdateDispatcher",
                 static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(player) - base), player,
                 reinterpret_cast<void*>(&PlayerUpdateDispatcher),
                 reinterpret_cast<void**>(&original_player_update),
                 std::vector<std::uint8_t>(pmw3_trainer::tests::kPlayerUpdateEntry.begin(),
                                           pmw3_trainer::tests::kPlayerUpdateEntry.end())},
    };
#else
    const std::uint32_t base = HostBase();
    namespace profile = pmw3_trainer::profiles::pmw3_pal;
    return {
        HookSpec{"game-update", "GameUpdateDispatcher", HostProfile().HookRva("game-update"),
                 reinterpret_cast<void*>(base + HostProfile().HookRva("game-update")),
                 reinterpret_cast<void*>(&GameUpdateDispatcher),
                 reinterpret_cast<void**>(&original_game_update),
                 {0x6A, 0xFF, 0x68, 0x79, 0xC7, 0x71, 0x00, 0x64,
                  0xA1, 0x00, 0x00, 0x00, 0x00, 0x50}},
        HookSpec{"player-update", "PlayerUpdateDispatcher", HostProfile().HookRva("player-update"),
                 reinterpret_cast<void*>(base + HostProfile().HookRva("player-update")),
                 reinterpret_cast<void*>(&PlayerUpdateDispatcher),
                 reinterpret_cast<void**>(&original_player_update),
                 {0x81, 0xEC, 0xA0, 0x00, 0x00, 0x00, 0x53, 0x55, 0x56, 0x8B, 0xE9}},
    };
#endif
}

std::vector<pmw3_trainer::hooks::HookSpec> PersistentHooks() {
    auto specs = DispatcherHooks();
    const auto& profile = HostProfile();
    // The allowlist is built from verified named exports only in test builds;
    // shipping uses the exact supported-game RVAs and extended damage span.
#ifdef PMW3_TRAINER_TEST_PROFILE
    constexpr auto expected_hooks = pmw3_trainer::feature_sites::kHookCount;
#else
    constexpr auto expected_hooks = pmw3_trainer::feature_sites::kShippingHookCount;
#endif
    if (profile.dispatcher_rvas.size() != expected_hooks) return {};
    const auto damage_rva = profile.HookRva("damage");
    std::vector<std::uint8_t> damage_expected;
    for (const auto& span : profile.owned_spans) {
        if (span.rva == damage_rva) damage_expected = span.expected;
    }
    auto behaviors = pmw3_trainer::hooks::ConditionalHooks(HostBase(), damage_rva,
                                                         profile.HookRva("power-up-timer"), std::move(damage_expected));
    for (auto& spec : behaviors) specs.push_back(std::move(spec));
    std::uint32_t speed_operand_rva = pmw3_trainer::feature_sites::kSpeedOperandRva;
#ifdef PMW3_TRAINER_TEST_PROFILE
    const auto speed_operand = reinterpret_cast<std::uintptr_t>(
        GetProcAddress(GetModuleHandleW(nullptr), "Pmw3TestSpeedBase"));
    if (speed_operand == 0) return {};
    speed_operand_rva = static_cast<std::uint32_t>(speed_operand - HostBase());
#endif
    auto multipliers = pmw3_trainer::hooks::MultiplierHooks(HostBase(),
        {profile.HookRva("speed"), profile.HookRva("jump"), profile.HookRva("bounce-launch"),
         profile.HookRva("bounce-update"), speed_operand_rva});
    for (auto& spec : multipliers) specs.push_back(std::move(spec));
    namespace sites = pmw3_trainer::feature_sites;
    pmw3_trainer::hooks::AbilityHookSites abilities{
        profile.HookRva("infinite-bounce"), profile.HookRva("strongest-bounce"), profile.HookRva("instant-charge"),
        profile.HookRva("roll-ground"), profile.HookRva("roll-air"),
        sites::kFullChargeRva, sites::kChargeInputRva, sites::kRevVtableRva, sites::kRollAirGateRva,
        sites::kRollGroundStopRva, sites::kRollAirInputRva};
#ifdef PMW3_TRAINER_TEST_PROFILE
    const auto exported_rva = [](const char* name) {
        const auto address = reinterpret_cast<std::uintptr_t>(GetProcAddress(GetModuleHandleW(nullptr), name));
        return address == 0 ? 0u : static_cast<std::uint32_t>(address - HostBase());
    };
    abilities.full_charge_rva = exported_rva("Pmw3TestFullCharge");
    abilities.charge_input_rva = exported_rva("Pmw3TestChargeInput");
    abilities.rev_vtable_rva = exported_rva("Pmw3TestRevVtable");
    abilities.air_gate_rva = exported_rva("Pmw3TestAirGate");
    abilities.roll_ground_stop_rva = exported_rva("Pmw3TestRollGroundStop");
    abilities.roll_air_input_rva = exported_rva("Pmw3TestRollAirInput");
    if (abilities.full_charge_rva == 0 || abilities.charge_input_rva == 0 ||
        abilities.rev_vtable_rva == 0 || abilities.air_gate_rva == 0 || abilities.roll_ground_stop_rva == 0 ||
        abilities.roll_air_input_rva == 0) return {};
#endif
    auto ability_hooks = pmw3_trainer::hooks::AbilityHooks(HostBase(), abilities);
    for (auto& spec : ability_hooks) specs.push_back(std::move(spec));
#ifndef PMW3_TRAINER_TEST_PROFILE
    namespace graphics = pmw3_trainer::profiles::pmw3_pal;
    auto releases = pmw3_trainer::ui::DeviceReleaseHooks(HostBase(),profile.HookRva("device-release"),
        profile.HookRva("device-release-create-a"),profile.HookRva("device-release-create-b"));
    for (auto& spec : releases) specs.push_back(std::move(spec));
    auto renderer = pmw3_trainer::ui::RenderHooks(HostBase(), profile.HookRva("present"),
        profile.HookRva("reset"), graphics::kPresentParametersRva);
    for (auto& spec : renderer) specs.push_back(std::move(spec));
    auto input = pmw3_trainer::ui::InputHooks(HostBase(), profile.HookRva("input-poll"),
        graphics::kInputPollFunctionRva, profile.HookRva("input-control"));
    for (auto& spec : input) specs.push_back(std::move(spec));
#endif
    return specs;
}

Failure HookFailure(pmw3_trainer::hooks::InstallFailure failure) {
    using pmw3_trainer::hooks::InstallFailure;
    switch (failure) {
        case InstallFailure::Conflict: return Failure::HookConflict;
        case InstallFailure::Initialize: return Failure::HookInitializeFailed;
        case InstallFailure::Create: return Failure::HookCreateFailed;
        case InstallFailure::Enable: return Failure::HookEnableFailed;
        default: return Failure::InternalError;
    }
}

struct HostCheck {
    Failure failure = Failure::None;
    std::uint32_t failure_rva = 0;
    std::uint32_t verified = 0;
};

HostCheck ValidateHost() {
    HostCheck check;
    const GameProfile& profile = HostProfile();
    std::wstring path(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (length == 0 || length >= path.size()) {
        check.failure = Failure::HostNameMismatch;
        return check;
    }
    path.resize(length);
    const auto slash = path.find_last_of(L"\\/");
    const std::wstring name = slash == std::wstring::npos ? path : path.substr(slash + 1);
    if (CompareStringOrdinal(name.c_str(), -1, profile.executable_name.c_str(), -1, TRUE) != CSTR_EQUAL) {
        check.failure = Failure::HostNameMismatch;
        return check;
    }
    check.verified |= kVerifiedName;

    const std::uint32_t base = HostBase();
    if (base != profile.required_base) {
        check.failure = Failure::HostBaseMismatch;
        return check;
    }
    check.verified |= kVerifiedBase;

    const auto read = SelfReader(base);
    pmw3_trainer::ImageInfo info;
    if (!pmw3_trainer::ReadImageInfo(read, info) || info.machine != profile.machine ||
        info.image_base != profile.required_base ||
        (profile.size_of_image != 0 && info.size_of_image != profile.size_of_image)) {
        check.failure = Failure::HostHeaderMismatch;
        return check;
    }
    check.verified |= kVerifiedHeaders;

    if (profile.require_hash) {
        pmw3_trainer::Sha256 digest{};
        std::uint64_t size = 0;
        DWORD error = 0;
        if (!pmw3_trainer::HashFile(path, digest, size, error)) {
            check.failure = Failure::HostHashUnavailable;
            return check;
        }
        if (digest != profile.sha256 || (profile.file_size != 0 && size != profile.file_size)) {
            check.failure = Failure::HostHashMismatch;
            return check;
        }
        check.verified |= kVerifiedHash;
    }

    const auto spans = pmw3_trainer::VerifySpans(profile.owned_spans, read);
    if (!spans.mismatches.empty()) {
        check.failure = Failure::LiveBytesMismatch;
        check.failure_rva = spans.mismatches.front().rva;
        return check;
    }
    check.verified |= kVerifiedLiveBytes;
    return check;
}

std::wstring PipeName(std::uint32_t pid, std::uint64_t session) {
    wchar_t suffix[40]{};
    std::swprintf(suffix, 40, L"%lu.%016llx", static_cast<unsigned long>(pid),
                  static_cast<unsigned long long>(session));
    return std::wstring(kPipePrefix) + suffix;
}

// DACL: only the host token's user may open the endpoint.
RuntimeStatus Snapshot() {
    AcquireSRWLockShared(&status_lock);
    RuntimeStatus copy = status;
    const ULONGLONG ready = ready_tick;
    ReleaseSRWLockShared(&status_lock);
    const auto spine = runtime_spine.Snapshot();
    copy.game_dispatch_calls = spine.game_dispatch_calls;
    copy.player_dispatch_calls = spine.player_dispatch_calls;
    copy.game_native_calls = spine.game_native_calls;
    copy.player_native_calls = spine.player_native_calls;
    copy.game_state = spine.game_state;
    copy.current_level_index = spine.current_level_index;
    copy.gameplay_active = spine.gameplay_active;
    copy.player_available = spine.player_available;
    copy.command_queue_depth = spine.commands.depth;
    copy.commands_accepted = spine.commands.accepted;
    copy.commands_rejected = spine.commands.rejected;
    copy.commands_processed = spine.commands.processed;
    copy.last_command_sequence = spine.commands.last_sequence;
    copy.last_command_outcome = spine.commands.last_outcome;
    copy.world_epoch = spine.world_epoch;
    copy.multiplier_diagnostics = pmw3_trainer::hooks::ReadMultiplierDiagnostics();
    copy.renderer = pmw3_trainer::ui::RendererSnapshot();
    copy.input = pmw3_trainer::ui::InputSnapshot();
    const auto render_profile = pmw3_trainer::ui::ReadRenderProfile();
    copy.render_diagnostics.enabled = render_profile.enabled ? 1u : 0u;
    copy.render_diagnostics.coherent = render_profile.coherent ? 1u : 0u;
    copy.render_diagnostics.generation = render_profile.generation;
    copy.render_diagnostics.dropped = render_profile.dropped;
    copy.render_diagnostics.frequency = render_profile.frequency;
    copy.render_diagnostics.stages = render_profile.stages;
    if (copy.stage == Stage::GameReady) {
        copy.feature_count = kFeatureStatusCount;
        copy.feature_capacity = kFeatureStatusCount;
        for (std::size_t index = 0; index < kFeatureStatusCount; ++index) {
            copy.features[index] = spine.features[index];
        }
    } else {
        copy.feature_count = 0;
        copy.feature_capacity = kFeatureStatusCount;
    }
    if (copy.stage == Stage::GameReady) {
        // Recheck every complete span. At a dispatcher only the five-byte E9
        // prefix belongs to us; every remaining byte must still be stock.
        std::uint32_t checked = 0, mismatched = 0, first_mismatch = 0;
        const auto read = SelfReader(copy.module_base);
        for (const auto& span : HostProfile().owned_spans) {
            ++checked;
            bool healthy = false;
            if (hook_registry.OwnsSpan(span.rva, span.expected.size())) {
                healthy = hook_registry.VerifyOwnedSpan(span.rva, span.expected.data(), span.expected.size(),
                                                        pmw3_trainer::hooks::ReadLocalMemory);
            } else {
                std::vector<std::uint8_t> actual(span.expected.size());
                healthy = read(span.rva, actual.data(), actual.size()) && actual == span.expected;
            }
            if (!healthy) {
                ++mismatched;
                if (first_mismatch == 0) first_mismatch = span.rva;
            }
        }
        const auto hooks = hook_registry.VerifyOwned(pmw3_trainer::hooks::ReadLocalMemory);
        copy.live_spans_checked = checked;
        copy.live_spans_mismatched = mismatched;
        copy.first_mismatch_rva = first_mismatch;
        copy.hooks_expected = static_cast<std::uint32_t>(HostProfile().dispatcher_rvas.size());
        copy.hooks_installed = hook_registry.Count();
        copy.hooks_mismatched = hooks.mismatched;
        copy.first_hook_mismatch_rva = hooks.first_mismatch_rva;
        copy.uptime_ms = GetTickCount64() - ready;
    }
    return copy;
}

void CountConnection(bool rejected) {
    AcquireSRWLockExclusive(&status_lock);
    if (rejected) {
        ++status.connections_rejected;
    } else {
        ++status.connections_served;
    }
    ReleaseSRWLockExclusive(&status_lock);
}

// ----- Endpoint ---------------------------------------------------------

enum class Io { Ok, Timeout, Broken, Oversized, Failed };

Io WaitIo(HANDLE pipe, OVERLAPPED& overlapped, BOOL started, DWORD timeout, DWORD& bytes) {
    bytes = 0;
    if (!started) {
        const DWORD error = GetLastError();
        if (error == ERROR_MORE_DATA) return Io::Oversized;
        if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED || error == ERROR_NO_DATA) {
            return Io::Broken;
        }
        if (error != ERROR_IO_PENDING) return Io::Failed;
    }
    if (WaitForSingleObject(overlapped.hEvent, timeout) != WAIT_OBJECT_0) {
        CancelIoEx(pipe, &overlapped);
        GetOverlappedResult(pipe, &overlapped, &bytes, TRUE);
        return Io::Timeout;
    }
    if (!GetOverlappedResult(pipe, &overlapped, &bytes, FALSE)) {
        const DWORD error = GetLastError();
        if (error == ERROR_MORE_DATA) return Io::Oversized;
        if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED) return Io::Broken;
        return Io::Failed;
    }
    return Io::Ok;
}

Io ReadMessage(HANDLE pipe, HANDLE event, std::uint8_t* buffer, DWORD& bytes) {
    OVERLAPPED overlapped{};
    overlapped.hEvent = event;
    ResetEvent(event);
    const BOOL started = ReadFile(pipe, buffer, kMaxMessageSize, nullptr, &overlapped);
    return WaitIo(pipe, overlapped, started, kPipeIoTimeoutMs, bytes);
}

bool WriteMessage(HANDLE pipe, HANDLE event, const void* message, DWORD size) {
    OVERLAPPED overlapped{};
    overlapped.hEvent = event;
    ResetEvent(event);
    const BOOL started = WriteFile(pipe, message, size, nullptr, &overlapped);
    DWORD bytes = 0;
    return WaitIo(pipe, overlapped, started, kPipeIoTimeoutMs, bytes) == Io::Ok && bytes == size;
}

MessageHeader ReplyHeader(MessageType type, std::uint32_t size, std::uint32_t sequence) {
    return MessageHeader{size, kVersion, type, sequence};
}

bool TokenMatches(const std::uint8_t* token) {
    std::uint8_t difference = 0;
    for (std::size_t i = 0; i < sizeof(session_token); ++i) difference |= token[i] ^ session_token[i];
    return difference == 0;
}

// Serves one client: Hello first, then status requests. Any protocol error
// receives an ErrorReply and ends the connection.
void ServeClient(HANDLE pipe, HANDLE event, std::uint64_t session_id) {
    alignas(8) std::uint8_t buffer[kMaxMessageSize]{};
    bool authenticated = false;
    bool rejected = false;
    for (int messages = 0; messages < 32; ++messages) {
        DWORD bytes = 0;
        const Io io = ReadMessage(pipe, event, buffer, bytes);
        EndpointResult error = EndpointResult::Ok;
        MessageHeader header{};
        if (io == Io::Oversized) {
            error = EndpointResult::Malformed;
        } else if (io != Io::Ok) {
            break;  // Closed, idle timeout or I/O failure.
        } else if (bytes < sizeof(header)) {
            error = EndpointResult::Malformed;
        } else {
            std::memcpy(&header, buffer, sizeof(header));
            if (header.size != bytes) {
                error = EndpointResult::Malformed;
            } else if (header.version != kVersion) {
                error = EndpointResult::UnsupportedVersion;
            } else if (header.type == MessageType::Hello) {
                HelloMessage hello{};
                if (bytes != sizeof(hello)) {
                    error = EndpointResult::Malformed;
                } else {
                    std::memcpy(&hello, buffer, sizeof(hello));
                    ULONG peer = 0;
                    if (!GetNamedPipeClientProcessId(pipe, &peer) || peer != hello.client_pid) {
                        error = EndpointResult::PeerMismatch;
                    } else if (!TokenMatches(hello.token)) {
                        error = EndpointResult::AuthenticationFailed;
                    } else {
                        authenticated = true;
                        HelloReplyMessage reply{ReplyHeader(MessageType::HelloReply, sizeof(HelloReplyMessage),
                                                            header.sequence),
                                                EndpointResult::Ok, GetCurrentProcessId(), session_id};
                        if (!WriteMessage(pipe, event, &reply, sizeof(reply))) break;
                        continue;
                    }
                }
            } else if (header.type == MessageType::StatusRequest) {
                if (bytes != sizeof(StatusRequestMessage)) {
                    error = EndpointResult::Malformed;
                } else if (!authenticated) {
                    error = EndpointResult::NotAuthenticated;
                } else {
#ifdef PMW3_TRAINER_TEST_PROFILE
                    // Test-only: reproduces an allocation failure while building a status reply.
                    if (header.sequence == 0x7E570001u &&
                        GetEnvironmentVariableW(L"PMW3_TEST_ENDPOINT_THROW", nullptr, 0) != 0) {
                        throw std::bad_alloc();
                    }
#endif
                    StatusReplyMessage reply{ReplyHeader(MessageType::StatusReply, sizeof(StatusReplyMessage),
                                                         header.sequence),
                                             Snapshot()};
                    if (!WriteMessage(pipe, event, &reply, sizeof(reply))) break;
                    continue;
                }
            } else if (header.type == MessageType::CommandRequest) {
                if (bytes != sizeof(CommandRequestMessage)) {
                    error = EndpointResult::Malformed;
                } else if (!authenticated) {
                    error = EndpointResult::NotAuthenticated;
                } else {
                    CommandRequestMessage request{};
                    std::memcpy(&request, buffer, sizeof(request));
                    const CommandOutcome outcome = runtime_spine.Submit(request, GetTickCount64());
                    const auto spine = runtime_spine.Snapshot();
                    CommandReplyMessage reply{
                        ReplyHeader(MessageType::CommandReply, sizeof(CommandReplyMessage), header.sequence),
                        outcome, spine.commands.depth, spine.world_epoch};
                    if (!WriteMessage(pipe, event, &reply, sizeof(reply))) break;
                    continue;
                }
            } else if (header.type == MessageType::CommandResultRequest) {
                CommandResultRequestMessage request{};
                if (bytes != sizeof(request)) {
                    error = EndpointResult::Malformed;
                } else if (!authenticated) {
                    error = EndpointResult::NotAuthenticated;
                } else {
                    std::memcpy(&request, buffer, sizeof(request));
                    if (request.command_sequence == 0 || request.reserved != 0) {
                        error = EndpointResult::Malformed;
                    } else {
                        const auto result = runtime_spine.CommandResult(request.command_sequence);
                        CommandResultReplyMessage reply{
                            ReplyHeader(MessageType::CommandResultReply, sizeof(CommandResultReplyMessage), header.sequence),
                            result.sequence, result.state, result.outcome, 0};
                        if (!WriteMessage(pipe, event, &reply, sizeof(reply))) break;
                        continue;
                    }
                }
            } else {
                error = EndpointResult::UnknownRequest;
            }
        }
        rejected = true;
        ErrorReplyMessage reply{ReplyHeader(MessageType::ErrorReply, sizeof(ErrorReplyMessage), header.sequence),
                                error, 0};
        WriteMessage(pipe, event, &reply, sizeof(reply));
        Log("Endpoint rejected a request; result " + std::to_string(static_cast<std::uint32_t>(error)) + ".");
        // Give the client a bounded chance to read the reply and close first.
        ReadMessage(pipe, event, buffer, bytes);
        break;
    }
    CountConnection(rejected || !authenticated);
}

DWORD WINAPI EndpointThread(void* parameter) {
    const std::uint64_t session_id = *static_cast<const std::uint64_t*>(parameter);
    delete static_cast<std::uint64_t*>(parameter);
    HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (event == nullptr) return 1;
    for (;;) {
        OVERLAPPED overlapped{};
        overlapped.hEvent = event;
        ResetEvent(event);
        bool connected = ConnectNamedPipe(endpoint_pipe, &overlapped) != 0;
        if (!connected) {
            const DWORD error = GetLastError();
            if (error == ERROR_PIPE_CONNECTED) {
                connected = true;
            } else if (error == ERROR_IO_PENDING) {
                DWORD bytes = 0;
                connected = WaitForSingleObject(event, INFINITE) == WAIT_OBJECT_0 &&
                            GetOverlappedResult(endpoint_pipe, &overlapped, &bytes, FALSE);
            }
        }
        if (connected) {
            // An exception must never leave this thread: it would terminate the
            // game. Serving allocates (live span checks, log text), so a failure
            // there drops this client, counts it as rejected and keeps serving.
            // No pipe I/O is pending when ServeClient can throw.
            try {
                ServeClient(endpoint_pipe, event, session_id);
            } catch (...) {
                CountConnection(true);
                try {
                    Log("Endpoint request failed with an internal error; the connection was closed.");
                } catch (...) {
                }
            }
        }
        DisconnectNamedPipe(endpoint_pipe);
        if (!connected) Sleep(50);  // Avoid a busy loop after an unexpected connect failure.
    }
}

void Fault(Failure failure, std::uint32_t rva, std::uint32_t verified, Result& result, Result code) {
    status.stage = Stage::Faulted;
    status.failure = failure;
    status.failure_rva = rva;
    status.verified_mask = verified;
    PublishBeacon([&](RuntimeBeacon& beacon) {
        beacon.stage = Stage::Faulted;
        beacon.failure = failure;
    });
    result = code;
    char text[96]{};
    std::snprintf(text, sizeof(text), "Game initialization failed; failure %u, rva 0x%08X.",
                  static_cast<unsigned>(failure), static_cast<unsigned>(rva));
    Log(text);
}

// Called with status_lock held exclusively and stage == Initializing.
Result InitializeGame(std::uint32_t launcher_pid) {
    Result result = Result::Ok;
    FILETIME creation{}, exit{}, kernel{}, user{};
    GetProcessTimes(GetCurrentProcess(), &creation, &exit, &kernel, &user);
    status.host_pid = GetCurrentProcessId();
    status.host_creation_time = FileTimeValue(creation);
    status.module_base = HostBase();
#ifdef PMW3_TRAINER_TEST_PROFILE
    // Test-only: reproduces an allocation failure during initialization.
    if (GetEnvironmentVariableW(L"PMW3_TEST_INIT_THROW", nullptr, 0) != 0) throw std::bad_alloc();
#endif

    const HostCheck host = ValidateHost();
    if (host.failure != Failure::None) {
        Fault(host.failure, host.failure_rva, host.verified, result, Result::UnsupportedHost);
        return result;
    }

    std::uint64_t session_id = 0;
    if (!BCRYPT_SUCCESS(BCryptGenRandom(nullptr, session_token, sizeof(session_token),
                                        BCRYPT_USE_SYSTEM_PREFERRED_RNG)) ||
        !BCRYPT_SUCCESS(BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(&session_id), sizeof(session_id),
                                        BCRYPT_USE_SYSTEM_PREFERRED_RNG)) ||
        session_id == 0) {
        Fault(Failure::TokenUnavailable, 0, host.verified, result, Result::EndpointFailed);
        return result;
    }

    // The runtime is pinned before any entry jump can point into it. Hooks are
    // prepared and enabled as one transaction; GameReady is impossible with a
    // partial dispatcher set.
    HMODULE pinned = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                            reinterpret_cast<LPCWSTR>(&GameUpdateDispatcher), &pinned)) {
        Fault(Failure::HookInitializeFailed, 0, host.verified, result, Result::HookFailed);
        return result;
    }
#ifndef PMW3_TRAINER_TEST_PROFILE
    settings_load_result = pmw3_trainer::LoadSettings(pmw3_trainer::SettingsPath(),initial_settings);
    if (settings_load_result == pmw3_trainer::SettingsResult::Invalid || settings_load_result == pmw3_trainer::SettingsResult::IoError ||
        settings_load_result == pmw3_trainer::SettingsResult::UnsupportedVersion)
        pmw3_trainer::WriteLog(pmw3_trainer::LogSource::Runtime,"User settings unavailable or invalid; using defaults.");
    runtime_spine.Configure(status.module_base, session_id, HostLayout(), &initial_settings.multiplier_bits);
    pmw3_trainer::ui::ConfigureAppearance({initial_settings.light,initial_settings.accent,initial_settings.size_percent,initial_settings.hotkey});
    pmw3_trainer::ui::ConfigureRenderer(std::uintptr_t{status.module_base} +
        pmw3_trainer::profiles::pmw3_pal::kD3DDeviceRva);
#else
    runtime_spine.Configure(status.module_base, session_id, HostLayout());
#endif
    auto hook_specs = PersistentHooks();
#ifdef PMW3_TRAINER_TEST_PROFILE
    // Make MinHook reject the named second Super Bounce preparation before
    // activation. Missing test exports may yield an empty list instead.
    if (hook_specs.size() == pmw3_trainer::feature_sites::kHookCount &&
        GetEnvironmentVariableW(L"PMW3_TEST_FAIL_BOUNCE_PREPARE", nullptr, 0) != 0) {
        for (auto& spec : hook_specs) {
            if (spec.id != nullptr && std::strcmp(spec.id, "super-bounce-update") == 0) {
                spec.detour = &status;
                break;
            }
        }
    }
#endif
    const auto hook_result = hook_registry.Install(hook_specs, pmw3_trainer::hooks::ReadLocalMemory);
    if (hook_result.failure != pmw3_trainer::hooks::InstallFailure::None) {
        // If ApplyQueued was attempted, MinHook may already have redirected a
        // game thread. The pinned runtime and every trampoline stay resident
        // as pass-through code until process exit, even though we report Faulted.
        Fault(HookFailure(hook_result.failure), hook_result.failure_rva, host.verified, result, Result::HookFailed);
        return result;
    }
    status.hooks_expected = static_cast<std::uint32_t>(HostProfile().dispatcher_rvas.size());
    status.hooks_installed = hook_registry.Count();

    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (!pmw3_trainer::BuildUserOnlySecurity(descriptor, false)) {
        Fault(Failure::EndpointCreateFailed, 0, host.verified, result, Result::EndpointFailed);
        return result;
    }
    SECURITY_ATTRIBUTES attributes{sizeof(attributes), descriptor, FALSE};
    const std::wstring name = PipeName(status.host_pid, session_id);
    endpoint_pipe = CreateNamedPipeW(
        name.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1,
        kMaxMessageSize, kMaxMessageSize, 0, &attributes);
    LocalFree(descriptor);
    if (endpoint_pipe == INVALID_HANDLE_VALUE) {
        Fault(Failure::EndpointCreateFailed, 0, host.verified, result, Result::EndpointFailed);
        return result;
    }

    auto* parameter = new (std::nothrow) std::uint64_t(session_id);
    HANDLE thread = nullptr;
    if (parameter != nullptr) {
        thread = CreateThread(nullptr, 0, EndpointThread, parameter, 0, nullptr);
    }
    if (thread == nullptr) {
        delete parameter;
        CloseHandle(endpoint_pipe);
        endpoint_pipe = INVALID_HANDLE_VALUE;
        Fault(Failure::EndpointThreadFailed, 0, host.verified, result, Result::EndpointFailed);
        return result;
    }
    CloseHandle(thread);

    status.verified_mask = host.verified | kVerifiedHooks | kVerifiedEndpoint;
    status.session_id = session_id;
    status.failure = Failure::None;
    ready_tick = GetTickCount64();
    char text[128]{};
    std::snprintf(text, sizeof(text), "Initialized in game process; launcher pid %u, session %016llx.",
                  static_cast<unsigned>(launcher_pid), static_cast<unsigned long long>(session_id));
    const bool logged = pmw3_trainer::WriteLog(pmw3_trainer::LogSource::Runtime, text);
    status.initialization_log = logged ? LogState::Written : LogState::Unavailable;
    status.stage = Stage::GameReady;
#ifndef PMW3_TRAINER_TEST_PROFILE
    pmw3_trainer::ui::BindFeatureSource({nullptr,ReadUiFeatures,SubmitUiFeature,UiFeatureReceipt});
    pmw3_trainer::ui::ActivateRenderer();
    HANDLE settings_thread = CreateThread(nullptr,0,SettingsThread,nullptr,0,nullptr);
    if (settings_thread) CloseHandle(settings_thread);
    else pmw3_trainer::WriteLog(pmw3_trainer::LogSource::Runtime,"Could not start settings worker; preferences will not be saved.");
#endif
    PublishBeacon([&](RuntimeBeacon& beacon) {
        beacon.host_pid = status.host_pid;
        beacon.host_creation_time = status.host_creation_time;
        beacon.session_id = session_id;
        beacon.hooks_installed = hook_registry.Count();
        beacon.game_update_detour = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(&GameUpdateDispatcher));
        beacon.player_update_detour = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(&PlayerUpdateDispatcher));
        std::memcpy(beacon.token, session_token, sizeof(beacon.token));
        beacon.failure = Failure::None;
        beacon.stage = Stage::GameReady;
    });
    return result;
}

}  // namespace

extern "C" DWORD WINAPI Initialize(void* parameters) noexcept {
    try {
        if (parameters == nullptr) {
            return static_cast<DWORD>(Result::InvalidArgument);
        }
        // The caller supplies a readable size field, followed by the version and
        // any fields in the advertised request layout.
        std::uint32_t size = 0;
        std::memcpy(&size, parameters, sizeof(size));
        if (size < 2 * sizeof(std::uint32_t)) {
            return static_cast<DWORD>(Result::InvalidArgument);
        }
        std::uint32_t version = 0;
        std::memcpy(&version, static_cast<const std::uint8_t*>(parameters) + 4, sizeof(version));
        if (version != kVersion) {
            return static_cast<DWORD>(Result::UnsupportedVersion);
        }
        if (size != sizeof(InitializeRequest)) {
            return static_cast<DWORD>(Result::InvalidArgument);
        }
        InitializeRequest request{};
        std::memcpy(&request, parameters, sizeof(request));
        if ((request.mode != Mode::Local && request.mode != Mode::Game) || request.flags != kRequestFlagsNone ||
            request.reserved != 0) {
            return static_cast<DWORD>(Result::InvalidArgument);
        }

        struct ExclusiveLock {
            ExclusiveLock() noexcept { AcquireSRWLockExclusive(&status_lock); }
            ~ExclusiveLock() { ReleaseSRWLockExclusive(&status_lock); }
            ExclusiveLock(const ExclusiveLock&) = delete;
            ExclusiveLock& operator=(const ExclusiveLock&) = delete;
        } lock;
        Result result = Result::Ok;
        if (status.stage != Stage::Dormant) {
            if (request.mode != active_mode) {
                result = Result::ModeConflict;
            } else {
                // A faulted runtime keeps reporting its original failure.
                result = status.stage == Stage::Faulted ? first_result : Result::AlreadyInitialized;
            }
        } else if (request.mode == Mode::Local) {
            active_mode = Mode::Local;
            const bool logged = pmw3_trainer::WriteLog(pmw3_trainer::LogSource::Runtime, "Initialized locally.");
            status.initialization_log = logged ? LogState::Written : LogState::Unavailable;
            status.stage = Stage::LocalReady;
            PublishBeacon([](RuntimeBeacon& beacon) { beacon.stage = Stage::LocalReady; });
        } else {
            active_mode = Mode::Game;
            status.stage = Stage::Initializing;
            PublishBeacon([](RuntimeBeacon& beacon) { beacon.stage = Stage::Initializing; });
            result = InitializeGame(request.launcher_pid);
            first_result = result;
        }
        return static_cast<DWORD>(result);
    } catch (...) {
        // The lock was released during unwinding. A game initialization that
        // threw must still end Faulted, never stay Initializing.
        AcquireSRWLockExclusive(&status_lock);
        Result result = Result::InvalidArgument;
        if (status.stage == Stage::Initializing) {
            try {
                Fault(Failure::InternalError, 0, status.verified_mask, result, Result::InternalError);
            } catch (...) {
                status.stage = Stage::Faulted;
                status.failure = Failure::InternalError;
                PublishBeacon([](RuntimeBeacon& beacon) {
                    beacon.stage = Stage::Faulted;
                    beacon.failure = Failure::InternalError;
                });
                result = Result::InternalError;
            }
            first_result = result;
        }
        ReleaseSRWLockExclusive(&status_lock);
        return static_cast<DWORD>(result);
    }
}

extern "C" DWORD WINAPI GetRuntimeStatus(DWORD version, RuntimeStatus* output, DWORD output_size) noexcept {
    if (version != kVersion) {
        return static_cast<DWORD>(Result::UnsupportedVersion);
    }
    if (output == nullptr || output_size < sizeof(RuntimeStatus)) {
        return static_cast<DWORD>(Result::InvalidArgument);
    }
    try {
        *output = Snapshot();
    } catch (...) {
        return static_cast<DWORD>(Result::InvalidArgument);
    }
    return static_cast<DWORD>(Result::Ok);
}
