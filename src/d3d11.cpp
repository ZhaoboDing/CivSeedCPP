#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstring>
#include "batch.hpp"
#include "climate.hpp"
#include <cmath>
#include <numeric>
#include <cstdio>
#include <cstdlib>

namespace civseed::detail {
namespace {
#include "shader.hpp"
using Microsoft::WRL::ComPtr;
using U = std::uint32_t;

const auto& jump_table() {
    static const auto table=[] {
        std::vector<Jump> v(max_plates*pixels+1);
        U a=1, b=0;
        for (auto& jump : v) {
            jump={a,b};
            a*=1103515245u;
            b=1103515245u*b+12345u;
        }
        return v;
    }();
    return table;
}

void check(HRESULT hr, const char* what) {
    if (FAILED(hr)) throw std::runtime_error(std::string(what)+" "+std::to_string(hr));
}

class Device {
public:
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<ID3D11ComputeShader> kernel;
    ComPtr<ID3D11ShaderResourceView> offsets;

    ComPtr<ID3D11Buffer> buffer(UINT bytes, UINT bind, D3D11_USAGE usage, const void* data=nullptr) {
        D3D11_BUFFER_DESC d{};
        d.ByteWidth=bytes;
        d.BindFlags=bind;
        d.Usage=usage;
        if (usage==D3D11_USAGE_STAGING) d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        D3D11_SUBRESOURCE_DATA initial{data,0,0};
        ComPtr<ID3D11Buffer> b;
        check(dev->CreateBuffer(&d, data ? &initial : nullptr, &b),"buffer");
        return b;
    }
    ComPtr<ID3D11ShaderResourceView> view(ID3D11Buffer* b, DXGI_FORMAT format, UINT n) {
        D3D11_SHADER_RESOURCE_VIEW_DESC d{};
        d.Format=format;
        d.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;
        d.Buffer.NumElements=n;
        ComPtr<ID3D11ShaderResourceView> v;
        check(dev->CreateShaderResourceView(b,&d,&v),"SRV");
        return v;
    }
    explicit Device(bool ridge_kernel=true) {
        ComPtr<IDXGIFactory1> factory;
        check(CreateDXGIFactory1(__uuidof(IDXGIFactory1),reinterpret_cast<void**>(factory.GetAddressOf())),"DXGI");
        ComPtr<IDXGIAdapter1> adapter;
        SIZE_T best=0;
        for (UINT i=0;;++i) {
            ComPtr<IDXGIAdapter1> a;
            HRESULT hr=factory->EnumAdapters1(i,&a);
            if (hr==DXGI_ERROR_NOT_FOUND) break;
            check(hr,"EnumAdapters1");
            DXGI_ADAPTER_DESC1 desc{};
            check(a->GetDesc1(&desc),"GetDesc1");
            if (!(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) && (!adapter || desc.DedicatedVideoMemory>best)) {
                adapter=a;
                best=desc.DedicatedVideoMemory;
            }
        }
        if (!adapter) throw std::runtime_error("no hardware adapter");
        DXGI_ADAPTER_DESC1 desc{};
        check(adapter->GetDesc1(&desc),"adapter");

        D3D_FEATURE_LEVEL level=D3D_FEATURE_LEVEL_11_0;
        check(D3D11CreateDevice(adapter.Get(),D3D_DRIVER_TYPE_UNKNOWN,nullptr,0,&level,1,
                                D3D11_SDK_VERSION,&dev,nullptr,&ctx),"device");
        if (ridge_kernel) {
            ComPtr<ID3DBlob> code, errors;
            HRESULT hr=D3DCompile(source,sizeof(source)-1,"ridges.hlsl",nullptr,nullptr,"main","cs_5_0",
                                  D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&errors);
            if (FAILED(hr) && errors) throw std::runtime_error(static_cast<const char*>(errors->GetBufferPointer()));
            check(hr,"compile");
            check(dev->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&kernel),"shader");
        }
        const auto& jumps=jump_table();
        auto b=buffer(UINT(jumps.size()*sizeof(Jump)),D3D11_BIND_SHADER_RESOURCE,D3D11_USAGE_IMMUTABLE,jumps.data());
        offsets=view(b.Get(),DXGI_FORMAT_R32G32_UINT,UINT(jumps.size()));
    }
};

struct Batch final : DeviceBatch {
    Device gpu;
    ComPtr<ID3D11Buffer> in,out,readback;
    ComPtr<ID3D11ShaderResourceView> input;
    ComPtr<ID3D11UnorderedAccessView> output;
    explicit Batch(int capacity) {
        UINT bytes=capacity*pixels;
        in=gpu.buffer(capacity*sizeof(Packet),D3D11_BIND_SHADER_RESOURCE,D3D11_USAGE_DEFAULT);
        out=gpu.buffer(bytes,D3D11_BIND_UNORDERED_ACCESS,D3D11_USAGE_DEFAULT);
        readback=gpu.buffer(bytes,0,D3D11_USAGE_STAGING);
        input=gpu.view(in.Get(),DXGI_FORMAT_R32_UINT,capacity*sizeof(Packet)/4);
        D3D11_UNORDERED_ACCESS_VIEW_DESC d{};
        d.Format=DXGI_FORMAT_R32_UINT;
        d.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
        d.Buffer.NumElements=bytes/4;
        check(gpu.dev->CreateUnorderedAccessView(out.Get(),&d,&output),"UAV");
    }
    void submit(std::span<const Packet> packets) override {
        auto& ctx=gpu.ctx;
        D3D11_BOX box{0,0,0,UINT(packets.size_bytes()),1,1};
        ctx->UpdateSubresource(in.Get(),0,&box,packets.data(),0,0);
        ctx->CSSetShader(gpu.kernel.Get(),nullptr,0);
        ID3D11ShaderResourceView* views[]{input.Get(),gpu.offsets.Get()};
        ctx->CSSetShaderResources(0,2,views);
        ctx->CSSetUnorderedAccessViews(0,1,output.GetAddressOf(),nullptr);
        ctx->Dispatch(128,UINT(packets.size()),1);
        box.right=UINT(packets.size()*sizeof(Output));
        ctx->CopySubresourceRegion(readback.Get(),0,0,0,0,out.Get(),0,&box);
        ctx->Flush();
    }
    void collect(std::span<Output> results) override {
        auto& ctx=gpu.ctx;
        D3D11_MAPPED_SUBRESOURCE mapped{};
        check(ctx->Map(readback.Get(),0,D3D11_MAP_READ,0,&mapped),"readback");
        std::memcpy(results.data(),mapped.pData,results.size_bytes());
        ctx->Unmap(readback.Get(),0);
        check(gpu.dev->GetDeviceRemovedReason(),"device lost");
    }
};
} // namespace

