// Independent post-terrain stages. One group owns one map. u0 is the
// resident terrain scratch allocation (5 * 8500 words per map).
Buffer<uint> inputData : register(t4);
Buffer<uint> neighbors : register(t5);
Buffer<uint> rules : register(t6);
RWBuffer<uint> work : register(u0);
// Previous terrain payload. A river group replaces its base tiles with
// the updated terrain and edge bits for the subsequent candidate group.
RWBuffer<uint> retained : register(u4);
RWBuffer<uint> header : register(u6);
RWBuffer<uint> outputData : register(u7);
cbuffer PostConfig : register(b1) {
    uint W,H,N,wrapX;
    uint riverMinimum,wanted,scriptID,upstreamLength;
    uint reuseRivers,fused,rainfall,lakeLimit;
    uint wonderLimit,tiltedCut,whole,apocalypse;
    uint minHorse,minIron,numRegions,regionPad;
    uint4 regionRules[8];
};
groupshared uint cells[7000];
groupshared uint lanes[256];
groupshared uint iceBits[528];
groupshared uint offsetOut,wordCount,found;


// Device-only map record. The prefix holds RNG checkpoints and up to 28
// ordered wonder edits, followed by N tile words and the river stroke list.
RWBuffer<uint> live : register(u5);
uint recordBase(uint m) {return m*(128+(4+whole)*N);}
uint mapBase(uint m) {return recordBase(m)+128;}
static const uint NEW_LAKE=1u<<18, EXCLUDED=1u<<17;
// Previous successful slots stay complete across landmass retry windows.
uint mapSlot(uint x) {return whole ? x+header[1537] : x;}
bool dead(uint m) {return header[2+3*m]>=0xfffffffeu;}

int adj(int i,uint d) {
    return i<0 ? -1 : asint(neighbors[i*6+d]);
}
int axial(int i,int dx,int dy) {
    int y=i/int(W)+dy;
    int x=i%int(W)+dx+y/2-(i/int(W))/2;
    if (y<0 || y>=int(H) || (!wrapX && (x<0 || x>=int(W)))) return -1;
    return y*int(W)+(x+int(W))%int(W);
}
uint tile(int i) {return cells[max(i,0)];}
bool wet(int i) {return i>=0 && (tile(i)&31)>=15;}
bool salt(int i) {return wet(i) && !(tile(i)&2048);}
uint feature(int i) {return (tile(i)>>5)&63;} // feature + 1

