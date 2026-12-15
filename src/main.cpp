
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdint>
#include <atomic>
#include <chrono>
#include <ctime>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <sstream>
#include <iomanip>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

#include "main.h"
#include "nativecaller.h"

// Built-in fallbacks so the mod works out of the box. The INI file overrides these.
static constexpr char kDefaultDiscordApplicationId[] = "1581944323782611007";
static char g_configPath[MAX_PATH] = "GTA6DiscordRPC.ini";
static std::string g_discordApplicationId = kDefaultDiscordApplicationId;

namespace {
    HMODULE g_module = nullptr;
    HANDLE g_stopEvent = nullptr;
    HANDLE g_rpcThread = nullptr;
    std::atomic<bool> g_started{false};

    struct Presence {
        std::string character = "Story mode";
        std::string activity = "Exploring Leonida";
        std::string smallImage;
        std::string smallText = "Grand Theft Auto VI";
        uint64_t model = 0;
        bool inVehicle = false;
        bool paused = false;
        bool loading = false;
        bool valid = false;
    };

    std::mutex g_presenceMutex;

    Presence g_presence = [] {
        Presence p;
        // While the game is loading there is no player yet, so keep the
        // large-image text as the only "Grand Theft Auto VI" string and use
        // different wording for the details and small text.
        p.character = "Starting up";
        p.activity = "Loading into Leonida...";
        p.smallText = "Loading";
        p.loading = true;
        p.valid = true;
        return p;
    }();

    std::time_t g_sessionStart = std::time(nullptr);

    struct DisplayOptions {
        bool mission = true;
        bool wanted = true;
        bool combat = true;
        bool vehicle = true;
        bool character = true;
    } g_display;

    bool ReadDisplayOption(const char* key) {
        return GetPrivateProfileIntA("Display", key, 1, g_configPath) != 0;
    }

    // flowRun is optional in older ViceHook versions. Its empty command is
    // read-only; only a labelled title is accepted as a mission name.
    std::string ReadMissionName() {
        using FlowRun = int (*)(const char*, char*, int);
        const HMODULE viceHook = GetModuleHandleA("ViceHook.dll");
        if (!viceHook) return {};
        const auto flow = reinterpret_cast<FlowRun>(
            GetProcAddress(viceHook, "flowRun"));
        if (!flow) return {};

        char output[2048]{};
        if (flow("", output, sizeof(output)) != 1) return {};
        std::istringstream lines(output);
        std::string line;
        while (std::getline(lines, line)) {
            const std::string prefix = "Mission: ";
            if (line.rfind(prefix, 0) == 0) {
                std::string title = line.substr(prefix.size());
                if (!title.empty() && title != "none") return title.substr(0, 120);
            }
        }
        return {};
    }

    // Native IDs for GTA VI build 1.0.2.1.
    constexpr uint64_t N_PLAYER_PED_ID           = 0x6471F11FF69D8A77ull;
    constexpr uint64_t N_GET_ENTITY_MODEL        = 0x6DEF2C9A2589560Cull;
    constexpr uint64_t N_GET_ENTITY_COORDS       = 0x6C660BB25792A0F9ull;
    constexpr uint64_t N_IS_PED_IN_ANY_VEHICLE   = 0xE2DA35F466854298ull;

    constexpr uint64_t N_GET_PLAYER_WANTED_LEVEL = 0xF6740262543ACD06ull;
    constexpr uint64_t N_GET_MAX_WANTED_LEVEL    = 0x1D4867B52FB3052Eull;
    constexpr uint64_t N_IS_PLAYER_WANTED_LEVEL_GREATER = 0xDBCDB3C91E3F52B3ull;
    constexpr uint64_t N_IS_SCREEN_FADED_OUT     = 0x20D007B80AB8D37Full;
    constexpr uint64_t N_GET_IS_LOADING_SCREEN_ACTIVE = 0x6F9A64F38E2B40A7ull;
    constexpr uint64_t N_IS_PED_RUNNING_MELEE_TASK = 0x72CA8A3B6BECD283ull;

