// Decodes one game message from a copy of its bytes, using the game's own field descriptors.
// No Windows or GWCA dependencies, so test/decoder_test.cpp can run it natively.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <span>
#include <string>

namespace PassiveLoggerDecode {

    // Descriptor word: type = bits 0-3, size code = bits 4-7, count = bits 8-23.
    // An array's (type 11) element is 1 << size bytes: 0 = 8-bit, 1 = 16-bit, 2 = 32-bit. That is the client's
    // own rule: its serializer shifts the array count by the size code, and its codec check asserts
    // "1 << MSG_FIELD_INDEX_GET(cmds[i]) == sizeof(wchar)" for strings. GWToolbox 8.34's PacketLoggerWindow
    // maps 1 to 8-bit and has no case for 0, so it is not the reference here.
    constexpr uint32_t ArrayElemBytes(uint32_t size) { return size <= 2 ? 1u << size : 0; }

    inline std::string Num(double v)
    {
        if (!std::isfinite(v)) return "null";
        char buf[32];
        snprintf(buf, sizeof(buf), "%.6g", v);
        return buf;
    }

    // A facing from a cos/sin pair, in radians to 3 places; 0 when both are 0 (an agent the client never turned).
    inline std::string Facing(float c, float s)
    {
        char buf[32];
        snprintf(buf, sizeof(buf), "%.3f", (c == 0.f && s == 0.f) ? 0.0 : std::atan2(static_cast<double>(s), static_cast<double>(c)));
        return buf;
    }

    // One pos row: [id, allegiance, x, y, plane, rotation (rad), move_x, move_y (per s), hp (0-1), model_state, facing, facing2].
    // rotation is rotation_angle as read; it stays 0 for a walking player (rev out-fstairs0, F-3), so facing and facing2 are the client's
    // other two facing fields (rotation_cos/sin, rotation_cos2/sin2) as angles. Which one the client draws is not read yet.
    inline std::string PosRow(uint32_t id, uint32_t allegiance, float x, float y, uint32_t plane, float rotation, float cos1, float sin1,
                              float cos2, float sin2, float move_x, float move_y, float hp, uint32_t model_state)
    {
        return "[" + std::to_string(id) + "," + std::to_string(allegiance) + "," + Num(x) + "," + Num(y) + "," + std::to_string(plane) + "," +
               Num(rotation) + "," + Num(move_x) + "," + Num(move_y) + "," + Num(hp) + "," + std::to_string(model_state) + "," +
               Facing(cos1, sin1) + "," + Facing(cos2, sin2) + "]";
    }

    // Fields that could carry text without being typed as text: blobs (5, 9) and any array that isn't
    // 32-bit (8/16-bit, or an unknown size code).
    constexpr bool MaybeText(uint32_t f)
    {
        const uint32_t type = f & 0xF, size = f >> 4 & 0xF;
        return type == 5 || type == 9 || (type == 11 && ArrayElemBytes(size) != 4);
    }

    // A player's typed chat line as the client gets it (0x5D): GW's literal string 0x108 0x107 <text> 0x1.
    // Returns its first `max` characters as a JSON string, ASCII only (anything else becomes '?'), or "" when it
    // isn't a literal (a server or NPC line is a string id, not text).
    inline std::string ChatPrefix(std::span<const uint16_t> s, size_t max = 16)
    {
        if (s.size() < 2 || s[0] != 0x108 || s[1] != 0x107) return "";
        std::string out = "\"";
        for (size_t i = 2; i < s.size() && i - 2 < max && s[i] > 1; i++) {
            const uint16_t c = s[i];
            if (c == '"' || c == '\\') out += '\\';
            out += c >= 0x20 && c < 0x7F ? static_cast<char>(c) : '?';
        }
        return out + "\"";
    }

