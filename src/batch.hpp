#pragma once
#include "civseed/scan.hpp"
#include "ridge_work.hpp"

namespace civseed::detail {
constexpr int pixels = 128*64, max_plates = 40;
struct Jump { std::uint32_t mul, add; };
struct PackedPlate { int x,y,bias,meta; };
struct Packet {
    std::uint32_t state, count, flags, blend, weight;
    PackedPlate plate[max_plates];
    std::uint8_t field[pixels];
};
static_assert(sizeof(Packet)==2213*4 && sizeof(Jump)==8);
using Output = std::array<std::uint8_t,pixels>;

struct DeviceBatch {
    virtual ~DeviceBatch() = default;
    // One outstanding batch. submit consumes packets before returning, while
    // the device runs asynchronously until collect synchronizes the readback.
    virtual void submit(std::span<const Packet>) = 0;
    virtual void collect(std::span<Output>) = 0;
};
std::unique_ptr<DeviceBatch> create_device(int capacity);

struct TerrainSeed {
    std::uint32_t state, temperature, water, width, height, minimum, kind, age_quarters;
    std::uint32_t offset, plates, extra, ratio, blend, weight, grain, reserved;
};
static_assert(sizeof(TerrainSeed)==64);
struct TerrainResults {
    std::uint64_t metadata_bytes=0;
    std::vector<std::uint32_t> meta;
    std::vector<std::uint8_t> data;
};
struct TerrainDevice {
    virtual ~TerrainDevice() = default;
    virtual void submit(std::span<const TerrainSeed>) = 0;
    virtual void collect(TerrainResults&) = 0;
};
std::unique_ptr<TerrainDevice> create_terrain(int capacity, const Search&, bool filter);

struct BatchItem {
    static void skip(Random&, std::uint32_t);
    static TerrainSeed terrain_seed(const Search&, std::uint32_t, int);
    static World restore_plots(const Search&, std::uint32_t, const std::uint8_t*, std::uint32_t);
    static void restore_base(World&, const std::uint8_t*, std::uint32_t);
    std::optional<World> world;
    std::optional<LakesPrefix> prefix;
    RidgeWork work;
    void prepare(const Search&, std::uint32_t seed, Packet*);
    World finish(const Search&, const Output*);
};
} // namespace civseed::detail
