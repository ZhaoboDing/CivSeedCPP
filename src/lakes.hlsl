// XP2 terrain, one seed per group except where a field or column is a group.
// All arithmetic is integer. Tables for jump-ahead and latitude are read-only.
Buffer<uint> seeds : register(t0);
Buffer<uint2> jumps : register(t1);
Buffer<uint> climate : register(t2);
Buffer<uint> minima : register(t3); // 17 terrain IDs, then hills and mountains
RWBuffer<uint> todo : register(u5); // count, followed by two alternating retry lists
RWBuffer<uint> field : register(u0);
RWBuffer<uint> aux : register(u1);
RWBuffer<uint> plots : register(u2);
RWBuffer<uint> meta : register(u3);
RWBuffer<uint> packed : register(u4);

cbuffer Config : register(b0) { uint phaseID,scriptID,wraps,layerID; };
// Script values follow profile.hpp. Shuffle resolves to a different kind per seed.
static const uint LAKES=0, CONTINENTS=1, PANGAEA=2, CI=3, SEVEN=4, HIGHLANDS=5,
    ARCH=6, INLAND=7, FRACTAL=8, PLATES=9, PRIMORDIAL=10, SMALL=11, SPLINTER=12,
    TERRA=13, TILTED=14, WETLANDS=15, SHUFFLE=16, MIRROR=17;
uint kindOf(uint m) {return seeds[16*m+6];}
bool earlyRelief(uint kind) {return kind==PRIMORDIAL || kind==SPLINTER;}
uint fullDraws() {return wraps ? 8320 : 8385;}
uint survivor(uint index) { return aux[index*352+351]; }
groupshared uint cells[7000];
groupshared uint tmp[512];
groupshared uint bits[224];
groupshared uint blocks[16];
groupshared uint calls, sx, sy, total;
uint jump(uint s,uint n) {
    uint2 j=jumps[n];
    return s*j.x+j.y;
}
uint randAt(uint s,uint n,uint bound) { return ((jump(s,n)>>16)*bound)>>16; }
uint get(inout uint s,uint bound) {
    s=1103515245u*s+12345u;
    return ((s>>16)*bound)>>16;
}
uint pos(uint m,uint f) { return (m*5+f)*8500; }
uint md(uint m) {return 2+3*m;}
uint idx(uint x,uint y,uint h) {return x*(h+1)+y;}

