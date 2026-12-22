// Included by hd.cpp. LGT1 is little-endian, tied to the unmodified GRP CRC.
struct HdLocalLamp
{
    uint32 chunk, index, type, flags; // low bits: car diffuse, world diffuse, car specular, spot
    float position[3], radius, axis[3], outer, color[3], power;
    float falloff, specular, inner, size, glow;
};
static_assert(sizeof(HdLocalLamp) == 84, "LGT1 record layout");
static HdLocalLamp localLamps[1024];
static uint32 localCount;
struct LocalSlot { uint32 id; float fade; };
static LocalSlot localSlots[2][44]; // 8 scenery + 9 cars x 4
static int localUsed[2][10];

// Visibility entries contain 10-bit chunk indices. Cache reach across chunk seams.
struct LocalReach { uint32 bits[32]; };
static LocalReach localReach[1024], localPrevious[2];
static uint16 localCandidates[2][1024], localOwnerTable[2048];
static uint32 localCandidateCount[2];
static const void *localOwners[1024];
static float localRadiusSquared[1024], localCarLimitSquared[1024];
static float localShadowLimitSquared[1024];
static bool localIndexed;

static void local_clear()
{
    localCount = 0;
    localIndexed = false;
    memset(localCandidateCount, 0, sizeof(localCandidateCount));
    memset(localPrevious, 0, sizeof(localPrevious));
    memset(localSlots, 0, sizeof(localSlots));
    memset(localUsed, 0, sizeof(localUsed));
}

static void local_load(const char *path, const void *grp, uint32 bytes)
{
    FILE *stream = 0;
    if (!openfile(path, 1, &stream))
        return;
    struct { char magic[8]; uint32 crc, count, sum; } h = {};
    bool ok = xport_fread(&h, 1, sizeof(h), stream) == sizeof(h) &&
        !memcmp(h.magic, "NFS4LGT1", 8) && h.count <= 1024 && h.crc == hd_track_crc(grp, bytes);
    if (ok)
    {
        size_t length = h.count * sizeof(HdLocalLamp);
        ok = xport_fread(localLamps, 1, length, stream) == length && fseek(stream, 0, SEEK_END) == 0 && ftell(stream) == (long)(sizeof(h)+length) &&
             h.sum == hd_track_crc(localLamps, length);
    }
    fclose(stream);
    if (!ok) return;
    for (uint32 i = 0; i < h.count; ++i)
    {
        const HdLocalLamp &l = localLamps[i];
        float fields[17];
        memcpy(fields, &l.position, sizeof(fields));
        for (int j = 0; j < 17; ++j)
            if (!(fabsf(fields[j]) <= 10000000)) return;
        if (l.flags > 15 || l.radius <= 0 || l.power < 0 || l.power > 100 ||
            l.falloff < 0.1f || l.falloff > 16 || l.size < 0 || l.size > 10 || l.glow < 0 || l.glow > 10 ||
            l.specular < 0 || l.specular > 10 || l.outer < -1 || l.inner > 1 || l.inner < l.outer)
            return;
        for (int j = 0; j < 3; ++j)
            if (l.color[j] < 0 || l.color[j] > 1 || fabsf(l.axis[j]) > 1.001f) return;
    }
    localCount = h.count;
}

static uint32 local_hash(const void *owner)
{
    size_t address = (size_t)owner;
    return (uint32)(((address >> 4) ^ (address >> 15)) & 2047);
}

