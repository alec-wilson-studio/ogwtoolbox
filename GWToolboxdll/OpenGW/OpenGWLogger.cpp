// OpenGW Logger (spec): the live PassiveLogger (engine opengw/tools/gwca-logger, 18e47270), built in as a module instead of a
// plugin: the fork's renamed DLL breaks a plugin's GWToolboxdll.dll import, and plugins are not loaded here. Everything above the
// module class is the plugin's own code, with three changes: Record is on by default, logs go to <toolbox folder>/logs/PassiveLogger/,
// a `pos` record (every agent's position, facing, velocity and health every pos_ms) gives positions over time between snapshots, and a
// `vit` record (take list A7, after Py4GW Native) gives every agent's vitals and the party's bars, flags, effects and targets every vit_ms.
// The send detour (PASSIVELOGGER_SEND_DETOUR, off in the shipped plugin) is not carried: sends are not recorded, as live.
// It only records: it sends nothing and passes every message on unchanged.
#include "stdafx.h"

#include "OpenGWLogger.h"
#include "MessageDecoder.h"

#include <bcrypt.h>
#include <imgui.h>

#include <condition_variable>
#include <thread>

#include <Defines.h>
#include <GWToolbox.h>
#include <Utils/SettingsDoc.h>
#include <Utils/SettingsRegistry.h>

#include <GWCA/GameContainers/Array.h>
#include <GWCA/GameEntities/Agent.h>
#include <GWCA/GameEntities/Attribute.h>
#include <GWCA/GameEntities/Party.h>
#include <GWCA/GameEntities/Skill.h>
#include <GWCA/Context/CharContext.h>
#include <GWCA/Context/WorldContext.h>
#include <GWCA/GameEntities/Hero.h>
#include <GWCA/Managers/AgentMgr.h>
#include <GWCA/Managers/EffectMgr.h>
#include <GWCA/Managers/MapMgr.h>
#include <GWCA/Managers/PartyMgr.h>
#include <GWCA/Managers/SkillbarMgr.h>
#include <GWCA/Managers/StoCMgr.h>
#include <GWCA/Packets/Opcodes.h>
#include <GWCA/Packets/StoC.h>
#include <GWCA/Utilities/Hook.h>
#include <GWCA/Utilities/Hooker.h>
#include <GWCA/Utilities/Scanner.h>

namespace {
    using namespace PassiveLoggerDecode;

    constexpr char plugin_version[] = "0.1.0+opengw-module";

    // Knobs (OpenGWLogger::Settings, in the module's settings). In the bundle, Record is on from the first start.
    OpenGWLogger::Settings& knobs = OpenGWLogger::settings;
    bool& enabled = knobs.enabled;
    int& snapshot_seconds = knobs.snapshot_seconds;
    int& pos_ms = knobs.pos_ms;
    int& vit_ms = knobs.vit_ms;
    int& rotate_mb = knobs.rotate_mb;

    // Server-to-client headers whose body never reaches disk: header and timestamp only.
    // Every other header is decoded, and every text field in it becomes a per-session hash.
    struct DropRow {
        uint32_t first, last;
    };
    constexpr DropRow drop_rows[] = {
        {GAME_SMSG_TRADE_REQUEST, GAME_SMSG_TRADE_OFFERED_COUNT},          // player trade
        {GAME_SMSG_FRIENDLIST_MESSAGE, GAME_SMSG_FRIENDLIST_MESSAGE},      // friends
        {GAME_SMSG_CHAT_MESSAGE_CORE, GAME_SMSG_CHAT_MESSAGE_LOCAL},       // chat, all channels, whispers
        {GAME_SMSG_SPEECH_BUBBLE, GAME_SMSG_SPEECH_BUBBLE},                // chat text over heads
        {GAME_SMSG_GUILD_PLAYER_ROLE, GAME_SMSG_GUILD_PLAYER_ROLE},        // guild roster
        {GAME_SMSG_GUILD_ALLIANCE_INFO, GAME_SMSG_GUILD_INVITE_RECEIVED},
        {GAME_SMSG_GUILD_PLAYER_INFO, GAME_SMSG_GUILD_CHANGE_PLAYER_TYPE},
        {GAME_SMSG_JUMBO_MESSAGE, GAME_SMSG_JUMBO_MESSAGE},                // may carry player names
        {GAME_SMSG_PARTY_INVITE_ADD, GAME_SMSG_PARTY_INVITE_RESPONSE},     // other players' invites
        {GAME_SMSG_PARTY_SEARCH_REQUEST_JOIN, GAME_SMSG_PARTY_SEARCH_TYPE}, // player ads
        {GAME_SMSG_HERO_ACCOUNT_NAME, GAME_SMSG_HERO_ACCOUNT_NAME},        // account name
        {GAME_SMSG_TRANSFER_GAME_SERVER_INFO, GAME_SMSG_TRANSFER_GAME_SERVER_INFO}, // tokens for the next game server
    };
    // Headers past GWCA's opcode list have no descriptor we trust: header and timestamp only.
    constexpr uint32_t last_listed_header = GAME_SMSG_PARTY_SEARCH_TYPE;

    bool IsDropped(uint32_t header)
    {
        return std::ranges::any_of(drop_rows, [header](const DropRow& r) { return header >= r.first && header <= r.last; });
    }