// The ice exclusion is an exact hex dilation. Each lane updates 32 tiles
// without crossing a non-wrapping edge or treating padding bits as ice.
uint iceRow(uint base,int y,uint word,uint stride,int delta) {
    if (y<0 || y>=int(H)) return 0;
    uint start=base+y*stride,endBit=(W-1)&31;
    uint v=iceBits[start+word],r=v;
    if (delta>=0) {
        uint high=word+1<stride ? iceBits[start+word+1]<<31 :
            (wrapX ? (iceBits[start]&1)<<endBit : 0);
        r|=(v>>1)|high;
    }
    if (delta<=0) {
        uint low=word>0 ? iceBits[start+word-1]>>31 :
            (wrapX ? iceBits[start+stride-1]>>endBit : 0);
        r|=(v<<1)|low;
    }
    return word==stride-1 ? r&(0xffffffffu>>(31-endBit)) : r;
}
bool onRiver(int i) {
    [unroll] for (uint d=0;d<6;++d) {
        int j=adj(i,d);
        if (j>=0 && (wet(i) || wet(j))) continue;
        int owner=d>=1 && d<=3 ? i : j;
        if (owner>=0 && (tile(owner)&(1u<<(13+(d+2)%3)))) return true;
    }
    return false;
}
uint2 ruleMask(uint t) {return uint2(rules[t*2],rules[t*2+1]);}
uint2 bitPair(uint k) {
    return uint2(k<32 ? 1u<<(k&31) : 0,k>=32 ? 1u<<(k&31) : 0);
}
uint popRule(inout uint2 v) {
    uint k=v.x ? firstbitlow(v.x) : 32+firstbitlow(v.y);
    v&=~bitPair(k);
    return k;
}
bool withinThree(int i) {
    for (int q=-3;q<=3;++q) for (int r=-3;r<=3;++r) {
        if (abs(q+r)>3) continue;
        int j=axial(i,q,r);
        if (j>=0 && !wet(j)) return true;
    }
    return false;
}
uint2 allowed(int i,bool icy) {
    if (!fused && feature(i)) return 0;
    uint2 mask=ruleMask(tile(i)&2048 ? 17 : tile(i)&31);
    if (icy) mask&=~ruleMask(19);
    if (!any(mask)) return 0;
    bool nearRiver=(tile(i)&65536)!=0,coastal=false,lake=false,occupied=false,land=false;
    uint terrainSet=0,featureSet=0;
    [unroll] for (uint d=0;d<6;++d) {
        int j=adj(i,d);
        if (j<0) continue;
        uint v=tile(j),f=feature(j);
        nearRiver=nearRiver || (v&65536)!=0;
        coastal=coastal || (wet(j) && (v&4096) && f!=2);
        lake=lake || (v&2048)!=0;
        occupied=occupied || f>0;
        land=land || !wet(j);
        terrainSet|=1u<<(v&31);
        if (f<32) featureSet|=1u<<f;
    }
    if (nearRiver) mask&=bitPair(12); // id 18
    if (!wet(i) && coastal) mask&=ruleMask(18);
    else mask&=~bitPair(1); // Dover
    if (lake) mask&=~ruleMask(17);
    if (occupied) mask&=~(bitPair(3)|bitPair(14));
    if (!land) mask&=~(bitPair(0)|bitPair(12));
    if (land || ((mask.x&32) && !withinThree(i))) mask.x&=~32u;
    uint2 remaining=mask;
    [loop] while (any(remaining)) {
        uint k=popRule(remaining),r=40+6*k;
        uint avoid=rules[r+3],need=rules[r+4],f=rules[r+5];
        if ((avoid&terrainSet) || (need && !(need&terrainSet)) || (f && !(featureSet&(1u<<f))))
            mask&=~bitPair(k);
    }
    return mask;
}
// A legal center must stay more than eight hexes from any earlier tile.
// Failed standard layouts can still flatten their anchor. Refresh nearby
// masks in that case, leaving the original scored candidate list intact.
// IgnoreExisting only relaxes the occupied-feature check, never distance.
bool eligible(uint base,int j,uint k,bool ignore) {
    return j>=0 && !(tile(j)&EXCLUDED) && (ignore || !feature(j)) &&
           (work[base+2*max(j,0)+k/32]&(1u<<(k&31)))!=0;
}
int4 layoutAt(uint base,int i,uint k,bool ignore) {
    uint r=40+6*k,n=rules[r+1],kind=rules[r+2];
    int4 result=int4(i,-1,-1,-1);
    if (n==1) return result;
    if (kind==2 || kind==7) {
        result.y=adj(i,kind==2 ? 1 : 2);
        if (!eligible(base,result.y,k,false)) return -1;
        if (kind==7) {
            result.z=adj(i,3);
            if (!eligible(base,result.z,k,false)) return -1;
        }
        return result;
    }
    if (kind==1) {
        int j=-1;
        if (salt(adj(i,4)) && wet(adj(i,3))) j=adj(i,2);
        else if (salt(adj(i,3)) && salt(adj(i,2))) j=adj(i,1);
        else if (salt(adj(i,2)) && salt(adj(i,1))) j=adj(i,0);
        if (!eligible(base,j,k,false)) return -1;
        result.y=j;
        return result;
    }
    if (kind==4) {
        if (wet(i) || (tile(i)&31)%3==1) return -1;
        static const uint order[6]={3,2,4,1,5,0};
        [loop] for (uint d=0;d<6;++d) {
            int j=adj(i,order[d]);
            if (salt(j)) {result.y=j;return result;}
        }
        return -1;
    }
    if (kind==3) {
        for (uint d=0;d<6;++d) if (adj(i,d)<0 || wet(adj(i,d))) return -1;
        static const uint order[6]={2,1,3,4,0,5};
        [loop] for (uint z=0;z<6;++z) {
            uint a=order[z],b=(a+1)%6;
            int j=adj(i,a),p=adj(i,b);
            if (eligible(base,j,k,false) && eligible(base,p,k,false)) {
                if (wet(adj(j,a)) && wet(adj(p,a)) && wet(adj(p,b))) return int4(i,j,p,-1);
                break;
            }
        }
        return -1;
    }
    [loop] for (uint d=0;d<6;++d) {
        int j=adj(i,d);
        if (!eligible(base,j,k,ignore)) continue;
        if (n==2) return int4(i,j,-1,-1);
        int p=kind==5 || kind==6 ? adj(j,d) : adj(i,(d+1)%6);
        if (!eligible(base,p,k,ignore)) continue;
        if (n==3) return int4(i,j,p,-1);
        int l=kind==5 ? adj(i,(d+5)%6) : adj(p,d);
        if (eligible(base,l,k,ignore)) return int4(i,j,p,l);
    }
    return -1;
}
// Stable prefix for ordered RNG slices and compact candidate records.
groupshared uint blockSums[16],groupTotal;
uint groupPrefix(uint t,uint count) {
    lanes[t]=count;
    GroupMemoryBarrierWithGroupSync();
    uint local=0,prior=0,g=t/16,j=t%16;
    [unroll] for (uint k=0;k<16;++k) if (k<j) local+=lanes[16*g+k];
    if (j==15) blockSums[g]=local+count;
    GroupMemoryBarrierWithGroupSync();
    [unroll] for (uint k=0;k<16;++k) if (k<g) prior+=blockSums[k];
    if (t==255) groupTotal=local+prior+count;
    GroupMemoryBarrierWithGroupSync();
    return prior+local;
}
groupshared uint maskLo,maskHi;
groupshared uint skipMap;
bool rejectedMap(uint m,uint t) {
    if (!t) skipMap=dead(m);
    GroupMemoryBarrierWithGroupSync();
    return skipMap!=0;
}
[numthreads(256,1,1)]
void wonderStage(uint3 group:SV_GroupID,uint t:SV_GroupIndex) {
    uint m=mapSlot(group.x),base=m*42500,record=1+3*m;
    if (fused && rejectedMap(m,t)) return;
    uint stride=(W+31)/32,words=stride*H;
    for (uint j=t;j<words;j+=256) iceBits[j]=0;
    if (!t) {found=0; maskLo=0; maskHi=0;}
    GroupMemoryBarrierWithGroupSync();
    for (uint i=t;i<N;i+=256) {
        uint v;
        if (fused) v=live[mapBase(m)+i];
        else if (reuseRivers) {
            uint row=m*(N/4+1);
            uint prev=(retained[inputData[row]+i/4]>>(8*(i&3)))&255;
            uint edit=(inputData[row+1+i/4]>>(8*(i&3)))&255;
            uint terrain=prev&31;
            // Lakes can convert land to coast. Jungle converts grass to
            // plains, preserving hills. All other terrain remains unchanged.
            if (edit&128) terrain=15;
            if ((edit&63)==3) terrain=3+uint(terrain%3==1);
            v=terrain|((edit&127)<<5)|((prev&224)<<8);
            if (terrain>=15 && !(edit&64)) v|=4096;
        } else v=(inputData[(m*N+i)/2]>>(16*(i&1)))&65535;
        cells[i]=v;
        if (((v>>5)&63)==2) InterlockedOr(iceBits[i/W*stride+(i%W)/32],1u<<((i%W)&31));
    }
    GroupMemoryBarrierWithGroupSync();
    uint flags=0;
    for (uint i=t;i<N;i+=256) if (onRiver(i)) flags|=1u<<(i/256);
    GroupMemoryBarrierWithGroupSync();
    for (uint i=t;i<N;i+=256) if (flags&(1u<<(i/256))) cells[i]|=65536;
    uint bank=0;
    [loop] for (uint step=0;step<min(N/256,24u);++step) {
        for (uint j=t;j<words;j+=256) {
            int y=j/stride,delta=(y&1) ? 1 : -1;
            uint x=j%stride;
            iceBits[264-bank+j]=iceRow(bank,y,x,stride,0)|iceRow(bank,y+1,x,stride,delta)|
                                iceRow(bank,y-1,x,stride,delta);
        }
        GroupMemoryBarrierWithGroupSync();
        bank=264-bank;
    }
    GroupMemoryBarrierWithGroupSync();
    for (uint i=t;i<N;i+=256) {
        bool icy=(iceBits[bank+i/W*stride+(i%W)/32]&(1u<<((i%W)&31)))!=0;
        if (fused && scriptID==17 && icy) live[mapBase(m)+i]|=1u<<22;
        uint2 mask=allowed(i,icy);
        work[base+2*i]=mask.x;
        work[base+2*i+1]=mask.y;
    }
    AllMemoryBarrierWithGroupSync();
    uint span=(N+255)/256,lo=t*span,hi=min(lo+span,N),count=0;
    if (fused && scriptID==17) hi=lo;
    for (uint i=lo;i<hi;++i) {
        uint2 mask=uint2(work[base+2*i],work[base+2*i+1]),left=mask;
        if (feature(i)) {mask=0;left=0;}
        [loop] while (any(left)) {
            uint k=popRule(left);
            if (layoutAt(base,i,k,false).x<0) mask&=~bitPair(k);
            else if (rules[40+6*k]==wanted) InterlockedOr(found,1);
        }
        if (any(mask)) {
            if (fused) {InterlockedOr(maskLo,mask.x);InterlockedOr(maskHi,mask.y);}
            work[base+2*N+2*i]=i|(mask.y<<13);
            work[base+2*N+2*i+1]=mask.x;
            count+=2;
        } else work[base+2*N+2*i]=0xffffffffu;
    }
    uint offset=groupPrefix(t,count);
    AllMemoryBarrierWithGroupSync();
    if (!t) {
        uint n=words+groupTotal;
        uint start=0;
        if (fused) {
            uint rec=recordBase(m);
            live[rec+9]=(n-words)/2;
            live[rec+10]=maskLo;
            live[rec+11]=maskHi;
            if (dead(m)) n=0xffffffffu;
            else if (scriptID!=17 && wanted && !found) {
                n=0xffffffffu;
                header[record]=1;
                header[record+1]=n;
            }
        } else {
            if (wanted && !found) n=0xffffffffu;
            else InterlockedAdd(header[0],n,start);
            header[record]=start;header[record+1]=n;header[record+2]=0;
        }
        offsetOut=start;wordCount=n;
    }
    GroupMemoryBarrierWithGroupSync();
    if (wordCount==0xffffffffu) return;
    if (fused) {
        uint outIndex=base+4*N+offset/2;
        for (uint i=lo;i<hi;++i)
            if (work[base+2*N+2*i]!=0xffffffffu) work[outIndex++]=i;
        return;
    }
    for (uint j=t;j<words;j+=256) outputData[offsetOut+j]=iceBits[bank+j];
    uint dest=offsetOut+words+offset;
    for (uint i=lo;i<hi;++i) {
        uint key=work[base+2*N+2*i];
        if (key!=0xffffffffu) {
            outputData[dest++]=key;
            outputData[dest++]=work[base+2*N+2*i+1];
        }
    }
}

