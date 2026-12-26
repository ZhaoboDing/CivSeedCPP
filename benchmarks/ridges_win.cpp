// DirectCompute experiment for the two XP2 Lakes ridge fields only.
// No changes to the shipping CLI or generator. All arithmetic is integral.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include "civseed/lakes.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <fstream>
#include <iostream>
#include <latch>
#include <stdexcept>
#include <thread>

namespace {
using namespace civseed;
using Microsoft::WRL::ComPtr;
using Clock = std::chrono::steady_clock;
using U = std::uint32_t;
constexpr int width=128, height=64, pixels=width*height, plates=13;
struct Jump { U mul, add; };
struct Plate { int x,y,bias,meta; };
struct Packet { U state; Plate plate[plates]; unsigned char field[pixels]; };
static_assert(sizeof(Packet)==2101*4 && sizeof(Jump)==8);
struct Result {
    unsigned char field[(width+1)*(height+1)];
    std::array<int,256> levels;
};

// A pair (a,b) represents s -> a*s+b modulo 2^32. One jump per pixel
// position is shared between all fields and seeds.
auto make_jumps() {
    std::array<Jump,pixels+1> table{};
    U a=1,b=0;
    for (auto& j: table) {
        j={a,b};
        for (int k=0;k<plates;++k) {
            a*=1103515245u;
            b=1103515245u*b+12345u;
        }
    }
    return table;
}
const auto jumps=make_jumps();

U prepare(Packet& out, U state, const Fractal& f) {
    Random rng(state);
    auto draw=[&](int limit){ return rng.get(limit,""); };
    for (int i=0;i<plates;++i) {
        int y=draw(height), x=draw(width)-y/2;
        int bias=draw(7)>=3 ? draw(7)-3 : 0;
        int dir=draw(6);
        int strength=draw(8)>=4 ? draw(8)-4 : 0;
        for (int attempt=0;;++attempt) {
            if (attempt==10000) throw std::runtime_error("plate retries");
            bool valid=true;
            for (int k=0;k<i;++k) {
                int dx=x-out.plate[k].x, dy=y-out.plate[k].y;
                if (std::max({std::abs(dx),std::abs(dy),std::abs(dx+dy)})<=6) {
                    valid=false;
                    break;
                }
            }
            if (valid) break;
            x=draw(width);
            y=draw(height);
        }
        out.plate[i]={x,y,bias,dir+8*strength};
    }
    out.state=rng.state();
    for (int x=0;x<width;++x)
        std::memcpy(out.field+x*height,f.grid().data()+x*(height+1),height);
    return out.state*jumps.back().mul+jumps.back().add;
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
    explicit Device(const char* path) {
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
        std::wcerr<<L"Adapter: "<<desc.Description<<L"\n";
        D3D_FEATURE_LEVEL level=D3D_FEATURE_LEVEL_11_0;
        check(D3D11CreateDevice(adapter.Get(),D3D_DRIVER_TYPE_UNKNOWN,nullptr,0,&level,1,
                                D3D11_SDK_VERSION,&dev,nullptr,&ctx),"device");
        std::ifstream file(path);
        std::string source((std::istreambuf_iterator<char>(file)),{});
        if (source.empty()) throw std::runtime_error("missing shader");
        ComPtr<ID3DBlob> code, errors;
        HRESULT hr=D3DCompile(source.data(),source.size(),path,nullptr,nullptr,"main","cs_5_0",
                              D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&errors);
        if (errors) std::cerr<<static_cast<const char*>(errors->GetBufferPointer());
        check(hr,"compile");
        check(dev->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&kernel),"shader");
        auto b=buffer(sizeof(jumps),D3D11_BIND_SHADER_RESOURCE,D3D11_USAGE_IMMUTABLE,jumps.data());
        offsets=view(b.Get(),DXGI_FORMAT_R32G32_UINT,pixels+1);
    }
};