    // ---- small helpers -------------------------------------------------------------------------

    uint64_t NowMs()
    {
        FILETIME ft;
        GetSystemTimeAsFileTime(&ft);
        return ((static_cast<uint64_t>(ft.dwHighDateTime) << 32 | ft.dwLowDateTime) - 116444736000000000ull) / 10000;
    }

    // Copies game memory; a fault returns false instead of reaching the game.
    bool SafeCopy(void* dst, const void* src, size_t n)
    {
        __try {
            memcpy(dst, src, n);
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }
    template <typename T>
    bool SafeRead(uintptr_t addr, T& out) { return addr && SafeCopy(&out, reinterpret_cast<const void*>(addr), sizeof(T)); }

    struct Sha256 {
        BCRYPT_ALG_HANDLE alg = nullptr;
        Sha256() { BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0); }
        ~Sha256() { if (alg) BCryptCloseAlgorithmProvider(alg, 0); }
        std::array<uint8_t, 32> Digest(std::initializer_list<std::span<const uint8_t>> parts) const
        {
            std::array<uint8_t, 32> out{};
            BCRYPT_HASH_HANDLE h = nullptr;
            if (alg && BCryptCreateHash(alg, &h, nullptr, 0, nullptr, 0, 0) == 0) {
                for (auto p : parts) BCryptHashData(h, const_cast<PUCHAR>(p.data()), static_cast<ULONG>(p.size()), 0);
                BCryptFinishHash(h, out.data(), static_cast<ULONG>(out.size()), 0);
                BCryptDestroyHash(h);
            }
            return out;
        }
    };

    std::string Hex(std::span<const uint8_t> bytes)
    {
        static constexpr char digits[] = "0123456789abcdef";
        std::string s;
        s.reserve(bytes.size() * 2);
        for (auto b : bytes) { s += digits[b >> 4]; s += digits[b & 15]; }
        return s;
    }

    // ---- session: folder, salt, rotating JSONL writer ------------------------------------------

    struct Session {
        std::filesystem::path dir;
        std::array<uint8_t, 16> salt{}; // per session, never written
        Sha256 sha;

        std::mutex mutex;
        std::condition_variable wake;
        std::deque<std::string> lines;
        bool stopping = false;
        std::atomic<uint64_t> last_tick = 0, last_sc = 0; // game-thread tick and last server message, for "quiet"
        std::thread writer;
        FILE* file = nullptr;
        size_t file_bytes = 0;
        int file_index = 0;

        // A player's name, any other text, or bytes that might be text: "h:" + 12 hex of SHA-256(salt || bytes).
        // Equal within a session only.
        std::string HashBytes(std::span<const uint8_t> bytes) const
        {
            const auto d = sha.Digest({salt, bytes});
            return "\"h:" + Hex({d.data(), 6}) + "\"";
        }
        std::string HashText(const wchar_t* text, size_t len) const
        {
            return HashBytes({reinterpret_cast<const uint8_t*>(text), len * sizeof(wchar_t)});
        }

        void Push(std::string line)
        {
            {
                std::scoped_lock lock(mutex);
                lines.push_back(std::move(line));
            }
            wake.notify_one();
        }

        void OpenNext()
        {
            if (file) fclose(file);
            wchar_t name[32];
            swprintf(name, 32, L"events-%04d.jsonl", ++file_index);
            file = _wfopen((dir / name).c_str(), L"ab");
            file_bytes = 0;
        }

        void Run()
        {
            OpenNext();
            std::unique_lock lock(mutex);
            while (true) {
                // Nothing for 30 s while recording: say which side went quiet, so a silent log reads (report #19).
                if (!wake.wait_for(lock, std::chrono::seconds(30), [this] { return stopping || !lines.empty(); })) {
                    const uint64_t now = NowMs();
                    lines.push_back("{\"t\":" + std::to_string(now) + ",\"d\":\"quiet\",\"tick_age_ms\":" + std::to_string(now - last_tick) +
                                    ",\"sc_age_ms\":" + std::to_string(now - last_sc) + "}");
                }
                auto batch = std::move(lines);
                lines.clear();
                const bool stop = stopping;
                lock.unlock();
                for (auto& l : batch) {
                    if (file && file_bytes > static_cast<size_t>(rotate_mb) << 20) OpenNext();
                    if (file) { // flushed per line: a crash or kill loses at most the line being written
                        fwrite(l.data(), 1, l.size(), file);
                        fputc('\n', file);
                        fflush(file);
                        file_bytes += l.size() + 1;
                    }
                }
                if (stop) break;
                lock.lock();
            }
            if (file) fclose(file);
            file = nullptr;
        }