// The lower six bits hold terrain and lake. Higher bits cache static source
// tests, traversal costs and the dynamic edge state of a single map.
static const uint CORNER=64,COAST=128,LAKE_FRESH=256,BLOCK1=512,BLOCK2=1024;
static const uint EDGE=1u<<22,RIVER=1u<<25,USED=1u<<26,PEAK_NEIGHBOR=1u<<27;
static const uint WETLANDS=15,MIRROR=17;
bool reverseFlow() {return scriptID==5 || scriptID==7;}
bool peak(int i) {return !wet(i) && (tile(i)&31)%3==2;}
uint elevation(int i) {return wet(i) ? 1 : 2+(tile(i)&31)%3;}
uint riverInput(uint m,int i) {return work[m*42500+4*N+i];}
struct Walker {
    uint m,state,draws,id,n;
    int quadrant;
};
uint roll(inout Walker r,uint bound) {
    r.state=r.state*1103515245u+12345u;
    ++r.draws;
    return ((r.state>>16)*bound)>>16;
}
uint freshRadius(bool early) {
    uint d=early ? 4 : 2;
    return scriptID==WETLANDS || scriptID==MIRROR ? d/2 : d;
}
bool edgeAt(int i,uint d) {return i>=0 && (tile(i)&(EDGE<<d))!=0;}
void markTile(int i) {
    cells[i]|=RIVER;
    if (!wet(i) && !peak(i))
        iceBits[i/W*((W+31)/32)+(i%W)/32]|=1u<<((i%W)&31);
}
void mark(inout Walker r,int i,uint dir) {
    uint base=r.m*42500;
    if (r.n<3*N) work[base+N+r.n]=uint(i)|(dir<<13)|(r.id<<16);
    ++r.n;
    uint e=dir%3;
    if (!reverseFlow() && !edgeAt(i,e)) {
        uint region=(riverInput(r.m,i)>>6)&8191;
        work[base+region]+=1;
    }
    cells[i]|=EDGE<<e;
    int j=adj(i,e+1);
    if (j<0 || (!wet(i) && !wet(j))) {
        markTile(i);
        if (j>=0) markTile(j);
    }
}
// Test the current river footprint using consecutive bits of each hex row.
bool rowHit(uint row,uint first,uint last) {
    uint x=row*((W+31)/32);
    uint a=iceBits[x+first/32]&(0xffffffffu<<(first&31));
    uint mask=0xffffffffu>>(31-(last&31));
    if (first/32==last/32) return (a&mask)!=0;
    return a!=0 || (iceBits[x+last/32]&mask)!=0;
}
bool blocked(int i,bool early) {
    int radius=freshRadius(early),y=i/int(W);
    [loop] for (int dy=-radius;dy<=radius;++dy) {
        int yy=y+dy;
        if (yy<0 || yy>=int(H)) continue;
        int cx=i%int(W)+yy/2-y/2;
        int l=cx-radius+max(0,-dy),h=cx+radius-max(0,dy);
        if (wrapX && l<0 && rowHit(yy,max(0,int(W)+l),W-1)) return true;
        if (wrapX && h>=int(W) && rowHit(yy,0,max(0,h-int(W)))) return true;
        if (rowHit(yy,max(l,0),min(h,int(W-1)))) return true;
    }
    return false;
}
int inlandCorner(inout Walker r,int i) {
    int choices[4]={i,adj(i,0),adj(i,5),adj(i,4)};
    [unroll] for (uint k=0;k<4;++k) {
        uint j=k+roll(r,4-k);
        int v=choices[k];choices[k]=choices[j];choices[j]=v;
    }
    [unroll] for (uint k=0;k<4;++k)
        if (choices[k]>=0 && (tile(choices[k])&CORNER)) return choices[k];
    return -1;
}
bool follow(inout Walker r,inout int i,int dir) {
    if (dir==2) i=adj(i,1);
    if (dir==3) i=adj(i,3);
    if (i<0) return false;
    cells[i]|=USED;
    mark(r,i,dir);
    int e=adj(i,1),se=adj(i,2),sw=adj(i,3);
    if (!dir) {i=adj(i,0);return i>=0 && !edgeAt(i,2) && !edgeAt(i,1);}
    if (dir==1) return e>=0 && !wet(e) && !edgeAt(i,0) && !edgeAt(e,2);
    if (dir==2) return se>=0 && !wet(se) && !edgeAt(i,1) && sw>=0 && !edgeAt(sw,0);
    if (dir==3) return se>=0 && !wet(se) && !edgeAt(i,1) && e>=0 && !edgeAt(e,2);
    if (dir==4) return sw>=0 && !wet(sw) && !edgeAt(sw,0) && !edgeAt(i,2);
    i=adj(i,4);return i>=0 && !edgeAt(i,1) && !edgeAt(i,0);
}
int chooseTurn(inout Walker r,int i,int dir,int original,bool reverse) {
    static const uint dirs[6]={5,0,1,3,4,5};
    int best=-1,minimum=100000;
    // Iterate legal turns in increasing direction order. The two adjacent
    // directions wrap at zero, so trying left then right changes the RNG.
    static const uint turns[6]={34,5,10,20,40,17};
    uint valid=dir<0 ? 63 : turns[max(0,dir)];
    if (original>=0) valid&=~(1u<<((original+3)%6));
    [loop] while (valid) {
        int next=firstbitlow(valid);
        valid&=valid-1;
        int j=adj(i,dirs[next]);
        if (j<0) continue;
        int score=(cells[j]>>11)&2047;
        if (reverse && (cells[j]&COAST)) score=1000;
        else score+=roll(r,10);
        if (r.quadrant>=0) {
            int x=j%W,y=j/W;
            if (r.quadrant==0 && x>int(W/2)-4) score+=100+x;
            if (r.quadrant==1 && x<int(W/2)+4) score+=100+int(W)-x;
            if (y>int(H/2)-4) score+=100+y;
        }
        score*=reverse ? (next==original ? 1 : 4) : (next==original ? 11 : 12);
        if (score<minimum) {minimum=score;best=next;}
    }
    if (best<0 && original==1) {mark(r,i,1);mark(r,i,0);}
    return best;
}
void traceRiver(inout Walker r,int i,int original) {
    if (original<0 && (cells[i]&USED)) return;
    int dir=original;
    [loop] for (uint n=0;n<=6*N;++n) {
        if (dir>=0) {
            if (!follow(r,i,dir)) return;
        }
        if (wet(i)) return;
        int best=chooseTurn(r,i,dir,original,false);
        if (best<0) return;
        if (original<0) original=best;
        dir=best;
    }
    r.n=3*N+1;
}
// Up to 219 words per source set. iceBits[0..263] remains the dynamic
// river footprint. Phase 1 must roll for every non-coastal land tile,
// including those blocked by a lake or a river.
groupshared uint lateSources[219];
void buildSources(uint t) {
    uint words=(N+31)/32;
    if (t>=words) return;
    uint hills=0,inland=0,late=0;
    for (uint i=32*t;i<min(N,32*t+32);++i) {
        uint v=cells[i];
        if ((v&31)>=15) continue;
        uint bit=1u<<(i&31);
        if (!(v&COAST)) inland|=bit;
        if (!(v&BLOCK2)) {
            late|=bit;
            if ((v&31)%3) hills|=bit;
        }
    }
    lanes[t]=hills;
    iceBits[264+t]=inland;
    lateSources[t]=late;
}
void downstream(inout Walker r) {
    bool mirror=scriptID==MIRROR;
    [loop] for (uint run=0;run<(mirror ? 6 : 4);++run) {
        uint phase=mirror ? run%3 : run;
        r.quadrant=mirror ? int(run/3) : -1;
        [loop] for (uint j=0;j<(N+31)/32;++j) {
            uint mask=phase==1 ? iceBits[264+j] : phase==3 ? lateSources[j] : lanes[j];
            [loop] while (mask) {
                int i=32*j+firstbitlow(mask);
                mask&=mask-1;
                if (mirror) {
                    int x=i%int(W)-r.quadrant*int(W/2),y=i/int(W);
                    if (x<2 || x>=int(W/2)-2 || y<2 || y>=int(H/2)-2) continue;
                }
                if (phase==1 && !mirror) {if (roll(r,8)) continue;}
                if (cells[i]&(phase<2 ? BLOCK1 : BLOCK2)) continue;
                if (phase>=2) {
                    uint v=riverInput(r.m,i),size=v>>19;
                    uint taken=work[r.m*42500+((v>>6)&8191)];
                    if (mirror ? r.n*12>=(size+3)*uint(r.quadrant+1) : taken*12>=size+12) continue;
                }
                if (blocked(i,phase<2)) continue;
                int corner=inlandCorner(r,i);
                if (corner>=0) {
                    traceRiver(r,corner,mirror ? (r.quadrant ? 2 : 4) : -1);
                    ++r.id;
                }
            }
        }
    }
    if (mirror && r.n<=3*N) {
        uint end=r.n,delta=r.id;
        [loop] for (uint j=0;j<end;++j) {
            uint v=work[r.m*42500+N+j],d=(v>>13)&7;
            int dest=adj(N-1-(v&8191),(d%3+4)%6);
            r.id=(v>>16)+delta;
            if (dest>=0) mark(r,dest,(d+3)%6);
        }
    }
}