    constexpr uint64_t N_IS_PAUSE_MENU_ACTIVE    = 0x5075876DA9A0ADF6ull;
    constexpr uint64_t N_IS_PLAYER_PLAYING       = 0xA9B9CCF9ECF5E7DFull;
    constexpr uint64_t N_IS_WANTED_STAR_FLASHING = 0x81A0F618F137BFE4ull;
    constexpr uint64_t N_ARE_CRIME_REPORTS_ACTIVE = 0x601F90093F9ED4BCull;
    constexpr uint64_t N_GET_PLAYER_GROUP        = 0xF94A2A0EEFCA250Cull;

    constexpr uint64_t N_IS_PED_IN_COMBAT        = 0x9959D871B7A60E03ull;
    constexpr uint64_t N_IS_PED_IN_MELEE_COMBAT  = 0xE152AEA6B1DF64D3ull;
    constexpr uint64_t N_IS_PED_SHOOTING         = 0x32F80E5ECB9E97D7ull;

    std::string JsonEscape(const std::string& s) {
        std::string out;
        out.reserve(s.size() + 8);

        for (unsigned char c : s) {
            switch (c) {
                case '"': out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\b': out += "\\b"; break;
                case '\f': out += "\\f"; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                case '\t': out += "\\t"; break;

                default:
                    if (c < 0x20) {
                        char b[7];
                        sprintf_s(b, "\\u%04x", c);
                        out += b;
                    } else {
                        out += static_cast<char>(c);
                    }
            }
        }

        return out;
    }

    std::string MakeActivityJson(const Presence& p) {
        std::ostringstream j;

        j << "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":"
          << GetCurrentProcessId()
          << ",\"activity\":{\"type\":0,\"details\":\""
          << JsonEscape(p.activity)
          << "\",\"state\":\""
          << JsonEscape(p.character)
          << "\",\"timestamps\":{\"start\":"
          << static_cast<long long>(g_sessionStart)
          << "},\"assets\":{\"large_image\":\"gta6\",\"large_text\":\"Grand Theft Auto VI\"";

        if (!p.smallImage.empty()) {
            j << ",\"small_image\":\""
              << JsonEscape(p.smallImage)
              << "\",\"small_text\":\""
              << JsonEscape(p.smallText)
              << "\"";
        }

        j << "}}},\"nonce\":\""
          << GetTickCount64()
          << "\"}";

        return j.str();
    }

    void RpcLog(const char* message) {
        std::string line = "GTA6DiscordRPC: ";
        line += message;
        logLine(line.c_str());
    }

    bool WritePacket(HANDLE pipe, uint32_t opcode, const std::string& payload) {
        uint32_t header[2] = {
            opcode,
            static_cast<uint32_t>(payload.size())
        };

        DWORD written = 0;

        if (!WriteFile(pipe, header, sizeof(header), &written, nullptr) ||
            written != sizeof(header)) {
            char line[160];
            sprintf_s(
                line,
                "Discord IPC write failed (header), Windows error %lu.",
                GetLastError()
            );
            RpcLog(line);
            return false;
        }

        if (!WriteFile(
                pipe,
                payload.data(),
                static_cast<DWORD>(payload.size()),
                &written,
                nullptr
            ) || written != payload.size()) {
            char line[160];
            sprintf_s(
                line,
                "Discord IPC write failed (payload), Windows error %lu.",
                GetLastError()
            );
            RpcLog(line);
            return false;
        }

        return true;
    }

    bool ReadExact(HANDLE pipe, void* buffer, DWORD bytes) {
        auto* p = static_cast<unsigned char*>(buffer);
        DWORD total = 0;

        while (total < bytes) {
            DWORD got = 0;

            if (!ReadFile(
                    pipe,
                    p + total,
                    bytes - total,
                    &got,
                    nullptr
                ) || got == 0) {
                return false;
            }

            total += got;
        }

        return true;
    }

