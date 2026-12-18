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

inline bool hd_car_glass_facet(sint32 part, sint32 texture, uint16 flags)
{
    return (part == 0 || part == 41 || part == 42) &&
           (texture == 4 || texture == 13) && (flags & 1) != 0;
}

inline bool hd_car_arch_cutout(sint32 carType, sint32 part, sint32 texture)
{
    return carType == 1 && texture == 2 &&
           (part == 0 || part == 1 || part == 41 || part == 42);
}

// Reflective paint also needs the exported UVs when drawing its base atlas.
inline bool hd_car_body_exact_uv(sint32 part, sint32 texture)
{
    return texture == 4 || (texture == 1 && (part == 0 || part == 41 || part == 42));
}

enum { HD_CAR_BODY_EXACT_UV = 1024 };

#define HD_CAR_BODY_UV_GLSL \
    "bool hdCarBodyUV(uvec4 tex,uint overlay){return (tex.w&32768u)!=0u&&(tex.z&1024u)!=0u&&overlay==0u;}\n"

// Material 4 shares its atlas with body panels that need the stock stripe CLUT.
enum { HD_CAR_ATLAS_GLASS_ONLY = 16 };

inline bool hd_z3_wheel_upgrade(sint32 carType, sint32 texture, uint32 upgrades)
{
    return carType == 1 && (upgrades & 2) != 0 && (texture == 19 || texture == 22 || texture == 23);
}

inline bool hd_z3_uses_stripe_palette(sint32 carType, sint32 texture, uint32 upgrades)
{
    // Level 2 selects the second set of CLUT rows for these body panels
    return carType == 1 && (upgrades & 1) != 0 &&
           (texture == 0 || texture == 3 || texture == 4 ||
            texture == 5 || texture == 8 || texture == 9 || texture == 10);
}

// Keep the HD detail even when edited UVs no longer match the PS1 gold pixels
#define HD_WHEEL_UPGRADE_GLSL \
    "vec3 hdWheelUpgrade(vec3 hd,vec3 palette){vec3 luma=vec3(0.2126,0.7152,0.0722);" \
    "float gold=min(palette.r,palette.g)-palette.b;float originalMask=smoothstep(0.025,0.12,gold);" \
    "float brightness=dot(hd,luma);float metalMask=smoothstep(0.09,0.28,brightness);" \
    "vec3 goldTint=mix(vec3(1.0,0.70,0.16),palette,originalMask);" \
    "vec3 recolored=clamp(brightness*goldTint/max(dot(goldTint,luma),0.001),0.0,1.0);" \
    "return mix(hd,recolored,max(originalMask,metalMask));}\n"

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