bool touchesRiver(uint m,int i,uint except) {
    [unroll] for (uint d=0;d<6;++d) {
        int j=adj(i,d);
        uint v=work[m*42500+max(0,j)];
        if (j>=0 && v>1 && v!=except) return true;
    }
    return false;
}
void upstream(inout Walker r,int i,int dir,int original) {
    [loop] for (uint n=1;n<=2*upstreamLength+1;++n) {
        if (dir==0) i=adj(i,3);
        if (dir==5) i=adj(i,1);
        if (i<0) return;
        int j=adj(i,dir%3+1);
        if (j<0 || edgeAt(i,dir%3) || wet(i) || wet(j)) {
            if (wet(i)) mark(r,i,dir);
            return;
        }
        mark(r,i,dir);
        if (dir==2) i=adj(i,4);
        if (dir==3) i=adj(i,0);
        if (i<0 || touchesRiver(r.m,i,r.id+1) ||
            (n>upstreamLength && (tile(i)&PEAK_NEIGHBOR)) || n*2>upstreamLength*3) return;
        work[r.m*42500+i]=r.id+1;
        dir=chooseTurn(r,i,dir,original,true);
        if (dir<0) return;
    }
}
static const uint SOURCE=1u<<28;
bool nearSource(int i) {
    [loop] for (int y=-4;y<=4;++y)
        [loop] for (int x=-4+max(0,-y);x<=4-max(0,y);++x) {
            int j=axial(i,x,y);
            if (j>=0 && (tile(j)&SOURCE)) return true;
        }
    return false;
}
void mouths(inout Walker r) {
    static const uint turns[12]={5,1,0,2,3,1,4,2,3,5,4,0};
    static const int owner[6]={-1,-1,-1,4,5,0},cursor[6]={-1,-1,4,5,5,0};
    [loop] for (int i=W;i<int(N-W);++i) {
        if (!(cells[i]&COAST) || (cells[i]&PEAK_NEIGHBOR)) continue;
        uint mask=0;
        [unroll] for (uint k=0;k<6;++k) {
            int j=adj(i,k);
            if (j<0 || (tile(j)&RIVER)) mask|=64;
            if (wet(j)) mask|=1u<<k;
        }
        if (mask&64) continue;
        mask|=mask<<6;
        [loop] for (uint d=1;d<=6;++d) {
            if (((mask>>d)&15)!=1) continue;
            uint e=d%6;
            if ((i%W<W/2)!=(e>=2 && e<=4)) break;
            if (i/W<H/2 ? e==1 || e==2 : e==4 || e==5) break;
            if (touchesRiver(r.m,i,0) || nearSource(i)) break;
            cells[i]|=SOURCE;
            uint turn=roll(r,2);
            mark(r,owner[e]<0 ? i : adj(i,owner[e]),e);
            upstream(r,cursor[e]<0 ? i : adj(i,cursor[e]),turns[2*e+turn],e);
            ++r.id;
            break;
        }
    }
}
uint staticFlags(uint m,int i) {
    uint v=cells[i],score=20*elevation(i);
    bool coast=false,nearLake=false;
    [unroll] for (uint d=0;d<6;++d) {
        int j=adj(i,d);
        if (j<0) score=reverseFlow() ? 1000 : score+40;
        else {
            score+=elevation(j)+(!reverseFlow() && (tile(j)&31)==6 ? 4 : 0);
            coast=coast || wet(j);
            nearLake=nearLake || (tile(j)&32);
            if (reverseFlow() && (riverInput(m,j)>>19)) v|=PEAK_NEIGHBOR;
        }
    }
    if (!wet(i) && !wet(adj(i,1)) && !wet(adj(i,2))) v|=CORNER;
    if (!wet(i) && coast) v|=COAST;
    if (!wet(i) && !peak(i) && nearLake) v|=LAKE_FRESH;
    return v|(score<<11);
}
uint staticBlocks(int i) {
    if (wet(i)) return 0;
    uint flags=0;
    [loop] for (int y=-4;y<=4;++y)
        [loop] for (int x=-4+max(0,-y);x<=4-max(0,y);++x) {
            int j=axial(i,x,y);
            if (j<0) continue;
            uint d=max(abs(x),max(abs(y),abs(x+y)));
            if (wet(j)) {
                if (d<=(scriptID==WETLANDS ? 1 : 3)) flags|=BLOCK1;
                if (d<=(scriptID==WETLANDS ? 0 : 1)) return BLOCK1|BLOCK2;
            } else if (tile(j)&LAKE_FRESH) {
                if (d<=freshRadius(true)) flags|=BLOCK1;
                if (d<=freshRadius(false)) return BLOCK1|BLOCK2;
            }
        }
    return flags;
}
// Temporary parent pointers live above the eight low tile bits. Every link
// decreases the index. Competing unions can only replace a root, never cut
// an existing tree. The walk needs membership and size, not CPU area IDs.
void unite(uint i,uint j) {
    [allow_uav_condition] while (i!=j) {
        uint hi=max(i,j),lo=min(i,j);
        uint v=cells[hi];
        if ((v>>8)==hi) {
            uint old;
            InterlockedCompareExchange(cells[hi],v,(lo<<8)|(v&255),old);
            if (old==v) return;
            v=old;
        }
        i=v>>8;
        j=cells[lo]>>8;
    }
}
void labelAreas(uint base,uint t) {
    // Water is never a source. Its lake flag is already known on the host.
    for (uint i=t;i<N;i+=256) if (!wet(i)) {
        [unroll] for (uint d=0;d<3;++d) {
            int j=adj(i,d);
            if (j>=0 && !wet(j) && peak(i)==peak(j)) unite(i,j);
        }
    }
    GroupMemoryBarrierWithGroupSync();
    for (uint i=t;i<N;i+=256) {
        uint root=cells[i]>>8;
        [loop] while ((cells[root]>>8)!=root) root=cells[root]>>8;
        work[base+4*N+i]=root;
        InterlockedAdd(work[base+5*N+root],1);
    }
    AllMemoryBarrierWithGroupSync();
    for (uint i=t;i<N;i+=256) {
        uint root=work[base+4*N+i];
        work[base+4*N+i]=(root<<6)|(work[base+5*N+root]<<19);
        cells[i]&=63;
    }
}
uint riverEdit(uint m,uint row,uint i) {
    if (whole) return live[mapBase(m)+4*N+i]&15;
    return (inputData[row+2+i/8]>>(4*(i&7)))&15;
}
uint baseWords() {return (N/4)*(scriptID==MIRROR ? 2 : 1);}
[numthreads(256,1,1)]
void riverStage(uint3 group:SV_GroupID,uint t:SV_GroupIndex) {
    uint m=mapSlot(group.x),base=m*42500,record=1+3*m;
    uint row=m*((N+7)/8+2),saved=whole ? m*baseWords() : inputData[row+1];
    for (uint i=t;i<N;i+=256) {
        uint terrain=(retained[saved+i/4]>>(8*(i&3)+3))&31;
        uint edit=riverEdit(m,row,i);
        if (terrain<15) terrain=terrain-terrain%3+(edit&3);
        cells[i]=terrain|(terrain>=15 ? (edit&4)<<3 : 0);
        if (reverseFlow()) work[base+4*N+i]=(edit&8)<<16;
        else cells[i]|=i<<8;
        work[base+i]=0;
        work[base+5*N+i]=0;
    }
    for (uint j=t;j<528;j+=256) iceBits[j]=0;
    AllMemoryBarrierWithGroupSync();
    if (!reverseFlow()) labelAreas(base,t);
    AllMemoryBarrierWithGroupSync();
    for (uint i=t;i<N;i+=256) work[base+N+i]=staticFlags(m,i);
    AllMemoryBarrierWithGroupSync();
    for (uint i=t;i<N;i+=256) cells[i]=work[base+N+i];
    AllMemoryBarrierWithGroupSync();
    if (!reverseFlow()) {
        for (uint i=t;i<N;i+=256) work[base+N+i]=staticBlocks(i);
    }
    AllMemoryBarrierWithGroupSync();
    if (!reverseFlow()) {
        for (uint i=t;i<N;i+=256) cells[i]|=work[base+N+i];
    }
    AllMemoryBarrierWithGroupSync();
    if (!reverseFlow()) buildSources(t);
    GroupMemoryBarrierWithGroupSync();
    // An ordered walk is required within each map. Other groups have
    // independent random streams, even when submitted in the same batch.
    if (!t) {
        Walker r={m,whole ? live[recordBase(m)+49] : inputData[row],0,0,0,-1};
        if (reverseFlow()) mouths(r);
        else downstream(r);
        wordCount=r.n;
        header[record+2]=r.draws;
        if (fused) {
            live[recordBase(m)]=r.state;
            live[recordBase(m)+1]=r.draws;
            live[recordBase(m)+2]=r.n;
        }
        found=0;
    }
    AllMemoryBarrierWithGroupSync();
    uint count=0;
    for (uint i=t;i<N;i+=256) if (cells[i]&RIVER) ++count;
    InterlockedAdd(found,count);
    GroupMemoryBarrierWithGroupSync();
    if (!t) {
        uint start=0,n=wordCount;
        if (n>3*N) n=0xfffffffe;
        else if (found<riverMinimum) n=0xffffffff;
        else if (!fused) InterlockedAdd(header[0],n,start);
        offsetOut=start;
        wordCount=n;
        header[record]=start;
        header[record+1]=n;
    }
    GroupMemoryBarrierWithGroupSync();
    if (wordCount>3*N) return;
    if (fused) {
        for (uint i=t;i<N;i+=256) {
            uint v=cells[i],edit=riverEdit(m,row,i);
            uint attr=wet(i) ? (v&32 ? 2048 : 4096) : (edit&4 ? 35<<5 : 0);
            live[mapBase(m)+i]=(v&31)|attr|(((v>>22)&7)<<13)|(v&RIVER ? 65536 : 0);
        }
        for (uint j=t;j<wordCount;j+=256) live[mapBase(m)+N+j]=work[base+N+j];
        return;
    }
    if (reuseRivers) {
        for (uint j=t;j<N/4;j+=256) {
            uint word=0;
            [unroll] for (uint k=0;k<4;++k) {
                uint v=cells[4*j+k];
                word|=((v&31)|(((v>>22)&7)<<5))<<(8*k);
            }
            retained[saved+j]=word;
        }
    }
    for (uint j=t;j<wordCount;j+=256) outputData[offsetOut+j]=work[base+N+j];
}
// The standard lake pass never changes a river bank or attaches a lake
// to existing water. A new component has at most seven tiles.
bool nearBank(int i) {
    if (tile(i)&65536) return true;
    [unroll] for (uint d=0;d<6;++d) {
        int j=adj(i,d);
        if (j>=0 && (tile(j)&65536)) return true;
    }
    return false;
}
bool besideWater(int i) {
    [unroll] for (uint d=0;d<6;++d) if (wet(adj(i,d))) return true;
    return false;
}
static const uint NO_LAKE=1u<<19, NO_EXTRA=1u<<20;
bool lakeCandidate(int i) {return i>=0 && !(tile(i)&(NO_LAKE|NO_EXTRA));}
void makeLake(int i) {
    cells[i]=(cells[i]&~31u)|15|2048|NEW_LAKE|NO_LAKE;
    [unroll] for (uint d=0;d<6;++d) {
        int j=adj(i,d);
        if (j>=0) cells[j]|=NO_LAKE;
    }
}
void scatterLakes(inout Walker r) {
    uint large=0;
    [loop] for (int i=0;i<int(N);++i) {
        // Keep the conditional roll explicit for the SM5 compiler. A
        // blocked tile consumes neither a state transition nor a draw.
        bool skip=(cells[i]&(scriptID==0 ? NO_LAKE : NO_LAKE|NO_EXTRA))!=0;
        uint old=r.state,v=roll(r,40);
        r.state=skip ? old : r.state;
        r.draws-=uint(skip);
        if (skip || v) continue;
        if (large<lakeLimit) {
            uint mask=0,extra=0;
            [loop] for (uint d=0;d<6;++d) {
                int j=adj(i,d);
                if (!lakeCandidate(j)) continue;
                if (roll(r,4+extra)<3) { mask|=1u<<d; ++extra; }
            }
            [unroll] for (uint d=0;d<6;++d) if (mask&(1u<<d)) makeLake(adj(i,d));
            if (extra>2) ++large;
        }
        makeLake(i);
    }
}
// Mirror chooses lake centers in column order and reflects each edit.
// Recompute bank flags locally when a reflection removes an existing edge.
bool mirrorCandidate(int i) {
    return i>=0 && !wet(i) && !besideWater(i) && !nearBank(i);
}
void reflectLake(int i) {
    [loop] for (uint k=0;k<4;++k) {
        int x=i%W,y=i/W;
        if (k&1) x=int(W)-1-x;
        if (k&2) y=int(H)-1-y;
        int p=y*int(W)+x;
        if (onRiver(p)) {
            [unroll] for (uint d=0;d<6;++d) {
                int j=adj(p,d);
                int owner=d>=1 && d<=3 ? p : j;
                if (j>=0) cells[owner]&=~(1u<<(13+(d+2)%3));
            }
        }
        cells[p]=(cells[p]&~31u)|15|NEW_LAKE;
        [loop] for (uint d=0;d<=6;++d) {
            int j=d==6 ? p : adj(p,d);
            if (j>=0) {
                bool bank=onRiver(j);
                cells[j]=(cells[j]&~65536u)|(bank ? 65536 : 0);
            }
        }
    }
}
void mirroredLakes(inout Walker r) {
    bool large=false,changed=false;
    [loop] for (uint x=0;x<W/2;++x) [loop] for (uint y=0;y<H/2;++y) {
        int i=y*W+x;
        bool skip=!mirrorCandidate(i);
        uint prev=r.state,draw=roll(r,40);
        r.state=skip ? prev : r.state;
        r.draws-=uint(skip);
        if (skip || draw) continue;
        if (!large) {
            int last=(H/2-3)*W+W-3;
            uint mask=0,count=0;
            [loop] for (uint d=0;d<6;++d) {
                int j=adj(last,d);
                if (!mirrorCandidate(j)) continue;
                if (roll(r,4+count)<3) {mask|=1u<<d;++count;}
            }
            [loop] for (uint d=0;d<6;++d) if (mask&(1u<<d)) reflectLake(adj(last,d));
            large=count>2;
        }
        reflectLake(i);
        changed=true;
    }
    if (!changed) return;
    // Mirrored lakes may touch existing water. Refresh the lake/sea flags
    // before ice and reef placement. Bit 21 is temporary visitation state.
    uint queueStart=r.m*42500+2*N+4;
    [loop] for (uint i=0;i<N;++i) {
        if (!wet(i) || (cells[i]&(1u<<21))) continue;
        uint n=1;
        work[queueStart]=i;
        cells[i]|=1u<<21;
        [loop] for (uint h=0;h<n;++h) {
            int p=work[queueStart+h];
            [loop] for (uint d=0;d<6;++d) {
                int j=adj(p,d);
                if (wet(j) && !(tile(j)&(1u<<21))) {
                    cells[j]|=1u<<21;
                    work[queueStart+n++]=j;
                }
            }
        }
        [loop] for (uint j=0;j<n;++j) {
            uint p=work[queueStart+j];
            cells[p]=(cells[p]&~6144u)|(n<=9 ? 2048 : 4096);
        }
    }
}