// Shared lattice builder for wrap, closed and polar fields. Fixed iteration
// count keeps group barriers uniform on mixed-grain Shuffle batches.
void lattice(uint m,uint f,uint tid,uint state,uint h,uint grain,bool wrapX,bool polar) {
    uint start=h>>grain,w=h*2,base=pos(m,f),edge=wrapX ? 0 : 1;
    [unroll] for (uint step=32;step>0;step/=2) {
        uint rows=h/step+1, oldRows=h/(2*step)+1;
        if (polar && step<start) {
            if (tid<=w) {field[base+tid*(h+1)]=0;field[base+tid*(h+1)+h]=0;}
            if (tid>0 && tid<h) {field[base+tid]=0;field[base+w*(h+1)+tid]=0;}
        }
        DeviceMemoryBarrierWithGroupSync();
        if (step<=start) {
            uint prior=(w/(step*2)+edge)*oldRows;
            for (uint j=tid;j<(w/step+edge)*rows;j+=256) {
                uint a=j/rows,b=j%rows,x=a*step,y=b*step;
                if (step==start) {
                    field[base+idx(x,y,h)]=jump(state,j+1)>>24;
                } else if ((a|b)&1) {
                    uint dx=(a&1)*step,dy=(b&1)*step;
                    uint l=base+idx(x-dx,y,h),r=base+idx(wrapX ? (x+dx)%w : x+dx,y,h);
                    int avg=(field[l-dy]+field[l+dy]+field[r-dy]+field[r+dy])/4;
                    uint rank=prior+j-((a+1)/2)*oldRows-((a&1) ? 0 : (b+1)/2);
                    uint amplitude=256*step/start;
                    int noise=int(randAt(state,rank+1,amplitude))-int(amplitude/2);
                    field[base+idx(x,y,h)]=uint(clamp(avg+noise,0,255));
                }
            }
        }
        DeviceMemoryBarrierWithGroupSync();
    }
}
[numthreads(256,1,1)]
void initial(uint3 g:SV_GroupID,uint t:SV_GroupIndex) {
    uint m=g.y,f=g.x;
    lattice(m,f,t,jump(seeds[m*16],f ? 2112+8320*(f-1) : 0),
            f==0 ? 32 : 64,3+f,true,false);
}
[numthreads(256,1,1)]
void reliefFields(uint3 g:SV_GroupID,uint t:SV_GroupIndex) {
    uint m=survivor(g.x),state=aux[m*352+330];
    if (scriptID==LAKES) state=jump(seeds[m*16],2112+2*8320);
    lattice(m,g.y+3,t,jump(state,g.y*fullDraws()),64,3,wraps!=0,false);
}
[numthreads(256,1,1)]
void climateFields(uint3 g:SV_GroupID,uint t:SV_GroupIndex) {
    uint m=survivor(g.x);
    lattice(m,g.y,t,jump(aux[m*352+334],fullDraws()*g.y),64,3,wraps!=0,false);
}
// phase 6 uses slots 3,4 for local relief and slot 0 for the Highlands lakes.
[numthreads(256,1,1)]
void localFields(uint3 g:SV_GroupID,uint t:SV_GroupIndex) {
    uint m=survivor(g.x),f=g.y;
    bool high=scriptID==HIGHLANDS;
    uint stream=high ? (f==0 ? 2 : f==1 ? 0 : 1) : f;
    lattice(m,f==2 ? 0 : 3+f,t,jump(aux[m*352+330],2145*stream),32,
            high && f!=2 ? 5 : 3,false,false);
}
uint layerGrain(uint k) {
    if (k==ARCH) return layerID+3;
    if (k==PLATES) return layerID ? 4 : 3;
    if (k==SEVEN || k==SMALL) return layerID+4;
    if (k==WETLANDS) return 4;
    if (k==PRIMORDIAL) return layerID<2 ? 3 : layerID+2;
    return 3+layerID%3;
}
uint layerHeight(uint k) {
    return layerGrain(k)==3 && k!=PLATES && k!=INLAND ? 32 : 64;
}
[numthreads(256,1,1)]
void layerFields(uint3 g:SV_GroupID,uint t:SV_GroupIndex) {
    uint m=survivor(g.x),k=kindOf(m);
    lattice(m,0,t,aux[m*352+330],layerHeight(k),k==INLAND ? seeds[16*m+14] : layerGrain(k),
            wraps!=0,k==INLAND);
}
[numthreads(256,1,1)]
void histogram(uint3 g:SV_GroupID,uint t:SV_GroupIndex) {
    uint m=phaseID==0 ? g.y : survivor(g.x);
    uint f=phaseID==0 ? g.x : phaseID==6 ? (g.y==2 ? 0 : g.y+3) : phaseID==1 ? g.y+3 : g.y;
    uint h=phaseID==7 ? layerHeight(kindOf(m)) : (phaseID==6 || (phaseID==0 && f==0)) ? 32 : 64;
    tmp[t]=0;
    GroupMemoryBarrierWithGroupSync();
    for (uint j=t;j<2*h*h;j+=256) {
        uint v=field[pos(m,f)+j+j/h];
        InterlockedAdd(tmp[v],1);
    }
    GroupMemoryBarrierWithGroupSync();
    for (uint d=1;d<256;d*=2) {
        uint val=t>=d ? tmp[t-d] : 0;
        GroupMemoryBarrierWithGroupSync();
        tmp[t]+=val;
        GroupMemoryBarrierWithGroupSync();
    }
    if (t<100) {
        uint lo=0,hi=255;
        [unroll] for (uint k=0;k<8;++k) {
            uint mid=(lo+hi)/2;
            if (tmp[mid]*100 >= (t+1)*2*h*h) hi=mid;
            else lo=mid+1;
        }
        // The CPU clamps even a percentile whose first matching bucket is 255.
        field[pos(m,f)+8400+t]=min(lo,254u);
    }
}
uint pct(uint m,uint f,uint p) {
    return p>=100 ? 255 : field[pos(m,f)+8400+p];
}
// The extra X border is refreshed before (not after) the last refinement.
// Only even Y values have been written at that point.
uint at(uint base,uint x,uint y,uint h) {
    if (x==2*h && wraps && phaseID!=6) return (y&1) ? 0 : field[base+y];
    return field[base+idx(x,y,h)];
}
uint heightAt(uint m,uint f,uint h,uint i,uint wMap,uint hMap) {
    uint u=(i%wMap)*(2000*h/wMap), v=(i/wMap)*(1000*h/hMap);
    uint x=u/1000,y=v/1000,b=pos(m,f);
    u%=1000;
    v%=1000;
    uint a=at(b,x,y,h)*(1000-u)+at(b,x+1,y,h)*u;
    uint c=at(b,x,y+1,h)*(1000-u)+at(b,x+1,y+1,h)*u;
    return (a*(1000-v)+c*v)/1000000;
}
int neighbor(uint i,uint d,uint W,uint H) {
    int x=i%W,y=i/W;
    int dx=(d==1 ? 1 : d==4 ? -1 : (y&1)-(d==3 || d==5 ? 1 : 0));
    int dy=(d==0 || d==5) ? 1 : (d==2 || d==3 ? -1 : 0);
    int yy=y+dy;
    if (yy<0 || yy>=int(H) || (!wraps && (x+dx<0 || x+dx>=int(W)))) return -1;
    return yy*int(W)+(x+dx+int(W))%int(W);
}
uint distanceTo(uint i,uint j,uint W) {
    int dy=int(i/W)-int(j/W);
    int dx=int(i%W)-int(i/W/2)-int(j%W)+int(j/W/2);
    int a=max(abs(dx),abs(dx+dy));
    if (wraps) {
        int w=int(W);
        a=min(a,min(max(abs(dx-w),abs(dx+dy-w)),max(abs(dx+w),abs(dx+dy+w))));
    }
    return uint(max(abs(dy),a));
}
bool adjacent(uint i,uint W,uint H,uint value) {
    [unroll] for (uint d=0;d<6;++d) {
        int j=neighbor(i,d,W,H);
        if (j>=0 && (cells[max(0,j)]&31)==value) return true;
    }
    return false;
}
uint sumAround(uint n,uint start,uint i,uint r) {
    uint s=0;
    for (uint j=0;j<=r*2;++j) s+=tmp[start+(n+i+j-r)%n];
    return s;
}
[numthreads(256,1,1)]
void overlay(uint3 g:SV_GroupID,uint t:SV_GroupIndex) {
    uint m=g.x, W=seeds[m*16+3], H=seeds[m*16+4], N=W*H;
    for (uint i=t;i<=N;i+=256) cells[i]=i ? 3 : 4;
    GroupMemoryBarrierWithGroupSync();
    [loop] for (uint f=0;f<3;++f) {
        if (t==0) {sx=0xffffffff;sy=0xffffffff;}
        if (t<W) {
            uint count=0;
            for (uint y=0;y<H;++y) count+=uint(cells[1+t+y*W]!=3);
            tmp[t]=count;
        }
        if (t<H) {
            uint count=0;
            for (uint x=0;x<W;++x) count+=uint(cells[1+x+t*W]!=3);
            tmp[t+128]=count;
        }
        GroupMemoryBarrierWithGroupSync();
        if (t<W) InterlockedMin(sx,256*sumAround(W,0,t,W/10)+t);
        if (t<H) InterlockedMin(sy,256*sumAround(H,128,t,H/15)+t);
        GroupMemoryBarrierWithGroupSync();
        uint dx=sx&255,dy=sy&255;
        uint threshold=pct(m,f,(f==0 ? 77 : f==1 ? 84 : 91)+seeds[16*m+2]);
        for (uint j=t;j<=N;j+=256) {
            uint sourceIndex=(dx|dy)==0 ? j : ((j/W+dy)%H)*W+(j%W+dx)%W;
            uint value=cells[sourceIndex];
            uint prev=max(j,1u)-1u;
            if (j>0 && heightAt(m,f,f==0 ? 32 : 64,prev,W,H)<threshold &&
                cells[prev]!=2 && !adjacent(prev,W,H,2)) value=2;
            plots[m*14000+j]=value;
        }
        AllMemoryBarrierWithGroupSync();
        for (uint p=t;p<=N;p+=256) cells[p]=plots[m*14000+p];
        AllMemoryBarrierWithGroupSync();
    }
    uint land=0;
    for (uint j=t;j<N;j+=256) land+=uint(cells[j]!=3);
    tmp[t]=land;
    GroupMemoryBarrierWithGroupSync();
    for (uint stride=128;stride>0;stride/=2) {
        if (t<stride) tmp[t]+=tmp[t+stride];
        GroupMemoryBarrierWithGroupSync();
    }
    // Relief only changes land classes. The ocean set is final, even at
    // index zero where the script may have left its original sentinel.
    if (t==0) {
        uint id=0;
        if (tmp[0]>=seeds[m*16+5]) {
            InterlockedAdd(meta[0],1,id);
            aux[id*352+351]=m;
            ++id;
        }
        meta[md(m)]=id;

    }
}

