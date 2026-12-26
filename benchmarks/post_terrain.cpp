// Measure CPU worker wall time between callbacks on the terrain backend.
// Timings include only survivors of earlier stages, not device initialization.
#include "civseed/scan.hpp"
#include <atomic>
#include <chrono>
#include <iostream>
using namespace civseed;
int main(int argc,char** argv) {
    std::cout<<"map,size,stage,inputs,calls,worker_ns,us_per_input,percent\n";
    for (auto script:{Script::lakes,Script::continents,Script::pangaea,Script::archipelago,Script::inlandsea}) {
        Search q;
        q.backend=Backend::terrain;
        q.first=100000;
        q.count=argc>1 ? std::stoi(argv[1]) : 1024;
        q.threads=16;
        q.options.script=script;
        q.options.size=MapSize::standard;
        q.resource_set=ResourceSet::secret_societies;
        using Clock=std::chrono::steady_clock;
        constexpr auto count=std::size(World::stages);
        std::atomic<long long> ns[count]{},calls[count]{};
        for (unsigned k=1;k<count-1;++k)
            q.filters.push_back({std::string(World::stages[k]),[&,k](const World&){
                static thread_local Clock::time_point previous;
                auto now=Clock::now();
                if (k>1) {
                    ns[k]+=std::chrono::duration_cast<std::chrono::nanoseconds>(now-previous).count();
                    ++calls[k];
                }
                previous=Clock::now();
                return true;
            }});
        auto stats=scan_seeds(q,[](const Hit&){});
        if (stats.terrain_maps!=q.count) return 1;
        long long total=0;
        for (auto& n:ns) total+=n.load();
        for (unsigned k=2;k<count-1;++k)
            std::cout<<script_info(script).name<<",standard,"<<World::stages[k]<<','<<q.count<<','
                     <<calls[k]<<','<<ns[k]<<','<<ns[k]/1000./q.count<<','<<100.*ns[k]/total<<'\n';
    }
}