void putFeature(int i,uint f) {cells[i]=(cells[i]&~2016u)|(f<<5);}
uint floodType(int i) {
    if (i<0 || !(tile(i)&65536)) return 0;
    uint v=tile(i)&31;
    return v==6 ? 1 : v==0 ? 32 : v==3 ? 33 : 0;
}
// Preserve the first occurrence of each bank before traversing from the
// mouth. A channel may be absent if the corresponding source failed.
void floodBanks(uint m) {
    uint base=m*42500,list=mapBase(m)+N,strokes=live[recordBase(m)+2];
    bool forward=reverseFlow() || scriptID==14 || scriptID==MIRROR;
    uint at=0;
    [loop] while (at<strokes) {
        uint channel=live[list+at]>>16,n=0;
        [loop] while (at<strokes) {
            uint stroke=live[list+at];
            if ((stroke>>16)!=channel) break;
            ++at;
            int a=stroke&8191,b=adj(a,((stroke>>13)&7)%3+1);
            [unroll] for (uint k=0;k<2;++k) {
                int p=k ? b : a;
                if (work[base+p+1]!=channel+1) {
                    work[base+p+1]=channel+1;
                    work[base+N+1+n++]=p;
                }
            }
        }
        uint end=0,runSize=0;
        [loop] for (uint x=0;x<n;++x) {
            int p=asint(work[base+N+1+(forward ? x : n-1-x)]);
            if (floodType(p)) {
                end=x+1;
                if (++runSize==10) break;
            } else if (runSize>=4) break;
            else runSize=0;
        }
        if (runSize>=4) {
            [loop] for (uint x=end-runSize;x<end;++x) {
                int p=asint(work[base+N+1+(forward ? x : n-1-x)]);
                putFeature(p,floodType(p));
            }
        }
    }
}
uint adjacentCount(int i,uint f) {
    uint n=0;
    [unroll] for (uint d=0;d<6;++d) {
        int j=adj(i,d);
        if (j>=0 && feature(j)==f) ++n;
    }
    return n;
}
bool besideLand(int i) {
    [unroll] for (uint d=0;d<6;++d) {
        int j=adj(i,d);
        if (j>=0 && !wet(j)) return true;
    }
    return false;
}
uint randomStep(inout uint state,uint bound) {
    state=state*1103515245u+12345u;
    return ((state>>16)*bound)>>16;
}
uint advanceState(uint state,uint n) {
    uint a=1103515245u,b=12345u;
    [loop] while (n) {
        if (n&1) state=state*a+b;
        b*=a+1;
        a*=a;
        n>>=1;
    }
    return state;
}
// Tables use the CPU's binary64 cutoff for every possible candidate count.
// Storing the number of successful outcomes keeps the <= test exact.
uint iceCut(uint phase,uint n,uint nearby,bool land) {
    uint slot=nearby+7*uint(land);
    uint row=uint(phase>=5)*(N+1)+n;
    return (rules[244+4*row+slot/4]>>(8*(slot&3)))&255;
}
void tiltedIce(inout Walker r) {
    int center=int(H/2*W+W/2);
    [loop] for (int phase=8;phase>0;--phase) {
        int rad=phase==8 ? 4 : 8;
        uint count=0;
        [loop] for (int x=-rad;x<=rad;++x) [loop] for (int y=-rad;y<=rad;++y) {
            int i=axial(center,x,y);
            if (!wet(i) || feature(i) || (tile(i)&2048)) continue;
            if (phase==8) {
                if (roll(r,65)<tiltedCut) putFeature(i,2);
            } else {
                uint nearby=adjacentCount(i,2);
                if (!nearby) continue;
                int j=y<0 || (!wrapX && x<0) ? -1 : y*int(W)+(x+int(W))%int(W);
                iceBits[count++]=nearby+7*uint(j>=0 && besideLand(j));
            }
        }
        [loop] for (uint j=0;j<count;++j) {
            uint slot=iceBits[j];
            if (roll(r,100)<iceCut(phase,count,slot%7,slot>=7)) putFeature(0,2);
        }
    }
}
groupshared uint streamState,streamDraws;
void polarIce(uint t) {
    uint span=(N+255)/256,lo=t*span,hi=min(lo+span,N);
    [loop] for (int phase=8;phase>0;--phase) {
        uint mask=0;
        for (uint i=lo;i<hi;++i) {
            if (!wet(i) || feature(i) || (cells[i]&2048)) continue;
            if (phase==8 ? ((i<W || i>=N-W) && !besideLand(i)) : adjacentCount(i,2)>0)
                mask|=1u<<(i-lo);
        }
        uint offset=groupPrefix(t,countbits(mask));
        if (!t) {
            uint n=groupTotal;
            wordCount=n;
            offsetOut=streamState;
            streamState=advanceState(streamState,n);
            streamDraws+=n;
        }
        GroupMemoryBarrierWithGroupSync();
        uint state=advanceState(offsetOut,offset),chosen=0;
        [loop] while (mask) {
            uint k=firstbitlow(mask),i=lo+k;
            mask&=mask-1;
            uint limit=iceCut(phase,wordCount,adjacentCount(i,2),besideLand(i));
            if (randomStep(state,100)<limit) chosen|=1u<<k;
        }
        GroupMemoryBarrierWithGroupSync();
        [loop] while (chosen) {
            uint k=firstbitlow(chosen);
            chosen&=chosen-1;
            putFeature(lo+k,2);
        }
        GroupMemoryBarrierWithGroupSync();
    }
}
int hexNorm(int q,int r) {return max(abs(q),max(abs(r),abs(q+r)));}
int hexDistance(int i,int j) {
    int y=i/int(W),b=j/int(W),dx=i%int(W)-y/2-j%int(W)+b/2,dy=y-b;
    int d=hexNorm(dx,dy);
    return wrapX ? min(d,min(hexNorm(dx-int(W),dy),hexNorm(dx+int(W),dy))) : d;
}
bool plant(inout Walker r,int i,uint f,int placed,int percent,int available) {
    static const uint score[7]={300,350,450,450,250,100,100};
    if (100*placed>percent*available) return false;
    if (roll(r,450)>score[adjacentCount(i,f)]) return false;
    putFeature(i,f);
    return true;
}
void vegetation(inout Walker r,int rain,int delta) {
    bool tilt=scriptID==14,swamp=scriptID==15,primal=scriptID==10;
    int marshPct=tilt ? 1+rain/2 : (swamp ? 12 : primal ? 9 : 3)+(delta+6)/2-3;
    int junglePct=tilt ? 40+rain : (swamp ? 24 : primal ? 60 : 40)+delta;
    int forestPct=tilt ? 18+rain : (swamp ? 27 : 18)+delta;
    int jungles=0,forests=0,marshes=0,reefs=0,humid=0,shallows=0,land=0;
    [loop] for (int i=0;i<int(N);++i) {
        if (peak(i) || feature(i)) continue;
        int radial=tilt ? hexDistance(i,H/2*W+W/2) : 0;
        int lat=abs((tilt ? radial : i/int(W))-int(H/2));
        uint v=cells[i]&31;
        if (wet(i)) {
            if (v!=15 || (cells[i]&2048) || nearBank(i)) continue;
            if (tilt ? radial<=int((H+9)/10) : lat*2000>=int(H)*702) continue;
            ++shallows;
            if (100*reefs>(tilt ? 8 : 9)*shallows) continue;
            static const int score[7]={100,125,150,175,175,10000,10000};
            int bonus=tilt ? (radial-int((H+9)/10)+1)/2 : lat;
            if (roll(r,200)>=score[adjacentCount(i,31)]+3*bonus) {
                putFeature(i,31);++reefs;
            }
            continue;
        }
        ++land;
        if (v==0) {
            if (plant(r,i,6,marshes,marshPct,land)) {++marshes;continue;}
        }
        if (v<6 && lat*9<=int(H)) {
            ++humid;
            if (plant(r,i,3,jungles,junglePct,humid)) {
                ++jungles;continue;
            }
        }
        if (v<6 || v/3==3) {
            if (plant(r,i,4,forests,forestPct,land)) ++forests;
        }
    }
    live[recordBase(r.m)+5]=tilt ? 0 : land;
    live[recordBase(r.m)+6]=(swamp ? 2 : 1)+(delta+8)/4-2;
}
groupshared int rainValue,deltaValue;
[numthreads(256,1,1)]
void featureStage(uint3 group:SV_GroupID,uint t:SV_GroupIndex) {
    uint m=mapSlot(group.x),rec=recordBase(m);
    if (fused && rejectedMap(m,t)) return;
    for (uint i=t;i<N;i+=256) cells[i]=live[mapBase(m)+i];
    GroupMemoryBarrierWithGroupSync();
    uint blocked=0,extra=0;
    for (uint i=t;i<N;i+=256) {
        if (wet(i) || (cells[i]&65536) || besideWater(i)) blocked|=1u<<(i/256);
        if (feature(i)==35 || nearBank(i)) extra|=1u<<(i/256);
    }
    GroupMemoryBarrierWithGroupSync();
    for (uint i=t;i<N;i+=256) {
        if (blocked&(1u<<(i/256))) cells[i]|=NO_LAKE;
        if (extra&(1u<<(i/256))) cells[i]|=NO_EXTRA;
    }
    for (uint j=t;j<=N;j+=256) work[m*42500+j]=0;
    AllMemoryBarrierWithGroupSync();
    if (!t) {
        Walker r={m,live[rec],0,0,0,-1};
        if (!dead(m)) {
            if (scriptID==MIRROR) mirroredLakes(r);
            else scatterLakes(r);
        }
        live[rec+3]=r.draws;
        r.draws=0;
        int rain=rainfall;
        if (scriptID!=16 && scriptID!=7 && rain==4) rain=1+roll(r,3);
        if (scriptID==14 && rainfall==4) roll(r,3);
        if (scriptID==7) rain=2;
        int delta=(rain-2)*4;
        if (scriptID==16) delta=int(roll(r,11))-5;
        rainValue=rain;
        deltaValue=delta;
        if (!dead(m)) floodBanks(m);
        if (scriptID==14) tiltedIce(r);
        streamState=r.state;
        streamDraws=r.draws;
    }
    GroupMemoryBarrierWithGroupSync();
    if (scriptID!=14) polarIce(t);
    if (!t) {
        Walker r={m,streamState,streamDraws,0,0,-1};
        if (!dead(m)) vegetation(r,rainValue,deltaValue);
        live[rec]=r.state;
        live[rec+4]=r.draws;
    }
    GroupMemoryBarrierWithGroupSync();
    // Vegetation reads adjacent features only. Apply jungle's terrain
    // conversion when committing the completed grid in parallel.
    for (uint i=t;i<N;i+=256) {
        uint v=cells[i];
        if (feature(i)==3) v=(v&~31u)|(3+uint((v&31)%3==1));
        live[mapBase(m)+i]=v;
    }
}

