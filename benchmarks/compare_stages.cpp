// Link once against each build. Compare the raw streams with compare_stages.py.
#include "civseed/world.hpp"
#include <cstdio>
#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#endif
using namespace civseed;
int main() {
#ifdef _WIN32
    _setmode(_fileno(stdout),_O_BINARY);
#endif
    auto write=[](auto v){std::fwrite(&v,sizeof(v),1,stdout);};
    auto grid=[](const Grid& v){std::fwrite(v.data(),sizeof(int),v.size(),stdout);};
    for (const auto& info:scripts) for (auto size:sizes) {
        MapOptions options;
        options.script=parse_script(info.name);
        if (options.script==Script::mirror && size.name!="tiny") continue;
        options.size=parse_size(size.name);
        options.start=1;
        options.world_age=options.temperature=options.sea_level=options.rainfall=options.resources=4;
        for (int n=0;n<20;++n) {
            unsigned seed=100003+n;
            options.apocalypse=n%2;
            auto w=World::generate(seed,42,PlayerSetup{},"continents",nullptr,ResourceSet::secret_societies,options);
            for (int stage=2;stage<=3;++stage) {
                if (stage==3) w.advance();
                write(int(options.script));write(int(options.size));write(seed);write(stage);write(w.N);
                write(w.rng.map.state());write(w.rng.map.calls());
                grid(w.continent);grid(w.area);grid(w.water_size);grid(w.terrain);grid(w.feature);
            }
        }
    }
}