    bool ReadPacket(HANDLE pipe, uint32_t& opcode, std::string& payload) {
        uint32_t header[2]{};

        if (!ReadExact(pipe, header, sizeof(header))) {
            return false;
        }

        if (header[1] > 1024 * 1024) {
            return false;
        }

        payload.resize(header[1]);

        return ReadExact(pipe, payload.data(), header[1]) &&
               (opcode = header[0], true);
    }

    bool ReadPacketWithTimeout(
        HANDLE pipe,
        uint32_t& opcode,
        std::string& payload,
        DWORD timeoutMs
    ) {
        const ULONGLONG deadline = GetTickCount64() + timeoutMs;
        DWORD available = 0;

        while (GetTickCount64() < deadline) {
            if (!PeekNamedPipe(
                    pipe,
                    nullptr,
                    0,
                    nullptr,
                    &available,
                    nullptr
                )) {
                return false;
            }

            if (available >= sizeof(uint32_t) * 2) {
                return ReadPacket(pipe, opcode, payload);
            }

            Sleep(25);
        }

        SetLastError(ERROR_TIMEOUT);
        return false;
    }

    bool SendActivity(HANDLE pipe, const Presence& presence, bool logResponse) {
        if (!WritePacket(pipe, 1, MakeActivityJson(presence))) {
            return false;
        }

        uint32_t opcode = 0;
        std::string response;

        if (!ReadPacketWithTimeout(pipe, opcode, response, 2500)) {
            if (GetLastError() == ERROR_TIMEOUT) {
                RpcLog(
                    "SET_ACTIVITY was written, but Discord did not return "
                    "an acknowledgement within 2.5 seconds."
                );

                return true;
            }

            char line[160];
            sprintf_s(
                line,
                "Lost Discord IPC while waiting for SET_ACTIVITY acknowledgement "
                "(error %lu).",
                GetLastError()
            );
            RpcLog(line);
            return false;
        }

        if (opcode != 1) {
            char line[128];
            sprintf_s(
                line,
                "Unexpected Discord IPC response opcode %u after SET_ACTIVITY.",
                opcode
            );
            RpcLog(line);
            return true;
        }

        if (response.find("\"ERROR\"") != std::string::npos ||
            response.find("\"error\"") != std::string::npos) {
            std::string line =
                "Discord returned an RPC error: " + response.substr(0, 600);

            RpcLog(line.c_str());
            return true;
        }

        if (logResponse) {
            RpcLog("Discord returned an IPC response to SET_ACTIVITY.");
        }

        return true;
    }

    HANDLE ConnectDiscord() {
        for (int i = 0; i < 10; ++i) {
            wchar_t name[64];
            swprintf_s(name, L"\\\\.\\pipe\\discord-ipc-%d", i);

            if (!WaitNamedPipeW(name, 250)) {
                continue;
            }

            HANDLE pipe = CreateFileW(
                name,
                GENERIC_READ | GENERIC_WRITE,
                0,
                nullptr,
                OPEN_EXISTING,
                0,
                nullptr
            );

            if (pipe != INVALID_HANDLE_VALUE) {
                char line[128];
                sprintf_s(line, "Connected to Discord IPC pipe %d.", i);
                RpcLog(line);
                return pipe;
            }

            char line[160];
            sprintf_s(
                line,
                "Discord IPC pipe %d was found but could not be opened (error %lu).",
                i,
                GetLastError()
            );
            RpcLog(line);
        }

        return INVALID_HANDLE_VALUE;
    }