static void local_index()
{
    memset(localReach, 0, sizeof(localReach));
    memset(localOwnerTable, 0, sizeof(localOwnerTable));
    for (uint32 i = 0; i < localCount; ++i)
    {
        const HdLocalLamp &l = localLamps[i];
        if (l.chunk < (uint32)worldChunkCount)
        {
            Group *group = Track::chunkList[l.chunk].sfxBuf;
            if (group && l.index < (uint32)group->m_num_elements && (l.size != 1 || l.glow != 1))
            {
                const void *owner = reinterpret_cast<const Trk::SFX *>(group + 1) + l.index;
                uint32 key = local_hash(owner);
                while (localOwnerTable[key]) key = (key + 1) & 2047;
                localOwnerTable[key] = (uint16)(i+1);
                localOwners[i] = owner;
            }
        }
        if (!(l.flags & 7) || l.power <= 0) continue;
        localRadiusSquared[i] = l.radius*l.radius;
        // Ignore the outer fringe below one 8-bit intensity step. Include the
        // vehicle bounds so the leading edge starts casting before the center.
        float peak = l.power * fmaxf(l.color[0], fmaxf(l.color[1], l.color[2]));
        float reach = 0;
        if (peak > 1.0f/255)
        {
            // The port has no powf. Round the reciprocal exponent up to 1/4096
            // and evaluate x^(1/falloff) once at load time by successive roots.
            uint32 exponent = (uint32)ceil(4096.0f / l.falloff);
            float x = 1/(255*peak), cutoff = 1;
            for (uint32 k=0; k<(exponent >> 12); ++k) cutoff *= x;
            for (uint32 bit=2048; bit; bit >>= 1)
            {
                x = sqrtf(x);
                if (exponent & bit) cutoff *= x;
            }
            reach = l.radius * (1-cutoff) + 192;
        }
        localShadowLimitSquared[i] = reach * reach;
        localCarLimitSquared[i] = (l.radius+192)*(l.radius+192);
        float nearest = 1e30f;
        int closest = -1;
        for (int c = 0; c < worldChunkCount && c < 1024; ++c)
        {
            const HdWorldChunk &mesh = worldChunks[c];
            float distance2 = 0, center2 = 0;
            for (int axis = 0; axis < 3; ++axis)
            {
                float p = l.position[axis] - mesh.center.v[axis];
                center2 += p*p;
                if (mesh.boundsValid)
                    p -= fminf(mesh.boundsMax.v[axis], fmaxf(mesh.boundsMin.v[axis], p));
                distance2 += p*p;
            }
            if (center2 < nearest) { nearest = center2; closest = c; }
            if ((uint32)c == l.chunk || distance2 <= localCarLimitSquared[i])
                localReach[c].bits[i/32] |= 1u << (i%32);
        }
        // Free lights and displaced lamps may sit outside the road mesh.
        if (closest >= 0) localReach[closest].bits[i/32] |= 1u << (i%32);
    }
    localIndexed = true;
}

static void local_active(int view, const HdViewPose &pose)
{
    if (!localIndexed) local_index();
    LocalReach active = {};
    int source = pose.world.chunk;
    uint32 words = (localCount+31)/32;
    if (source >= 0 && source < worldChunkCount && Track::gInViewList && Track::gInViewCount &&
        Track::gInViewCount[source] <= Track::MaxVisibleChunks)
    {
        for (int j = 0; j < Track::gInViewCount[source]; ++j)
        {
            uint16 entry = Track::gInViewList[source][j];
            int c = entry & 1023;
            // Keep chunks contributing either terrain or scenery.
            if (c >= worldChunkCount || ((entry & 0x2800) && (entry & 0x4800))) continue;
            float dx = worldChunks[c].center.x - pose.pose.position.x;
            float dz = worldChunks[c].center.z - pose.pose.position.z;
            if (dx*dx + dz*dz > pose.world.chunkFarSquared*4) continue;
            for (uint32 k = 0; k < words; ++k)
                active.bits[k] |= localReach[c].bits[k];
        }
    }
    else
        memset(&active, 255, sizeof(active));
    if (!memcmp(&active, localPrevious+view, sizeof(active))) return;
    localPrevious[view] = active;
    uint32 used = 0;
    for (uint32 k = 0; k < words; ++k)
    {
        uint32 bits = active.bits[k];
        for (uint32 i = k*32; bits && i < localCount; ++i, bits >>= 1)
            if (bits & 1) localCandidates[view][used++] = (uint16)i;
    }
    localCandidateCount[view] = used;
}

static const HdLocalLamp *local_sprite(const PreparedTrackHalo *source)
{
    if (!localIndexed || source->objectHalo || !source->owner) return 0;
    uint32 key = local_hash(source->owner);
    while (localOwnerTable[key])
    {
        uint32 i = localOwnerTable[key]-1;
        if (localOwners[i] == source->owner && localLamps[i].type == (uint32)source->type)
            return &localLamps[i];
        key = (key+1) & 2047;
    }
    return 0;
}

static VEC3F localCarCenters[9];
static bool localCarValid[9];

static int local_shadow(int view, uint32 id)
{
    if (!hd_gpu_shadows_enabled) return 0;
    const HdLocalLamp &l = localLamps[id-1];
    for (int car=0; car<9; ++car)
    {
        if (!localCarValid[car]) continue;
        float d2 = 0, cone = 0;
        for (int k=0; k<3; ++k)
        {
            float d = localCarCenters[car].v[k] - l.position[k];
            d2 += d*d;
            cone += d*l.axis[k];
        }
        if (d2 >= localShadowLimitSquared[id-1]) continue;
        if ((l.flags & 8) && cone + 384 < sqrtf(d2)*l.outer) continue;
        HdLightingLamp lamp = {};
        memcpy(&lamp.position, l.position, sizeof(l.position));
        if (l.flags & 8) memcpy(&lamp.direction, l.axis, sizeof(l.axis));
        else lamp.direction.y = -1;
        lamp.range = l.radius;
        lamp.owner = -1;
        lamp.active = true;
        return hd_lighting_local_shadow(view, id, lamp, (l.flags & 8) ? l.outer : 0);
    }
    return 0;
}