    // Walks one record. Strings, blobs and 8/16-bit arrays: hashed. Numbers, ids, vectors, 32-bit arrays: as is.
    // An unknown field type or array size code fails the whole message (written as header only).
    // Hasher: std::string HashBytes(std::span<const uint8_t>) const.
    template <typename Hasher>
    struct Decoder {
        const Hasher& hasher;
        const uint8_t* p;
        const uint8_t* end;
        bool ok = true;
        // Quest text (milestone): a UTF-16 field as its 16-bit words, the client's coded text ids. A literal (0x107, or any plain
        // character before one) is never written: from there on the field is hashed, so a name in a quest line stays off disk.
        bool raw_text = false;

        void Align(size_t a) { p = reinterpret_cast<const uint8_t*>((reinterpret_cast<uintptr_t>(p) + a - 1) & ~(a - 1)); }
        bool Need(size_t n) { return ok = ok && p + n <= end; }
        template <typename T>
        T Take()
        {
            T v{};
            if (Need(sizeof(T))) { memcpy(&v, p, sizeof(T)); p += sizeof(T); }
            return v;
        }

        void Record(std::span<const uint32_t> fields, std::string& out)
        {
            out += '[';
            for (size_t i = 0; i < fields.size() && ok; i++) {
                const uint32_t type = fields[i] & 0xF, size = fields[i] >> 4 & 0xF, count = fields[i] >> 8 & 0xFFFF;
                if (type == 6 || type == 10) continue; // array terminators carry no data
                if (out.back() != '[') out += ',';
                switch (type) {
                    case 0: Align(4); out += "{\"a\":" + std::to_string(Take<uint32_t>()) + "}"; break;
                    case 1: Align(4); out += Num(Take<float>()); break;
                    case 2: case 3: {
                        Align(4);
                        out += '[';
                        for (uint32_t k = 0; k < type; k++) out += (k ? "," : "") + Num(Take<float>());
                        out += ']';
                        break;
                    }
                    case 4: case 8: Align(4); out += std::to_string(Take<uint32_t>()); break;
                    case 5: case 9: {
                        if (!Need(count)) break;
                        out += hasher.HashBytes({p, count});
                        p += count;
                        break;
                    }
                    case 7: { // UTF-16 text, up to its first zero
                        Align(2);
                        if (!Need(count * 2)) break;
                        size_t len = 0;
                        while (len < count && (p[2 * len] | p[2 * len + 1])) len++;
                        if (raw_text) {
                            size_t cut = 0;
                            out += '[';
                            for (uint16_t w; cut < len; cut++) {
                                memcpy(&w, p + 2 * cut, 2);
                                if (w == 0x107 || (w >= 0x20 && w < 0x100)) break;
                                out += (cut ? "," : "") + std::to_string(w);
                            }
                            if (cut < len) out += (cut ? "," : "") + hasher.HashBytes({p + 2 * cut, (len - cut) * 2});
                            out += ']';
                        }
                        else
                            out += hasher.HashBytes({p, len * 2});
                        p += count * 2;
                        break;
                    }
                    case 11: {
                        const uint32_t elem = ArrayElemBytes(size);
                        if (!elem) { ok = false; break; }
                        Align(4);
                        const uint32_t len = std::min(Take<uint32_t>(), count);
                        if (!Need(len * elem)) break;
                        const uint8_t* next = p + count * elem;
                        if (elem < 4) { // 8/16-bit arrays: text as numbers would be text on disk
                            out += hasher.HashBytes({p, len * elem});
                        }
                        else {
                            out += '[';
                            for (uint32_t k = 0; k < len; k++) {
                                uint32_t v;
                                memcpy(&v, p + 4 * k, 4);
                                out += (k ? "," : "") + std::to_string(v);
                            }
                            out += ']';
                        }
                        p = next;
                        Align(4);
                        break;
                    }
                    case 12: { // nested records; always the last field
                        Align(4);
                        const uint32_t reps = std::min(Take<uint32_t>(), 256u);
                        out += '[';
                        for (uint32_t r = 0; r < reps && ok; r++) {
                            if (r) out += ',';
                            Record(fields.subspan(i + 1), out);
                        }
                        out += ']';
                        i = fields.size();
                        break;
                    }
                    default: ok = false; break;
                }
            }
            out += ']';
        }
    };

} // namespace PassiveLoggerDecode