// Keys store the index in the low 13 bits. Comparisons deliberately
// ignore it: equal-key swaps must match the script's table sort.
void exchange(uint a,uint b) {
    uint tmp=work[a];work[a]=work[b];work[b]=tmp;
}
uint keyScore(uint at) {return work[at]>>13;}
void orderKeys(uint start,int n,bool allKeys) {
    int l=0,r=n-1;
    uint depth=0;
    [allow_uav_condition] while (true) {
        [allow_uav_condition] while (l<r) {
            if (keyScore(start+r)>keyScore(start+l)) exchange(start+r,start+l);
            if (r-l==1) break;
            int mid=(l+r)/2;
            if (keyScore(start+l)<=keyScore(start+mid)) exchange(start+l,start+mid);
            else if (keyScore(start+mid)<=keyScore(start+r)) exchange(start+mid,start+r);
            if (r-l==2) break;
            uint pivot=keyScore(start+mid);
            int i=l+1,j=r-1;
            [allow_uav_condition] while (i<=j) {
                [allow_uav_condition] while (keyScore(start+i)>pivot) ++i;
                [allow_uav_condition] while (pivot>keyScore(start+j)) --j;
                if (i>j) break;
                if (i<j) exchange(start+i,start+j);
                ++i;--j;
            }
            // Candidate scoring needs only the first element. The full
            // selection order has at most 34 keys and fits in lanes[].
            if (allKeys && i<r) lanes[depth++]=uint(i)|(uint(r)<<16);
            r=j;
        }
        if (!depth) break;
        uint v=lanes[--depth];
        l=int(v&65535);r=int(v>>16);
    }
}
void excludeAround(int i) {
    [loop] for (int y=-8;y<=8;++y) {
        [loop] for (int x=-8+max(0,-y);x<=8-max(0,y);++x) {
            int j=axial(i,x,y);
            if (j>=0) cells[j]|=EXCLUDED;
        }
    }
}
groupshared uint numChoices,numCenters,numEdits,selectedHit,bestScore,bestCount;
void placeSelected(uint m,uint t) {
    uint rec=recordBase(m),base=m*42500,keys=base+6*N,scores=base+5*N;
    if (!t) {
        Walker r={m,live[rec],0,0,0,-1};
        uint2 mask=uint2(live[rec+10],live[rec+11]);
        uint choices=0;
        if (!dead(m)) {
            [loop] while (any(mask)) {
                uint k=popRule(mask);
                work[keys+choices++]=k|(roll(r,100)<<13);
            }
            orderKeys(keys,choices,true);
            [loop] for (uint i=0;i<choices;++i) iceBits[8+i]=work[keys+i]&8191;
        }
        numChoices=choices;
        streamState=r.state;
        streamDraws=r.draws;
        numCenters=0;numEdits=0;selectedHit=0;
    }
    GroupMemoryBarrierWithGroupSync();
    uint entries=live[rec+9],span=(entries+255)/256,lo=t*span,hi=min(lo+span,entries);
    [loop] for (uint c=0;c<numChoices;++c) {
        uint centers=numCenters;
        GroupMemoryBarrierWithGroupSync();
        if (centers>=wonderLimit) break;
        uint k=iceBits[8+c],mask=0;
        if (!t) {bestScore=0;bestCount=0;}
        for (uint j=lo;j<hi;++j) {
            uint i=work[base+4*N+j];
            uint bits=work[base+2*N+2*i+(k<32 ? 1 : 0)];
            if (k>=32) bits>>=13;
            if (bits&(1u<<(k&31))) mask|=1u<<(j-lo);
        }
        uint pos=groupPrefix(t,countbits(mask));
        uint state=advanceState(streamState,pos),top=0,ties=0;
        [loop] while (mask) {
            uint j=lo+firstbitlow(mask);
            mask&=mask-1;
            uint i=work[base+4*N+j];
            int closest=1000;
            [loop] for (uint z=0;z<centers;++z) closest=min(closest,hexDistance(i,iceBits[z]));
            uint score=(closest<=10 ? 100*closest : 990+closest)+randomStep(state,100);
            uint key=i|(score<<13);
            work[scores+pos++]=key;
            if (score>(top>>13)) ties=0;
            if (score>=(top>>13)) ++ties;
            top=max(top,key);
        }
        if (ties) InterlockedMax(bestScore,top);
        AllMemoryBarrierWithGroupSync();
        if ((top>>13)==(bestScore>>13)) InterlockedAdd(bestCount,ties);
        GroupMemoryBarrierWithGroupSync();
        if (!t && groupTotal) {
            streamState=advanceState(streamState,groupTotal);
            streamDraws+=groupTotal;
            uint p=bestScore&8191;
            // Equal maxima require the exact swaps of the script's sort.
            if (bestCount>1) {
                orderKeys(scores,groupTotal,false);
                p=work[scores]&8191;
            }
            if (eligible(base,p,k,false)) {
                uint id=rules[40+6*k],size=rules[41+6*k],kind=rules[42+6*k];
                int4 layout=layoutAt(base,p,k,kind==0 && size>1);
                if (layout.x<0 && kind==0 && !wet(p) && (cells[p]&31)%3) {
                    // ID zero records only the terrain change. Do not exclude
                    // neighbors or count the failed feature as a search hit.
                    live[rec+16+numEdits++]=p;
                    cells[p]-=(cells[p]&31)%3;
                    [loop] for (uint d=0;d<7;++d) {
                        int j=d==6 ? int(p) : adj(p,d);
                        if (j<0 || wet(j)) continue; // ice restrictions are water-only
                        uint2 updated=allowed(j,false);
                        work[base+2*j]=updated.x;
                        work[base+2*j+1]=updated.y;
                    }
                }
                [loop] for (uint j=0;j<4;++j) {
                    int i=layout[j];
                    if (i<0) break;
                    live[rec+16+numEdits++]=uint(i)|(id<<13)|(uint(kind!=0)<<19);
                    if (id==wanted) selectedHit=1;
                    excludeAround(i);
                }
                iceBits[numCenters++]=p;
            }
        }
        AllMemoryBarrierWithGroupSync();
    }
    if (!t && !dead(m)) {
        live[rec+7]=streamDraws;
        live[rec+8]=numEdits;
        if (wanted && !selectedHit) {
            header[1+3*m]=2;
            header[2+3*m]=0xffffffffu;
        }
    }
}
// The four center probes clear their feature one at a time. Refresh the
// affected masks after each clear, retaining the original ice exclusion.
void centered(uint m) {
    uint base=m*42500,rec=recordBase(m),count=0;
    bool possible=false;
    [loop] for (uint z=0;z<4;++z) {
        int i=(H/2-1+(z&1))*W+W/2-1+z/2;
        putFeature(i,0);
        [loop] for (uint d=0;d<7;++d) {
            int j=d==6 ? i : adj(i,d);
            uint2 mask=allowed(j,(cells[j]&(1u<<22))!=0);
            work[base+2*j]=mask.x;
            work[base+2*j+1]=mask.y;
        }
        [loop] for (uint k=0;k<34;++k) {
            if (!eligible(base,i,k,false)) continue;
            if (layoutAt(base,i,k,false).x<0) continue;
            if (rules[40+6*k]==wanted) possible=true;
            lanes[count++]=uint(i)|(k<<13);
        }
    }
    uint edits=0;
    bool hit=false;
    if (count) {
        uint state=live[rec],idx=randomStep(state,count);
        uint key=lanes[idx],k=key>>13,i=key&8191;
        uint id=rules[40+6*k],kind=rules[42+6*k];
        bool ignore=kind==0 && rules[41+6*k]>1;
        // A single-tile choice is already validated when its center is
        // probed. Later probes may clear a required neighboring feature.
        if (rules[41+6*k]==1 || eligible(base,i,k,ignore)) {
            int4 shape=layoutAt(base,i,k,ignore);
            [loop] for (uint j=0;j<4;++j) {
                if (shape[j]<0) break;
                live[rec+16+edits++]=uint(shape[j])|(id<<13)|(uint(kind!=0)<<19);
                if (id==wanted) hit=true;
            }
        }
        if (!edits && kind==0 && !wet(i) && (cells[i]&31)%3)
            live[rec+16+edits++]=i; // same terrain-only reset as ordinary placement
    }
    live[rec+7]=uint(count>0);
    live[rec+8]=edits;
    if (wanted && !hit) {
        header[1+3*m]=possible ? 2 : 1;
        header[2+3*m]=0xffffffffu;
    }
}