// Keep slots stable through changes of rank. Fade departures before reusing a slot.
static void local_select(int view, int receiver, const MATRIXF &frame, float range)
{
    bool car = receiver != 0;
    if (car) memcpy(&localCarCenters[receiver-1], frame.t, 3*sizeof(float));
    int count = car ? 4 : 8, base = car ? 8 + (receiver-1)*4 : 0;
    uint32 best[8] = {};
    float scores[8] = {};
    LocalSlot *slots = localSlots[view] + base;
    for (uint32 candidate = 0; candidate < localCandidateCount[view]; ++candidate)
    {
        uint32 i = localCandidates[view][candidate];
        const HdLocalLamp &l = localLamps[i];
        if (!(l.flags & (car ? 5 : 2)) || l.power <= 0) continue;
        float d2 = 0, z = 0, cone = 0;
        for (int j = 0; j < 3; ++j)
        {
            float d = l.position[j] - frame.t[j];
            d2 += d*d;
            if (!car) z += d * frame.m[j][2];
            else if (l.flags & 8) cone -= d * l.axis[j];
        }
        float limit = l.radius + range;
        if (d2 >= (car ? localCarLimitSquared[i] : limit*limit) || (!car && z < -l.radius)) continue;
        if (car && (l.flags & 8) && cone + range*2 < sqrtf(d2)*l.outer) continue;
        float score = l.power / (1 + d2/localRadiusSquared[i]);
        for (int j = 0; j < count; ++j)
            if (slots[j].id == i+1) score *= 1.1f;
        for (int j = 0; j < count; ++j)
            if (score > scores[j])
            {
                for (int k = count-1; k > j; --k) { best[k]=best[k-1]; scores[k]=scores[k-1]; }
                scores[j]=score; best[j]=i+1;
                break;
            }
    }
    for (int j = 0; j < count; ++j)
    {
        LocalSlot &s = slots[j];
        if (!s.id) continue;
        int k = 0;
        while (k < count && best[k] != s.id) ++k;
        if (k < count) { best[k] = 0; s.fade = fminf(1, s.fade + .12f); }
        else if ((s.fade -= .12f) <= 0) s = {};
    }
    int used = 0;
    for (int j = 0; j < count; ++j)
    {
        LocalSlot &s = slots[j];
        if (!s.id)
            for (int k = 0; k < count; ++k)
                if (best[k]) { s.id = best[k]; best[k] = 0; s.fade = .12f; break; }
        if (!s.id) continue;
        const HdLocalLamp &l = localLamps[s.id-1];
        float (*dst)[4] = hd_local_record(view, base + used++);
        memcpy(dst[0], l.position, 3*sizeof(float)); dst[0][3] = l.radius;
        memcpy(dst[1], l.axis, 3*sizeof(float)); dst[1][3] = (l.flags & 8) ? l.outer : -2;
        for (int k = 0; k < 3; ++k) dst[2][k] = l.color[k] * l.power * s.fade;
        dst[2][3] = l.falloff;
        dst[3][0] = l.inner;
        dst[3][1] = car && (l.flags & 4) ? l.specular : 0;
        dst[3][2] = car && !(l.flags & 1) ? 0 : 1;
    }
    // World lights only lose their own direct contribution.
    if (!car && hd_gpu_shadows_enabled)
    {
        int row = 0;
        for (int j=0; j<count; ++j)
            if (slots[j].id)
                hd_local_record(view, row++)[3][3] = (float)local_shadow(view, slots[j].id);

        // Vehicles Only uses baked road lighting. Reuse the car's faded light
        // without adding diffuse energy or displacing any actual world light.
        uint32 seen[8] = {};
        int seenCount = 0;
        for (int k=0; k<9 && used<count; ++k)
        {
            int carRow = 8+k*4;
            for (int j=0; j<4 && used<count; ++j)
            {
                uint32 id = localSlots[view][8+k*4+j].id;
                if (!id) continue;
                float (*source)[4] = hd_local_record(view, carRow++);
                if ((localLamps[id-1].flags & 3) != 1) continue;
                int idx = 0;
                while (idx<seenCount && seen[idx]!=id) ++idx;
                if (idx<seenCount) continue;
                int matrix = local_shadow(view,id);
                if (!matrix) continue;
                seen[seenCount++] = id;
                float (*dst)[4] = hd_local_record(view,used++);
                memcpy(dst,source,4*4*sizeof(float));
                dst[3][2] = 0;
                dst[3][3] = (float)matrix;
            }
        }
    }
    localUsed[view][receiver] = used;
}
