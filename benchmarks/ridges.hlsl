// Two 128 x 64 ridge fields per Lakes seed. Each column forms a group.
// The CPU advances past variable-length plate placement. Each cell can now
// jump directly to its 13 draws, preserving the reference's column order.
Buffer<uint> inputData : register(t0);
Buffer<uint2> jumpTable : register(t1);
RWBuffer<uint> outputData : register(u0);
groupshared uint values[64];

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
void main(uint3 group : SV_GroupID, uint y : SV_GroupIndex) {
    uint base = group.y * 2101;
    uint i = group.x*64 + y;
    uint2 jump = jumpTable[i];
    uint state = inputData[base]*jump.x + jump.y;
    int best = 1073741824, second = best;
    [loop] for (int k=0;k<13;++k) {
        uint p = base + 1 + 4*k;
        int dx = (int)group.x - (int)(y/2) - asint(inputData[p]);
        int dy = (int)y - asint(inputData[p+1]);
        int meta = (int)inputData[p+3];
        int side = meta & 7, strength = meta >> 3;
        int d = max(abs(dx),max(abs(dy),abs(dx+dy)));
        state = 1103515245u*state+12345u;
        d += asint(inputData[p+2]) + (int)(((state>>16)*3u)>>16);
        if (strength) {
            int dir = sector(dx,dy);
            if (dir == side) d += strength;
            else if (dir >= 0 && (dir+3)%6 == side) d -= strength;
        }
        d = max(d,1);
        second = min(second,max(best,d));
        best = min(best,d);
    }
    uint h = (inputData[base+53+i/4] >> (8*(i%4))) & 255;
    uint ridge = 255u*(uint)best/(uint)second;
    values[y] = (ridge*10 + h*5)/15;
    GroupMemoryBarrierWithGroupSync();
    if (y < 16) {
        uint j = 4*y;
        outputData[group.y*2048+group.x*16+y] =
            values[j] | values[j+1]<<8 | values[j+2]<<16 | values[j+3]<<24;
    }
}