// Up to eight small wonder-centered rules. Scratch bits 24..31 mark
// visited plots for each rule. The live checkpoint and RNG remain intact.
bool regionCapacity(uint rec) {
    uint count=live[rec+8];
    [loop] for (uint k=0;k<count;++k) {
        uint e=live[rec+16+k],i=e&8191,id=(e>>13)&63;
        uint terrain=cells[i]&31;
        if (id==8 || id==9 || id==25) terrain=15;
        else if (terrain<15) terrain-=terrain%3;
        cells[i]=(cells[i]&~31u)|terrain;
        if (id) putFeature(i,id+1);
    }
    [loop] for (uint r=0;r<numRegions;++r) {
        uint4 rule=regionRules[r];
        uint seen=1u<<(24+r),have=0;
        int radius=rule.x;
        [loop] for (uint a=0;a<count;++a) {
            uint e=live[rec+16+a];
            if (((e>>13)&63)!=wanted) continue;
            [loop] for (int y=-radius;y<=radius;++y) {
                [loop] for (int x=-radius+max(0,-y);x<=radius-max(0,y);++x) {
                    int j=axial(e&8191,x,y);
                    if (j<0 || (tile(j)&seen) || feature(j)==wanted+1) continue;
                    cells[j]|=seen;
                    uint v=tile(j)&31;
                    if (rule.y==0) have+=uint(v==rule.z);
                    else if (rule.y==1) have+=uint(feature(j)==rule.z+1);
                    else if (!feature(j)) {
                        have+=rule.z==42 ? uint(v==0 || v==3) : uint(v==1 || v==4 || v==7 || v==10);
                    }
                }
            }
        }
        if (have<rule.w) return false;
    }
    return true;
}