// Non-continental starts have no rejection loop. Their first field or island
// layer consumes the state directly after the resolved options.
[numthreads(256,1,1)]
void seedPlots(uint3 g:SV_GroupID,uint t:SV_GroupIndex) {
    uint m=g.x,N=seeds[16*m+3]*seeds[16*m+4];
    for (uint i=t;i<=N;i+=256) {
        plots[m*14000+i]=i ? 3 : 4;
        plots[m*14000+7000+i]=0;
    }
    if (!t) {
        aux[m*352+330]=seeds[16*m];
        aux[m*352+331]=0;
        aux[m*352+351]=m;
        meta[md(m)]=m+1;
        InterlockedAdd(meta[0],1);
    }
}
uint layerPercent(uint m,uint kind) {
    int mod=int(seeds[16*m+8])-16;
    if (kind==ARCH) return 75+10*layerID+mod;
    if (kind==PLATES) return (layerID==0 ? 65 : layerID==1 ? 95 : 90)+mod;
    if (kind==SEVEN) return layerID ? 151 : 85;
    if (kind==SMALL) return (layerID ? 95 : 85)+mod;
    if (kind==WETLANDS) return 87+mod;
    if (kind==PRIMORDIAL) return 68+9*layerID+mod;
    if (kind==SPLINTER) return 75+mod;
    if (kind==INLAND) return 60;
    return (layerID%3==0 ? 82 : layerID%3==1 ? 87 : 95)+mod;
}
[numthreads(256,1,1)]
void applyLayer(uint3 g:SV_GroupID,uint t:SV_GroupIndex) {
    uint m=survivor(g.x),b=m*352,p=m*14000,k=kindOf(m);
    uint W=seeds[16*m+3],H=seeds[16*m+4],N=W*H;
    bool activeLayer=scriptID!=SHUFFLE || k==PLATES;
    bool shiftOnly=phaseID==8;
    bool shift=activeLayer && k!=TERRA && k!=TILTED && k!=INLAND;
    for (uint i=t;i<=N;i+=256) cells[i]=plots[p+i];
    if (!t) {sx=0xffffffff;sy=0xffffffff;}
    GroupMemoryBarrierWithGroupSync();
    if (shift && t<W) {
        uint n=0;
        for (uint y=0;y<H;++y) n+=uint(cells[1+t+y*W]!=3);
        tmp[t]=n;
    }
    if (shift && t<H) {
        uint n=0;
        for (uint x=0;x<W;++x) n+=uint(cells[1+x+t*W]!=3);
        tmp[t+128]=n;
    }
    GroupMemoryBarrierWithGroupSync();
    if (shift && t<W) InterlockedMin(sx,256*sumAround(W,0,t,W/10)+t);
    if (shift && t<H) InterlockedMin(sy,256*sumAround(H,128,t,H/15)+t);
    GroupMemoryBarrierWithGroupSync();
    if (!activeLayer) return;
    uint dx=shift ? sx&255 : 0,dy=shift ? sy&255 : 0;
    uint grain=layerGrain(k),h=layerHeight(k),cut=pct(m,0,layerPercent(m,k));
    uint padding=W/(2*grain+4),west=k==TERRA ? layerID/3*(W/2)+padding : 0;
    uint width=k==TERRA ? W/2-2*padding : W;
    for (uint j=t;j<=N;j+=256) {
        uint v=cells[(dx|dy)==0 ? j : ((j/W+dy)%H)*W+(j%W+dx)%W];
        uint i=max(j,1u)-1,x=i%W,y=i/W;
        if (k==INLAND && j) {
            // The fixed ellipse and regional bounds come from the size LUT.
            uint index=climate[3*H*256+i];
            bool sea=(index&65536)!=0;
            if (index&65535) sea=sea || heightAt(m,0,64,(index&65535)-1,climate[3*H*256+N],climate[3*H*256+N+1])>=cut;
            v=sea ? 3 : 2;
        } else if (j && !shiftOnly && x>=west && x<west+width) {
            uint r=y*width+x-west;
            bool allow=k==PLATES || (cells[r]!=2 && !adjacent(r,W,H,2));
            if (k==TILTED && distanceTo(r,(H/2)*W+W/2,W)<=H/(grain==3 ? 10 : grain==4 ? 15 : 19)) allow=false;
            if (k==TERRA && distanceTo(y*W+x-west,0,W)<=H/10) allow=false;
            if (allow && heightAt(m,0,h,y*W+x-west,W,H)>cut)
                v=k==PLATES && layerID==2 ? 3 : 2;
        }
        plots[p+j]=v;
    }
    if (!t && !shiftOnly) {
        uint draws=(h*2+1-wraps)*(h+1);
        aux[b+330]=jump(aux[b+330],draws);
        aux[b+331]+=draws;
    }
}

uint plateCount(uint m,uint f) {
    return phaseID==6 ? (f ? 3 : 4) : seeds[m*16+9];
}
bool jittered() {return wraps && scriptID!=HIGHLANDS;}
[numthreads(1,1,1)]
void plates(uint3 g:SV_GroupID) {
    uint m=survivor(g.x),b=m*352;
    bool high=scriptID==HIGHLANDS;
    uint h=phaseID==6 ? 32 : 64;
    uint advance=phaseID==6 ? (high ? 3 : 2)*2145 : 2*fullDraws();
    uint draws=scriptID==LAKES ? 2112+4*8320 : aux[b+331]+advance;
    uint state=scriptID==LAKES ? jump(seeds[16*m],draws) : jump(aux[b+330],advance);
    if (high) aux[b+337]=pct(m,3,85);
    [loop] for (uint f=0;f<(high ? 1 : 2);++f) {
        uint platesN=plateCount(m,f);
        uint base=b+f*161;
        [loop] for (uint i=0;i<platesN;++i) {
            int y=get(state,h);
            int x=int(get(state,2*h))-y/2;
            int bias=0, strength=0;
            if (get(state,7)>=3) {bias=int(get(state,7))-3; ++draws;}
            int side=get(state,6);
            if (get(state,8)>=4) {strength=int(get(state,8))-4; ++draws;}
            draws+=5;
            [loop] for (uint retry=0;retry<10000;++retry) {
                bool valid=true;
                [loop] for (uint k=0;k<i;++k) {
                    int dx=x-asint(aux[base+1+k*4]), dy=y-asint(aux[base+2+k*4]);
                    if (max(abs(dx),max(abs(dy),abs(dx+dy)))<=6) {valid=false;break;}
                }
                if (valid) break;
                if (retry==9999) {meta[md(m)]=0xffffffff;return;}
                x=get(state,2*h);
                y=get(state,h);
                draws+=2;
            }
            aux[base+i*4+1]=asuint(x);
            aux[base+i*4+2]=asuint(y);
            aux[base+i*4+3]=asuint(bias);
            aux[base+i*4+4]=side+8*strength;
        }
        aux[base]=state;
        state=jump(state,jittered() ? platesN*2*h*h : 0);
        draws+=jittered() ? platesN*2*h*h : 0;
    }
    aux[b+332]=state;
    aux[b+333]=draws;
}
int sector(int x, int y) {
    if (x == 0 && y == 0) return -1;
    if (x > 0) {
        if (y < 0) return 3*x*x > y*y ? 1 : 3;
        return x*x > 3*y*y ? 1 : 0;
    }
    if (x*x > 3*y*y) return 4;
    return y > 0 ? 5 : 3;
}


