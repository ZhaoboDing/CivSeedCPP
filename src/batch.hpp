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
    std::uint32_t offset, plates, extra, ratio, blend, weight, grain, world_age;
};
static_assert(sizeof(TerrainSeed)==64);
// One record per input. A rejected seed has no payload. River records
// contain ordered strokes, wonder records contain sparse masks and ice bits.
struct PostResults {
    std::vector<std::uint32_t> meta,data;
    bool rejected(int m) const {return meta[2+3*m]==UINT32_MAX;}
    std::span<const std::uint32_t> row(int m) const {
        return std::span(data).subspan(meta[1+3*m],meta[2+3*m]);
    }
};
struct TerrainResults {
    PostResults post;
    std::uint64_t metadata_bytes=0,post_header_bytes=0;
    std::vector<std::uint32_t> meta;
    std::vector<std::uint8_t> data;
};
std::vector<std::uint32_t> wonder_rules();
using WonderCandidates=std::array<Grid,34>;
// Empty input builds the CPU reference. Non-empty input decodes one GPU row.
WonderCandidates wonder_candidates(World&,std::span<const std::uint32_t>,Grid& near_ice);
struct TerrainDevice {
    virtual ~TerrainDevice() = default;
    virtual void submit(std::span<const TerrainSeed>) = 0;
    virtual void collect(TerrainResults&) = 0;
    // One post dispatch may be outstanding in addition to the next terrain
    // batch. Its compact input can be reused immediately after submit_post.
    virtual void submit_post(bool rivers,int n,std::span<const std::uint32_t>) = 0;
    virtual void collect_post(PostResults&) = 0;
    void post(bool rivers,int n,std::span<const std::uint32_t> input,PostResults& out) {
        submit_post(rivers,n,input);
        collect_post(out);
    }
};
std::unique_ptr<TerrainDevice> create_terrain(int capacity, const Search&, bool filter);

Backend auto_backend(const Search&);
using TerrainFactory=decltype(&create_terrain);
// The injected factory also allows device loss to be tested without resetting hardware.
ScanStats scan_with_factory(const Search&,const std::function<void(const Hit&)>&,TerrainFactory);

struct BatchItem {
    static void skip(Random&, std::uint32_t);
    static TerrainSeed terrain_seed(const Search&, std::uint32_t, int);
    static World restore_plots(const Search&, std::uint32_t, const std::uint8_t*, std::uint32_t);
    static void restore_geology(World&,std::span<const std::uint32_t>,int stage);
    static void restore_base(World&, const std::uint8_t*, std::uint32_t);
    static void pack_post(const World&,bool rivers,std::uint32_t*,int saved=-1);
    static void restore_rivers(World&,std::span<const std::uint32_t>,std::uint32_t);
    static void restore_resident(World&,std::span<const std::uint32_t>,int stage);
    static void restore_wonders(World&,std::span<const std::uint32_t>);
    std::optional<World> world;
    std::optional<LakesPrefix> prefix;
    RidgeWork work;
    void prepare(const Search&, std::uint32_t seed, Packet*);
    World finish(const Search&, const Output*);
};
} // namespace civseed::detail