        bool Start(const std::filesystem::path& root)
        {
            SYSTEMTIME st;
            GetSystemTime(&st);
            wchar_t name[32];
            swprintf(name, 32, L"%04d%02d%02d-%02d%02d%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
            dir = root / name;
            std::error_code ec;
            std::filesystem::create_directories(dir, ec);
            if (ec) return false;
            // No random salt, no session: a fixed salt would make the hashes the same across sessions.
            if (BCryptGenRandom(nullptr, salt.data(), static_cast<ULONG>(salt.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) return false;
            last_tick = last_sc = NowMs();
            writer = std::thread([this] { Run(); });
            return true;
        }

        void Stop()
        {
            {
                std::scoped_lock lock(mutex);
                stopping = true;
            }
            wake.notify_one();
            if (writer.joinable()) writer.join();
        }
    };
    std::unique_ptr<Session> session;

    // ---- the game's own message descriptors ----------------------------------------------------
    // Each message type has a list of field descriptors (type, size, count). The game-server codec holds
    // one list per server-to-client header (12-byte entries at +0x2C) and per client-to-server header
    // (8-byte entries at +0x1C, count at +0x24). Same layout GWToolbox's packet logger reads.

    uintptr_t game_server_slot = 0; // address of the GameServer* pointer

    uintptr_t GameCodec()
    {
        uintptr_t gs = 0, codec = 0;
        return SafeRead(game_server_slot, gs) && SafeRead(gs + 8, codec) ? codec : 0;
    }

    struct Descriptors {
        std::vector<uint32_t> fields; // without the header field
    };

    bool ReadDescriptors(uintptr_t codec, uint32_t header, bool client_to_server, Descriptors& out)
    {
        uintptr_t entries = 0;
        uint32_t count = 0;
        const uintptr_t base = codec + (client_to_server ? 0x1C : 0x2C);
        if (!SafeRead(base, entries) || !SafeRead(base + 8, count) || header >= count) return false;
        uintptr_t fields = 0;
        uint32_t n = 0;
        const uintptr_t entry = entries + header * (client_to_server ? 8 : 12);
        if (!SafeRead(entry, fields) || !SafeRead(entry + 4, n) || n == 0 || n > 256) return false;
        out.fields.resize(n);
        if (!SafeCopy(out.fields.data(), reinterpret_cast<const void*>(fields), n * 4)) return false;
        out.fields.erase(out.fields.begin()); // the header itself
        return true;
    }

    // A send keeps its body only when every field is a plain number: agent id, float, vector, integer.
    bool AllPlainNumbers(const Descriptors& d)
    {
        return std::ranges::all_of(d.fields, [](uint32_t f) {
            const uint32_t type = f & 0xF;
            return type <= 4 || type == 8;
        });
    }

    std::string Head(const char* dir, uint32_t header)
    {
        return "{\"t\":" + std::to_string(NowMs()) + ",\"d\":\"" + dir + "\",\"h\":" + std::to_string(header);
    }

    // Copies up to `limit` bytes of a message, then decodes the copy, never the game's memory.
    void Record(const char* dir, uint32_t header, const void* packet, size_t limit, const Descriptors* d)
    {
        std::string line = Head(dir, header);
        static thread_local std::vector<uint8_t> copy;
        copy.resize(limit);
        if (!d) {
            line += ",\"x\":\"nodesc\"}";
        }
        else if (!SafeCopy(copy.data(), packet, limit)) {
            line += ",\"x\":\"unreadable\"}";
        }
        else {
            Decoder<Session> dec{*session, copy.data() + 4, copy.data() + limit};
            // Quest text ids (milestone): a server quest add, description, general info and name update keep their coded words (MessageDecoder.h).
            dec.raw_text = dir[0] == 's' && (header == GAME_SMSG_QUEST_ADD || header == GAME_SMSG_QUEST_DESCRIPTION ||
                                             header == GAME_SMSG_QUEST_GENERAL_INFO || header == GAME_SMSG_QUEST_UPDATE_NAME);
            std::string fields;
            dec.Record(d->fields, fields);
            line += dec.ok ? ",\"f\":" + fields + "}" : ",\"x\":\"short\"}";
        }
        session->Push(std::move(line));
    }

    // One record per session, once the game-server codec exists: every header whose descriptor has a field
    // that could carry text without being typed as text, and the headers with an array of each size code
    // (0 = 8-bit, 1 = 16-bit, 2 = 32-bit). For review of what gets hashed.
    std::atomic<bool> census_done = false;
    void Census(uintptr_t codec)
    {
        std::string line = "{\"t\":" + std::to_string(NowMs()) + ",\"d\":\"census\"";
        for (const bool cs : {false, true}) {
            uint32_t count = 0;
            SafeRead(codec + (cs ? 0x1C : 0x2C) + 8, count);
            std::string text, arrays[16]; // arrays: headers with an array of each size code
            for (uint32_t h = 0; h < std::min(count, 0x400u); h++) {
                Descriptors d;
                if (!ReadDescriptors(codec, h, cs, d)) continue;
                if (std::ranges::any_of(d.fields, MaybeText)) text += (text.empty() ? "" : ",") + std::to_string(h);
                uint16_t codes = 0;
                for (const uint32_t f : d.fields) if ((f & 0xF) == 11) codes |= 1 << (f >> 4 & 0xF);
                for (int c = 0; c < 16; c++)
                    if (codes >> c & 1) arrays[c] += (arrays[c].empty() ? "" : ",") + std::to_string(h);
            }
            line += (cs ? ",\"cs\":[" : ",\"sc\":[") + text + "]";
            line += cs ? ",\"cs_arrays\":{" : ",\"sc_arrays\":{";
            bool first = true;
            for (int c = 0; c < 16; c++) {
                if (arrays[c].empty()) continue;
                line += (first ? "\"" : ",\"") + std::to_string(c) + "\":[" + arrays[c] + "]";
                first = false;
            }
            line += "}";
            if (!cs) line += ",\"sc_unlisted\":" + std::to_string(count > last_listed_header + 1 ? count - last_listed_header - 1 : 0);
        }
        session->Push(line + "}");
    }

    // ---- server to client: observe after the game handled it, never block ----------------------

    GW::HookEntry stoc_entry;
    constexpr size_t stoc_copy_limit = 0x2000;

    // the chat markers (report #18): the first 16 characters of the player's OWN chat lines. The text comes first
    // (0x5D), the sender after (0x61, player number = login number). Anyone else's line stays dropped.
    uint32_t own_login = 0; // read in Tick
    std::string pending_chat;

    void OnChat(uint32_t header, const GW::Packet::StoC::PacketBase* packet)
    {
        if (header == GAME_SMSG_CHAT_MESSAGE_CORE) {
            uint16_t text[2 + 122]{}; // dword header, then wchar_t message[122]
            // Every 0x5D replaces the pending text, so a 0x61 only sees the line just before it, never a stale stranger's.
            pending_chat = SafeCopy(text, packet, sizeof(text)) ? ChatPrefix({text + 2, 122}) : "";
            session->Push(Head("sc", header) + ",\"x\":\"drop\"}");
            return;
        }
        uint32_t sender = 0, channel = 0; // 0x61: player_number, channel
        const bool mine = header == GAME_SMSG_CHAT_MESSAGE_LOCAL && !pending_chat.empty() && own_login &&
                          SafeRead(reinterpret_cast<uintptr_t>(packet) + 4, sender) && sender == own_login &&
                          SafeRead(reinterpret_cast<uintptr_t>(packet) + 8, channel);
        session->Push(Head("sc", header) + (mine ? ",\"x\":\"chat\",\"ch\":" + std::to_string(channel) + ",\"text\":" + pending_chat + "}"
                                                 : ",\"x\":\"drop\"}"));
        pending_chat.clear(); // 0x5E-0x61 each deliver the pending text
    }

    void OnServerMessage(GW::HookStatus*, GW::Packet::StoC::PacketBase* packet)
    {
        if (!session) return;
        const uint32_t header = packet->header;
        session->last_sc = NowMs();
        if (const uintptr_t codec = GameCodec(); codec && !census_done.exchange(true)) Census(codec);
        if (header >= GAME_SMSG_CHAT_MESSAGE_CORE && header <= GAME_SMSG_CHAT_MESSAGE_LOCAL) {
            OnChat(header, packet);
            return;
        }
        if (IsDropped(header)) {
            session->Push(Head("sc", header) + ",\"x\":\"drop\"}");
            return;
        }
        if (header > last_listed_header) {
            session->Push(Head("sc", header) + ",\"x\":\"unlisted\"}");
            return;
        }
        Descriptors d;
        const bool have = ReadDescriptors(GameCodec(), header, false, d);
        // The decoded struct has no length of its own: copy up to the limit, but not past its memory region.
        size_t limit = stoc_copy_limit;
        MEMORY_BASIC_INFORMATION mbi{};
        if (VirtualQuery(packet, &mbi, sizeof(mbi))) {
            const auto region_end = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
            limit = std::min<size_t>(limit, region_end - reinterpret_cast<uintptr_t>(packet));
        }
        Record("sc", header, packet, limit, have ? &d : nullptr);
    }


    // ---- snapshots: read on the game thread, on map load and every N seconds -------------------
    // The tick runs from the plugin's Update: 8.34 calls Update from its own GWCA game-thread callback, so it is already
    // on the game thread. The logger registers no game-thread callback of its own; doing that from inside GWCA's
    // game-thread dispatch crashed the client in a map (lg7, lg8, lg10, lg14, lg17).
    uint32_t last_map = 0;
    bool was_loaded = false;
    uint64_t map_snapshot_due = 0; // set at a map load; the map snapshot waits until the player's agent exists (max 10 s)

    bool PlayerReady()
    {
        const auto agents = GW::Agents::GetAgentArray(); // indexed by agent id
        const auto bar = GW::SkillbarMgr::GetPlayerSkillbar();
        if (!agents || !bar || !bar->agent_id || bar->agent_id >= agents->size()) return false;
        const auto me = (*agents)[bar->agent_id];
        const auto living = me ? me->GetAsAgentLiving() : nullptr;
        if (living) own_login = living->login_number;
        return living != nullptr;
    }
    uint64_t next_snapshot = 0;

    std::string ItemData(const GW::ItemData& item)
    {
        uint32_t raw[4];
        memcpy(raw, &item, sizeof(raw));
        return "[" + std::to_string(raw[0]) + "," + std::to_string(raw[1]) + "," + std::to_string(raw[2]) + "," + std::to_string(raw[3]) + "]";
    }

    void Snapshot(const char* why)
    {
        std::string s = "{\"t\":" + std::to_string(NowMs()) + ",\"d\":\"snap\",\"src\":\"mem\",\"why\":\"" + why +
                        "\",\"map\":" + std::to_string(static_cast<uint32_t>(GW::Map::GetMapID())) + ",\"agents\":[";
        bool first = true;
        if (const auto agents = GW::Agents::GetAgentArray()) {
            for (const auto agent : *agents) {
                const auto living = agent ? agent->GetAsAgentLiving() : nullptr;
                if (!living) continue;
                s += first ? "" : ",";
                first = false;
                s += "{\"id\":" + std::to_string(living->agent_id) + ",\"pn\":" + std::to_string(living->player_number) +
                     ",\"mt\":" + std::to_string(living->agent_model_type) + ",\"al\":" + std::to_string(static_cast<uint32_t>(living->allegiance)) +
                     ",\"lv\":" + std::to_string(living->level) + ",\"pr\":" + std::to_string(static_cast<uint32_t>(living->primary)) +
                     ",\"se\":" + std::to_string(static_cast<uint32_t>(living->secondary)) + ",\"tm\":" + std::to_string(living->type_map) +
                     ",\"p\":[" + Num(living->x) + "," + Num(living->y) + "," + Num(living->z) + "," + std::to_string(living->plane) + "]" +
                     ",\"w\":[" + std::to_string(living->weapon_item_type) + "," + std::to_string(living->offhand_item_type) + "," +
                     std::to_string(living->weapon_item_id) + "," + std::to_string(living->offhand_item_id) + "]";
                if (living->login_number) {
                    const wchar_t* name = GW::Agents::GetPlayerNameByLoginNumber(living->login_number);
                    if (name) s += ",\"name\":" + session->HashText(name, wcsnlen(name, 64));
                }
                if (living->equip && *living->equip) {
                    const GW::NPCEquipment* eq = *living->equip;
                    s += ",\"eq\":[";
                    for (int i = 0; i < 9; i++) s += (i ? "," : "") + ItemData(eq->items[i]);
                    s += "]";
                }
                s += "}";
            }
        }
        s += "],\"party\":{";
        if (const auto party = GW::PartyMgr::GetPartyInfo()) {
            s += "\"players\":[";
            for (size_t i = 0; i < party->players.size(); i++) s += (i ? "," : "") + std::to_string(party->players[i].login_number);
            s += "],\"heroes\":[";
            for (size_t i = 0; i < party->heroes.size(); i++) {
                const auto& h = party->heroes[i];
                s += (i ? ",[" : "[") + std::to_string(h.agent_id) + "," + std::to_string(static_cast<uint32_t>(h.hero_id)) + "," +
                     std::to_string(h.owner_player_id) + "," + std::to_string(h.level) + "]";
            }
            s += "],\"henchmen\":[";
            for (size_t i = 0; i < party->henchmen.size(); i++) {
                const auto& h = party->henchmen[i];
                s += (i ? ",[" : "[") + std::to_string(h.agent_id) + "," + std::to_string(h.level) + "]";
            }
            s += "]";
        }
        s += "}";
        if (const auto bar = GW::SkillbarMgr::GetPlayerSkillbar()) {
            s += ",\"skillbar\":[";
            for (int i = 0; i < 8; i++) s += (i ? "," : "") + std::to_string(static_cast<uint32_t>(bar->skills[i].skill_id));
            s += "]";
            if (const auto attrs = GW::PartyMgr::GetAgentAttributes(bar->agent_id)) {
                s += ",\"attrs\":[";
                bool f = true;
                for (int i = 0; i < 54; i++) {
                    if (!attrs[i].level_base && !attrs[i].level) continue;
                    s += (f ? "[" : ",[") + std::to_string(static_cast<uint32_t>(attrs[i].id)) + "," + std::to_string(attrs[i].level_base) + "," +
                         std::to_string(attrs[i].level) + "]";
                    f = false;
                }
                s += "]";
            }
        }
        session->Push(s + "}");
    }

    // OpenGW: every living agent's position, facing, velocity and health every pos_ms, so movement reads over time between snapshots
    // (rubberbanding, foes jumping, spinning). Same source and thread as Snapshot; ids join to its agents. One row per agent:
    // PassiveLoggerDecode::PosRow: [id, allegiance, x, y, plane, rotation (rad), move_x, move_y (per s), hp (0-1), model_state, facing, facing2].
    uint64_t next_pos = 0;
    void Positions()
    {
        std::string s = "{\"t\":" + std::to_string(NowMs()) + ",\"d\":\"pos\",\"src\":\"mem\",\"map\":" +
                        std::to_string(static_cast<uint32_t>(GW::Map::GetMapID())) + ",\"a\":[";
        bool first = true;
        if (const auto agents = GW::Agents::GetAgentArray()) {
            for (const auto agent : *agents) {
                const auto living = agent ? agent->GetAsAgentLiving() : nullptr;
                if (!living) continue;
                s += first ? "" : ",";
                first = false;
                s += PassiveLoggerDecode::PosRow(living->agent_id, static_cast<uint32_t>(living->allegiance), living->x, living->y, living->plane,
                                                 living->rotation_angle, living->rotation_cos, living->rotation_sin, living->rotation_cos2,
                                                 living->rotation_sin2, living->move_x, living->move_y, living->hp, living->model_state);
            }
        }
        session->Push(s + "]}");
    }

    // OpenGW (spec, take list A7, after Py4GW Native's agent reads, Apache-2.0; the fields are GWCA's AgentLiving): every living
    // agent's vitals every vit_ms, and the party's state: bars with their disabled mask, hero flags, effects and buffs, attributes,
    // the own target, controlled and observed agents and both player numbers. Reads only, on the game thread, like Snapshot.
    // energy, max_energy and max_hp are filled only for agents the client owns: 0 means not known. Columns: vit_cols in the session line.
    constexpr char vit_cols[] =
        "[\"id\",\"hp\",\"hp_pips\",\"max_hp\",\"energy\",\"max_energy\",\"energy_regen\",\"skill\",\"model_state\",\"effects\","
        "\"weapon_attack_speed\",\"attack_speed_modifier\",\"weapon_type\",\"dagger_status\",\"animation_id\",\"vx\",\"vy\",\"rotation\"]";
    uint64_t next_vit = 0;
    void Vitals()
    {
        std::string s = "{\"t\":" + std::to_string(NowMs()) + ",\"d\":\"vit\",\"src\":\"mem\",\"map\":" +
                        std::to_string(static_cast<uint32_t>(GW::Map::GetMapID())) + ",\"a\":[";
        bool first = true;
        if (const auto agents = GW::Agents::GetAgentArray()) {
            for (const auto agent : *agents) {
                const auto l = agent ? agent->GetAsAgentLiving() : nullptr;
                if (!l) continue;
                s += first ? "[" : ",[";
                first = false;
                s += std::to_string(l->agent_id) + "," + Num(l->hp) + "," + Num(l->hp_pips) + "," + std::to_string(l->max_hp) + "," + Num(l->energy) + "," +
                     std::to_string(l->max_energy) + "," + Num(l->energy_regen) + "," + std::to_string(l->skill) + "," + std::to_string(l->model_state) + "," +
                     std::to_string(l->effects) + "," + Num(l->weapon_attack_speed) + "," + Num(l->attack_speed_modifier) + "," +
                     std::to_string(l->weapon_type) + "," + std::to_string(l->dagger_status) + "," + std::to_string(l->animation_id) + "," +
                     Num(l->velocity.x) + "," + Num(l->velocity.y) + "," + Num(l->rotation_angle) + "]";
            }
        }
        const auto* w = GW::GetWorldContext();
        const auto* c = GW::GetCharContext();
        s += "],\"target\":" + std::to_string(GW::Agents::GetTargetId()) + ",\"controlled\":" + std::to_string(GW::Agents::GetControlledCharacterId()) +
             ",\"observing\":" + std::to_string(GW::Agents::GetObservingId()) + ",\"pn_world\":" + std::to_string(w ? w->player_number : 0) +
             ",\"pn_char\":" + std::to_string(c ? c->player_number : 0);
        // Every bar the client holds (player and heroes): [agent, disabled mask, [[skill, recharge ms, adrenaline_a, event] x 8]]
        s += ",\"bars\":[";
        if (const auto bars = GW::SkillbarMgr::GetSkillbarArray()) {
            bool fb = true;
            for (const auto& bar : *bars) {
                if (!bar.IsValid()) continue;
                s += (fb ? "[" : ",[") + std::to_string(bar.agent_id) + "," + std::to_string(bar.disabled) + ",[";
                fb = false;
                for (int i = 0; i < 8; i++) {
                    const auto& k = bar.skills[i];
                    s += (i ? ",[" : "[") + std::to_string(static_cast<uint32_t>(k.skill_id)) + "," + std::to_string(k.GetRecharge()) + "," +
                         std::to_string(k.adrenaline_a) + "," + std::to_string(k.event) + "]";
                }
                s += "]]";
            }
        }
        // Hero flags: [hero id, agent, behaviour (0 fight, 1 guard, 2 avoid), flag x, flag y, locked target]
        s += "],\"heroes\":[";
        if (w) {
            bool fh = true;
            for (const auto& h : w->hero_flags) {
                s += (fh ? "[" : ",[") + std::to_string(static_cast<uint32_t>(h.hero_id)) + "," + std::to_string(h.agent_id) + "," +
                     std::to_string(static_cast<uint32_t>(h.hero_behavior)) + "," + Num(h.flag.x) + "," + Num(h.flag.y) + "," + std::to_string(h.locked_target_id) + "]";
                fh = false;
            }
        }
        // Party effects (party members only; foes have the effects bitmap above): [agent, [[skill, caster, duration s, remaining ms]], [[skill, target]]]
        s += "],\"fx\":[";
        if (const auto fx = GW::Effects::GetPartyEffectsArray()) {
            bool ff = true;
            for (const auto& a : *fx) {
                s += (ff ? "[" : ",[") + std::to_string(a.agent_id) + ",[";
                ff = false;
                bool fe = true;
                for (const auto& e : a.effects) {
                    s += (fe ? "[" : ",[") + std::to_string(static_cast<uint32_t>(e.skill_id)) + "," + std::to_string(e.agent_id) + "," + Num(e.duration) + "," +
                         std::to_string(e.duration > 0 ? e.GetTimeRemaining() : 0) + "]";
                    fe = false;
                }
                s += "],[";
                bool fu = true;
                for (const auto& b : a.buffs) {
                    s += (fu ? "[" : ",[") + std::to_string(static_cast<uint32_t>(b.skill_id)) + "," + std::to_string(b.target_agent_id) + "]";
                    fu = false;
                }
                s += "]]";
            }
        }
        // Attributes per party member (players and heroes): [agent, [[id, level_base, level]]]
        s += "],\"attrs\":[";
        if (const auto party = GW::PartyMgr::GetPartyInfo()) {
            std::vector<uint32_t> ids;
            for (const auto& p : party->players) ids.push_back(GW::Agents::GetAgentIdByLoginNumber(p.login_number));
            for (const auto& h : party->heroes) ids.push_back(h.agent_id);
            bool fa = true;
            for (const uint32_t id : ids) {
                const auto attrs = id ? GW::PartyMgr::GetAgentAttributes(id) : nullptr;
                if (!attrs) continue;
                s += (fa ? "[" : ",[") + std::to_string(id) + ",[";
                fa = false;
                bool f = true;
                for (int i = 0; i < 54; i++) {
                    if (!attrs[i].level_base && !attrs[i].level) continue;
                    s += (f ? "[" : ",[") + std::to_string(static_cast<uint32_t>(attrs[i].id)) + "," + std::to_string(attrs[i].level_base) + "," +
                         std::to_string(attrs[i].level) + "]";
                    f = false;
                }
                s += "]]";
            }
        }
        session->Push(s + "]}");
    }

    // Server-message callbacks only for headers the game's own handler table has (its run-time count, and no
    // further than GWCA's opcode list): GWCA patches that table per header, so nothing is registered past it.
    bool stoc_registered = false;
    uint32_t stoc_count = 0, stoc_ok = 0;
    void RegisterServerCallbacks()
    {
        const uintptr_t codec = GameCodec();
        if (stoc_registered || !codec || !SafeRead(codec + 0x2C + 8, stoc_count) || stoc_count == 0) return;
        stoc_registered = true;
        const uint32_t limit = std::min(stoc_count, last_listed_header + 1);
        for (uint32_t h = 0; h < limit; h++) stoc_ok += GW::StoC::RegisterPacketCallback(&stoc_entry, h, OnServerMessage, 0x8000);
        session->Push("{\"t\":" + std::to_string(NowMs()) + ",\"d\":\"stoc\",\"table\":" + std::to_string(stoc_count) +
                      ",\"registered\":" + std::to_string(stoc_ok) + "}");
    }

    void Tick()
    {
        if (!session) return;
        if (!stoc_registered) RegisterServerCallbacks();
        const bool loaded = GW::Map::GetIsMapLoaded();
        const auto map = static_cast<uint32_t>(GW::Map::GetMapID());
        const uint64_t now = NowMs();
        session->last_tick = now;
        if (loaded) PlayerReady(); // own_login for OnChat
        if (loaded && (!was_loaded || map != last_map)) map_snapshot_due = now; // the client fills agents in after the load
        if (map_snapshot_due && loaded && (PlayerReady() || now - map_snapshot_due > 10000)) {
            map_snapshot_due = 0;
            Snapshot("map");
            next_snapshot = now + snapshot_seconds * 1000ull;
        }
        else if (!map_snapshot_due && loaded && snapshot_seconds > 0 && now >= next_snapshot) {
            Snapshot("timer");
            next_snapshot = now + snapshot_seconds * 1000ull;
        }
        if (loaded && vit_ms > 0 && now >= next_vit) {
            Vitals();
            next_vit = now + static_cast<uint64_t>(vit_ms);
        }
        if (loaded && pos_ms > 0 && now >= next_pos) {
            Positions();
            next_pos = now + static_cast<uint64_t>(pos_ms);
        }
        was_loaded = loaded;
        last_map = map;
    }

    // ---- session header ------------------------------------------------------------------------

    std::string ExeFacts(const Sha256& sha)
    {
        wchar_t path[MAX_PATH]{};
        GetModuleFileNameW(nullptr, path, MAX_PATH);
        std::string digest = "null";
        if (FILE* f = _wfopen(path, L"rb")) {
            std::vector<uint8_t> data;
            uint8_t buf[1 << 16];
            for (size_t n; (n = fread(buf, 1, sizeof(buf), f)) > 0;) data.insert(data.end(), buf, buf + n);
            fclose(f);
            const auto d = sha.Digest({data});
            digest = "\"" + Hex(d) + "\"";
        }
        const auto base = reinterpret_cast<const uint8_t*>(GetModuleHandleW(nullptr));
        const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
        return "\"exe_sha256\":" + digest + ",\"exe_timedatestamp\":" + std::to_string(nt->FileHeader.TimeDateStamp);
    }

    // OpenGW: logs under the bundle, beside the DLL: <toolbox folder>/logs/PassiveLogger/<UTC start>/events-NNNN.jsonl.
    std::filesystem::path LogsRoot()
    {
        wchar_t dll[MAX_PATH]{};
        if (!GetModuleFileNameW(GWToolbox::GetDLLModule(), dll, MAX_PATH)) return {};
        return std::filesystem::path(dll).parent_path() / L"logs";
    }

    void StartLogging()
    {
        const auto root = LogsRoot();
        if (session || root.empty()) return;
        session = std::make_unique<Session>();
        if (!session->Start(root / L"PassiveLogger")) {
            session.reset();
            enabled = false; // no retry every frame; author can tick Record again
            return;
        }
        const uintptr_t found = GW::Scanner::Find("\x75\x04\x33\xC0\x5D\xC3\x8B\x41\x08\xA8\x01\x75", "xxxxxxxxxxxx", -6);
        uintptr_t slot = 0;
        game_server_slot = found && SafeRead(found, slot) ? slot : 0;
        const std::string sends = "not built: this DLL never records the client's sends";
        stoc_registered = false;
        stoc_count = stoc_ok = 0;
        was_loaded = false;
        next_pos = next_vit = 0;
        session->Push("{\"t\":" + std::to_string(NowMs()) + ",\"d\":\"session\",\"plugin\":\"" + plugin_version + "\",\"gwtoolbox\":\"" +
                      GWTOOLBOXDLL_VERSION + "\"," + ExeFacts(session->sha) + ",\"stoc_callbacks\":\"at the first tick with a game-server table\"" +
                      ",\"descriptors\":" + (game_server_slot ? "true" : "false") + ",\"sends\":\"" + sends + "\",\"snapshot_seconds\":" +
                      std::to_string(snapshot_seconds) + ",\"pos_ms\":" + std::to_string(pos_ms) + ",\"vit_ms\":" + std::to_string(vit_ms) +
                      ",\"vit_cols\":" + vit_cols + ",\"rotate_mb\":" + std::to_string(rotate_mb) +
                      ",\"sources\":{\"sc\":\"msg\",\"cs\":\"msg\",\"snap\":\"mem\",\"pos\":\"mem\",\"vit\":\"mem\"},\"drop_rows\":" + std::to_string(std::size(drop_rows)) + "}");
    }

    // Toggling off removes the hooks at once; the session is freed only when no hook is running (Update).
    std::atomic<bool> finishing = false;
    bool terminating = false;

    void StopLogging()
    {
        if (!session || finishing) return;
        finishing = true;
        GW::StoC::RemoveCallbacks(&stoc_entry);
    }

    void FinishLogging()
    {
        if (!session) return;
        // The last line of a session that ended normally; a log without it ended with the process.
        session->Push("{\"t\":" + std::to_string(NowMs()) + ",\"d\":\"end\",\"why\":\"" + (terminating ? "toolbox closing" : "record off") + "\"}");
        session->Stop();
        session.reset();
        finishing = false;
        census_done = false;
    }
}

OpenGWLogger::Settings OpenGWLogger::settings;

// ---- the module: the plugin's class, on ToolboxModule ----------------------------------------------
// Update runs on the game thread (GWToolbox::Update is a GWCA game-thread callback), as the plugin's did. While the loopback guard
// holds Toolbox inert, Disable() turns off its hooks and Update, so nothing is recorded off our server.

void OpenGWLogger::Initialize()
{
    ToolboxModule::Initialize();
    SettingsRegistry::Register(this, settings);
}

void OpenGWLogger::LoadSettings(SettingsDoc& doc, ToolboxIni* legacy)
{
    ToolboxModule::LoadSettings(doc, legacy);
    doc.GetStruct(Name(), settings);
    snapshot_seconds = std::clamp(snapshot_seconds, 0, 3600);
    pos_ms = std::clamp(pos_ms, 0, 60000);
    vit_ms = std::clamp(vit_ms, 0, 60000);
    rotate_mb = std::clamp(rotate_mb, 1, 4096);
}

void OpenGWLogger::SaveSettings(SettingsDoc& doc)
{
    ToolboxModule::SaveSettings(doc);
    doc.SetStruct(Name(), settings);
}

void OpenGWLogger::Update(float)
{
    if (!enabled && session && !finishing) StopLogging(); // Record turned off other than by the checkbox (/tb_setting, a settings load)
    if (finishing && GW::Hook::GetInHookCount() == 0) FinishLogging();
    if (enabled && !session && !terminating) StartLogging();
    if (session && !finishing) Tick();
}

void OpenGWLogger::DrawSettingsInternal()
{
    if (ImGui::Checkbox("Record (passive: observes only)", &enabled) && !enabled) StopLogging(); // Update starts and finishes
    ImGui::InputInt("Snapshot every N seconds (0 = map load only)", &snapshot_seconds);
    ImGui::InputInt("Positions every N ms (0 = off)", &pos_ms);
    ImGui::InputInt("Vitals and party state every N ms (0 = off)", &vit_ms);
    ImGui::InputInt("Rotate files at MB", &rotate_mb);
    snapshot_seconds = std::clamp(snapshot_seconds, 0, 3600);
    pos_ms = std::clamp(pos_ms, 0, 60000);
    vit_ms = std::clamp(vit_ms, 0, 60000);
    rotate_mb = std::clamp(rotate_mb, 1, 4096);
    if (const auto root = LogsRoot(); !root.empty()) ImGui::TextDisabled("Logs: %s", (root / L"PassiveLogger").string().c_str());
    ImGui::TextDisabled(session ? "Recording" : "Not recording");
}

void OpenGWLogger::SignalTerminate()
{
    terminating = true;
    StopLogging();
}

bool OpenGWLogger::CanTerminate()
{
    return GW::Hook::GetInHookCount() == 0;
}

void OpenGWLogger::Terminate()
{
    FinishLogging();
    ToolboxModule::Terminate();
}
