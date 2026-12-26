// One group per compacted terrain slot. Keep retry state (u1/u2) intact.
// u5: checkpoint words, map, stroke list, packed continent/relief edits.
Buffer<uint> seeds : register(t0);
Buffer<uint> neighbors : register(t5);
RWBuffer<uint> work : register(u0);
RWBuffer<uint> meta : register(u3);
RWBuffer<uint> packed : register(u4);
RWBuffer<uint> live : register(u5);
RWBuffer<uint> header : register(u6);
cbuffer PostConfig : register(b1) {
    uint W,H,N,wrapX;
    uint riverMinimum,wanted,scriptID,upstreamLength;
    uint reuseRivers,fused,rainfall,lakeLimit;
    uint wonderLimit,tiltedCut,whole,apocalypse;
};
static const uint MIRROR=17, PRIMAL=10;
uint recordBase(uint m) {return m*(128+5*N);}
uint edits(uint m) {return recordBase(m)+128+4*N;}
uint terrain(uint m,uint i) {
    uint pos=m*(N/4)*(scriptID==MIRROR ? 2 : 1)+i/4;
    return (packed[pos]>>(8*(i&3)+3))&31;
}
uint random(inout uint state,uint bound) {
    state=state*1103515245u+12345u;
    return ((state>>16)*(bound&65535))>>16;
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
int adj(uint i,uint d) {return asint(neighbors[i*6+d]);}
int cellAt(int x,int y) {
    if (y<0 || y>=int(H) || (!wrapX && (x<0 || x>=int(W)))) return -1;
    return y*int(W)+(x+int(W))%int(W);
}
int axial(uint i,int q,int r) {
    int y=int(i/W)+r;
    return cellAt(int(i%W)+q+y/2-int(i/W)/2,y);
}
uint normHex(int q,int r) {return max(max(abs(q),abs(r)),abs(q+r));}

// Invert the terrain compaction without a host count or a host index list.
[numthreads(1,1,1)]
void indexStage(uint3 group:SV_GroupID) {
    uint src=group.x,slot=meta[2+3*src];
    // Two private words follow 512 three-word output headers.
    if (!src) header[1538]=meta[1]-header[1537];
    if (slot>header[1537] && slot<=meta[1]) {
        uint rec=recordBase(slot-1);
        live[rec+48]=seeds[16*src+15];
        live[rec+49]=advanceState(seeds[16*src],meta[3+3*src]+(meta[4+3*src]&65535));
        live[rec+50]=0;
    }
}

// During union, the high bits point towards strictly smaller tile IDs.
// After reduction the same memory holds a FIFO in the top 13 bits, plus
// membership bits, temporary BFS labels and permanent ranks in the low bits.
// A boundary tile can also be a seed, hence room for seven duplicate entries.
groupshared uint cells[7010];
groupshared uint types[43],roots[7],sizes[7],parts[7],starts[7];
groupshared uint landCount,coreCount,regions;
void unite(uint i,uint j) {
    [allow_uav_condition] while (i!=j) {
        uint hi=max(i,j),lo=min(i,j),v=cells[hi];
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
// Stable top-six selection. Prefer lower roots on ties. The union
// parent is no longer needed after each tile saved its root to u0.
groupshared uint winners[7];
void rankCores(uint base,uint t) {
    if (t<7) winners[t]=0;
    for (uint i=t;i<N;i+=256) {
        uint v=cells[i],kind=v&255;
        uint key=kind!=2 && (v>>8)==i ? (work[base+i]<<13)|(8191-i) : 0;
        cells[i]=(key<<2)|kind;
    }
    GroupMemoryBarrierWithGroupSync();
    uint limit=0xffffffff;
    [loop] for (uint k=0;k<1+(upstreamLength-8)/3;++k) {
        uint local=0;
        for (uint i=t;i<N;i+=256) {
            uint key=cells[i]>>2;
            if (key<limit) local=max(local,key);
        }
        if (local) InterlockedMax(winners[k],local);
        GroupMemoryBarrierWithGroupSync();
        limit=winners[k];
    }
}
void chooseCores() {
    uint target=1+(upstreamLength-8)/3;
    for (uint k=0;k<7;++k) {
        sizes[k]=winners[k]>>13;
        parts[k]=1;
        roots[k]=8191-(winners[k]&8191);
    }
    coreCount=0;
    if (!landCount) return;
    uint limit=landCount/target/3;
    if (sizes[0]<limit) {
        if (!sizes[target-1]) return;
        limit=sizes[target-1];
    }
    uint count=0;
    [loop] while (count<target && sizes[count]>limit) ++count;
    coreCount=max(1u,count);
    [loop] for (uint extra=count;extra<target;++extra) {
        ++parts[0];
        [loop] for (uint j=1;j<coreCount;++j) {
            uint n=sizes[j-1],p=parts[j-1],id=roots[j-1];
            if (n*parts[j]>sizes[j]*p) break;
            sizes[j-1]=sizes[j];parts[j-1]=parts[j];roots[j-1]=roots[j];
            sizes[j]=n;parts[j]=p;roots[j]=id;
        }
    }
}
// The FIFO lives in the high 13 bits. The low 11 bits hold a settled
// rank (0..7), an in-flight priority (8..1543), or an unclaimed tile.
static const uint LABEL=2047, RANK=7<<11, PEAK=1<<14, SEA=1<<15;
static const uint MATCH=1<<16, EDGE=1<<17, QUEUE=8191u<<19;
groupshared uint sums[256],blocks[16],total;

uint prefix(uint t,uint count) {
    sums[t]=count;
    GroupMemoryBarrierWithGroupSync();
    uint j=t&15,g=t>>4,local=0;
    [unroll] for (uint k=0;k<16;++k) local+=k<j ? sums[16*g+k] : 0;
    if (j==15) blocks[g]=local+count;
    GroupMemoryBarrierWithGroupSync();
    uint prior=0;
    [unroll] for (uint k=0;k<16;++k) prior+=k<g ? blocks[k] : 0;
    if (t==255) total=prior+local+count;
    GroupMemoryBarrierWithGroupSync();
    return local+prior;
}
uint at(uint pos) {return cells[pos]>>19;}
void enqueue(uint pos,uint i) {
    cells[pos]=(cells[pos]&~QUEUE)|(i<<19);
}
void mark(uint i,uint v) {cells[i]=(cells[i]&~LABEL)|v;}
// Stable compaction of up to 28 consecutive tiles per thread.
uint append(uint t,uint flag,uint tail) {
    uint span=(N+255)/256,begin=t*span,end=min(begin+span,N);
    uint bits=0;
    [loop] for (uint i=begin;i<end;++i)
        if ((cells[i]&flag)==flag) bits|=1u<<(i-begin);
    uint pos=tail+prefix(t,countbits(bits));
    [loop] while (bits) {
        enqueue(pos++,begin+firstbitlow(bits));
        bits&=bits-1;
    }
    GroupMemoryBarrierWithGroupSync();
    return tail+total;
}
bool boundary(uint i,uint mask) {
    [unroll] for (uint d=0;d<6;++d) {
        int j=adj(i,d);
        if (j>=0 && !(cells[max(j,0)]&mask)) return true;
    }
    return false;
}
// Process a prefix of the queue simultaneously. Minimum (parent position,
// direction) wins the same destination as an ordered scalar flood. Compact
// winning edges in that order, including when a chunk spans two BFS levels.
uint spread(uint t,uint tail) {
    static const uint dirs[6]={0,4,2,3,1,5};
    // At most N distinct tiles and seven duplicate seed entries.
    uint head=0;
    [loop] while (head<tail && tail<=N+7) {
        uint n=min(tail-head,256u),i=at(head+min(t,n-1)),rank=cells[i]&LABEL;
        uint key=8+t*6;
        int dest[6];
        [unroll] for (uint d=0;d<6;++d) {
            int j=adj(i,dirs[d]);
            dest[d]=j;
            if (t<n && j>=0) {
                uint old=cells[j];
                if ((old&LABEL)>key+d) InterlockedMin(cells[j],(old&~LABEL)|(key+d));
            }
        }
        GroupMemoryBarrierWithGroupSync();
        uint wins=0;
        [unroll] for (uint d=0;d<6;++d)
            if (dest[d]>=0 && (cells[max(0,dest[d])]&LABEL)==key+d) wins|=1<<d;
        uint pos=tail+prefix(t,countbits(wins));
        [unroll] for (uint d=0;d<6;++d) if (wins&(1<<d)) mark(dest[d],rank);
        GroupMemoryBarrierWithGroupSync();
        [unroll] for (uint d=0;d<6;++d) if (wins&(1<<d)) enqueue(pos++,dest[d]);
        head+=n;
        tail+=total;
        GroupMemoryBarrierWithGroupSync();
    }
    return tail;
}
void splitCore(uint base,uint k,uint t) {
    uint mask=1u<<k;
    uint chosen=0;
    for (uint i=t;i<N;i+=256) {
        uint v=cells[i]&~(MATCH|EDGE|LABEL);
        if (work[base+4*N+i]&mask) v|=MATCH;
        cells[i]=v;
    }
    AllMemoryBarrierWithGroupSync();
    if (parts[k]>1) {
        for (uint i=t;i<N;i+=256) if ((cells[i]&MATCH) && boundary(i,MATCH))
            InterlockedOr(cells[i],EDGE);
        GroupMemoryBarrierWithGroupSync();
        uint edges=append(t,EDGE,0);
        [loop] for (uint r=0;r<parts[k] && edges;++r) {
            for (uint i=t;i<N;i+=256) {
                uint v=cells[i];
                if (v&MATCH) mark(i,(v&EDGE) ? 1 : LABEL);
            }
            GroupMemoryBarrierWithGroupSync();
            if (t<chosen) mark(starts[t],1);
            GroupMemoryBarrierWithGroupSync();
            if (t<chosen) enqueue(edges+t,starts[t]);
            GroupMemoryBarrierWithGroupSync();
            uint tail=spread(t,edges+chosen);
            uint last=at(tail-1);
            bool used=false;
            [unroll] for (uint j=0;j<7;++j) if (j<chosen && starts[j]==last) used=true;
            GroupMemoryBarrierWithGroupSync();
            if (used) break;
            if (!t) starts[chosen]=last;
            ++chosen;
            GroupMemoryBarrierWithGroupSync();
        }
    }
    if (!chosen) {
        bool mountains=(cells[roots[k]]&PEAK)!=0;
        GroupMemoryBarrierWithGroupSync();
        if (!mountains) {
            for (uint i=t;i<N;i+=256) if (cells[i]&MATCH)
                cells[i]=(cells[i]&~RANK)|((regions+1)<<11);
            GroupMemoryBarrierWithGroupSync();
            if (!t) ++regions;
        }
    } else {
        for (uint i=t;i<N;i+=256) mark(i,(cells[i]&MATCH) ? LABEL : 0);
        GroupMemoryBarrierWithGroupSync();
        if (t<chosen) mark(starts[t],regions+t+1);
        GroupMemoryBarrierWithGroupSync();
        if (t<chosen) enqueue(t,starts[t]);
        GroupMemoryBarrierWithGroupSync();
        spread(t,chosen);
        for (uint i=t;i<N;i+=256) {
            uint v=cells[i]&LABEL;
            if (v && v!=LABEL) cells[i]=(cells[i]&~RANK)|(v<<11);
        }
        GroupMemoryBarrierWithGroupSync();
        if (!t) regions+=chosen;
    }
    GroupMemoryBarrierWithGroupSync();
}
// Unrestricted floods have a closed-form distance: the first labelled
// ring wins. Within that ring the first source in the scalar queue wins.
// Query only island centroids and remaining unlabelled land/lake tiles.
uint closest(uint origin,bool islands) {
    int x=int(origin%W),y=int(origin/W),w=int(W);
    [loop] for (int d=0;d<=int(W+H);++d) {
        uint best=0xffffffff;
        [loop] for (int r=max(-d,-y);r<=min(d,int(H)-1-y);++r) {
            int left=max(-d,-d-r),right=min(d,d-r);
            int row=(y+r)*w,shift=x+(y+r)/2-y/2;
            // Horizontal sides contribute whole rows, all others two endpoints.
            int stride=abs(r)==d ? 1 : right-left;
            [loop] for (int q=left;q<=right;q+=stride) {
                int xx=q+shift;
                if (wrapX) xx+=xx<0 ? w : xx>=w ? -w : 0;
                if (xx<0 || xx>=w) continue;
                uint i=row+xx,v=cells[i],rank=(v&RANK)>>11;
                if (rank && (!islands || !(v&PEAK))) best=min(best,islands ? rank : (i<<3)|rank);
            }
        }
        if (best!=0xffffffff) return best&7;
    }
    return 0;
}
[numthreads(256,1,1)]
void continentStage(uint3 group:SV_GroupID,uint t:SV_GroupIndex) {
    uint m=group.x+header[1537],base=m*42500,rec=recordBase(m);
    if (!t) {
        uint state=live[rec+49];
        if (scriptID!=MIRROR) {
            [loop] for (uint i=0;i<43;++i) types[i]=i+1;
            [loop] for (uint i=0;i<43;++i) {
                uint j=i+random(state,43-i),v=types[i];
                types[i]=types[j];types[j]=v;
            }
            live[rec+49]=state;
        }
        landCount=0;regions=0;
    }
    for (uint i=t;i<N;i+=256) {
        uint v=terrain(m,i);
        cells[i]=(i<<8)|(v>=15 ? 2 : uint(v%3==2));
        work[base+i]=0;work[base+N+i]=0;work[base+2*N+i]=0;
    }
    AllMemoryBarrierWithGroupSync();
    uint lands=0;
    for (uint i=t;i<N;i+=256) {
        uint kind=cells[i]&255;
        lands+=uint(kind!=2);
        [unroll] for (uint d=0;d<3;++d) {
            int j=adj(i,d);
            if (j>=0 && (cells[max(j,0)]&255)==kind) unite(i,j);
        }
    }
    InterlockedAdd(landCount,lands);
    GroupMemoryBarrierWithGroupSync();
    for (uint i=t;i<N;i+=256) {
        uint root=cells[i]>>8;
        [loop] while ((cells[root]>>8)!=root) root=cells[root]>>8;
        work[base+3*N+i]=root;
        InterlockedAdd(work[base+root],1);
        InterlockedAdd(work[base+N+root],i%W-(i/W)/2);
        InterlockedAdd(work[base+2*N+root],i/W);
    }
    AllMemoryBarrierWithGroupSync();
    if (scriptID!=MIRROR) rankCores(base,t);
    if (!t) {
        live[rec+51]=landCount;
        if (scriptID!=MIRROR) chooseCores();
        else coreCount=0;
    }
    GroupMemoryBarrierWithGroupSync();
    for (uint i=t;i<N;i+=256) {
        uint root=work[base+3*N+i],kind=cells[i]&3;
        uint flags=kind==2 ? SEA : kind ? PEAK : 0;
        uint membership=0;
        if (kind!=2) {
            [loop] for (uint k=0;k<coreCount;++k) {
                uint n=0;
                if (parts[k]>1 && roots[k]!=root) {
                    [unroll] for (uint d=0;d<6;++d) {
                        int j=adj(i,d);
                        n+=uint(j>=0 && work[base+3*N+max(0,j)]==roots[k]);
                    }
                }
                if (roots[k]==root || n>=5) membership|=1u<<k;
            }
        }
        cells[i]=flags;
        work[base+4*N+i]=membership;
    }
    AllMemoryBarrierWithGroupSync();
    [loop] for (uint k=0;k<coreCount;++k) splitCore(base,k,t);

    // Sample the same immutable core labels for every island centroid.
    for (uint i=t;i<N;i+=256) {
        uint root=work[base+3*N+i],rank=(cells[i]&RANK)>>11;
        int n=work[base+root];
        if (!rank && !(cells[i]&(PEAK|SEA))) {
            int y=int(work[base+2*N+root])/n;
            int center=cellAt(asint(work[base+N+root])/n+y/2,y);
            if (center>=0 && regions) rank=closest(center,true);
        }
        work[base+4*N+i]=rank;
    }
    AllMemoryBarrierWithGroupSync();
    for (uint i=t;i<N;i+=256) cells[i]=(cells[i]&~RANK)|(work[base+4*N+i]<<11);
    GroupMemoryBarrierWithGroupSync();

    for (uint i=t;i<N;i+=256) {
        uint v=terrain(m,i),rank=(cells[i]&RANK)>>11;
        bool lake=v>=15 && work[base+work[base+3*N+i]]<=9;
        if (regions && !rank && (v<15 || lake)) rank=closest(i,false);
        uint id=(rank && (v<15 || lake)) ? types[max(1u,rank)-1] : 0;
        live[edits(m)+i]=(id<<4)|(lake ? 4 : 0)|((cells[i]&PEAK) ? 8 : 0)|(v%3);
    }
}

// The script iterates positive dense keys first, then hash slots. A resize
// re-inserts the previous slots in reverse order. At most seven keys exist.
groupshared uint present[44],keys[8],slots[8],previous[8],order[8];
groupshared uint first[44],last[44],counts[44],borderCount;
void insertKey(uint key,uint extent,uint size) {
    if (key && key<=extent) return;
    uint mask=size-1,pos=key&mask;
    if (slots[pos]!=255) {
        uint vacant=mask;
        [loop] while (vacant && slots[vacant]!=255) --vacant;
        if ((slots[pos]&mask)!=pos) slots[vacant]=slots[pos];
        else pos=vacant;
    }
    slots[pos]=key;
}
uint tableOrder() {
    uint count=0,extent=0,size=0,used=0;
    [loop] for (uint id=0;id<43;++id) if (present[id+1]) keys[count++]=id;
    [loop] for (uint k=0;k<count;++k) {
        uint key=keys[k];
        if (key && key<=extent) continue;
        if (used==size) {
            [loop] for (uint n=1;n<=2*(k+1);n*=2) {
                uint freq=0;
                [loop] for (uint i=0;i<=k;++i) freq+=uint(keys[i] && keys[i]<=n);
                if (freq*2>n) extent=n;
            }
            uint capacity=0;
            [loop] for (uint i=0;i<=k;++i) capacity+=uint(!keys[i] || keys[i]>extent);
            uint oldSize=size;
            size=capacity ? 1 : 0;
            [loop] while (size<capacity) size*=2;
            [unroll] for (uint i=0;i<8;++i) {previous[i]=slots[i];slots[i]=255;}
            [loop] while (oldSize) {
                --oldSize;
                if (previous[oldSize]!=255) insertKey(previous[oldSize],extent,size);
            }
            used=capacity;
        } else ++used;
        insertKey(key,extent,size);
    }
    uint j=0;
    [loop] for (uint i=0;i<count;++i) if (keys[i] && keys[i]<=extent) order[j++]=keys[i]+1;
    [loop] for (uint i=0;i<size;++i) if (slots[i]!=255) order[j++]=slots[i]+1;
    return j;
}
static const uint WATER=1024, NEAR=2048, FAR=4096;
uint continent(uint i) {return (cells[i]>>4)&63;}
uint distanceToBorder(uint i) {
    if ((cells[i]&WATER) || !continent(i)) return 4;
    uint best=4;
    [loop] for (int q=-3;q<=3;++q) [loop] for (int r=-3;r<=3;++r) {
        uint d=normHex(q,r);
        if (d>=best) continue;
        int j=axial(i,q,r);
        if (j>=0 && !(cells[max(j,0)]&WATER) && continent(max(j,0))!=continent(i)) best=d;
    }
    return best;
}
void erupt(uint i) {
    cells[i]|=4;
    int w=W,y=i/W,x=int(i%W)-y/2;
    [loop] for (int r=max(-4,-y);r<=min(4,int(H)-1-y);++r) {
        int row=(y+r)*w,shift=x+(y+r)/2;
        [loop] for (int q=max(-4,-4-r);q<=min(4,4-r);++q) {
            int col=q+shift;
            if (wrapX) col+=col<0 ? w : col>=w ? -w : 0;
            if (col>=0 && col<w) cells[row+col]|=normHex(q,r)<=3 ? NEAR|FAR : FAR;
        }
    }
}
// Each mask describes a 32-row segment of one column. Bits 16..18
// cache the adjacent peak count; only actual relief changes update it.
groupshared uint eligible[318];
void changeRelief(uint i,uint v,uint relief) {
    cells[i]=(v&~3u)|relief;
    if (((v&3)==2)!=(relief==2)) {
        [unroll] for (uint dir=0;dir<6;++dir) {
            int j=adj(i,dir);
            if (j>=0) cells[j]+=relief==2 ? 65536u : (0u-65536u);
        }
    }
}
uint draw(inout uint state,inout uint calls,uint bound) {
    ++calls;
    return random(state,bound);
}
// Sparse corrections at exact integer thresholds, computed once per profile
// with the host's binary64 expression. Other results use integer arithmetic.
Buffer<uint> corrections : register(t7);
uint adjustments(uint age,uint lands,uint borders) {
    uint key=age*(N+1)+lands;
    uint end=corrections[key+1];
    [loop] for (uint j=corrections[key];j<end;++j) {
        uint v=corrections[j];
        if ((v>>3)==borders) return v&7;
    }
    return 0;
}
// The high 13 bits form ordered linked lists of isolated peaks. Removing
// an entry preserves the order of every other entry, including blocked ones.
void linkTo(uint i,uint j) {cells[i]=(cells[i]&0x7ffff)|(j<<19);}
void volcanoWalk(uint m) {
    uint rec=recordBase(m),lands=live[rec+51];
    if (!lands || scriptID==MIRROR) return;
    uint age=live[rec+48],state=live[rec+49],calls=0;
    bool primal=scriptID==PRIMAL;
    uint denom=50*(primal ? 5-age/2 : 8-age),num=lands*(primal ? 4 : 1);
    uint diff=adjustments(age,lands,borderCount);
    uint scale=borderCount*3*denom;
    uint bounds[4]={0,scale*7/(20*num)-(diff&1),scale/(2*num)-((diff>>1)&1),
                    scale*3/(4*num)-(diff>>2)};
    static const uint peaks[4]={0,42,24,6},slopes[4]={0,50,40,30};
    uint placed=0,total=0;
    uint segments=(H+31)/32;
    [loop] for (uint x=0;x<W;++x) [loop] for (uint s=0;s<segments;++s) {
        uint bits=eligible[3*x+s];
        [loop] while (bits) {
            uint i=x+(32*s+firstbitlow(bits))*W;
            bits&=bits-1;
            uint v=cells[i],neighborsPeak=(v>>16)&7;
            if ((v&NEAR) || neighborsPeak==6) continue;
            uint d=(v>>13)&7;
            if (d==4) {
                uint id=continent(i);
                if (id && (v&8) && (neighborsPeak==0 || neighborsPeak==2 || neighborsPeak==3)) {
                    if (counts[id]) linkTo(last[id],i);
                    else first[id]=i;
                    last[id]=i;
                    ++counts[id];++total;
                }
            } else if (!draw(state,calls,bounds[d])) {
                changeRelief(i,v,2);
                erupt(i);++placed;
            } else if (draw(state,calls,100)<peaks[d]) {
                changeRelief(i,v,2);
            } else if (draw(state,calls,100)<slopes[d]) {
                changeRelief(i,v,1);
            }
        }
    }
    if (apocalypse && !primal) num=2*num+2*denom;
    if (num>denom*placed && total) {
        uint remaining=num-denom*placed;
        uint len=tableOrder();
        [loop] for (uint k=0;k<len;++k) {
            uint id=order[k],n=counts[id],added=0;
            uint quota=remaining*n;
            // An exact integer quota can round upwards. Subtracting placed
            // is exact; test whether the product rounds above that integer
            // times total. One ulp there suffices to round the quotient up.
            if (n && quota%(denom*total)==0) {
                uint error=corrections[(8+age)*(N+1)+1+lands];
                uint unit=1u<<firstbithigh(quota/denom);
                if (2*error*n>denom*unit) ++quota;
            }
            [loop] while (n) {
                uint pos=draw(state,calls,n),i=first[id],prev=i;
                [loop] for (uint j=0;j<pos;++j) {prev=i;i=cells[i]>>19;}
                if (pos) linkTo(prev,cells[i]>>19);
                else first[id]=cells[i]>>19;
                --n;
                if (added*denom*total<quota && !(cells[i]&FAR)) {
                    erupt(i);++added;
                }
            }
        }
    }
    live[rec+49]=state;
    live[rec+50]=calls;
}
[numthreads(256,1,1)]
void volcanoStage(uint3 group:SV_GroupID,uint t:SV_GroupIndex) {
    uint m=group.x+header[1537];
    if (scriptID==MIRROR) return;
    if (t<44) {present[t]=0;counts[t]=0;}
    for (uint j=t;j<3*W;j+=256) eligible[j]=0;
    if (t<8) slots[t]=255;
    if (!t) borderCount=0;
    GroupMemoryBarrierWithGroupSync();
    for (uint i=t;i<N;i+=256) {
        cells[i]=live[edits(m)+i]|(terrain(m,i)>=15 ? WATER : 0);
        InterlockedOr(present[continent(i)],1);
    }
    GroupMemoryBarrierWithGroupSync();
    uint hits=0;
    for (uint i=t;i<N;i+=256) {
        uint d=distanceToBorder(i);
        hits+=uint(d<=3);
        uint n=0;
        if (d<=3 || (!(cells[i]&WATER) && (cells[i]&8) && continent(i))) {
            uint y=i/W;
            InterlockedOr(eligible[3*(i%W)+y/32],1u<<(y&31));
        }
        [unroll] for (uint dir=0;dir<6;++dir) {
            int j=adj(i,dir);
            n+=uint(j>=0 && (cells[max(j,0)]&(WATER|3))==2);
        }
        work[m*42500+i]=d|(n<<3);
    }
    InterlockedAdd(borderCount,hits);
    AllMemoryBarrierWithGroupSync();
    for (uint i=t;i<N;i+=256) cells[i]|=work[m*42500+i]<<13;
    GroupMemoryBarrierWithGroupSync();
    if (!t) volcanoWalk(m);
    GroupMemoryBarrierWithGroupSync();
    for (uint i=t;i<N;i+=256) live[edits(m)+i]=cells[i]&1023;
}