[numthreads(64,1,1)]
void ridges(uint3 g:SV_GroupID,uint y:SV_GroupIndex) {
    uint m=survivor(g.x),f=g.y/128,base=m*352+f*161;
    g.x=g.y%128;
    uint h=phaseID==6 ? 32 : 64;
    if (g.x>=h*2 || y>=h || (scriptID==HIGHLANDS && f)) return;
    uint platesN=plateCount(m,f);
    uint state=jump(aux[base],(g.x*h+y)*platesN);
    int best=1073741824, second=best;
    [loop] for (uint k=0;k<platesN;++k) {
        uint p=base+1+k*4;
        int dx=int(g.x)-int(y/2)-asint(aux[p]),dy=int(y)-asint(aux[p+1]);
        int tag=aux[p+3],side=tag&7,strength=tag>>3;
        int d=max(abs(dx),max(abs(dy),abs(dx+dy)));
        if (jittered()) {
            d+=asint(aux[p+2])+int(get(state,3));
            if (strength) {
                int dir=sector(dx,dy);
                if (dir==side) d+=strength;
                else if (dir>=0 && (dir<3 ? dir+3 : dir-3)==side) d-=strength;
            }
            d=max(1,d);
        }
        second=min(second,max(best,d));
        best=min(best,d);
    }
    uint p=pos(m,f+3)+g.x*(h+1)+y;
    uint weight=phaseID==6 ? (f ? 1 : 2) : seeds[16*m+13];
    uint blend=phaseID==6 ? (f ? 6 : 1) : seeds[16*m+12];
    field[p]=(255u*uint(best)/uint(second)*blend+field[p]*weight)/(blend+weight);
}

// Number eligible cells in column order. Defer all mutations until every
// thread has assigned its draws so one shore change cannot affect another.
uint column(uint z,uint W,uint H) {return (z%H)*W+z/H;}
void randomChanges(uint W,uint H,uint t,uint seed,bool coast) {
    uint N=W*H, lo=t*((N+255)/256),hi=min(N,lo+((N+255)/256));
    uint n=0,z;
    for (z=lo;z<hi;++z) {
        uint i=column(z,W,H);
        bool use=coast ? (cells[i]==16 && adjacent(i,W,H,15)) :
                         (cells[i+1]==0 && adjacent(i,W,H,3));
        if (use) ++n;
    }
    tmp[t]=n;
    GroupMemoryBarrierWithGroupSync();
    if (t==0) {
        uint sum=calls;
        [loop] for (uint a=0;a<256;++a) {
            uint old=tmp[a];tmp[a]=sum;sum+=old;
        }
        calls=sum;
    }
    GroupMemoryBarrierWithGroupSync();
    uint offset=tmp[t];
    // Stage all decisions before changing the underlying grid.
    uint decisions=0;
    for (z=lo;z<hi;++z) {
        uint i=column(z,W,H);
        bool use=coast ? (cells[i]==16 && adjacent(i,W,H,15)) :
                         (cells[i+1]==0 && adjacent(i,W,H,3));
        if (use) {
            ++offset;
            if (randAt(seed,offset,coast && scriptID!=TERRA ? 4 : 10)<(coast ? 1 : 9)) decisions|=1u<<(z-lo);
        }
    }
    GroupMemoryBarrierWithGroupSync();
    for (z=lo;z<hi;++z)
        if (decisions & (1u<<(z-lo))) cells[column(z,W,H)+(coast ? 0 : 1)]=coast ? 15 : 1;
    GroupMemoryBarrierWithGroupSync();
}

