// Native test of MessageDecoder.h (no game, no Windows):
//   c++ -std=c++23 -Wall -I.. decoder_test.cpp -o decoder_test && ./decoder_test
// Exit 0 = all rows pass. Byte layouts are the in-memory message structs the plugin's callbacks see.
#include "MessageDecoder.h"

#include <cstdio>
#include <vector>

using namespace PassiveLoggerDecode;

namespace {
    int failures = 0;
    void Check(bool ok, const char* row, const std::string& got)
    {
        printf("%s %s: %s\n", ok ? "PASS" : "FAIL", row, got.c_str());
        failures += !ok;
    }

    // Writes "h<n>" for each hash and keeps the bytes, so a row can check exactly what was hashed.
    struct FakeHasher {
        mutable std::vector<std::vector<uint8_t>> seen;
        std::string HashBytes(std::span<const uint8_t> b) const
        {
            seen.emplace_back(b.begin(), b.end());
            return "\"h" + std::to_string(seen.size()) + "\"";
        }
    };

    struct Message {
        alignas(4) uint8_t bytes[256]{};
        size_t used = 0;
        void U32(uint32_t v) { memcpy(bytes + used, &v, 4); used += 4; }
        void Raw(const void* v, size_t n, size_t slot) { memcpy(bytes + used, v, n); used += slot; }
    };

    // Decodes like the plugin's Record(): fields start after the 4-byte header.
    std::string Decode(const Message& m, std::span<const uint32_t> fields, const FakeHasher& h, bool* ok = nullptr)
    {
        Decoder<FakeHasher> dec{h, m.bytes + 4, m.bytes + m.used};
        std::string out;
        dec.Record(fields, out);
        if (ok) *ok = dec.ok;
        return dec.ok ? out : "(fails)";
    }
}

