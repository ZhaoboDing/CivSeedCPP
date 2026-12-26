// Test-only pipe for differential testing. Each reply is a line of metadata
// followed by the exact digest byte sequence from test_portable.py.
#include "civseed/lakes.hpp"
#include <iostream>
#include <optional>
#include <stdexcept>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

using namespace civseed;

void write_bytes(std::span<const std::uint8_t> bytes) {
    std::cout.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

void emit(const Fractal& f, const Random& rng, bool metadata = true) {
    if (metadata) {
        std::cout << f.nx() << ' ' << f.ny() << ' ' << f.width() << ' ' << f.height()
                  << ' ' << rng.calls() << ' ' << rng.state() << '\n';
    }
    write_bytes(f.grid());
    write_bytes(f.height_map());
    for (int i = 0; i <= 100; ++i) std::cout.put(static_cast<char>(f.height_from_percent(i)));
}

int main(int argc, char** argv) try {
#ifdef _WIN32
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    const bool golden = argc == 2 && std::string_view(argv[1]) == "--golden";
    std::int64_t seed;
    char kind;
    while (std::cin >> kind >> seed) {
        const auto input = static_cast<std::uint32_t>(seed);
        if (kind == 'L') {
            LakesPrefix lakes(input);
            while (lakes.advance()) {
                if (!golden) {
                    const auto step = lakes.completed();
                    emit(lakes.fields()[step <= 5 ? step-1 : step-3], lakes.rng().map);
                }
            }
            if (golden) {
                int layer;
                if (!(std::cin >> layer) || layer < 1 || layer > 5)
                    throw std::invalid_argument("expected layer 1..5");
                write_bytes(lakes.fields()[layer-1].height_map());
                std::cerr << lakes.rng().map.calls() << ' ' << lakes.rng().map.state();
            }
        } else if (kind == 'F') {
            Random rng(input);
            FieldSpec s{};
            RidgeSpec r{};
            bool rift, ridge;
            if (!(std::cin >> s.width >> s.height >> s.grain >> s.flags >> s.xexp >> s.yexp
                  >> rift >> ridge >> r.plates >> r.flags >> r.ridge_weight >> r.field_weight))
                throw std::invalid_argument("incomplete field request");
            std::optional<Fractal> rf;
            if (rift) {
                rf.emplace(rng, FieldSpec{s.width, s.height, 1, 0, s.xexp, s.yexp});
                if (!golden) emit(*rf, rng);
            }
            Fractal f(rng, s, rf ? &*rf : nullptr);
            if (!golden) emit(f, rng);
            if (ridge) {
                f.build_ridges(rng, r);
                if (!golden) emit(f, rng);
            }
            if (golden) {
                emit(f, rng, false);
                std::cerr << rng.calls() << ' ' << rng.state();
            }
        } else {
            throw std::invalid_argument("unknown request");
        }
        std::cout.flush();
    }
    return std::cin.eof() && std::cout ? 0 : 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