// The CPU shuffles by removing a random rank from an ordered list. A two-level
// bit set preserves that order and avoids shifting thousands of elements.
uint takeRank(uint rank) {
    uint block=0;
    [loop] while (block<13 && rank>=blocks[block]) {rank-=blocks[block];++block;}
    --blocks[block];
    uint word=block*16;
    [loop] while (word<223 && rank>=countbits(bits[word])) {rank-=countbits(bits[word]);++word;}
    uint v=bits[word];
    [loop] for (uint j=0;j<rank;++j) v&=v-1;
    uint b=firstbitlow(v);
    bits[word]&=~(1u<<b);
    return word*32+b;
}
// The script truncates the two ends of each percentile interval
// independently, including the quarter-age variants.
uint reliefPlot(uint m,uint v,uint i,uint W,uint H,bool localPass) {
    uint age=seeds[16*m+7],extra=localPass ? 0 : seeds[16*m+10];
    uint h=localPass ? 32 : 64;
    uint a=heightAt(m,3,h,i,W,H),b=heightAt(m,4,h,i,W,H);
    if (v==3) {
        if (localPass || kindOf(m)==FRACTAL) {
            if (b==255) return 0;
            if (b==pct(m,4,99)) return 1;
            if (b==pct(m,4,97) || b==pct(m,4,95)) return 2;
        }
        return v;
    }
    uint shoulder=91-(age+1)/2-extra;
    if (b>=pct(m,4,97-(age+3)/4-extra) && a<pct(m,3,shoulder)) return 0;
    if (b>=pct(m,4,shoulder) || (a>=pct(m,3,(112-age)/4) && a<=pct(m,3,(112+age)/4)) ||
        (a>=pct(m,3,(288-age)/4) && a<=pct(m,3,(288+age)/4))) return 1;
    return 2;
}
[numthreads(256,1,1)]
void localRelief(uint3 g:SV_GroupID,uint t:SV_GroupIndex) {
    uint m=survivor(g.x),b=m*352,p=m*14000;
    uint W=seeds[16*m+3],H=seeds[16*m+4],N=W*H;
    bool high=scriptID==HIGHLANDS;
    for (uint i=t;i<N;i+=256) {
        uint v;
        if (high) {
            uint a=heightAt(m,3,32,i,W,H),r=heightAt(m,4,32,i,W,H);
            v=heightAt(m,0,32,i,W,H)>=pct(m,0,85) ? 3 :
                r>=pct(m,4,75) && a<aux[b+337] ? 0 : r>=pct(m,4,43) ? 1 : 2;
        } else v=reliefPlot(m,plots[p+i+1],i,W,H,true);
        plots[p+i+1]=v;
        if (!high) plots[p+7000+i+1]=uint(v!=3);
    }
    if (!t) {
        if (high) {
            aux[b+334]=aux[b+332];
            meta[md(m)+1]=aux[b+333];
        } else {
            plots[p+7000]=0;
            aux[b+330]=aux[b+332];aux[b+331]=aux[b+333];
        }
    }
}
[numthreads(256,1,1)]
void classify(uint3 g:SV_GroupID,uint t:SV_GroupIndex) {
    uint m=survivor(g.x), W=seeds[16*m+3],H=seeds[16*m+4],N=W*H;
    uint ratio=seeds[16*m+11],kind=kindOf(m);
    if (!t) {cells[0]=plots[m*14000];calls=0;total=0;sx=0;}
    if (t<224) bits[t]=0;
    if (t<16) blocks[t]=0;
    for (uint i=t;i<N;i+=256) {
        cells[i+1]=reliefPlot(m,plots[m*14000+i+1],i,W,H,false);
    }
    GroupMemoryBarrierWithGroupSync();
    uint s=aux[m*352+332];
    randomChanges(W,H,t,s,false);
    uint peaks=0,n=0;
    for (uint z=t;z<N;z+=256) {
        uint v=cells[column(z,W,H)];
        if (v==0) ++peaks;
        else if (v!=3) {
            InterlockedOr(bits[z/32],1u<<(z%32));
            ++n;
        }
    }
    InterlockedAdd(total,n);
    InterlockedAdd(sx,peaks);
    GroupMemoryBarrierWithGroupSync();
    if (t<14) {
        uint count=0;
        [unroll] for (uint j=0;j<16;++j) count+=countbits(bits[t*16+j]);
        blocks[t]=count;
    }
    GroupMemoryBarrierWithGroupSync();
    if (!t) {
        int quota=max(0,int((total+sx)/max(ratio,1u))-int(sx));
        uint state=jump(s,calls);
        [loop] for (uint left=ratio ? total : 0;left>0;--left) {
            uint r=get(state,left);
            uint i=column(takeRank(r),W,H);
            if (i<W || i>=N-W || (!wraps && (i%W==0 || i%W==W-1)) || adjacent(i,W,H,3) || adjacent(i,W,H,0)) continue;
            cells[i]=0;
            if (--quota<0) break;
        }
        calls+=ratio ? total : (kind==PANGAEA || kind==MIRROR ? 1 : 0);
        if (scriptID==SHUFFLE) {
            ++calls;
            aux[m*352+336]=1+randAt(s,calls,3);
        }
        aux[m*352+334]=jump(s,calls);

        meta[md(m)+1]=aux[m*352+333]+calls;
    }
    GroupMemoryBarrierWithGroupSync();
    for (uint j=t;j<N;j+=256) plots[m*14000+j]=cells[j];
}
[numthreads(256,1,1)]
void terrain(uint3 g:SV_GroupID,uint t:SV_GroupIndex) {
    uint m=survivor(g.x),W=seeds[16*m+3],H=seeds[16*m+4],N=W*H;
    uint kind=seeds[16*m+6];
    if (!t) calls=0;
    uint temp=scriptID==SHUFFLE ? aux[m*352+336] : seeds[m*16+1],i;
    uint fields=kind==TILTED ? 2 : 3;
    uint climState=jump(aux[m*352+334],fields*fullDraws());
    for (i=t;i<N;i+=256) cells[i]=plots[m*14000+i];
    GroupMemoryBarrierWithGroupSync();
    for (i=t;i<N;i+=256) {
        uint p=cells[i],v=0;
        if (p==3) {
            v=16;
            [unroll] for (uint d=0;d<6;++d) {
                int j=neighbor(i,d,W,H);
                if (j>=0 && cells[max(0,j)]!=3) v=15;
            }
        } else {
            uint flags;
            if (kind==TILTED) {
                int radial=abs(int(distanceTo(i,H/2*W+W/2,W))+int(randAt(climState,i%W*H+i/W+1,3))-2-int(H/2));
                uint a=uint(radial)*180;
                flags=(a>=65*H ? 1 : 0) | (a>=50*H ? 2 : 0) |
                    (a>=10*H && a<40*H ? 4 : 0) | (a>=9*H ? 8 : 0);
            } else {
                uint variation=heightAt(m,2,64,i,W,H);
                flags=climate[((temp-1)*H+i/W)*256+variation];
            }
            if (flags&1) v=12;
            else if (flags&2) v=9;
            else if ((flags&4) && heightAt(m,0,64,i,W,H)>=pct(m,0,kind==TILTED ? 75 : 43+16*temp)) v=6;
            else if ((flags&8) && heightAt(m,1,64,i,W,H)>=pct(m,1,(temp==2 || kind==TILTED ? 50 : 44)-(kind==PRIMORDIAL ? 6 : 0))) v=3;
            if ((kind==PANGAEA || kind==MIRROR || kind==TERRA) && p==0 && adjacent(i,W,H,3)) v+=1;
            else v+=p==0 ? 2 : p==1 ? 1 : 0;
        }
        uint tag=p==4 ? 0 : p+1;
        if (kind) {
            tag=plots[m*14000+7000+i]; // pre-shift land and previous large water
            if (kind==MIRROR) tag=(tag&1)|(p<<1);
            else if (p==4 || (p==0 && v%3==1)) tag|=4;
        }
        plots[m*14000+i]=v | (tag<<8);
    }
    AllMemoryBarrierWithGroupSync();
    for (i=t;i<N;i+=256) cells[i]=plots[m*14000+i]&31;
    GroupMemoryBarrierWithGroupSync();
    uint radialDraws=kind==TILTED ? N : 0;
    uint seed=jump(climState,radialDraws);
    [loop] for (uint iteration=0;iteration<3;++iteration) randomChanges(W,H,t,seed,true);
    uint baseCalls=fields*fullDraws()+radialDraws+calls;
    if (scriptID==MIRROR) {
        if (t<4) tmp[t]=0;
        GroupMemoryBarrierWithGroupSync();
        for (i=t;i<N;i+=256) if (cells[i]<15)
            InterlockedAdd(tmp[uint(i%W>=W/2)+2*uint(i/W>=H/2)],1);
        GroupMemoryBarrierWithGroupSync();
        // Four-element table_sort including its equal-key partition swaps.
        if (!t) {
            uint a=0,b=1,d=3;
            if (tmp[d]>tmp[a]) {a=3;d=0;}
            if (tmp[a]<=tmp[b]) {b=a;a=1;}
            else if (tmp[b]<=tmp[d]) b=d;
            if (tmp[2]>=tmp[b]) b=tmp[2]>tmp[a] ? a : 2;
            sy=b;
        }
        GroupMemoryBarrierWithGroupSync();
        for (i=t;i<N;i+=256) {
            uint x=min(i%W,W-1-i%W),y=min(i/W,H-1-i/W);
            uint src=(sy>=2 ? H-1-y : y)*W+(sy%2 ? W-1-x : x);
            plots[m*14000+i]=(plots[m*14000+i]&~31u)|cells[src];
        }
        AllMemoryBarrierWithGroupSync();
        for (i=t;i<N;i+=256) cells[i]=plots[m*14000+i]&31;
        GroupMemoryBarrierWithGroupSync();
        for (i=t;i<N;i+=256) {
            uint v=cells[i];
            [unroll] for (uint d=0;d<6;++d) {
                int j=neighbor(i,d,W,H);
                if (v>=15 && j>=0 && cells[max(j,0)]<15) v=15;
            }
            plots[m*14000+i]=(plots[m*14000+i]&~31u)|v;
        }
        AllMemoryBarrierWithGroupSync();
        for (i=t;i<N;i+=256) cells[i]=plots[m*14000+i]&31;
        GroupMemoryBarrierWithGroupSync();
        uint ca=randAt(seed,calls+1,43),cb=randAt(seed,calls+2,43);
        if (ca==cb) cb=(ca+1)%43;
        baseCalls=(baseCalls+2)|(ca<<16)|(cb<<24);
    }
    // A second compaction after coast expansion keeps rejected maps off the bus.
    if (t<17) tmp[t]=0;
    GroupMemoryBarrierWithGroupSync();
    for (i=t;i<N;i+=256) InterlockedAdd(tmp[cells[i]],1);
    GroupMemoryBarrierWithGroupSync();
    if (t==0) {
        uint hills=0,mountains=0;
        bool ok=true;
        [unroll] for (uint k=0;k<17;++k) {
            if (tmp[k]<minima[k]) ok=false;
            if (k<15 && k%3==1) hills+=tmp[k];
            if (k<15 && k%3==2) mountains+=tmp[k];
        }
        uint slot=0;
        if (meta[md(m)]!=0xffffffff) {
            if (ok && N-tmp[15]-tmp[16]>=seeds[16*m+5] && hills>=minima[17] && mountains>=minima[18]) {
                InterlockedAdd(meta[1],1,slot);
                ++slot;
            }
            meta[md(m)]=slot;
            meta[md(m)+2]=baseCalls;
        }
        sx=slot;
    }
    GroupMemoryBarrierWithGroupSync();
    uint id=sx;
    if (!id) return;
    for (uint j=t;j<N/4;j+=256) {
        uint word=0;
        [unroll] for (uint k=0;k<4;++k) {
            i=j*4+k;
            word|=((plots[m*14000+i]>>8) | (cells[i]<<3))<<(8*k);
        }
        uint outPos=(id-1)*(N/4)*(scriptID==MIRROR ? 2 : 1)+j;
        packed[outPos]=word;
        if (scriptID==MIRROR) {
            uint prev=0;
            [unroll] for (uint k=0;k<4;++k)
                prev|=(plots[m*14000+7000+j*4+k]&2)<<(8*k);
            packed[outPos+N/4]=prev;
        }
    }
}