int main()
{
    // Header 0x57 (GWCA NPCModelFile): a dword npc id, then a 32-bit array of up to 8 model file ids (code 2,
    // word 0x82B). A protocol notesshows the npc id as a plain number, so it is type 4 or 8 (both decode the same).
    {
        const uint32_t fields[] = {0x408, 0x82B, 0x6};
        Message m;
        m.U32(0x57);
        m.U32(1505);
        m.U32(2);
        const uint32_t files[8] = {128780, 116225};
        m.Raw(files, sizeof(files), sizeof(files));
        FakeHasher h;
        const std::string got = Decode(m, fields, h);
        Check(got == "[1505,[128780,116225]]" && h.seen.empty(), "0x57 code-2 array is 32-bit numbers", got);
    }

    // Code 0 (8-bit): bytes that may be text are hashed, never written as numbers; the field after the slot
    // decodes from the right offset.
    {
        const uint32_t fields[] = {0x80B, 0x6, 0x8};
        Message m;
        m.U32(0x99);
        m.U32(5);
        m.Raw("Hello", 5, 8);
        m.U32(77);
        FakeHasher h;
        const std::string got = Decode(m, fields, h);
        const bool hashed = h.seen.size() == 1 && h.seen[0] == std::vector<uint8_t>{'H', 'e', 'l', 'l', 'o'};
        Check(got == "[\"h1\",77]" && hashed, "code-0 array is hashed as 5 bytes, next field intact", got);
    }

    // Code 1 (16-bit): hashed as len*2 bytes; the field after the slot decodes from the right offset.
    {
        const uint32_t fields[] = {0x41B, 0x6, 0x8};
        Message m;
        m.U32(0x99);
        m.U32(2);
        const char16_t text[4] = {u'H', u'i'};
        m.Raw(text, sizeof(text), sizeof(text));
        m.U32(77);
        FakeHasher h;
        const std::string got = Decode(m, fields, h);
        const bool hashed = h.seen.size() == 1 && h.seen[0].size() == 4 && memcmp(h.seen[0].data(), text, 4) == 0;
        Check(got == "[\"h1\",77]" && hashed, "code-1 array is hashed as 4 bytes, next field intact", got);
    }

    // An unknown array size code fails the message closed (header only), never prints its bytes.
    {
        const uint32_t fields[] = {0x83B, 0x6};
        Message m;
        m.U32(0x99);
        m.U32(1);
        m.Raw("abcdefgh", 8, 64);
        FakeHasher h;
        bool ok = true;
        const std::string got = Decode(m, fields, h, &ok);
        Check(!ok && h.seen.empty(), "unknown size code fails closed", got);
    }

    // The census's "could be text" test agrees with the decoder.
    {
        const bool rows = MaybeText(0x80B) && MaybeText(0x81B) && !MaybeText(0x82B) && MaybeText(0x83B) &&
                          MaybeText(0x105) && MaybeText(0x109) && !MaybeText(0x8) && !MaybeText(0x2007);
        Check(rows, "MaybeText: codes 0, 1, 3 and blobs yes; code 2, numbers and typed text no", "");
    }

    // Quest text ids (milestone): 0x49 as protocol notes prints it (quest, marker, plane, map_to, log_state, location/name/npc as wchar_t[8], map_from).
    // Coded words are written as numbers; our server's literal name (0x108 0x107 text 0x1) and an id with a literal argument are hashed
    // from the literal on; the same message without raw_text hashes all three, as before.
    {
        const uint32_t fields[] = {0x8, 0x2, 0x8, 0x8, 0x8, 0x807, 0x807, 0x807, 0x8};
        const uint16_t loc[8] = {0x8101, 0x2A3B, 0x1}, name[8] = {0x108, 0x107, 'O', 'p', 'e', 'n', 0x1}, npc[8] = {0x8102, 0x2240, 0x10A, 0x108, 0x107, 'A', 0x1, 0x1};
        Message m;
        m.U32(0x49);
        m.U32(80);
        const float marker[2] = {11715, 3517};
        m.Raw(marker, 8, 8);
        m.U32(26);
        m.U32(148);
        m.U32(32);
        m.Raw(loc, 16, 16);
        m.Raw(name, 16, 16);
        m.Raw(npc, 16, 16);
        m.U32(146);
        FakeHasher h;
        Decoder<FakeHasher> dec{h, m.bytes + 4, m.bytes + m.used};
        dec.raw_text = true;
        std::string got;
        dec.Record(fields, got);
        const bool hashed = h.seen.size() == 2 && h.seen[0].size() == 12 && h.seen[1].size() == 8;
        Check(dec.ok && got == "[80,[11715,3517],26,148,32,[33025,10811,1],[264,\"h1\"],[33026,8768,266,264,\"h2\"],146]" && hashed,
              "quest add: coded words raw, a literal hashed from 0x107", got);
        FakeHasher h2;
        const std::string all = Decode(m, fields, h2);
        Check(all == "[80,[11715,3517],26,148,32,\"h1\",\"h2\",\"h3\",146]", "quest add without raw_text: all hashed", all);
    }

    // the chat markers (report #18): a typed line keeps its first 16 characters, JSON-escaped; a string id
    // (server/NPC line) gives nothing.
    {
        const std::u16string typed = u"\x108\x107marker \"3\" back\\to town\x1";
        const std::u16string short_line = u"\x108\x107ok\x1\x0zz";
        const std::u16string server = u"\x8101\x7e5d\x1";
        auto prefix = [](const std::u16string& s) { return ChatPrefix({reinterpret_cast<const uint16_t*>(s.data()), s.size()}); };
        const std::string a = prefix(typed), b = prefix(short_line), c = prefix(server);
        Check(a == "\"marker \\\"3\\\" back\\\\\"" && b == "\"ok\"" && c.empty(), "chat prefix: 16 chars, escaped; string id empty",
              a + " " + b + " [" + c + "]");
    }

    // pos row (F-3, rev out-fstairs0): agent 1 walked on heading -0.62 rad with rotation_angle 0 at every row, so the row also carries the
    // two other facing fields the client keeps, as angles: atan2(rotation_sin, rotation_cos) and atan2(rotation_sin2, rotation_cos2).
    {
        const std::string got = PosRow(1, 1, 7319.f, 3343.f, 0, 0.f, 0.8137f, -0.5812f, 0.8137f, -0.5812f, 193.75f, -136.95f, 1.f, 68);
        Check(got == "[1,1,7319,3343,0,0,193.75,-136.95,1,68,-0.620,-0.620]", "pos row: rotation as read, then both facing angles", got);
        const std::string none = PosRow(2, 3, 1.f, 2.f, 0, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0);
        Check(none == "[2,3,1,2,0,0,0,0,0,0,0.000,0.000]", "pos row: zero cos and sin read as angle 0", none);
    }

    printf("%s\n", failures ? "FAILED" : "ALL PASS");
    return failures != 0;
}