struct Batch {
    Device& gpu;
    int n;
    ComPtr<ID3D11Buffer> in,out,readback;
    ComPtr<ID3D11ShaderResourceView> input;
    ComPtr<ID3D11UnorderedAccessView> output;
    std::vector<Packet> packets;
    std::vector<U> states;
    std::vector<Result> results;
    Batch(Device& gpu,int n):gpu(gpu),n(n),packets(2*n),states(n),results(2*n) {
        UINT bytes=2*n*pixels;
        in=gpu.buffer(2*n*sizeof(Packet),D3D11_BIND_SHADER_RESOURCE,D3D11_USAGE_DEFAULT);
        out=gpu.buffer(bytes,D3D11_BIND_UNORDERED_ACCESS,D3D11_USAGE_DEFAULT);
        readback=gpu.buffer(bytes,0,D3D11_USAGE_STAGING);
        input=gpu.view(in.Get(),DXGI_FORMAT_R32_UINT,2*n*sizeof(Packet)/4);
        D3D11_UNORDERED_ACCESS_VIEW_DESC d{};
        d.Format=DXGI_FORMAT_R32_UINT;
        d.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
        d.Buffer.NumElements=bytes/4;
        check(gpu.dev->CreateUnorderedAccessView(out.Get(),&d,&output),"UAV");
    }
    std::array<double,3> run(const std::vector<LakesPrefix>& original) {
        auto start=Clock::now();
        for (int i=0;i<n;++i) {
            U s=original[i].rng().map.state();
            for (int layer=0;layer<2;++layer)
                s=prepare(packets[2*i+layer],s,original[i].fields()[3+layer]);
            states[i]=s;
        }
        auto ready=Clock::now();
        auto& ctx=gpu.ctx;
        ctx->UpdateSubresource(in.Get(),0,nullptr,packets.data(),0,0);
        ctx->CSSetShader(gpu.kernel.Get(),nullptr,0);
        ID3D11ShaderResourceView* views[]{input.Get(),gpu.offsets.Get()};
        ctx->CSSetShaderResources(0,2,views);
        ctx->CSSetUnorderedAccessViews(0,1,output.GetAddressOf(),nullptr);
        ctx->Dispatch(width,2*n,1);
        ctx->CopyResource(readback.Get(),out.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        check(ctx->Map(readback.Get(),0,D3D11_MAP_READ,0,&mapped),"readback");
        auto received=Clock::now();
        auto raw=static_cast<const unsigned char*>(mapped.pData);
        for (int k=0;k<2*n;++k) {
            Result& r=results[k];
            auto src=original[k/2].fields()[3+k%2].grid();
            std::memcpy(r.field,src.data(),src.size());
            r.levels.fill(0);
            for (int x=0;x<width;++x) {
                auto row=r.field+x*(height+1);
                std::memcpy(row,raw+k*pixels+x*height,height);
                for (int y=0;y<height;++y) ++r.levels[row[y]];
            }
            int sum=0;
            for (int& level:r.levels) {
                sum+=level;
                level=sum*100/pixels;
            }
        }
        ctx->Unmap(readback.Get(),0);
        auto us=[](auto t){return std::chrono::duration<double,std::micro>(t).count();};
        return {us(ready-start),us(received-ready),us(Clock::now()-received)};
    }
    void verify(const std::vector<LakesPrefix>& cpu) const {
        for (int i=0;i<n;++i) {
            if (states[i]!=cpu[i].rng().map.state()) throw std::runtime_error("stream mismatch");
            for (int j=0;j<2;++j) {
                auto& f=cpu[i].fields()[3+j];
                auto& r=results[2*i+j];
                if (std::memcmp(f.grid().data(),r.field,sizeof(r.field)))
                    throw std::runtime_error("field mismatch at seed "+std::to_string(100000+i));
                for (int pct=1;pct<100;++pct) {
                    int k=int(std::upper_bound(r.levels.begin(),r.levels.end(),pct)-r.levels.begin());
                    if (std::min(254,k)!=f.height_from_percent(pct)) throw std::runtime_error("level mismatch");
                }
            }
        }
    }
};

double cpu_time(std::vector<LakesPrefix>& fields, int threads) {
    // Exclude thread creation and input copies from the CPU baseline.
    threads=std::min(threads,int(fields.size()));
    std::latch ready(threads),go(1),done(threads);
    std::vector<std::thread> pool;
    for (int k=0;k<threads;++k) pool.emplace_back([&,k] {
        ready.count_down();
        go.wait();
        for (int i=k;i<int(fields.size());i+=threads) fields[i].finish();
        done.count_down();
    });
    ready.wait();
    auto t=Clock::now();
    go.count_down();
    done.wait();
    double us=std::chrono::duration<double,std::micro>(Clock::now()-t).count();
    for (auto& worker:pool) worker.join();
    return us;
}
} // namespace

int main(int argc,char** argv) try {
    if (argc!=2) throw std::invalid_argument("expected path to ridges.hlsl");
    Device gpu(argv[1]);
    std::cout<<"batch,round,prepare_us,dispatch_and_sync_us,restore_us,gpu_total_us,cpu16_us\n";
    for (int n:{1,8,32,64,128,256,512}) {
        std::vector<LakesPrefix> inputs;
        inputs.reserve(n);
        for (int i=0;i<n;++i) {
            auto& prefix=inputs.emplace_back(100000+i);
            for (int f=0;f<5;++f) prefix.advance();
            if (prefix.fields()[3].nx()!=width || prefix.fields()[3].ny()!=height)
                throw std::runtime_error("unsupported field dimensions");
        }
        Batch batch(gpu,n);
        for (int trial=-2;trial<11;++trial) {
            auto reference=inputs;
            auto cpu=cpu_time(reference,16);
            auto time=batch.run(inputs);
            batch.verify(reference);
            if (trial>=0)
                std::cout<<n<<','<<trial<<','<<time[0]<<','<<time[1]<<','<<time[2]<<','
                         <<time[0]+time[1]+time[2]<<','<<cpu<<'\n';
        }
    }
    return 0;
} catch (const std::exception& error) {
    std::cerr<<error.what()<<'\n';
    return 1;
}