// Non-wrapping 65 x 33 fields. The polar field clears all four borders
// before each refinement. A newly generated odd edge survives the last one.
uint parentSample(uint off,uint x,uint y) {
    if (off && (!x || x==64 || !y || y==32)) return 0;
    return cells[off+x*33+y];
}
void smallField(uint t,uint off,uint state,uint grain) {
    uint start=32>>grain;
    [unroll] for (uint step=32;step;step/=2) {
        uint rows=32/step+1,oldRows=16/step+1;
        for (uint j=t;j<(64/step+1)*rows;j+=256) {
            if (step>start) continue;
            uint a=j/rows,b=j%rows,x=a*step,y=b*step;
            if (step==start) cells[off+x*33+y]=jump(state,j+1)>>24;
            else if ((a|b)&1) {
                uint dx=(a&1)*step,dy=(b&1)*step;
                int avg=(parentSample(off,x-dx,y-dy)+parentSample(off,x-dx,y+dy)+
                         parentSample(off,x+dx,y-dy)+parentSample(off,x+dx,y+dy))/4;
                uint rank=(32/step+1)*oldRows+j-((a+1)/2)*oldRows-((a&1) ? 0 : (b+1)/2);
                uint span=256*step/start;
                int noise=int(randAt(state,rank+1,span))-int(span/2);
                cells[off+x*33+y]=uint(clamp(avg+noise,0,255));
            }
        }
        GroupMemoryBarrierWithGroupSync();
    }
}
uint landHeight(uint i,uint W,uint H) {
    uint u=(i%W)*(64000/W),v=(i/W)*(32000/H);
    uint p=2145+(u/1000)*33+v/1000;
    u%=1000; v%=1000;
    uint a=cells[p]*(1000-u)+cells[p+33]*u;
    uint b=cells[p+1]*(1000-u)+cells[p+34]*u;
    return (a*(1000-v)+b*v)/1000000;
}
// Four unjittered plates still consume the bias and strength draws.
void initialPlates(inout uint state) {
    [loop] for (uint i=0;i<4;++i) {
        int y=get(state,32),x=int(get(state,64))-y/2;
        if (get(state,7)>=3) {get(state,7);++calls;}
        get(state,6);
        if (get(state,8)>=4) {get(state,8);++calls;}
        calls+=5;
        [loop] for (uint retry=0;retry<10000;++retry) {
            bool ok=true;
            [loop] for (uint k=0;k<i;++k) {
                int dx=x-asint(tmp[256+2*k]),dy=y-asint(tmp[257+2*k]);
                if (max(abs(dx),max(abs(dy),abs(dx+dy)))<=6) ok=false;
            }
            if (ok) break;
            if (retry==9999) blocks[15]=1;
            x=get(state,64);y=get(state,32);
            calls+=2;
        }
        tmp[256+2*i]=asuint(x);tmp[257+2*i]=asuint(y);
    }
}
// Concurrent root linking. Only replace a root by a strictly smaller
// representative. If another lane got there first, join its tree too.
uint rootOf(uint a) {
    [allow_uav_condition] while (true) {
        uint b;
        InterlockedAdd(cells[a],0,b);
        if (a==b) return a;
        a=b;
    }
    return a;
}
void unite(uint a,uint b) {
    [allow_uav_condition] while (true) {
        a=rootOf(a); b=rootOf(b);
        if (a==b) return;
        uint hi=max(a,b),lo=min(a,b),old;
        InterlockedMin(cells[hi],lo,old);
        if (old==hi) return;
        a=lo;b=old;
    }
}
uint wrapCell(int x,int y,int W) {return uint(y*W+(x%W+W)%W)+1;}
// Walk in draw order. The bounds for the previous row get overwritten
// on the first diagonal step. tmp[0..65] = left, tmp[128..193] = right.
void cutRift(int W,int H,inout uint state) {
    int signX=get(state,2) ? -1 : 1;
    ++calls;
    int x=W/2-signX*(H/8),y=0,limit=W/2+signX*(H/8);
    int dir=0; // forward, backward, across
    cells[x+1]=3;
    [loop] while (y<H-1) {
        int len=get(state,1+H/(dir==0 ? 8 : dir==1 ? 11 : 14));
        ++calls;
        int nextDir=1;
        if (signX*(x-limit)<0) {
            ++calls;
            if (dir==2) nextDir=get(state,3)==1 ? 1 : 0;
            else if (dir==1) nextDir=get(state,4)==2 ? 2 : 0;
            else if (get(state,2)==1 && y*100>H*28) nextDir=2;
        }
        [loop] while (len>0 && y<H-1) {
            --len;
            if (dir==2) x+=signX;
            else {
                int east=dir==0 ? signX : -signX;
                x=((x+(y&1)-(east<0 ? 1 : 0))%W+W)%W;
                ++y;
            }
            if (y>0) {
                if (dir!=2 || signX<0) tmp[y-1]=asuint(x-1);
                if (dir!=2 || signX>0) tmp[128+y-1]=asuint(x+1);
            }
            cells[wrapCell(x,y,W)]=3;
        }
        dir=nextDir;
    }
    tmp[H-1]=asuint(x-1);tmp[128+H-1]=asuint(x+1);
    sx=asuint(2*signX);
}
// Invert the two bank copies. Each destination tile reads the unchanged
// snapshot, following the right bank back through the earlier left copy.
// This avoids two whole-map UAV round trips. The final gap can wrap.
uint bankTile(uint i,int W,int H) {
    if (!i) return cells[0];
    int y=int(i-1)/W,x=int(i-1)%W,dy=asint(sx);
    int l=y-dy,r=y+dy;
    bool left=l>=0 && l<H,right=r>=0 && r<H;
    int first=!left ? 0 : !right ? asint(tmp[128+y]) : asint(tmp[clamp(l,0,H-1)])-2;
    int last=!right ? W-1 : !left ? asint(tmp[y]) : asint(tmp[128+clamp(r,0,H-1)])+2;
    if ((x>=first && x<=last) || (x-W>=first && x-W<=last) ||
        (x+W>=first && x+W<=last)) return 3;
    if (right && x-3>=asint(tmp[128+clamp(r,0,H-1)])) {
        x-=3;
        y=r;
        l=y-dy;
        left=true;
    }
    if (left && x+3<=asint(tmp[clamp(l,0,H-1)])) {
        x+=3;
        y=l;
    }
    return cells[y*W+x+1];
}