std::unique_ptr<DeviceBatch> create_device(int capacity) {
    return std::make_unique<Batch>(capacity);
}

#ifdef CIVSEED_TERRAIN_GPU
namespace {
namespace dxbc {
#include "lakes_dxbc.hpp"
#include "post_dxbc.hpp"
#include "continents_dxbc.hpp"
}

// For exact rational integers, binary64 rounding of the script expression
// can lower the truncation by one. Enumerate only these multiples, once per
// device, with no per-seed computation or access to generated maps.
std::vector<U> volcano_corrections(int tiles,bool primal,bool apocalypse) {
    int quota=8*(tiles+1)+1;
    std::vector<U> lut(2*quota);
    std::vector<unsigned char> flags(tiles+1);
    for (int age=1;age<=7;++age) for (int lands=1;lands<=tiles;++lands) {
        int key=age*(tiles+1)+lands;
        lut[key]=U(lut.size());
        int denom=50*(primal ? 5-age/2 : 8-age);
        int num=lands*(primal ? 4 : 1);
        double desired=double(num)/denom;
        // For integer second-pass quotas only a positive rounding error
        // can change ceil(). Subtract the whole part before scaling so both
        // integer products fit in 64 bits. Store 2^52 * (value*denom - target).
        double value=apocalypse && !primal ? 2*desired+2 : desired;
        int target=apocalypse && !primal ? 2*num+2*denom : num;
        if (value>=1) {
            auto fraction=std::int64_t(std::ldexp(value-target/denom,52));
            auto error=fraction*denom-(std::int64_t(target%denom)<<52);
            lut[quota+key]=U(std::max<std::int64_t>(0,error));
        }
        constexpr int mul[]{7,10,15};
        constexpr double factor[]{.7,1.,1.5};
        for (int k=0;k<3;++k) {
            int stride=20*num/std::gcd(20*num,3*denom*mul[k]);
            for (int b=stride;b<=lands;b+=stride) {
                int bound=int(b/(desired*2/3)*factor[k]);
                if (bound<b*3*denom*mul[k]/(20*num)) flags[b]|=1<<k;
            }
        }
        for (int k:mul) {
            int stride=20*num/std::gcd(20*num,3*denom*k);
            for (int b=stride;b<=lands;b+=stride) if (flags[b]) {
                lut.push_back((b<<3)|flags[b]);
                flags[b]=0;
            }
        }
        lut[key+1]=U(lut.size());
    }
    return lut;
}

// Optional device diagnostics. Timestamp pairs do not synchronize the host
// between stages. Query data is consumed only after the normal metadata map.
class GpuTiming {
    using Query=ComPtr<ID3D11Query>;
    Device& gpu;
    Query window;
    std::array<Query,24> stamps;
    std::array<const char*,24> labels{};
    std::vector<std::pair<std::string,double>> totals;
    unsigned used=0,valid=0,invalid=0;
    Query create(D3D11_QUERY type) {
        Query result;
        D3D11_QUERY_DESC desc{type,0};
        check(gpu.dev->CreateQuery(&desc,&result),"GPU timing query");
        return result;
    }
    template<class T>
    T read(Query& q) {
        T value{};
        HRESULT hr;
        while ((hr=gpu.ctx->GetData(q.Get(),&value,sizeof(value),0))==S_FALSE) SwitchToThread();
        check(hr,"GPU timing read");
        return value;
    }
public:
    explicit GpuTiming(Device& d) : gpu(d),window(create(D3D11_QUERY_TIMESTAMP_DISJOINT)) {
        for (auto& stamp:stamps) stamp=create(D3D11_QUERY_TIMESTAMP);
    }
    void mark(const char* label) {
        labels.at(used)=label;
        gpu.ctx->End(stamps[used++].Get());
    }
    void begin() {
        used=0;
        gpu.ctx->Begin(window.Get());
        mark(nullptr);
    }
    void end() {gpu.ctx->End(window.Get());}
    void collect() {
        auto info=read<D3D11_QUERY_DATA_TIMESTAMP_DISJOINT>(window);
        if (info.Disjoint || !info.Frequency) {++invalid;return;}
        ++valid;
        auto prev=read<UINT64>(stamps[0]);
        for (unsigned i=1;i<used;++i) {
            auto now=read<UINT64>(stamps[i]);
            auto it=std::find_if(totals.begin(),totals.end(),[&](auto& p){return p.first==labels[i];});
            if (it==totals.end()) it=totals.emplace(totals.end(),labels[i],0.);
            it->second+=(now-prev)*1e6/info.Frequency;
            prev=now;
        }
    }
    ~GpuTiming() {
        std::fprintf(stderr,"gpu_windows=%u gpu_disjoint=%u",valid,invalid);
        for (const auto& [name,value]:totals)
            std::fprintf(stderr," gpu_us_%s=%.0f",name.c_str(),value);
        std::fprintf(stderr,"\n");
    }
};

struct ResidentTerrain final : TerrainDevice {
    Device gpu{false};
    std::unique_ptr<GpuTiming> timing;
    using Buffer=ComPtr<ID3D11Buffer>;
    using Shader=ComPtr<ID3D11ComputeShader>;
    Buffer inputs, metadata, payload, meta_read, data_read, queue, zero_word;
    UINT attempts=0, rounds=16;
    std::array<Buffer,9> phases;
    std::array<Buffer,6> layer_config;
    Script script;
    int layers=0;
    std::array<Buffer,4> indirect;
    ComPtr<ID3D11ShaderResourceView> input, climate, minima;
    ComPtr<ID3D11UnorderedAccessView> views[8];
    Buffer post_input, post_meta, post_output, post_headers, post_rows, post_config;
    ComPtr<ID3D11ShaderResourceView> post_srv, neighbors_srv, rules_srv, corrections_srv;
    Shader index_stage,continent_stage,volcano_stage;
    Shader river_stage,wonder_stage,feature_stage,placement_stage;
    ComPtr<ID3D11UnorderedAccessView> live_view;
    // Swap entire payloads after collect, keeping the previous batch in
    // VRAM for its post stages while the next terrain batch writes u4.
    Buffer retained;
    ComPtr<ID3D11UnorderedAccessView> retained_view;
    UINT post_limit=0,post_count=0;
    bool precopy=false;
    Shader landmass, initial, histogram, overlay, plates, relief, ridges, classify, climate_fields, terrain;
    Shader seed_plots, layer_fields, apply_layer, local_fields, local_relief;
    UINT tiles, count=0;
    template<std::size_t N>
    Shader compile(const unsigned char (&bytes)[N]) {
        Shader result;
        check(gpu.dev->CreateComputeShader(bytes,N,nullptr,&result),"ResidentTerrain kernel");
        return result;
    }
    Buffer storage(UINT slot, UINT bytes) {
        auto b=gpu.buffer(bytes,D3D11_BIND_UNORDERED_ACCESS,D3D11_USAGE_DEFAULT);
        D3D11_UNORDERED_ACCESS_VIEW_DESC d{};
        d.Format=DXGI_FORMAT_R32_UINT;
        d.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
        d.Buffer.NumElements=bytes/4;
        check(gpu.dev->CreateUnorderedAccessView(b.Get(),&d,&views[slot]),"ResidentTerrain UAV");
        return b;
    }
    ResidentTerrain(int capacity,const Search& q,bool filter) : script(q.options.script) {
        using enum Script;
        const auto& info=profile(q.options.size);
        U zero=0;
        zero_word=gpu.buffer(4,0,D3D11_USAGE_DEFAULT,&zero);
        std::array<U,19> limits{};
        if (filter) {
            std::copy(q.min_terrain.begin(),q.min_terrain.end(),limits.begin());
            limits[17]=q.min_hills;
            limits[18]=q.min_mountains;
        }
        auto params=gpu.buffer(sizeof(limits),D3D11_BIND_SHADER_RESOURCE,D3D11_USAGE_IMMUTABLE,limits.data());
        minima=gpu.view(params.Get(),DXGI_FORMAT_R32_UINT,UINT(limits.size()));
        switch (script) {
        case terra: layers=6;break;
        case primordial: layers=4;break;
        case continents_islands: case tilted_axis: case archipelago:
        case island_plates: case shuffle: layers=3;break;
        case seven_seas: case small_continents: layers=2;break;
        case splintered_fractal: case wetlands: case inlandsea: layers=1;break;
        default: break;
        }
        if (layers) {
            layer_fields=compile(dxbc::layerFields);
            apply_layer=compile(dxbc::applyLayer);
        }
        if (script==highlands || script==primordial || script==splintered_fractal) {
            local_fields=compile(dxbc::localFields);
            local_relief=compile(dxbc::localRelief);
        }
        if (script==lakes) {
            initial=compile(dxbc::initial);
            overlay=compile(dxbc::overlay);
        } else if (script==archipelago || script==island_plates || script==highlands || script==inlandsea) {
            seed_plots=compile(dxbc::seedPlots);
        } else {
            landmass=compile(dxbc::landmass);
            if (script==fractal || script==seven_seas || script==primordial || script==splintered_fractal)
                rounds=1;
            else if (capacity>=64 && script!=pangaea && script!=mirror) rounds=64;
        }
        int h=info.height;
        tiles=info.width*h;
        if (tiles>6996 || tiles%4) throw std::invalid_argument("unexpected ResidentTerrain dimensions");
        histogram=compile(dxbc::histogram);
        plates=compile(dxbc::plates);
        relief=compile(dxbc::reliefFields);
        ridges=compile(dxbc::ridges);
        classify=compile(dxbc::classify);
        climate_fields=compile(dxbc::climateFields);
        terrain=compile(dxbc::terrain);
        // Compute the finite latitude table once with the CPU's exact double
        // comparisons. The shader selects a row using the GPU variation field.
        // Static shape and binary64 cutoff tables depend only on the profile.
        std::vector<U> table(3*h*256);
        if (script==terra) {
            for (UINT i=0;i<=tiles;++i) table.push_back(U(std::ceil(i*.55)));
        } else if (script==inlandsea) {
            int w=info.width,west=int(w*.18)-1,south=int(h*.28)-1;
            int width=int(std::ceil(w*.82))-1-west,height=int(std::ceil(h*.72))-1-south;
            double cx=w/2-1,cy=h/2-1,a=cx/2,b=cy*.35;
            for (int i=0;i<w*h;++i) {
                int x=i%w-west,y=i/w-south;
                double dx=i%w-cx,dy=i/w-cy;
                U regional=x>=0 && y>=0 && x<width && y<height ? y*width+x+1 : 0;
                table.push_back(regional | (dx*dx/(a*a)+dy*dy/(b*b)<=1 ? 65536 : 0));
            }
            table.push_back(width);
            table.push_back(height);
        }
        // Mirror returns one additional byte per tile for the previous
        // attempt's water mask, as all three low tag bits are already used.
        if (script==mirror) tiles*=2;
        for (int temp=1;temp<=3;++temp) for (int y=0;y<h;++y) for (int v=0;v<256;++v) {
            double lat=std::clamp(std::abs(h/2-y)/(h/2.0)+(128-v)/1275.0,0.,1.);
            const ClimateLines lines(temp,script==primordial);
            table[((temp-1)*h+y)*256+v]=(lat>=lines.snow ? 1 : 0) | (lat>=lines.tundra ? 2 : 0)
                | (lat>=.2 && lat<lines.desert ? 4 : 0) | (lat>=lines.grass ? 8 : 0);
        }
        auto lut=gpu.buffer(UINT(table.size()*4),D3D11_BIND_SHADER_RESOURCE,D3D11_USAGE_IMMUTABLE,table.data());
        climate=gpu.view(lut.Get(),DXGI_FORMAT_R32_UINT,UINT(table.size()));
        inputs=gpu.buffer(UINT(capacity*sizeof(TerrainSeed)),D3D11_BIND_SHADER_RESOURCE,D3D11_USAGE_DEFAULT);
        input=gpu.view(inputs.Get(),DXGI_FORMAT_R32_UINT,UINT(capacity*sizeof(TerrainSeed)/4));
        storage(0,capacity*5*8500*4);
        storage(1,capacity*352*4);
        storage(2,capacity*14000*4);
        metadata=storage(3,(2+3*capacity)*4);
        if (q.gpu_rivers() && !q.whole()) {
            retained=storage(4,capacity*tiles);
            retained_view=std::move(views[4]);
        }
        payload=storage(4,capacity*tiles);
        precopy=!q.whole() && !landmass && (!filter || !q.has_terrain_filter());
        queue=storage(5,(1+1024)*4);
        if (q.gpu_rivers() || q.gpu_candidates()) {
            if (q.gpu_rivers()) river_stage=compile(dxbc::riverStage);
            if (q.gpu_candidates()) wonder_stage=compile(dxbc::wonderStage);
            HexGrid grid(q.options.size,script_info(script).wraps);
            std::vector<int> neighbors;
            for (int i=0;i<grid.N;++i)
                neighbors.insert(neighbors.end(),grid.neighbors(i).begin(),grid.neighbors(i).end());
            auto rules=wonder_rules();
            UINT tilted_cut=0;
            if (q.fused()) {
                feature_stage=compile(dxbc::featureStage);
                placement_stage=compile(dxbc::placementStage);
                auto queue_view=std::move(views[5]);
                storage(5,capacity*(128+(4+int(q.whole()))*grid.N)*4);
                live_view=std::move(views[5]);
                views[5]=std::move(queue_view);
                // Precompute binary64 ice cutoffs once, including the exact
                // rounding order and <= comparison from World::add_features.
                bool tilt=script==tilted_axis;
                double target=grid.N*(script==primordial ? 10 : 15)/100.0/(tilt ? 2 : 1);
                tilted_cut=UINT(25*target*.15/16)+1;
                for (int share:{10,15}) for (int n=0;n<=grid.N;++n) {
                    double percent=(tilt ? target*share : 100.0*(target*share/100.0))/std::max(1,n);
                    UINT table[4]{};
                    for (int j=0;j<14;++j) {
                        double chance=(percent+10*(j%7))/(j>=7 ? 5 : 1);
                        table[j/4]|=std::min(100u,UINT(chance)+1)<<(8*(j%4));
                    }
                    rules.insert(rules.end(),table,table+4);
                }
            }
            auto fixed=[&](const auto& values) {
                auto buf=gpu.buffer(UINT(values.size()*4),D3D11_BIND_SHADER_RESOURCE,D3D11_USAGE_IMMUTABLE,values.data());
                return gpu.view(buf.Get(),DXGI_FORMAT_R32_UINT,UINT(values.size()));
            };
            if (q.whole()) {
                if (auto v=std::getenv("CIVSEED_GPU_TIMING");v && std::strcmp(v,"1")==0)
                    timing=std::make_unique<GpuTiming>(gpu);
                index_stage=compile(dxbc::indexStage);
                continent_stage=compile(dxbc::continentStage);
                volcano_stage=compile(dxbc::volcanoStage);
                corrections_srv=fixed(volcano_corrections(grid.N,script==primordial,q.options.apocalypse));
            }
            neighbors_srv=fixed(neighbors);
            rules_srv=fixed(rules);
            if (grid.N>7000 || grid.N%4 || grid.H*((grid.W+31)/32)>264)
                throw std::runtime_error("unsupported post-stage grid");
            UINT words=capacity*(grid.N/2+2);
            if (!q.whole()) {
                post_input=gpu.buffer(words*4,D3D11_BIND_SHADER_RESOURCE,D3D11_USAGE_DEFAULT);
                post_srv=gpu.view(post_input.Get(),DXGI_FORMAT_R32_UINT,words);
            }
            post_limit=capacity*(q.fused() ? 3*grid.N+grid.N/4+(script==mirror ? grid.N/8 : 0)+36 : grid.N*3);
            if (q.whole()) post_limit+=capacity*(1+grid.N/2);
            post_meta=storage(6,(q.whole() ? 1539 : 1+3*capacity)*4);
            post_output=storage(7,post_limit*4);
            post_headers=gpu.buffer((1+3*capacity)*4,0,D3D11_USAGE_STAGING);
            post_rows=gpu.buffer(post_limit*4,0,D3D11_USAGE_STAGING);
            // A custom wonders predicate must observe the fully placed map.
            bool observe=std::any_of(q.filters.begin(),q.filters.end(),
                [&](const StageFilter& f){
                    return f.stage=="wonders" || (q.fused() && (f.stage=="rivers" || f.stage=="lakes" ||
                        f.stage=="features" || f.stage=="cliffs"));
                });
            bool early=q.whole() && std::any_of(q.filters.begin(),q.filters.end(),[](const StageFilter& f){
                return std::find(World::stages,World::stages+4,f.stage)!=World::stages+4;
            });
            UINT lake_limit=info.continents;
            if (script==lakes) lake_limit*=4;
            else if (script==pangaea) lake_limit=(3*lake_limit+1)/2;
            else if (script==highlands || script==archipelago || script==island_plates || script==inlandsea)
                lake_limit=(lake_limit+1)/2;
            UINT cfg[20+4*8]{UINT(grid.W),UINT(grid.H),UINT(grid.N),UINT(grid.wraps),
                early ? 0u : UINT(q.min_river_tiles),observe || early ? 0u : UINT(std::max(0,q.wonder)),
                UINT(script),UINT(8+3*int(q.options.size)),
                UINT(q.gpu_rivers() && q.gpu_candidates()),UINT(q.fused()),UINT(q.options.rainfall),lake_limit,
                UINT(info.wonders),tilted_cut,UINT(q.whole()),UINT(q.options.apocalypse),
                UINT(q.prune ? q.adjacent_minimum(42) : 0),UINT(q.prune ? q.adjacent_minimum(43) : 0),0,0};
            // Other rules (including larger radii) are still evaluated by
            // the CPU. Fissures and oases can appear after wonder placement.
            if (q.prune && q.fused()) for (const auto& r:q.regions) {
                using Layer=RegionFilter::Layer;
                if (cfg[18]>=8) break;
                if (r.anchor!=RegionFilter::Anchor::wonder || r.radius>6 || !r.minimum) continue;
                if (r.layer==Layer::resource && (r.radius==1 || (r.id!=42 && r.id!=43))) continue;
                if (r.layer==Layer::feature && (r.id==World::oasis || r.id==World::fissure)) continue;
                auto rule=cfg+20+4*cfg[18]++;
                rule[0]=UINT(r.radius);
                rule[1]=r.layer==Layer::terrain ? 0u : r.layer==Layer::feature ? 1u : 2u;
                rule[2]=UINT(r.id);
                rule[3]=UINT(r.minimum);
            }
            post_config=gpu.buffer(sizeof(cfg),D3D11_BIND_CONSTANT_BUFFER,D3D11_USAGE_IMMUTABLE,cfg);
        }
        meta_read=gpu.buffer((2+3*capacity)*4,0,D3D11_USAGE_STAGING);
        if (!q.whole()) data_read=gpu.buffer(tiles*capacity,0,D3D11_USAGE_STAGING);
        auto config=[&](UINT phase,UINT layer) {
            UINT cfg[]{phase,UINT(script),UINT(script_info(script).wraps),layer};
            return gpu.buffer(16,D3D11_BIND_CONSTANT_BUFFER,D3D11_USAGE_IMMUTABLE,cfg);
        };
        for (UINT i=0;i<phases.size();++i) phases[i]=config(i,0);
        for (int i=0;i<layers;++i) layer_config[i]=config(7,i);
        constexpr UINT rows[]{1,2,3,256};
        for (int i=0;i<4;++i) {
            D3D11_BUFFER_DESC d{};
            d.ByteWidth=12;
            d.MiscFlags=D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS;
            UINT args[]{0,rows[i],1};
            D3D11_SUBRESOURCE_DATA init{args,0,0};
            check(gpu.dev->CreateBuffer(&d,&init,&indirect[i]),"indirect arguments");
        }
    }
    void copy(Buffer& dst,Buffer& src,UINT bytes) {
        D3D11_BOX region{0,0,0,bytes,1,1};
        gpu.ctx->CopySubresourceRegion(dst.Get(),0,0,0,0,src.Get(),0,&region);
    }
    void submit(std::span<const TerrainSeed> seeds) override {
        auto& c=gpu.ctx;
        count=UINT(seeds.size());
        D3D11_BOX box{0,0,0,UINT(seeds.size_bytes()),1,1};
        c->UpdateSubresource(inputs.Get(),0,&box,seeds.data(),0,0);
        ID3D11ShaderResourceView* srvs[]{input.Get(),gpu.offsets.Get(),climate.Get(),minima.Get()};
        c->CSSetShaderResources(0,4,srvs);
        ID3D11UnorderedAccessView* uavs[6];
        for (int i=0;i<6;++i) uavs[i]=views[i].Get();
        UINT zero[4]{};
        c->ClearUnorderedAccessViewUint(uavs[3],zero);
        c->CSSetUnorderedAccessViews(0,6,uavs,nullptr);
        if (index_stage) c->ClearUnorderedAccessViewUint(views[6].Get(),zero);
        attempts=0;
        dispatch();
    }
    void dispatch() {
        auto& c=gpu.ctx;
        if (timing) timing->begin();
        auto mark=[&](const char* label){if (timing) timing->mark(label);};
        // A pending landmass retry can follow a post dispatch.
        c->CSSetUnorderedAccessViews(4,1,views[4].GetAddressOf(),nullptr);
        c->CSSetUnorderedAccessViews(5,1,views[5].GetAddressOf(),nullptr);
        auto set=[&](Shader& sh){c->CSSetShader(sh.Get(),nullptr,0);};
        auto run=[&](Shader& sh,int shape){set(sh);c->DispatchIndirect(indirect[shape].Get(),0);};
        auto phase=[&](int i){c->CSSetConstantBuffers(0,1,phases[i].GetAddressOf());};
        if (landmass) {
            // Retry only outstanding seeds. No per-attempt host synchronization.
            // Continuing after a metadata read keeps previous final slots intact.
            if (attempts) copy(metadata,zero_word,4);
            set(landmass);
            for (UINT end=attempts+rounds;attempts<end;++attempts) {
                phase(!attempts ? 3 : (attempts&1) ? 4 : 5);
                if (attempts) copy(indirect[0],queue,4);
                copy(queue,zero_word,4);
                if (!attempts) c->Dispatch(count,1,1);
                else c->DispatchIndirect(indirect[0].Get(),0);
            }
        } else if (seed_plots) {
            phase(0);
            set(seed_plots);c->Dispatch(count,1,1);
        } else {
            phase(0);
            set(initial); c->Dispatch(3,count,1);
            set(histogram); c->Dispatch(3,count,1);
            set(overlay); c->Dispatch(count,1,1);
        }
        mark("landmass");
        // Copy the survivor count directly into DispatchIndirect arguments.
        for (auto& args:indirect) copy(args,metadata,4);
        bool high=script==Script::highlands;
        if (local_fields) {
            phase(6);
            run(local_fields,high ? 2 : 1);
            if (high) run(histogram,2); // pass threshold precedes the ridge
            run(plates,0);
            run(ridges,3);
            run(histogram,1);
            run(local_relief,0);
            if (!high) {phase(8);run(apply_layer,0);}
        }
        for (int i=0;i<layers;++i) {
            c->CSSetConstantBuffers(0,1,layer_config[i].GetAddressOf());
            run(layer_fields,0);
            run(histogram,0);
            run(apply_layer,0);
        }
        if (local_fields && !high) {phase(8);run(apply_layer,0);}
        mark("layers");
        if (!high) {
            phase(1);
            run(plates,0);
            run(relief,1);
            run(ridges,3);
            run(histogram,1);
            run(classify,0);
        }
        mark("ridges");
        phase(2);
        run(climate_fields,script==Script::tilted_axis ? 1 : 2);
        run(histogram,1);
        if (index_stage) {
            // Save the old slot count on-device. A continuation emits only
            // newly accepted maps, retaining compact records from prior windows.
            D3D11_BOX box{4,0,0,8,1,1};
            c->CopySubresourceRegion(post_meta.Get(),0,1537*4,0,0,metadata.Get(),0,&box);
        }
        run(terrain,0);
        mark("terrain");
        if (index_stage) {
            // Remap compacted slots and feed the survivor count straight to
            // every subsequent dispatch. Retry metadata remains in u1/u2/u3.
            ID3D11ShaderResourceView* src[]{neighbors_srv.Get(),rules_srv.Get(),corrections_srv.Get()};
            c->CSSetShaderResources(5,3,src);
            c->CSSetConstantBuffers(1,1,post_config.GetAddressOf());
            ID3D11UnorderedAccessView* dst[]{live_view.Get(),views[6].Get(),views[7].Get()};
            c->CSSetUnorderedAccessViews(5,3,dst,nullptr);
            set(index_stage);
            c->Dispatch(count,1,1);
            D3D11_BOX box{1538*4,0,0,1539*4,1,1};
            c->CopySubresourceRegion(indirect[0].Get(),0,0,0,0,post_meta.Get(),0,&box);
            mark("index");
            run(continent_stage,0);
            mark("continent");
            run(volcano_stage,0);
            mark("volcano");
            run(river_stage,0);
            mark("river");
            run(feature_stage,0);
            mark("feature");
            run(wonder_stage,0);
            mark("wonder");
            run(placement_stage,0);
            mark("placement");
            copy(post_headers,post_meta,(1+3*count)*4);
        }
        if (timing) timing->end();
        copy(meta_read,metadata,(2+count*3)*4);
        if (precopy) copy(data_read,payload,tiles*count);
        c->Flush();
    }
    void read(Buffer& staging,void* dest,std::size_t bytes) {
        D3D11_MAPPED_SUBRESOURCE mapped{};
        check(gpu.ctx->Map(staging.Get(),0,D3D11_MAP_READ,0,&mapped),"ResidentTerrain readback");
        std::memcpy(dest,mapped.pData,bytes);
        gpu.ctx->Unmap(staging.Get(),0);
        check(gpu.dev->GetDeviceRemovedReason(),"ResidentTerrain device lost");
    }
    void submit_post(bool river,int n,std::span<const U> in) override {
        if (post_count || n<=0) throw std::logic_error("invalid post submission");
        post_count=n;
        auto& c=gpu.ctx;
        D3D11_BOX box{0,0,0,UINT(in.size_bytes()),1,1};
        c->UpdateSubresource(post_input.Get(),0,&box,in.data(),0,0);
        ID3D11ShaderResourceView* src[]{post_srv.Get(),neighbors_srv.Get(),rules_srv.Get()};
        c->CSSetShaderResources(4,3,src);
        c->CSSetConstantBuffers(1,1,post_config.GetAddressOf());
        UINT zero[4]{};
        c->ClearUnorderedAccessViewUint(views[6].Get(),zero);
        ID3D11UnorderedAccessView* dst[]{views[6].Get(),views[7].Get()};
        c->CSSetUnorderedAccessViews(6,2,dst,nullptr);
        // u0 is terrain scratch. Dispatch order guarantees that the next
        // terrain batch has finished using it. Its retry state lives in u1/u2.
        c->CSSetUnorderedAccessViews(0,1,views[0].GetAddressOf(),nullptr);
        c->CSSetUnorderedAccessViews(4,1,retained_view.GetAddressOf(),nullptr);
        if (live_view) c->CSSetUnorderedAccessViews(5,1,live_view.GetAddressOf(),nullptr);
        c->CSSetShader(river ? river_stage.Get() : wonder_stage.Get(),nullptr,0);
        c->Dispatch(n,1,1);
        if (live_view) {
            // All four dispatches share the same device-only records. The
            // first host synchronization occurs after final placement.
            for (auto shader:{feature_stage.Get(),wonder_stage.Get(),placement_stage.Get()}) {
                c->CSSetShader(shader,nullptr,0);
                c->Dispatch(n,1,1);
            }
        }
        copy(post_headers,post_meta,(1+3*post_count)*4);
        c->Flush();
    }
    void collect_post(PostResults& out) override {
        int n=int(post_count);
        if (!n) throw std::logic_error("no pending GPU post batch");
        post_count=0;
        out.meta.resize(1+3*n);
        read(post_headers,out.meta.data(),out.meta.size()*4);
        if (out.meta[0]>post_limit) throw std::runtime_error("GPU post-stage overflow");
        for (int i=0;i<n;++i) {
            UINT start=out.meta[1+3*i],len=out.meta[2+3*i];
            if (out.rejected(i)) continue;
            if (start>out.meta[0] || len>out.meta[0]-start)
                throw std::runtime_error("invalid GPU post-stage record "+std::to_string(i));
        }
        out.data.resize(out.meta[0]);
        if (!out.data.empty()) {
            copy(post_rows,post_output,UINT(out.data.size()*4));
            read(post_rows,out.data.data(),out.data.size()*4);
        }
    }
    void collect(TerrainResults& result) override {
        result.meta.resize(2+3*count);
        result.metadata_bytes=result.post_header_bytes=0;
        for (;;) {
            read(meta_read,result.meta.data(),result.meta.size()*4);
            if (timing) timing->collect();
            result.metadata_bytes+=result.meta.size()*4;
            if (index_stage) result.post_header_bytes+=(1+3*count)*4;
            bool pending=false;
            for (UINT i=0;i<count;++i) pending|=result.meta[2+3*i]==0xfffffffeu;
            if (!pending) break;
            if (!landmass || attempts>=1024) throw std::runtime_error("landmass rejection limit exceeded");
            dispatch();
        }
        UINT survivors=result.meta[1];
        if (survivors>count) throw std::runtime_error("invalid survivor count");
        std::vector<bool> used(survivors);
        for (UINT i=0;i<count;++i) {
            UINT id=result.meta[2+i*3];
            if (!id) continue;
            if (id>survivors || used[id-1] || !result.meta[3+i*3] || !result.meta[4+i*3])
                throw std::runtime_error("invalid GPU terrain record at index "+std::to_string(i));
            used[id-1]=true;
        }
        if (std::find(used.begin(),used.end(),false)!=used.end()) throw std::runtime_error("missing GPU terrain");
        if (index_stage) {
            post_count=survivors;
            if (survivors) collect_post(result.post);
            else result.post={};
            return;
        }
        result.data.resize(tiles*survivors);
        if (survivors) {
            if (!precopy) copy(data_read,payload,tiles*survivors);
            read(data_read,result.data.data(),result.data.size());
        }
        if (retained) {
            payload.Swap(retained);
            views[4].Swap(retained_view);
        }
    }
};
} // namespace
std::unique_ptr<TerrainDevice> create_terrain(int capacity,const Search& q,bool filter) {
    return std::make_unique<ResidentTerrain>(capacity,q,filter);
}
#endif
} // namespace civseed::detail