    bool DiscordHandshake(HANDLE pipe) {
        std::string hello =
            std::string("{\"v\":1,\"client_id\":\"") +
            g_discordApplicationId +
            "\"}";

        if (!WritePacket(pipe, 0, hello)) {
            RpcLog("Could not send the Discord RPC handshake.");
            return false;
        }

        RpcLog("Handshake sent. Waiting for Discord READY response...");

        uint32_t opcode = 0;
        std::string response;

        if (!ReadPacketWithTimeout(pipe, opcode, response, 5000)) {
            char line[160];
            sprintf_s(
                line,
                "No valid handshake response from Discord within 5 seconds "
                "(Windows error %lu).",
                GetLastError()
            );
            RpcLog(line);
            return false;
        }

        if (opcode != 1 ||
            response.find("\"READY\"") == std::string::npos) {
            std::string line =
                "Discord rejected or did not complete the handshake. Opcode=" +
                std::to_string(opcode) +
                ", response=" +
                response.substr(0, 500);

            RpcLog(line.c_str());
            return false;
        }

        RpcLog("Discord RPC handshake successful. READY received.");
        return true;
    }

    bool IsApplicationIdConfigured() {
        // The built-in default Application ID works for everyone; the INI
        // only needs an override if the user made their own Discord app.
        if (g_discordApplicationId.empty() ||
            !std::all_of(
                g_discordApplicationId.begin(),
                g_discordApplicationId.end(),
                [](unsigned char c) {
                    return c >= '0' && c <= '9';
                }
            )) {
            RpcLog(
                "Invalid Discord Application ID. "
                "Put the numeric Application ID in GTA6DiscordRPC.ini, "
                "or delete the application_id line to use the default."
            );

            return false;
        }

        return true;
    }

    DWORD WINAPI RpcWorker(void*) {
        RpcLog(
            "RPC worker started. Waiting for game state and Discord desktop IPC..."
        );

        bool reportedNoPipe = false;
        bool reportedNoPresence = false;
        ULONGLONG lastNoPipeLog = 0;

        while (WaitForSingleObject(g_stopEvent, 0) != WAIT_OBJECT_0) {
            if (!IsApplicationIdConfigured()) {
                WaitForSingleObject(g_stopEvent, 10000);
                continue;
            }

            Presence snapshot;

            {
                std::lock_guard<std::mutex> lock(g_presenceMutex);
                snapshot = g_presence;
            }

            if (!snapshot.valid) {
                if (!reportedNoPresence) {
                    RpcLog(
                        "Waiting for the GTA VI script to publish "
                        "its first game-state update..."
                    );

                    reportedNoPresence = true;
                }

                WaitForSingleObject(g_stopEvent, 1000);
                continue;
            }

            HANDLE pipe = ConnectDiscord();

            if (pipe == INVALID_HANDLE_VALUE) {
                const ULONGLONG now = GetTickCount64();

                if (!reportedNoPipe || now - lastNoPipeLog >= 10000) {
                    RpcLog(
                        "No Discord IPC pipe found. Make sure the Discord "
                        "desktop app is running, not just the browser version."
                    );

                    reportedNoPipe = true;
                    lastNoPipeLog = now;
                }

                WaitForSingleObject(g_stopEvent, 2000);
                continue;
            }

            reportedNoPipe = false;

            if (!DiscordHandshake(pipe)) {
                RpcLog(
                    "Discord IPC handshake failed. "
                    "Closing pipe and retrying in 2 seconds."
                );

                CloseHandle(pipe);
                WaitForSingleObject(g_stopEvent, 2000);
                continue;
            }

            bool firstActivity = true;

            while (WaitForSingleObject(g_stopEvent, 0) != WAIT_OBJECT_0) {
                {
                    std::lock_guard<std::mutex> lock(g_presenceMutex);
                    snapshot = g_presence;
                }

                if (!snapshot.valid) {
                    RpcLog(
                        "Game state is not ready. "
                        "Disconnecting from Discord IPC."
                    );

                    break;
                }

                if (!SendActivity(pipe, snapshot, firstActivity)) {
                    RpcLog(
                        "Failed to send Rich Presence to Discord. "
                        "The IPC connection will be retried."
                    );

                    break;
                }

                if (firstActivity) {
                    RpcLog(
                        "Initial SET_ACTIVITY packet sent. "
                        "Check your Discord profile for GTA VI."
                    );

                    firstActivity = false;
                }

                if (WaitForSingleObject(g_stopEvent, 4000) == WAIT_OBJECT_0) {
                    break;
                }
            }

            if (WaitForSingleObject(g_stopEvent, 0) == WAIT_OBJECT_0) {
                const std::string clear =
                    std::string(
                        "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":"
                    ) +
                    std::to_string(GetCurrentProcessId()) +
                    ",\"activity\":null},\"nonce\":\"clear\"}";

                WritePacket(pipe, 1, clear);
            }

            CloseHandle(pipe);

            if (WaitForSingleObject(g_stopEvent, 0) != WAIT_OBJECT_0) {
                RpcLog("Discord IPC connection closed. Reconnecting...");
                WaitForSingleObject(g_stopEvent, 1000);
            }
        }

        RpcLog("RPC worker stopped.");
        return 0;
    }