// A dispatch handles one attempt per active seed. Only failed attempts
// enqueue a continuation. The RNG and the one-based tail survive retries.
[numthreads(256,1,1)]
void landmass(uint3 g:SV_GroupID,uint t:SV_GroupIndex) {
    uint m=phaseID==3 ? g.x : todo[1+512*(phaseID&1)+g.x];
    uint b=m*352,p=m*14000,W=seeds[16*m+3],H=seeds[16*m+4],N=W*H;
    uint kind=kindOf(m);
    bool single=kind==PANGAEA || kind==MIRROR,tilted=kind==TILTED;
    bool special=kind==FRACTAL || earlyRelief(kind);
    bool fixedField=special || kind==SMALL || kind==SEVEN;
    bool shift=!single && !tilted && !earlyRelief(kind);
    bool riftWalk=shift && !fixedField;
    uint state=phaseID==3 ? seeds[16*m] : aux[b+330];
    uint grain=3,rift=special ? 3 : 0;
    if (!fixedField) {
        grain=((get(state,7)<4)==single) ? 1 : 2;
        rift=get(state,3);
    }
    uint mainState=rift ? jump(state,2145) : state;
    smallField(t,0,state,special ? 0 : rift);
    smallField(t,2145,mainState,grain);
    if (t<33) {cells[2145+2*t*33]=0;cells[2145+2*t*33+32]=0;}
    if (t>0 && t<16) {cells[2145+2*t]=0;cells[2145+64*33+2*t]=0;}
    tmp[t]=0;
    if (!t) {
        calls=(phaseID==3 ? 0 : aux[b+331])+(fixedField ? 0 : 2)+(rift ? 4290 : 2145);
        blocks[15]=0;
        state=jump(mainState,2145);
        initialPlates(state);
    }
    GroupMemoryBarrierWithGroupSync();
    if (rift && t<33) {
        int mid=(int(cells[48*33+t])-128)/16;
        [loop] for (int off=-15;off<=15;++off) {
            uint j=2145+((64+mid+off)%64)*33+t;
            cells[j]=cells[j]*abs(off)/16;
        }
        cells[2145+64*33+t]=cells[2145+t];
    }
    GroupMemoryBarrierWithGroupSync();
    for (uint j=t;j<2048;j+=256) {
        int x=j/32,y=j%32,best=1000,second=1000;
        [unroll] for (uint k=0;k<4;++k) {
            int dx=x-y/2-asint(tmp[256+2*k]),dy=y-asint(tmp[257+2*k]);
            int d=max(abs(dx),max(abs(dy),abs(dx+dy)));
            second=min(second,max(d,best));best=min(best,d);
        }
        uint i=2145+x*33+y;
        uint v=(255*best/second+2*cells[i])/3;
        cells[i]=v;
        InterlockedAdd(tmp[v],1);
    }
    GroupMemoryBarrierWithGroupSync();
    if (!t) {
        uint sum=0,limit=(seeds[16*m+2]+1)*2048;
        [loop] for (uint k=0;k<=254;++k) {
            sum+=tmp[k];sx=k;
            if (sum*100>=limit) break;
        }
    }
    GroupMemoryBarrierWithGroupSync();
    uint polar=tilted ? H/8 : H/13;
    for (uint i=t;i<N;i+=256) {
        uint v=landHeight(i,W,H),y=i/W;
        uint d=tilted ? distanceTo(i,H/2*W+W/2,W) : min(y,H-1-y);
        bool dry=kind==SEVEN ? v<=sx : single || special ? v>sx :
            v>=sx && (kind==SMALL || d>polar);
        plots[p+i]=dry ? 2 : 3;
    }
    AllMemoryBarrierWithGroupSync();
    // Classify the polar strip in column order. Each column owns a
    // contiguous slice of RNG draws, even when previous rows were water.
    bool strip=riftWalk && scriptID!=SHUFFLE;
    uint span=2*(polar/2),dryRows=0;
    if (strip && t<W) {
        for (uint k=0;k<span;++k) {
            uint y=k<polar/2 ? polar+1+k : H-1-polar-span+k;
            if (plots[p+t+y*W]==2) dryRows|=1u<<k;
        }
        tmp[t]=countbits(dryRows);
    }
    GroupMemoryBarrierWithGroupSync();
    if (!t && strip) {
        sy=state;
        uint n=0;
        [loop] for (uint x=0;x<W;++x) {
            uint v=tmp[x];tmp[x]=n;n+=v;
        }
        calls+=n;
        state=jump(state,n);
    }
    GroupMemoryBarrierWithGroupSync();
    if (dryRows) {
        uint local=jump(sy,tmp[t]);
        [loop] while (dryRows) {
            uint k=firstbitlow(dryRows),y=k<polar/2 ? polar+1+k : H-1-polar-span+k;
            dryRows&=dryRows-1;
            if (get(local,min(y,H-1-y)-polar+1)) plots[p+t+y*W]=3;
        }
    }
    if (!t) {
        if (tilted) {
            // Only the annulus around the pole can consume a draw.
            int r=polar+polar/2;
            for (int x=int(W/2)-r;x<=int(W/2)+r;++x)
                for (int y=int(H/2)-r;y<=int(H/2)+r;++y) {
                    uint i=y*W+x,d=distanceTo(i,H/2*W+W/2,W);
                    if (d>polar && d<=uint(r) && plots[p+i]==2) {
                        ++calls;
                        if (get(state,d-polar+1)) plots[p+i]=3;
                    }
                }
        }
        total=0;sx=0;
    }
    AllMemoryBarrierWithGroupSync();
    // Union both land and water. The largest land component decides
    // acceptance, water sizes are needed only for the next attempt's coast flag.
    for (uint i=t;i<N;i+=256) cells[i]=i;
    GroupMemoryBarrierWithGroupSync();
    for (uint i=t;i<N;i+=256) {
        [unroll] for (uint k=0;k<3;++k) {
            int j=neighbor(i,k==2 ? 5 : k,W,H);
            if (j>=0 && plots[p+i]==plots[p+uint(j)]) unite(i,uint(j));
        }
    }
    GroupMemoryBarrierWithGroupSync();
    uint land=0;
    for (uint i=t;i<N;i+=256) {
        // Counts change the upper half while other lanes still follow links.
        uint a=i;
        [allow_uav_condition] while (true) {
            uint link;
            InterlockedAdd(cells[a],0,link);
            if ((link&65535)==a) break;
            a=link&65535;
        }
        uint old;
        InterlockedAdd(cells[a],65536,old);
        if (plots[p+i]==2) {++land;InterlockedMax(sx,(old>>16)+1);}
    }
    InterlockedAdd(total,land);
    GroupMemoryBarrierWithGroupSync();
    bool accept=single ? sx*100>=total*84 : kind==TERRA ?
        (sx>=climate[3*H*256+total] && sx*1000<=total*648) :
        kind==SEVEN || special || kind==PLATES || sx*100<=total*(kind==SMALL ? 34 : tilted ? 50 : 64);
    for (uint i=t;i<N;i+=256) {
        uint a=i;
        [loop] while ((cells[a]&65535)!=a) a=cells[a]&65535;
        uint prev=phaseID==3 ? 0 : plots[p+7000+i];
        plots[p+7000+i]=accept ? prev+uint(plots[p+i]==2) :
            (plots[p+i]==3 && (cells[a]>>16)>=10 ? 2 : 0);
    }
    AllMemoryBarrierWithGroupSync();
    for (uint i=t;i<N;i+=256) cells[i]=plots[p+i];
    if (!t) {
        cells[N]=phaseID==3 ? 4 : aux[b+335];
        sx=0xffffffff;total=0xffffffff;
    }
    GroupMemoryBarrierWithGroupSync();
    if (shift && t<W) {
        uint n=0;
        for (uint y=0;y<H;++y) n+=uint(cells[1+t+y*W]!=3);
        tmp[t]=n;
    }
    if (shift && t<H) {
        uint n=0;
        for (uint x=0;x<W;++x) n+=uint(cells[1+t*W+x]!=3);
        tmp[t+128]=n;
    }
    GroupMemoryBarrierWithGroupSync();
    if (shift && t<W) InterlockedMin(sx,256*sumAround(W,0,t,W/10)+t);
    if (shift && t<H) InterlockedMin(total,256*sumAround(H,128,t,H/15)+t);
    GroupMemoryBarrierWithGroupSync();
    uint dx=sx&255,dy=total&255;
    for (uint i=t;i<=N && shift;i+=256)
        plots[p+i]=cells[(dx|dy)==0 ? i : ((i/W+dy)%H)*W+(i%W+dx)%W];
    AllMemoryBarrierWithGroupSync();
    for (uint i=t;i<=N && shift;i+=256) cells[i]=plots[p+i];
    AllMemoryBarrierWithGroupSync();
    if (!t) {
        if (riftWalk) cutRift(W,H,state);
        else sx=0;
        total=0;
    }
    GroupMemoryBarrierWithGroupSync();
    // A rejected attempt carries only its RNG, water sizes and the
    // one-based extra slot into the next attempt.
    land=0;
    for (uint i=t;i<=N && accept;i+=256) {
        uint v=riftWalk ? bankTile(i,W,H) : cells[i];
        if (kind==PLATES) {
            plots[p+i]=i ? 3 : 4;
            plots[p+7000+i]=0;
        } else if (earlyRelief(kind)) plots[p+i]=i ? cells[max(1u,i)-1] : 4;
        else plots[p+i]=v;
        if (i<N && v!=3) ++land;
    }
    InterlockedAdd(total,land);
    GroupMemoryBarrierWithGroupSync();
    if (!t) {
        aux[b+330]=kind==PLATES ? seeds[16*m] : state;
        aux[b+331]=kind==PLATES ? 0 : calls;aux[b+335]=riftWalk ? bankTile(N,W,H) : cells[N];
        uint id=0;
        if (blocks[15]) id=0xffffffff;
        else if (!accept) {
            uint slot;
            InterlockedAdd(todo[0],1,slot);
            todo[1+512*((phaseID+1)&1)+slot]=m;
            id=0xfffffffe;
        } else if (scriptID!=CONTINENTS && scriptID!=PANGAEA || total>=seeds[m*16+5]) {
            InterlockedAdd(meta[0],1,id);
            aux[id*352+351]=m;
            ++id;
        }
        meta[md(m)]=id;
    }
}
