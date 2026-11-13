#pragma once
// charmodels.txt, one body per line: <profession> <file> <scale-or-0> <part> [<part> ...]; '#' starts a comment.
#include <cstdint>
#include <cstdlib>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace OpenGWCharModels {
    constexpr uint32_t max_profession = 10;
    constexpr size_t max_parts = 8;

    struct Body {
        uint32_t file = 0;
        uint32_t scale = 0;
        std::vector<uint32_t> parts;
    };

    inline bool Number(const std::string& word, uint32_t& value)
    {
        if (word.empty() || word.size() > 10 || word.find_first_not_of("0123456789") != std::string::npos) return false;
        const auto parsed = std::strtoull(word.c_str(), nullptr, 10);
        if (parsed > 0xffffffffull) return false;
        value = static_cast<uint32_t>(parsed);
        return true;
    }

    inline bool Line(const std::string& text, uint32_t& profession, Body& body)
    {
        std::istringstream words(text.substr(0, text.find('#')));
        std::vector<uint32_t> numbers;
        for (std::string word; words >> word;) {
            uint32_t value = 0;
            if (!Number(word, value)) return false;
            numbers.push_back(value);
        }
        if (numbers.size() < 3 || numbers.size() > 3 + max_parts) return false;
        if (numbers[0] == 0 || numbers[0] > max_profession || numbers[1] == 0) return false;
        for (size_t i = 3; i < numbers.size(); i++) {
            if (numbers[i] == 0) return false;
        }
        profession = numbers[0];
        body.file = numbers[1];
        body.scale = numbers[2];
        body.parts.assign(numbers.begin() + 3, numbers.end());
        return true;
    }

    inline std::map<uint32_t, Body> Parse(std::istream& in, uint32_t& refused)
    {
        std::map<uint32_t, Body> bodies;
        refused = 0;
        for (std::string text; std::getline(in, text);) {
            if (text.substr(0, text.find('#')).find_first_not_of(" \t\r") == std::string::npos) continue;
            uint32_t profession = 0;
            Body body;
            if (Line(text, profession, body)) bodies[profession] = body;
            else refused++;
        }
        return bodies;
    }

    inline float Scale(uint32_t scale)
    {
        const auto percent = scale >> 24;
        return percent == 0 || percent == 100 ? 0.f : static_cast<float>(percent) * 0.01f;
    }
}