    std::string ReadIniString(
        const char* section,
        const char* key,
        const char* fallback
    ) {
        char value[256]{};

        GetPrivateProfileStringA(
            section,
            key,
            fallback,
            value,
            sizeof(value),
            g_configPath
        );

        return value;
    }

    // GTA VI model hashes are 64-bit.
    uint64_t ReadIniHash(const char* key) {
        char value[64]{};

        GetPrivateProfileStringA(
            "Characters",
            key,
            "0",
            value,
            sizeof(value),
            g_configPath
        );

        char* end = nullptr;
        unsigned long long parsed = _strtoui64(value, &end, 0);

        return (end == value)
            ? 0
            : static_cast<uint64_t>(parsed);
    }

    void UpdateGameState() {
        // These are the natives required for the basic presence.
        if (!nativeExists(N_PLAYER_PED_ID) ||
            !nativeExists(N_GET_ENTITY_MODEL) ||
            !nativeExists(N_GET_ENTITY_COORDS) ||
            !nativeExists(N_IS_PED_IN_ANY_VEHICLE)) {
            return;
        }

        const Entity player = vh::invoke<Entity>(N_PLAYER_PED_ID);

        if (!player.valid()) {
            return;
        }

        // Loading screen takes priority: nothing else is meaningful yet.
        bool loading = false;

        if (nativeExists(N_GET_IS_LOADING_SCREEN_ACTIVE)) {
            loading =
                vh::invoke<BOOL>(N_GET_IS_LOADING_SCREEN_ACTIVE) != FALSE;
        }

        if (!loading && nativeExists(N_IS_SCREEN_FADED_OUT)) {
            loading =
                vh::invoke<BOOL>(N_IS_SCREEN_FADED_OUT) != FALSE;
        }

        // Pause menu (the ESC/pause frontend). The player ped still exists
        // while paused, so this is checked after the player is resolved.
        bool paused = false;

        if (nativeExists(N_IS_PLAYER_PLAYING)) {
            // IS_PLAYER_PLAYING returns FALSE while the pause menu is open,
            // so treat it as "paused" once the loading screens are ruled out.
            paused = !loading &&
                     vh::invoke<BOOL>(
                         N_IS_PLAYER_PLAYING,
                         0
                     ) == FALSE;
        }

        // GET_ENTITY_MODEL returns Hash64 in GTA VI.
        const uint64_t model =
            vh::invoke<uint64_t>(N_GET_ENTITY_MODEL, player);

        // GET_PLAYER_WANTED_LEVEL takes the player's PED, not player index.
        int wantedLevel = 0;
        int maxWantedLevel = 5;
        bool wantedFlashing = false;

        if (nativeExists(N_GET_PLAYER_WANTED_LEVEL)) {
            wantedLevel = vh::invoke<int>(
                N_GET_PLAYER_WANTED_LEVEL,
                player
            );
        }

        if (nativeExists(N_GET_MAX_WANTED_LEVEL)) {
            const int fromGame =
                vh::invoke<int>(N_GET_MAX_WANTED_LEVEL);

            if (fromGame > 0) {
                maxWantedLevel = fromGame;
            }
        }

        if (nativeExists(N_IS_PLAYER_WANTED_LEVEL_GREATER)) {
            // Anything above the current level means stars are still rising
            // (police are actively escalating against the player).
            wantedFlashing =
                vh::invoke<BOOL>(
                    N_IS_PLAYER_WANTED_LEVEL_GREATER,
                    player,
                    0
                ) != FALSE;
        }

        // Optional combat checks. Each native is checked before use.
        bool inCombat = false;

        if (nativeExists(N_IS_PED_IN_COMBAT)) {
            inCombat =
                vh::invoke<BOOL>(
                    N_IS_PED_IN_COMBAT,
                    player,
                    Entity{}
                ) != FALSE;
        }

        if (!inCombat && nativeExists(N_IS_PED_IN_MELEE_COMBAT)) {
            inCombat =
                vh::invoke<BOOL>(
                    N_IS_PED_IN_MELEE_COMBAT,
                    player
                ) != FALSE;
        }

        if (!inCombat && nativeExists(N_IS_PED_SHOOTING)) {
            inCombat =
                vh::invoke<BOOL>(
                    N_IS_PED_SHOOTING,
                    player
                ) != FALSE;
        }

        if (!inCombat && nativeExists(N_IS_PED_RUNNING_MELEE_TASK)) {
            inCombat =
                vh::invoke<BOOL>(
                    N_IS_PED_RUNNING_MELEE_TASK,
                    player
                ) != FALSE;
        }

        const bool inVehicle =
            vh::invoke<BOOL>(
                N_IS_PED_IN_ANY_VEHICLE,
                player,
                TRUE,
                FALSE,
                FALSE
            ) != FALSE;

        const Vector3 coords =
            vh::invoke<Vector3>(
                N_GET_ENTITY_COORDS,
                player,
                TRUE
            );

        const uint64_t luciaHash = ReadIniHash("lucia");
        const uint64_t jasonHash = ReadIniHash("jason");

        Presence next;

        next.valid = true;
        next.model = model;
        next.inVehicle = inVehicle;
        next.paused = paused;
        next.loading = loading;

        if (loading) {
            next.character = "Starting up";
            next.activity = "Loading into Leonida...";
            next.smallText = "Loading";
            next.smallImage.clear();
        }
        else if (paused) {
            next.character = "Paused";
            next.activity = "Game paused";
            next.smallText = "Paused";
            next.smallImage.clear();
        }
        else {
            // Wanted level takes priority over combat and vehicle status.
            const int displayedWantedLevel =
                (std::max)(0, (std::min)(wantedLevel, maxWantedLevel));

            if (g_display.wanted && displayedWantedLevel > 0) {
                std::string stars;

                for (int i = 0; i < maxWantedLevel; ++i) {
                    stars += i < displayedWantedLevel ? "★" : "☆";
                }

                if (wantedFlashing) {
                    stars += " (rising)";
                }

                next.activity = "Wanted by police | " + stars;
            }
            else if (g_display.combat && inCombat) {
                next.activity = "In Combat";
            }
            else if (g_display.vehicle && inVehicle) {
                next.activity = "Driving through Leonida";
            }
            else {
                next.activity = "Exploring Leonida";
            }

            next.character = "Story mode";
            next.smallText = "Story mode";

            if (g_display.character && luciaHash != 0 && model == luciaHash) {
                next.character = "Playing as Lucia";
                next.smallImage = "lucia";
                next.smallText = "Lucia";
            }
            else if (g_display.character && jasonHash != 0 && model == jasonHash) {
                next.character = "Playing as Jason";
                next.smallImage = "jason";
                next.smallText = "Jason";
            }
            else {
                next.character = "Story mode";
                next.smallImage.clear();
            }

            if (g_display.mission) {
                const std::string mission = ReadMissionName();
                if (!mission.empty()) {
                    const std::string status = next.activity;
                    next.activity = "Mission: " + mission;
                    if ((g_display.wanted && displayedWantedLevel > 0) ||
                        (g_display.combat && inCombat)) {
                        next.character = status;
                    }
                }
            }
        }

        // Log the complete 64-bit model hash when it changes.
        static uint64_t lastModel = 0;

        if (model != lastModel) {
            char line[256];

            sprintf_s(
                line,
                "Player model changed: 0x%016llX",
                static_cast<unsigned long long>(model)
            );

            logLine(line);
            lastModel = model;
        }

        {
            std::lock_guard<std::mutex> lock(g_presenceMutex);
            g_presence = std::move(next);
        }

        (void)coords;
    }

