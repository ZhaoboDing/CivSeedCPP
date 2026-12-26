// Native Windows build helper. Keep the expensive shader compilation out
// of every seed search and embed DXBC so no sidecar files are required.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

int main(int argc,char** argv) {
    if (argc<3) return 2;
    std::ifstream shader(argv[1]);
    std::string src((std::istreambuf_iterator<char>(shader)),{});
    std::ofstream header(argv[2]);
    if (src.empty() || !header) return 2;
    std::vector<const char*> entries(argv+3,argv+argc);
    if (entries.empty()) entries={"landmass","seedPlots","layerFields","applyLayer","localFields","localRelief","initial","histogram","overlay","plates","reliefFields","ridges",
                    "classify","climateFields","terrain"};
    for (auto name:entries) {
        Microsoft::WRL::ComPtr<ID3DBlob> code,errors;
        HRESULT hr=D3DCompile(src.data(),src.size(),argv[1],nullptr,nullptr,name,
                              "cs_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&errors);
        if (FAILED(hr)) {
            if (errors) std::cerr<<static_cast<const char*>(errors->GetBufferPointer());
            return 1;
        }
        header<<"inline constexpr unsigned char "<<name<<"[]={";
        auto data=static_cast<const unsigned char*>(code->GetBufferPointer());
        for (std::size_t i=0;i<code->GetBufferSize();++i) {
            if (i%32==0) header<<'\n';
            header<<unsigned(data[i])<<',';
        }
        header<<"};\n";
    }
    header.close();
    return header ? 0 : 1;
}
