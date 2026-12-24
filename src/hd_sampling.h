#ifndef HD_SAMPLING_H
#define HD_SAMPLING_H

#include "vid_psx_sampling.h"
#include "game/psx/draw.h"

struct HdTextureRegion
{
    uint16 x;
    uint16 y;
    uint16 width;
    uint16 height;
};

enum HdTextureCategory
{
    HD_FILTER_WORLD = 1,
    HD_FILTER_CAR = 2,
    HD_FILTER_SKY = 4,
    HD_FILTER_FRONTEND_CAR = 8,
    HD_FILTER_BACKDROP = 16,
    HD_FILTER_SMOKE = 32,
    HD_FILTER_ALL = 63
};

extern uint32 hd_texture_filtering_enabled;

void hd_texture_loaded(const Draw::tPixMap *pixmap, sint32 x, sint32 y, sint32 width, sint32 height, sint32 storageX, sint32 storageY, sint32 storageDepth);
void hd_texture_alias(const Draw::tPixMap *source, const Draw::tPixMap *destination);
bool hd_texture_region(const Draw::tPixMap *pixmap, HdTextureRegion *region, bool respectPolicy = true);
void hd_texture_regions_free(void);

// GEO material "top" shares the roof atlas without its environment pass.
inline bool hd_car_matte_top(uint16 texture, uint16 flags)
{
    return texture == 4 && (flags & 0x4000u) != 0;
}

inline bool hd_car_glass_facet(sint32 part, sint32 texture, uint16 flags)
{
    return (part == 0 || part == 41 || part == 42) &&
           (texture == 4 || texture == 13) && (flags & 1) != 0;
}

inline bool hd_car_arch_cutout(sint32 part, sint32 texture)
{
    return texture == 2 &&
           (part == 0 || part == 1 || part == 41 || part == 42);
}

// Rear lamps use their edited atlas coordinates for both the base and first overlay
inline bool hd_rear_lamp_uv(sint32 base, sint32 texture, sint32 mode, bool precise)
{
    return precise && mode == 8 && (base == 24 || base == 25 || base == 28) &&
        (texture == base || texture == base + 6);
}

#define HD_REAR_LAMP_UV_GLSL \
    "bool rearLampUV=(aTex.w&32768u)!=0u&&mode==8u&&(aTex.x==24u||aTex.x==25u||aTex.x==28u)" \
    "&&(index==aTex.x||index==aTex.x+6u);"

// All meshes with exported UVs sample the full HD atlas. Only animated
// overlays wrap byte offsets. Keep unshifted edges at 1.0 and lamp offsets signed.
#define HD_CAR_ATLAS_UV_GLSL \
    "vec2 hdCarAtlasUV(vec2 uv,vec2 delta,bool overlay,bool rearLamp){" \
    "if(rearLamp&&delta.y>=128.0)delta.y-=256.0;" \
    "vec2 p=(uv+delta)/256.0;" \
    "if(overlay&&!rearLamp)p=mix(p,fract(p),notEqual(delta,vec2(0.0)));" \
    "return p;}\n"

// Read the original 4-bit indices even when the replacement atlas uses new UVs
#define HD_CAR_UPGRADE_GLSL \
    "vec4 hdUpgradeTap(ivec2 pixel,uvec2 tex,uint mask){" \
    "uvec2 uv=uvec2(pixel)&255u;uint page=tex.y;" \
    "uint packedUV=vidPsxWord(ivec2((page&15u)*64u+(uv.x>>2),((page>>4)&1u)*256u+uv.y));" \
    "uint index=(packedUV>>((uv.x&3u)*4u))&15u;if((mask&(1u<<index))==0u)return vec4(0.0);" \
    "uint word=vidPsxWord(ivec2((tex.x&63u)*16u+index,tex.x>>6));return vidPsxColor(word,0u,false);}\n" \
    "vec3 hdCarUpgrade(vec3 hd,vec2 uv,ivec2 pixel,uvec4 tex,ivec4 region){" \
    "uint data=tex.w>>16;if(data==0u)return hd;" \
    "if((tex.w&32u)!=0u){" \
    "vec3 luma=vec3(0.2126,0.7152,0.0722);float brightness=dot(hd,luma);" \
    "vec3 tint=vidPsxColor(data,0u,false).rgb;" \
    "vec3 metal=clamp(brightness*tint/max(dot(tint,luma),0.001),0.0,1.0);" \
    "return mix(hd,metal,smoothstep(0.09,0.28,brightness));}" \
    "if(((tex.y>>7)&3u)!=0u)return hd;vec4 paint;" \
    "if(region.z>0&&region.w>0){" \
    "vec2 p=uv-vec2(region.xy)-0.5;ivec2 base=ivec2(floor(p));vec2 f=fract(p);" \
    "vec4 a=hdUpgradeTap(VID_PSX_ADDRESS(base,region,0u),tex.xy,data);" \
    "vec4 b=hdUpgradeTap(VID_PSX_ADDRESS(base+ivec2(1,0),region,0u),tex.xy,data);" \
    "vec4 c=hdUpgradeTap(VID_PSX_ADDRESS(base+ivec2(0,1),region,0u),tex.xy,data);" \
    "vec4 d=hdUpgradeTap(VID_PSX_ADDRESS(base+ivec2(1,1),region,0u),tex.xy,data);" \
    "paint=mix(mix(a,b,f.x),mix(c,d,f.x),f.y);}else paint=hdUpgradeTap(pixel,tex.xy,data);" \
    "return hd*(1.0-paint.a)+paint.rgb;}\n"

#define HD_VRAM_WORD_GLSL "uint vidPsxWord(ivec2 address){uvec4 v=uvec4(round(texelFetch(uTex,address,0)*vec4(31.0,31.0,31.0,1.0)));return (v.r<<11)|(v.g<<6)|(v.b<<1)|v.a;}\n"

#define HD_BOUNDED_WINDOW_GLSL \
    "ivec2 hdWindowAddress(ivec2 local,ivec4 region,uint repeatAxes){uvec2 p=uvec2(local+region.xy);" \
    "p=(p&(~vWindow))|(vWindowOrigin&vWindow);return clamp(ivec2(p&uvec2(255u)),region.xy,region.xy+region.zw-1);}\n" \
    "#define VID_PSX_ADDRESS hdWindowAddress\n"

#define HD_PSX_COLOR_GLSL \
    "vec4 hdPsxColor(vec2 uv,uint page,uint clut,ivec4 region,uint stp,uint word){" \
    "vec4 color=vidPsxColor(word,stp,false);if(color.a>0.0&&region.z>0&&region.w>0){" \
    "vec4 filtered=vidPsxFilter(uv-vec2(region.xy),page,clut,region,0u,stp,false);" \
    "if(filtered.a>0.0)color=filtered;}return color;}\n"

#define HD_PSX_PREMULTIPLIED_GLSL \
    "vec4 hdPsxPremultiplied(vec3 color,uint mode,bool blended){color=clamp(color,0.0,1.0);if(!blended)return vec4(color,1.0);" \
    "if(mode==0u)return vec4(color*0.5,0.5);return vec4(color*(mode==3u?0.25:1.0),0.0);}\n"

#endif