// Scratch feature tags are local to placement. Output is copied from live,
// not cells. Later fissures, resource occupancy and starting adjustments
// cannot create additional bare flat/hill tiles. Ignore occupancy here.
bool adjacentCapacity(uint rec) {
    uint count=live[rec+8],horses=0,iron=0;
    [loop] for (uint k=0;k<count;++k) {
        uint e=live[rec+16+k],i=e&8191;
        if ((e>>13)&63) putFeature(i,63);
        else cells[i]-=(cells[i]&31)%3;
    }
    [loop] for (uint a=0;a<count;++a) {
        uint e=live[rec+16+a];
        if (((e>>13)&63)!=wanted) continue;
        [loop] for (uint d=0;d<6;++d) {
            int j=adj(e&8191,d);
            if (j<0 || feature(j)) continue;
            uint terrain=tile(j)&31;
            horses+=uint(terrain==0 || terrain==3);
            iron+=uint(terrain==1 || terrain==4 || terrain==7 || terrain==10);
            putFeature(j,63); // shared neighbor, count once
        }
    }
    return horses>=minHorse && iron>=minIron;
}

[numthreads(256,1,1)]
void placementStage(uint3 group:SV_GroupID,uint t:SV_GroupIndex) {
    uint m=mapSlot(group.x),rec=recordBase(m),record=1+3*m;
    if (fused && rejectedMap(m,t)) return;
    for (uint i=t;i<N;i+=256) cells[i]=live[mapBase(m)+i];
    GroupMemoryBarrierWithGroupSync();
    if (scriptID!=MIRROR) placeSelected(m,t);
    AllMemoryBarrierWithGroupSync();
    if (!t) {
        wordCount=0;
        if (!dead(m)) {
            if (scriptID==MIRROR) centered(m);
            if (!dead(m) && wanted) {
                bool fits=true;
                if (numRegions) fits=regionCapacity(rec);
                if (minHorse || minIron) fits=adjacentCapacity(rec) && fits;
                if (!fits) {
                    header[record]=3;
                    header[record+1]=0xffffffffu;
                }
            }
            if (!dead(m)) {
                uint n=whole*(1+baseWords()+(scriptID==MIRROR ? 0 : N/4))+8+live[rec+2]+N/4+live[rec+8]+(scriptID==MIRROR ? N/8 : 0),start=0;
                InterlockedAdd(header[0],n,start);
                offsetOut=start;
                wordCount=n;
                header[record]=start;
                header[record+1]=n;
            }
        }
    }
    AllMemoryBarrierWithGroupSync();
    if (!wordCount) return;
    // Only surviving maps need CPU checkpoints. River edges, feature
    // edits, and ordered wonder edits are returned in a single record.
    uint strokes=live[rec+2];
    uint dest=offsetOut;
    if (whole) {
        for (uint j=t;j<baseWords();j+=256) outputData[dest+j]=retained[m*baseWords()+j];
        dest+=baseWords();
        if (!t) outputData[dest]=live[rec+50];
        ++dest;
        if (scriptID!=MIRROR) {
            // Six bits for continent+1, two for flat/hill/peak/volcano.
            for (uint j=t;j<N/4;j+=256) {
                uint word=0;
                [unroll] for (uint k=0;k<4;++k) {
                    uint v=live[mapBase(m)+4*N+4*j+k];
                    word|=((v>>4)*4+((v&4) ? 3 : (v&3)))<<(8*k);
                }
                outputData[dest+j]=word;
            }
            dest+=N/4;
        }
    }
    if (t<8) outputData[dest+t]=live[rec+1+t];
    dest+=8;
    for (uint j=t;j<strokes;j+=256) outputData[dest+j]=live[mapBase(m)+N+j];
    dest+=strokes;
    for (uint j=t;j<N/4;j+=256) {
        uint word=0;
        [unroll] for (uint k=0;k<4;++k) {
            uint v=live[mapBase(m)+j*4+k];
            word|=(((v>>5)&63)|(v&NEW_LAKE ? 64 : 0))<<(k*8);
        }
        outputData[dest+j]=word;
    }
    dest+=N/4;
    if (scriptID==MIRROR) {
        for (uint j=t;j<N/8;j+=256) {
            uint word=0;
            [unroll] for (uint k=0;k<8;++k) word|=((cells[8*j+k]>>13)&7)<<(4*k);
            outputData[dest+j]=word;
        }
        dest+=N/8;
    }
    if (t<live[rec+8]) outputData[dest+t]=live[rec+16+t];
}
