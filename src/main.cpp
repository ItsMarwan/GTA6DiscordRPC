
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

// Set this to your Discord application's Application ID before building.
static constexpr char kDefaultDiscordApplicationId[] = "PASTE_DISCORD_APPLICATION_ID_HERE";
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
        bool valid = false;
    };

    std::mutex g_presenceMutex;

    Presence g_presence = [] {
        Presence p;
        p.character = "Grand Theft Auto VI";
        p.activity = "Loading...";
        p.smallText = "Grand Theft Auto VI";
        p.valid = true;
        return p;
    }();

    std::time_t g_sessionStart = std::time(nullptr);

    // Native IDs for GTA VI build 1.0.2.1.
    constexpr uint64_t N_PLAYER_PED_ID           = 0x6471F11FF69D8A77ull;
    constexpr uint64_t N_GET_ENTITY_MODEL        = 0x6DEF2C9A2589560Cull;
    constexpr uint64_t N_GET_ENTITY_COORDS       = 0x6C660BB25792A0F9ull;
    constexpr uint64_t N_IS_PED_IN_ANY_VEHICLE   = 0xE2DA35F466854298ull;

    constexpr uint64_t N_GET_PLAYER_WANTED_LEVEL = 0xF6740262543ACD06ull;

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
        if (g_discordApplicationId.empty() ||
            g_discordApplicationId == kDefaultDiscordApplicationId ||
            !std::all_of(
                g_discordApplicationId.begin(),
                g_discordApplicationId.end(),
                [](unsigned char c) {
                    return c >= '0' && c <= '9';
                }
            )) {
            RpcLog(
                "Invalid Discord Application ID. "
                "Put the numeric Application ID in GTA6DiscordRPC.ini."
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

        // GET_ENTITY_MODEL returns Hash64 in GTA VI.
        const uint64_t model =
            vh::invoke<uint64_t>(N_GET_ENTITY_MODEL, player);

        // GET_PLAYER_WANTED_LEVEL takes the player's PED, not player index.
        int wantedLevel = 0;

        if (nativeExists(N_GET_PLAYER_WANTED_LEVEL)) {
            wantedLevel = vh::invoke<int>(
                N_GET_PLAYER_WANTED_LEVEL,
                player
            );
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

        // Wanted level takes priority over combat and vehicle status.
        const int displayedWantedLevel =
            (std::max)(0, (std::min)(wantedLevel, 5));

        if (displayedWantedLevel > 0) {
            std::string stars;

            for (int i = 0; i < 5; ++i) {
                stars += i < displayedWantedLevel ? "★" : "☆";
            }

            next.activity = "Wanted by police | " + stars;
        }
        else if (inCombat) {
            next.activity = "In Combat";
        }
        else if (inVehicle) {
            next.activity = "Driving through Leonida";
        }
        else {
            next.activity = "Exploring Leonida";
        }

        next.character = "Story mode";
        next.smallText = "Story mode";

        if (luciaHash != 0 && model == luciaHash) {
            next.character = "Playing as Lucia";
            next.smallImage = "lucia";
            next.smallText = "Lucia";
        }
        else if (jasonHash != 0 && model == jasonHash) {
            next.character = "Playing as Jason";
            next.smallImage = "jason";
            next.smallText = "Jason";
        }
        else {
            next.character = "Story mode";
            next.smallImage.clear();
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