    void ScriptMain() {
        logLine("GTA6DiscordRPC: script started.");

        while (true) {
            UpdateGameState();
            WAIT(1500);
        }
    }
}

extern "C" __declspec(dllexport) void ViceHookOnLoad() {
    if (g_started.exchange(true)) {
        return;
    }

    char modulePath[MAX_PATH]{};

    GetModuleFileNameA(g_module, modulePath, MAX_PATH);

    char* slash = strrchr(modulePath, '\\');

    if (slash) {
        *(slash + 1) = '\0';

        strcpy_s(g_configPath, modulePath);
        strcat_s(g_configPath, "GTA6DiscordRPC.ini");
    }

    char appId[128]{};

    GetPrivateProfileStringA(
        "Discord",
        "application_id",
        kDefaultDiscordApplicationId,
        appId,
        sizeof(appId),
        g_configPath
    );

    g_discordApplicationId = appId;
    g_display.mission = ReadDisplayOption("show_mission");
    g_display.wanted = ReadDisplayOption("show_wanted");
    g_display.combat = ReadDisplayOption("show_combat");
    g_display.vehicle = ReadDisplayOption("show_vehicle");
    g_display.character = ReadDisplayOption("show_character");

    {
        std::string line = "Using configuration file: ";
        line += g_configPath;
        logLine(line.c_str());
    }

    if (g_discordApplicationId.size() >= 4 &&
        std::all_of(
            g_discordApplicationId.begin(),
            g_discordApplicationId.end(),
            [](unsigned char c) {
                return c >= '0' && c <= '9';
            }
        )) {
        std::string line =
            "Discord Application ID loaded (last 4 digits: ";

        line += g_discordApplicationId.substr(
            g_discordApplicationId.size() - 4
        );

        line += ").";
        logLine(line.c_str());
    }
    else {
        logLine(
            "GTA6DiscordRPC: WARNING. "
            "Discord Application ID is missing or invalid in the INI file."
        );
    }

    g_stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);

    if (g_stopEvent) {
        g_rpcThread = CreateThread(
            nullptr,
            0,
            RpcWorker,
            nullptr,
            0,
            nullptr
        );

        if (!g_rpcThread) {
            char line[160];

            sprintf_s(
                line,
                "GTA6DiscordRPC: failed to create RPC worker thread "
                "(error %lu).",
                GetLastError()
            );

            logLine(line);
        }
    }
    else {
        char line[160];

        sprintf_s(
            line,
            "GTA6DiscordRPC: failed to create stop event (error %lu).",
            GetLastError()
        );

        logLine(line);
    }

    scriptRegister(g_module, ScriptMain);

    logLine("GTA6DiscordRPC: loaded. Discord RPC worker started.");
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        DisableThreadLibraryCalls(module);
    }
    else if (reason == DLL_PROCESS_DETACH) {
        if (g_stopEvent) {
            SetEvent(g_stopEvent);
        }

        scriptUnregister(module);

        // Give the RPC worker a short chance to leave its pipe loop.
        if (g_rpcThread) {
            WaitForSingleObject(g_rpcThread, 500);
        }

        if (g_rpcThread) {
            CloseHandle(g_rpcThread);
        }

        if (g_stopEvent) {
            CloseHandle(g_stopEvent);
        }

        g_rpcThread = nullptr;
        g_stopEvent = nullptr;
        g_started = false;
    }

    return TRUE;
}
