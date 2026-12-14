#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace obf {

template <std::size_t N, uint32_t Seed>
struct ObfStr {
    std::array<uint8_t, N> data{};

    constexpr ObfStr(const char (&s)[N]) {
        uint8_t k = static_cast<uint8_t>((Seed ^ 0xA5u) & 0xFFu);
        for (std::size_t i = 0; i < N; ++i) {
            uint8_t mask = static_cast<uint8_t>(
                k ^ static_cast<uint8_t>(i * 31u + 0x5Au) ^
                static_cast<uint8_t>((Seed >> ((i & 3u) * 8u)) & 0xFFu));
            uint8_t enc = static_cast<uint8_t>(static_cast<uint8_t>(s[i]) ^ mask);
            data[i] = enc;
            k = static_cast<uint8_t>(k * 131u + enc + 17u);
        }
    }

    std::string decode() const {
        if (N <= 1) return {};
        std::string out(N - 1, '\0');
        volatile uint8_t k = static_cast<uint8_t>((Seed ^ 0xA5u) & 0xFFu);
        const volatile uint8_t* p = data.data();
        for (std::size_t i = 0; i < N - 1; ++i) {
            uint8_t enc = p[i];
            uint8_t cur_k = k;
            uint8_t mask = static_cast<uint8_t>(
                cur_k ^ static_cast<uint8_t>(i * 31u + 0x5Au) ^
                static_cast<uint8_t>((Seed >> ((i & 3u) * 8u)) & 0xFFu));
            out[i] = static_cast<char>(enc ^ mask);
            k = static_cast<uint8_t>(cur_k * 131u + enc + 17u);
        }
        return out;
    }
};

constexpr uint32_t fnv1a_seed(const char* s, uint32_t line) {
    uint32_t h = 2166136261u ^ (line * 2654435761u);
    while (*s) {
        h ^= static_cast<uint8_t>(*s++);
        h *= 16777619u;
    }
    return h;
}

} // namespace obf

#define OBF(str)                                                                       \
    ([]() -> std::string {                                                             \
        static constexpr ::obf::ObfStr<sizeof(str), ::obf::fnv1a_seed(str, __LINE__)>  \
            _o(str);                                                                   \
        return _o.decode();                                                            \
    }())
