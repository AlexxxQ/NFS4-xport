#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "xport.h"
#include "vid.h"
#include "hd.h"
#include "hd_frontend.h"
#include "hd_sampling.h"
#include "hd_ui.h"
#include "psx_gpu.h"
#include "eaclib/psx/eaclib.h"
#include "game/common/frame.h"
#include "game/psx/draw.h"

struct HdUiView
{
    VID_RECT clip;
    sint32 offsetX;
    sint32 offsetY;
    uint16 page;
};

struct HdUiCommand
{
    float x[4];
    float y[4];
    float u[4];
    float v[4];
    VID_RECT clip;
    uint32 color[4];
    uint32 order;
    uint16 page;
    uint16 clut;
    HdTextureRegion image;
    float offset[2];
    uint16 imagePage;
    sint32 view;
    uint8 kind;
    uint8 vertices;
    uint8 sourceKind;
    uint8 anchor;
    uint8 tachPart;
    uint8 tachPlayer;
    const void *source;
    bool textured;
    bool explicitPage;
    bool semi;
    bool raw;
    bool reflectionShade;
};

struct HdUiTach
{
    float previous;
    float current;
    float phaseOffset;
    float phaseScale;
    sint32 offsetX;
    sint32 offsetY;
    const void *source;
    bool valid;
};

struct HdUiTachSample
{
    float previous;
    float current;
    float velocity;
    const void *source;
    uint32 tick;
    uint32 renderTick;
    bool valid;
};

struct HdUiFrame
{
    HdUiCommand *commands;
    uint32 count;
    uint32 capacity;
    HdUiView views[10];
    HdUiTach tach[2];
    sint32 width;
    sint32 height;
    sint32 originX;
    sint32 originY;
    sint32 viewCount;
    uint32 worldViews;
    bool paused;
    bool frontend;
    bool frontend3d;
    bool valid;
};

struct HdUiCanvas
{
    float x;
    float y;
    float scaleX;
    float scaleY;
};

struct HdUiVertexCache
{
    HdUiCommand command;
    VID_RECT viewport;
    bool valid;
};

static HdUiFrame uiBuild;
static HdUiFrame uiComplete;
static sint32 uiView;
static HdUiTachSample uiTachSamples[2];
static bool uiActive;
static uint8 uiAnchor;
static HdTextureRegion uiImage;
static uint16 uiImagePage;
static VID_GEOMETRY *uiMesh;
static VID_INDEX *uiIndices;
static HdUiVertexCache *uiVertexCache;
static uint32 uiCapacity;
static VID_RECT *uiViewports;
static VID_MATERIAL *uiMaterials[6];
static VID_SHADER *uiShader;
static VID_SHADER *uiOverrideShader;
static const uint8 uiCornerSlot = 6;
static const uint8 uiTrackBackgroundSlot = uiCornerSlot + 1;
static const uint8 uiRecordsBackgroundSlot = uiTrackBackgroundSlot + 1;
static const uint8 uiTournamentBackgroundSlot = uiRecordsBackgroundSlot + 1;
static const uint8 uiRaceInfoBackgroundSlot = uiTournamentBackgroundSlot + 1;
static const uint8 uiCarBackgroundSlot = uiRaceInfoBackgroundSlot + 1;
static const uint8 uiTrophyRoomBackgroundSlot = uiCarBackgroundSlot + 1;
static const uint8 uiTrophyInfoBackgroundSlot = uiTrophyRoomBackgroundSlot + 1;
static const uint8 uiTitleFontSlot = uiTrophyInfoBackgroundSlot + 1;
static const uint8 uiSplitCarBackgroundSlot = uiTitleFontSlot + 1;
static const uint8 uiAudioBackgroundSlot = uiSplitCarBackgroundSlot + 1;
static const uint8 uiDisplayBackgroundSlot = uiAudioBackgroundSlot + 1;
static const uint8 uiControllerBackgroundSlot = uiDisplayBackgroundSlot + 1;
static const uint8 uiStandingsBackgroundSlot = uiControllerBackgroundSlot + 1;
static const uint8 uiFinalStandingsBackgroundSlot = uiStandingsBackgroundSlot + 1;
static const uint8 uiStartupBackgroundSlot = uiFinalStandingsBackgroundSlot + 1;
static const uint8 uiUserBackgroundStart = uiStartupBackgroundSlot + 1;
static const uint8 uiUserBackgroundCount = 6;
static const uint8 uiTVStart = uiUserBackgroundStart + uiUserBackgroundCount;
static const uint8 uiTVPictures = 31;
static const uint8 uiGarageTVStart = uiTVStart + uiTVPictures;
static const uint8 uiGarageTVCount = 64;
static const uint8 uiImageSlots = uiGarageTVStart + uiGarageTVCount;
struct HdUiGarageTVSlot
{
    char name[8];
    uint16 width;
    uint16 height;
};
static HdUiGarageTVSlot uiGarageTVSlots[uiGarageTVCount];
static const sint32 uiTVLeft = 163, uiTVTop = 42, uiTVWidth = 320, uiTVHeight = 168;
static VID_TEXTURE *uiOverrideTextures[uiImageSlots];
static VID_MATERIAL *uiOverrideMaterials[uiImageSlots];
static bool uiOverrideChecked[uiImageSlots];
static VID_MATERIAL *uiSurfaceMaterial;
static VID_MATERIAL *uiCompositeMaterials[2];
static sint32 uiPreparedWidth;
static sint32 uiPreparedHeight;
static bool uiPreparedBackdropFilter;
static uint64 uiStartupBackgroundDeadline;
uint32 hd_ui_frontend_models = 1;
uint32 hd_ui_unknown_pages;
uint32 hd_ui_enabled = 1;
uint32 hd_ui_view_mask = 1023;
uint32 hd_ui_draws_by_view[10];
uint32 hd_ui_command_count;
uint32 hd_ui_draws;
uint32 hd_ui_invalid;
uint32 hd_ui_preview_hash;
uint32 hd_ui_preview_pixels;

HdUiLayout::HdUiLayout(Anchor anchor)
{
    previous = uiAnchor;
    uiAnchor = (uint8)anchor;
}

HdUiLayout::~HdUiLayout(void)
{
    uiAnchor = previous;
}

HdUiImage::HdUiImage(uint16 page, sint32 x, sint32 y, sint32 width, sint32 height)
{
    memcpy(previous, &uiImage, sizeof(uiImage));
    previous[4] = uiImagePage;
    memset(&uiImage, 0, sizeof(uiImage));
    uiImagePage = page & 0x19f;
    if (((page >> 7) & 3) <= 2 && x >= 0 && y >= 0 && width > 0 && height > 0 && x < 256 && y < 256 && width <= 256 - x && height <= 256 - y)
    {
        uiImage.x = (uint16)x;
        uiImage.y = (uint16)y;
        uiImage.width = (uint16)width;
        uiImage.height = (uint16)height;
    }
}

HdUiImage::~HdUiImage(void)
{
    memcpy(&uiImage, previous, sizeof(uiImage));
    uiImagePage = previous[4];
}

void hd_ui_invalidate(void)
{
    FramePresentation::RestoreOriginal();
    hd_frontend_invalidate();
    hd_ui_tach_reset();
    uiActive = false;
    hd_ui_command_count = 0;
    uiBuild.count = uiComplete.count = 0;
    uiBuild.valid = uiComplete.valid = false;
}

void hd_ui_begin_frame(sint32 frame)
{
    FramePresentation::BeginOriginal();
    uiAnchor = HdUiLayout::Center;
    memset(&uiImage, 0, sizeof(uiImage));
    uiImagePage = 0;
    hd_frontend_begin_frame();
    hd_register_cleanup();
    if (frame < 0)
        frame = gFlip;
    uiBuild.count = 0;
    uiBuild.worldViews = 0;
    uiBuild.tach[0].valid = uiBuild.tach[1].valid = false;
    uiBuild.paused = false;
    uiBuild.frontend = uiBuild.frontend3d = false;
    uiBuild.valid = false;
    uiActive = false;
    if (frame < 0 || frame > 1 || Draw::gPlayer1View < 0 || Draw::gPlayer1View >= Draw::gNumView || Draw::gNumView > 10)
        return;
    const DRAWENV *root = &Draw::gView[Draw::gPlayer1View].drawenv[frame];
    uiBuild.width = gEnviro[frame].disp.disp.w;
    uiBuild.height = gEnviro[frame].disp.disp.h;
    if (uiBuild.width <= 0 || uiBuild.height <= 0)
        return;
    uiBuild.originX = root->clip.x;
    uiBuild.originY = root->clip.y;
    uiBuild.viewCount = Draw::gNumView;
    for (sint32 i = 0; i < Draw::gNumView; ++i)
    {
        const DRAWENV *env = &Draw::gView[i].drawenv[frame];
        HdUiView *view = uiBuild.views + i;
        view->clip.x = env->clip.x - uiBuild.originX;
        view->clip.y = env->clip.y - uiBuild.originY;
        view->clip.w = env->clip.w;
        view->clip.h = env->clip.h;
        view->offsetX = env->ofs[0] - uiBuild.originX;
        view->offsetY = env->ofs[1] - uiBuild.originY;
        view->page = env->tpage;
    }
    uiView = Draw::gPlayer1View;
    uiBuild.valid = true;
    uiActive = true;
}

void hd_ui_frontend_frame(bool supported)
{
    if (uiActive)
        uiBuild.frontend = supported;
}

void hd_ui_frontend_3d(void)
{
    if (uiActive)
        uiBuild.frontend3d = true;
}

bool hd_ui_frontend_ready(void)
{
    return uiComplete.valid && !uiComplete.paused && uiComplete.worldViews == 0 && ((uiComplete.frontend && !uiComplete.frontend3d) || (hd_ui_frontend_models != 0 && uiComplete.frontend3d && hd_frontend_ready_ui()));
}

void hd_ui_pause_frame(void)
{
    if (uiActive)
        uiBuild.paused = true;
}

bool hd_ui_pause_ready(void)
{
    return uiComplete.valid && uiComplete.paused;
}

void hd_ui_world_view(sint32 player)
{
    if (uiActive && player >= 0 && player < 2)
        uiBuild.worldViews |= 1 << player;
}

bool hd_ui_world_ready(sint32 views)
{
    return views >= 1 && views <= 2 && uiComplete.valid && uiComplete.worldViews == (uint32)((1 << views) - 1);
}

void hd_ui_set_view(sint32 view)
{
    uiView = view;
}

static HdUiCommand *hd_ui_append(uint8 kind)
{
    if (!uiActive || uiView < 0 || uiView >= uiBuild.viewCount)
        return 0;
    if (uiBuild.count == uiBuild.capacity)
    {
        uint32 capacity = uiBuild.capacity == 0 ? 256 : uiBuild.capacity * 2;
        HdUiCommand *commands = (HdUiCommand *)realloc(uiBuild.commands, capacity * sizeof(*commands));
        if (commands == 0)
        {
            ++hd_ui_invalid;
            uiBuild.valid = false;
            return 0;
        }
        uiBuild.commands = commands;
        uiBuild.capacity = capacity;
    }
    HdUiCommand *command = uiBuild.commands + uiBuild.count;
    memset(command, 0, sizeof(*command));
    command->order = uiBuild.count++;
    command->view = uiView;
    command->kind = kind;
    command->anchor = uiAnchor;
    command->vertices = 4;
    command->image = uiImage;
    command->imagePage = uiImagePage;
    return command;
}

void hd_ui_frontend_marker(uint32 token)
{
    HdUiCommand *command = hd_ui_append(3);
    if (command != 0)
    {
        command->clut = (uint16)token;
        command->vertices = 0;
    }
}

static const char uiOverrideFragment[] =
    "flat in uvec4 vUiTex;"
    "void main(){if((vUiTex.z&2u)!=0u){outColor=vec4(0.0,0.0,0.0,vColor.r);return;}"
    "vec4 color=texture(uTex,vUV);outColor=vec4(color.rgb*vColor.rgb,color.a);}";

static void hd_ui_load_image(uint8 slot)
{
    uiOverrideChecked[slot] = true;
    const bool corner = slot == uiCornerSlot;
    const bool garage = slot >= uiGarageTVStart;
    const bool tv = slot >= uiTVStart && !garage;
    char name[16];
    const bool title = slot == uiTitleFontSlot;
    if (title)
        strcpy(name, "ztitle.hft");
    else if (garage)
        sprintf(name, "%s.htv", uiGarageTVSlots[slot - uiGarageTVStart].name);
    else if (tv)
        sprintf(name, "zyvid%02d.htv", sint32(slot - uiTVStart));
    else if (slot == uiCarBackgroundSlot)
        strcpy(name, "zcars.hbg");
    else if (slot == uiSplitCarBackgroundSlot)
        strcpy(name, "zcarsb.hbg");
    else if (slot == uiAudioBackgroundSlot)
        strcpy(name, "zaudio.hbg");
    else if (slot == uiDisplayBackgroundSlot)
        strcpy(name, "zdsply.hbg");
    else if (slot == uiControllerBackgroundSlot)
        strcpy(name, "zpctrl.hbg");
    else if (slot == uiStandingsBackgroundSlot)
        strcpy(name, "ztrnstd.hbg");
    else if (slot == uiFinalStandingsBackgroundSlot)
        strcpy(name, "ztrnst1.hbg");
    else if (slot == uiStartupBackgroundSlot)
        strcpy(name, "ztitle.hbg");
    else if (slot >= uiUserBackgroundStart)
        sprintf(name, "zuser%d.hbg", sint32(slot - uiUserBackgroundStart));
    else if (slot == uiTrophyRoomBackgroundSlot)
        strcpy(name, "ztrophy.hbg");
    else if (slot == uiTrophyInfoBackgroundSlot)
        strcpy(name, "zsti.hbg");
    else if (slot == uiTournamentBackgroundSlot)
        strcpy(name, "ztourn.hbg");
    else if (slot == uiRaceInfoBackgroundSlot)
        strcpy(name, "zinfo.hbg");
    else if (slot == uiRecordsBackgroundSlot)
        strcpy(name, "zrec.hbg");
    else if (slot == uiTrackBackgroundSlot)
        strcpy(name, "ztrack.hbg");
    else if (corner)
        strcpy(name, "zperm030.hui");
    else
        sprintf(name, "zmain%d.hbg", sint32(slot));
    FILE *file = 0;
    if (!openfile(name, 1, &file))
        return;
    const sint32 size = getfilesize(file);
    uint8 header[12];
    VID_TEXTURE *texture = 0;
    if (size >= 12 && fseek(file, 0, SEEK_SET) == 0 &&
        xport_fread(header, 1, sizeof(header), file) == sizeof(header) &&
        memcmp(header, title ? "NFS4HFT1" : (tv || garage) ? "NFS4HTV1" : corner ? "NFS4HUI1" : "NFS4HBG1", 8) == 0)
    {
        uint32 width = header[8] | (header[9] << 8);
        uint32 height = header[10] | (header[11] << 8);
        bool validSize;
        if (title)
            validSize = width >= 512 && width <= 2048 && width % 256 == 0 && height == width / 2;
        else if (garage)
        {
            const HdUiGarageTVSlot &bank = uiGarageTVSlots[slot - uiGarageTVStart];
            const uint32 scale = width / bank.width;
            validSize = scale >= 2 && scale <= 4 && width == scale * bank.width && height == scale * bank.height;
        }
        else if (tv)
        {
            uint32 scale = width / uiTVWidth;
            validSize = scale >= 2 && scale <= 4 && width == scale * uiTVWidth && height == scale * uiTVHeight;
        }
        else if (corner)
            validSize = width > 12 && width <= 512 && width == height;
        else
            validSize = width >= 1024 && width <= 2048 && width == height * 2 && width % 512 == 0;
        if (validSize && width * height * 4 == (uint32)(size - 12))
        {
            texture = vid_tex_create(width, height);
            if (texture != 0)
            {
                uint32 bytes = width * height * 4;
                if (xport_fread(vid_tex_data(texture), 1, bytes, file) == bytes)
                {
                    vid_tex_commit(texture);
                    vid_tex_static(texture);
                }
                else
                {
                    vid_tex_free(texture);
                    texture = 0;
                }
            }
        }
    }
    closefile(file);
    uiOverrideTextures[slot] = texture;
}

uint32 hd_ui_image_start(void)
{
    return uiBuild.count;
}

static bool hd_ui_image_ready(uint8 slot)
{
    if (!uiActive || !uiBuild.frontend || !FramePresentation::WantsHd())
        return false;
    if (!uiOverrideChecked[slot])
        hd_ui_load_image(slot);
    return uiOverrideTextures[slot] != 0;
}

static bool hd_ui_append_image(uint8 slot, sint32 x, sint32 y, sint32 width, sint32 height,
                               uint32 color)
{
    HdUiCommand *command = hd_ui_append(4);
    if (command == 0)
        return false;
    command->clut = slot;
    for (sint32 i = 0; i < 4; ++i)
    {
        const float u = (float)(i & 1), v = (float)(i >> 1);
        command->x[i] = x + u * width;
        command->y[i] = y + v * height;
        const bool mainTV = slot >= uiTVStart && slot < uiGarageTVStart;
        command->u[i] = mainTV ? (command->x[i] - uiTVLeft) / uiTVWidth : u;
        command->v[i] = mainTV ? (command->y[i] - uiTVTop) / uiTVHeight : v;
        command->color[i] = color;
    }
    return true;
}

static void hd_ui_replace_image(uint32 first, uint8 slot, sint32 x, sint32 y,
                                sint32 width, sint32 height, uint32 color)
{
    if (!hd_ui_image_ready(slot))
        return;
    // Replace only the HD capture of the original PSX artwork.
    uiBuild.count = first;
    hd_ui_append_image(slot, x, y, width, height, color);
}

static uint32 hd_ui_image_fade(sint32 fade)
{
    sint32 brightness = (128 - fade) * 2;
    uint32 shade = brightness <= 0 ? 0 : brightness >= 255 ? 255 : brightness;
    return shade * 0x010101;
}

void hd_ui_main_background(uint32 first, uint8 language, sint32 fade)
{
    if (language < uiCornerSlot)
        hd_ui_replace_image(first, language, 0, 0, 512, 256, hd_ui_image_fade(fade));
}

void hd_ui_track_background(uint32 first, sint32 fade)
{
    hd_ui_replace_image(first, uiTrackBackgroundSlot, 0, 0, 512, 256, hd_ui_image_fade(fade));
}

void hd_ui_records_background(uint32 first, sint32 fade)
{
    hd_ui_replace_image(first, uiRecordsBackgroundSlot, 0, 0, 512, 256, hd_ui_image_fade(fade));
}

void hd_ui_standings_background(uint32 first, sint32 fade, bool finalStandings)
{
    const uint8 slot = finalStandings ? uiFinalStandingsBackgroundSlot : uiStandingsBackgroundSlot;
    hd_ui_replace_image(first, slot, 0, 0, 512, 256, hd_ui_image_fade(fade));
}

void hd_ui_tournament_background(uint32 first, sint32 fade)
{
    hd_ui_replace_image(first, uiTournamentBackgroundSlot, 0, 0, 512, 256, hd_ui_image_fade(fade));
}

void hd_ui_race_info_background(uint32 first, sint32 fade)
{
    hd_ui_replace_image(first, uiRaceInfoBackgroundSlot, 0, 0, 512, 256, hd_ui_image_fade(fade));
}

void hd_ui_car_background(uint32 first, sint32 fade)
{
    if (!hd_ui_image_ready(uiCarBackgroundSlot))
        return;

    // The full-size artwork already contains the reflection and its attenuation.
    const uint32 tint = hd_ui_image_fade(fade);
    hd_ui_replace_image(first, uiCarBackgroundSlot, 0, 0, 512, 256, tint);
    if (uiBuild.count != first + 1)
        return;

    // Submit the shade after the frame and TV reflections in draw order.
    hd_ui_replace_image(first + 1, uiCarBackgroundSlot, 0, hdMenuReflectionTop,
                        512, hdMenuReflectionBottom - hdMenuReflectionTop, 0);
    if (uiBuild.count != first + 2)
        return;
    HdUiCommand &shade = uiBuild.commands[first + 1];
    shade.reflectionShade = true;
    shade.color[2] = shade.color[3] = hdMenuReflectionOpacity * 0x010101;
    shade.order = first;
    uiBuild.commands[first].order = first + 1;
}

void hd_ui_split_car_background(uint32 first, sint32 playerOffset, sint32 fade)
{
    // One authored canvas, with independent fade and ordering for each player's panel.
    const sint32 split = 105;
    const sint32 height = playerOffset == 0 ? split : 256 - split;
    hd_ui_replace_image(first, uiSplitCarBackgroundSlot, 0, playerOffset, 512, height, hd_ui_image_fade(fade));
    if (uiBuild.count != first + 1 || uiBuild.commands[first].kind != 4 ||
        uiBuild.commands[first].clut != uiSplitCarBackgroundSlot)
        return;
    HdUiCommand &panel = uiBuild.commands[first];
    for (sint32 i = 0; i < 4; ++i)
        panel.v[i] = panel.y[i] / 256.0f;
}

void hd_ui_audio_background(uint32 first, sint32 fade)
{
    hd_ui_replace_image(first, uiAudioBackgroundSlot, 0, 0, 512, 256, hd_ui_image_fade(fade));
}

void hd_ui_display_background(uint32 first, sint32 fade)
{
    hd_ui_replace_image(first, uiDisplayBackgroundSlot, 0, 0, 512, 256, hd_ui_image_fade(fade));
}

void hd_ui_controller_background(uint32 first, sint32 fade)
{
    hd_ui_replace_image(first, uiControllerBackgroundSlot, 0, 0, 512, 256, hd_ui_image_fade(fade));
}

void hd_ui_controller_corners(uint32 first)
{
    // The HD artwork includes the fixed frame. Keep the original GPU primitives for PS1 fallback.
    if (hd_ui_image_ready(uiControllerBackgroundSlot))
        uiBuild.count = first;
}

void hd_ui_user_background(uint32 first, uint8 language, sint32 fade)
{
    if (language < uiUserBackgroundCount)
        hd_ui_replace_image(first, (uint8)(uiUserBackgroundStart + language), 0, 0, 512, 256, hd_ui_image_fade(fade));
}

void hd_ui_trophy_room_background(uint32 first, sint32 fade)
{
    hd_ui_replace_image(first, uiTrophyRoomBackgroundSlot, 0, 0, 512, 256, hd_ui_image_fade(fade));
}

void hd_ui_trophy_info_background(uint32 first, sint32 fade)
{
    hd_ui_replace_image(first, uiTrophyInfoBackgroundSlot, 0, 0, 512, 256, hd_ui_image_fade(fade));
}

void hd_ui_background_behind(uint32 first)
{
    if (first >= uiBuild.count || uiBuild.commands[first].kind != 4)
        return;

    // Later commands draw first in the PSX ordering table.
    HdUiCommand background = uiBuild.commands[first];
    const uint32 last = uiBuild.count - 1;
    memmove(uiBuild.commands + first, uiBuild.commands + first + 1, (last - first) * sizeof(background));
    uiBuild.commands[last] = background;
    for (uint32 i = first; i <= last; ++i)
        uiBuild.commands[i].order = i;
}

void hd_ui_menu_corner(uint32 first, sint32 x, sint32 y, sint32 width, sint32 height, sint32 fade)
{
    hd_ui_replace_image(first, uiCornerSlot, x, y, width, height, hd_ui_image_fade(fade));
}

static uint32 hd_ui_tv_color(uint32 tint)
{
    uint32 color = 0;
    for (uint32 shift = 0; shift < 24; shift += 8)
    {
        uint32 component = ((tint >> shift) & 255) * 2;
        color |= (component > 255 ? 255 : component) << shift;
    }
    return color;
}

sint32 hd_ui_garage_tv_slot(const char *name, sint32 width, sint32 height)
{
    if (!uiActive || !uiBuild.frontend || !FramePresentation::WantsHd() ||
        strlen(name) != 7 || width <= 0 || width > 512 || height <= 0 || height > 256)
        return -1;

    char key[8];
    for (sint32 i = 0; i < 7; ++i)
    {
        char value = name[i];
        if (value >= 'A' && value <= 'Z')
            value += 'a' - 'A';
        if (!((value >= 'a' && value <= 'z') || (value >= '0' && value <= '9')))
            return -1;
        key[i] = value;
    }
    key[7] = 0;
    if (key[0] != 'z' || key[1] != 'z' || (key[6] != '1' && key[6] != '2'))
        return -1;

    for (uint8 i = 0; i < uiGarageTVCount; ++i)
    {
        HdUiGarageTVSlot &bank = uiGarageTVSlots[i];
        if (bank.name[0] == 0)
        {
            memcpy(bank.name, key, sizeof(key));
            bank.width = (uint16)width;
            bank.height = (uint16)height;
        }
        if (strcmp(bank.name, key) == 0)
        {
            const uint8 slot = uiGarageTVStart + i;
            return bank.width == width && bank.height == height && hd_ui_image_ready(slot) ? slot : -1;
        }
    }
    return -1;
}

void hd_ui_garage_tv_tile(uint32 first, const HdUiGarageTV &image, const PSX_RECT &tile,
                          sint32 reflectionAxis, uint32 topTint, uint32 bottomTint)
{
    const bool reflected = reflectionAxis > 0;
    const sint32 y = reflected ? 2 * reflectionAxis - tile.y - tile.h : tile.y;
    hd_ui_replace_image(first, (uint8)image.slot, tile.x, y, tile.w, tile.h, hd_ui_tv_color(topTint));
    if (uiBuild.count != first + 1 || uiBuild.commands[first].kind != 4 ||
        uiBuild.commands[first].clut != image.slot)
        return;

    HdUiCommand &command = uiBuild.commands[first];
    for (sint32 i = 0; i < 4; ++i)
    {
        command.u[i] = (tile.x - image.bounds.x + (i & 1) * tile.w) / (float)image.bounds.w;
        const sint32 row = reflected ? 1 - (i >> 1) : i >> 1;
        command.v[i] = (tile.y - image.bounds.y + row * tile.h) / (float)image.bounds.h;
    }
    command.color[2] = command.color[3] = hd_ui_tv_color(bottomTint);
}

void hd_ui_tv_tile(uint32 first, sint32 picture, sint32 x, sint32 y, sint32 width, sint32 height, uint32 tint)
{
    if (picture < 0 || picture >= uiTVPictures || x < uiTVLeft || y < uiTVTop ||
        width <= 0 || height <= 0 || x + width > uiTVLeft + uiTVWidth || y + height > uiTVTop + uiTVHeight)
        return;
    hd_ui_replace_image(first, (uint8)(uiTVStart + picture), x, y, width, height, hd_ui_tv_color(tint));
}

void hd_ui_page(uint16 page)
{
    HdUiCommand *command = hd_ui_append(1);
    if (command != 0)
        command->page = page;
}

void hd_ui_area(const PSX_RECT *area)
{
    HdUiCommand *command = hd_ui_append(2);
    if (command != 0)
    {
        command->clip.x = area->x - uiBuild.originX;
        command->clip.y = area->y - uiBuild.originY;
        command->clip.w = area->w;
        command->clip.h = area->h;
    }
}

static void hd_ui_read(HdUiCommand *command, const SPRT *sprite)
{
    if (sprite->w <= 0 || sprite->h <= 0)
    {
        command->vertices = 0;
        return;
    }
    for (sint32 i = 0; i < 4; ++i)
    {
        command->x[i] = (float)sprite->p[0].xy.x + ((i & 1) != 0 ? sprite->w : 0);
        command->y[i] = (float)sprite->p[0].xy.y + (i >= 2 ? sprite->h : 0);
        command->u[i] = (float)sprite->p[0].uv.u + ((i & 1) != 0 ? sprite->w : 0);
        command->v[i] = (float)sprite->p[0].uv.v + (i >= 2 ? sprite->h : 0);
    }
    command->clut = sprite->p[0].attr;
    for (sint32 i = 0; i < 4; ++i)
        command->color[i] = sprite->rgbc.r | ((uint32)sprite->rgbc.g << 8) | ((uint32)sprite->rgbc.b << 16);
    command->textured = true;
    command->semi = (sprite->rgbc.code & 2) != 0;
    command->raw = (sprite->rgbc.code & 1) != 0;
}

static void hd_ui_read_line(HdUiCommand *command, const uint32 position[4], uint32 color, uint8 code)
{
    float x = (float)(sint16)position[0], y = (float)(sint16)(position[0] >> 16);
    float dx = (float)(sint16)position[1] - x, dy = (float)(sint16)(position[1] >> 16) - y;
    float length = sqrtf(dx * dx + dy * dy);
    if (length > 0)
    {
        dx /= length;
        dy /= length;
    }
    else
    {
        dx = 1;
        dy = 0;
    }
    for (sint32 i = 0; i < 4; ++i)
    {
        float side = (i & 1) != 0 ? 0.5f : -0.5f;
        float end = i >= 2 ? length + 0.5f : -0.5f;
        command->x[i] = x + 0.5f + end * dx - side * dy;
        command->y[i] = y + 0.5f + end * dy + side * dx;
        command->color[i] = color & 0xFFFFFF;
    }
    command->semi = (code & 2) != 0;
}

bool hd_ui_colored(const uint32 position[4], const uint32 color[4], uint8 code)
{
    uint8 kind = code & 0xFC;
    if (kind != 0x20 && kind != 0x30 && kind != 0x40 && kind != 0x50)
        return false;
    HdUiCommand *command = hd_ui_append(0);
    if (command == 0)
        return false;
    if ((code & 0xE0) == 0x40)
    {
        hd_ui_read_line(command, position, color[0], code);
        if ((code & 16) != 0 && position[0] != position[1])
            command->color[2] = command->color[3] = color[1] & 0xFFFFFF;
    }
    else
    {
        command->vertices = 3;
        for (sint32 i = 0; i < 3; ++i)
        {
            command->x[i] = (float)(sint16)position[i];
            command->y[i] = (float)(sint16)(position[i] >> 16);
            command->color[i] = color[(code & 16) != 0 ? i : 0] & 0xFFFFFF;
        }
        command->semi = (code & 2) != 0;
    }
    return true;
}

bool hd_ui_flat(const uint32 position[4], uint32 color, uint8 code)
{
    if ((code & 0xFC) != 0x20 && (code & 0xFC) != 0x40)
        return false;
    uint32 colors[4] = {color, color, color, color};
    return hd_ui_colored(position, colors, code);
}

bool hd_ui_quad(const uint32 position[4], const uint32 color[4], uint8 code, const uint32 texture[4])
{
    HdUiCommand *command = hd_ui_append(0);
    if (command == 0)
        return false;
    for (sint32 i = 0; i < 4; ++i)
    {
        command->x[i] = (float)(sint16)position[i];
        command->y[i] = (float)(sint16)(position[i] >> 16);
        command->color[i] = color[(code & 16) != 0 ? i : 0] & 0xFFFFFF;
    }
    command->semi = (code & 2) != 0;
    if (texture != 0)
    {
        for (sint32 i = 0; i < 4; ++i)
        {
            command->u[i] = (float)(texture[i] & 255);
            command->v[i] = (float)((texture[i] >> 8) & 255);
        }
        command->clut = (uint16)(texture[0] >> 16);
        command->page = (uint16)(texture[1] >> 16);
        command->textured = command->explicitPage = true;
        command->raw = (code & 1) != 0;
    }
    return true;
}

bool hd_ui_title_glyph(sint32 x, sint32 y, sint32 u, sint32 v, sint32 width, sint32 height, uint32 tint)
{
    if (width <= 0 || height <= 0 || u < 0 || v < 0 || u + width > 256 || v + height > 128 ||
        !hd_ui_image_ready(uiTitleFontSlot))
        return false;
    HdUiCommand *command = hd_ui_append(4);
    if (command == 0)
        return false;
    command->clut = uiTitleFontSlot;
    for (sint32 i = 0; i < 4; ++i)
    {
        const sint32 dx = (i & 1) * width, dy = (i >> 1) * height;
        command->x[i] = x + dx;
        command->y[i] = y + dy;
        command->u[i] = (u + dx) / 256.0f;
        command->v[i] = (v + dy) / 128.0f;
        command->color[i] = tint & 0xFFFFFFU;
    }
    return true;
}

bool hd_ui_glyph(uint32 position, uint32 texture, uint32 color, uint32 size)
{
    HdUiCommand *command = hd_ui_append(0);
    if (command == 0)
        return false;
    sint16 x = (sint16)position;
    sint16 y = (sint16)(position >> 16);
    sint16 width = (sint16)size;
    sint16 height = (sint16)(size >> 16);
    for (sint32 i = 0; i < 4; ++i)
    {
        command->x[i] = (float)x + ((i & 1) != 0 ? width : 0);
        command->y[i] = (float)y + (i >= 2 ? height : 0);
        command->u[i] = (float)(texture & 255) + ((i & 1) != 0 ? width : 0);
        command->v[i] = (float)((texture >> 8) & 255) + (i >= 2 ? height : 0);
        command->color[i] = color & 0xFFFFFF;
    }
    command->clut = (uint16)(texture >> 16);
    command->textured = true;
    command->semi = (color & 0x02000000) != 0;
    command->raw = (color & 0x01000000) != 0;
    return true;
}

void hd_ui_sprite(const SPRT *sprite)
{
    if (sprite->w <= 0 || sprite->h <= 0)
        return;
    HdUiCommand *command = hd_ui_append(0);
    if (command != 0)
        hd_ui_read(command, sprite);
}

static void hd_ui_read(HdUiCommand *command, const POLY_FT4 *quad)
{
    for (sint32 i = 0; i < 4; ++i)
    {
        command->x[i] = (float)quad->p[i].xy.x;
        command->y[i] = (float)quad->p[i].xy.y;
        command->u[i] = (float)quad->p[i].uv.u;
        command->v[i] = (float)quad->p[i].uv.v;
    }
    command->page = quad->p[1].attr;
    command->clut = quad->p[0].attr;
    for (sint32 i = 0; i < 4; ++i)
        command->color[i] = quad->rgbc.r | ((uint32)quad->rgbc.g << 8) | ((uint32)quad->rgbc.b << 16);
    command->textured = true;
    command->semi = (quad->rgbc.code & 2) != 0;
    command->raw = (quad->rgbc.code & 1) != 0;
    command->explicitPage = true;
}

void hd_ui_ft4(const POLY_FT4 *quad)
{
    HdUiCommand *command = hd_ui_append(0);
    if (command != 0)
        hd_ui_read(command, quad);
}

static void hd_ui_read(HdUiCommand *command, const POLY_GT4 *quad)
{
    for (sint32 i = 0; i < 4; ++i)
    {
        command->x[i] = (float)quad->p[i].xy.x;
        command->y[i] = (float)quad->p[i].xy.y;
        command->u[i] = (float)quad->p[i].uv.u;
        command->v[i] = (float)quad->p[i].uv.v;
        command->color[i] = quad->p[i].rgbc.r | ((uint32)quad->p[i].rgbc.g << 8) | ((uint32)quad->p[i].rgbc.b << 16);
    }
    command->page = quad->p[1].attr;
    command->clut = quad->p[0].attr;
    command->semi = (quad->p[0].rgbc.code & 2) != 0;
    command->raw = (quad->p[0].rgbc.code & 1) != 0;
    command->textured = command->explicitPage = true;
}

void hd_ui_gt4(const POLY_GT4 *quad)
{
    HdUiCommand *command = hd_ui_append(0);
    if (command != 0)
        hd_ui_read(command, quad);
}

static void hd_ui_read(HdUiCommand *command, const POLY_F4 *quad)
{
    for (sint32 i = 0; i < 4; ++i)
    {
        command->x[i] = (float)quad->p[i].x;
        command->y[i] = (float)quad->p[i].y;
        command->color[i] = quad->rgbc.r | ((uint32)quad->rgbc.g << 8) | ((uint32)quad->rgbc.b << 16);
    }
    command->semi = (quad->rgbc.code & 2) != 0;
}

void hd_ui_f4(const POLY_F4 *quad)
{
    HdUiCommand *command = hd_ui_append(0);
    if (command != 0)
        hd_ui_read(command, quad);
}

static void hd_ui_read(HdUiCommand *command, const POLY_G4 *quad)
{
    for (sint32 i = 0; i < 4; ++i)
    {
        command->x[i] = (float)quad->p[i].xy.x;
        command->y[i] = (float)quad->p[i].xy.y;
        command->color[i] = quad->p[i].rgbc.r | ((uint32)quad->p[i].rgbc.g << 8) | ((uint32)quad->p[i].rgbc.b << 16);
    }
    command->semi = (quad->p[0].rgbc.code & 2) != 0;
}

void hd_ui_g4(const POLY_G4 *quad)
{
    HdUiCommand *command = hd_ui_append(0);
    if (command != 0)
        hd_ui_read(command, quad);
}

static void hd_ui_read(HdUiCommand *command, const POLY_F3 *triangle)
{
    command->vertices = 3;
    for (sint32 i = 0; i < 3; ++i)
    {
        command->x[i] = (float)triangle->p[i].x;
        command->y[i] = (float)triangle->p[i].y;
        command->color[i] = triangle->rgbc.r | ((uint32)triangle->rgbc.g << 8) | ((uint32)triangle->rgbc.b << 16);
    }
    command->semi = (triangle->rgbc.code & 2) != 0;
}

static void hd_ui_read(HdUiCommand *command, const POLY_G3 *triangle)
{
    command->vertices = 3;
    for (sint32 i = 0; i < 3; ++i)
    {
        command->x[i] = (float)triangle->p[i].xy.x;
        command->y[i] = (float)triangle->p[i].xy.y;
        command->color[i] = triangle->p[i].rgbc.r | ((uint32)triangle->p[i].rgbc.g << 8) | ((uint32)triangle->p[i].rgbc.b << 16);
    }
    command->semi = (triangle->p[0].rgbc.code & 2) != 0;
}

static void hd_ui_read(HdUiCommand *command, const LINE_F2 *line)
{
    uint32 position[4] = {0, 0, 0, 0};
    uint32 color;
    memcpy(position, line->p, sizeof(line->p));
    memcpy(&color, &line->rgbc, sizeof(color));
    hd_ui_read_line(command, position, color, line->rgbc.code);
}

static void hd_ui_read(HdUiCommand *command, const LINE_G2 *line)
{
    LINE_F2 flat;
    flat.rgbc = line->p[0].rgbc;
    for (sint32 i = 0; i < 2; ++i)
    {
        flat.p[i].x = line->p[i].xy.x;
        flat.p[i].y = line->p[i].xy.y;
    }
    hd_ui_read(command, &flat);
    if (flat.p[0].x != flat.p[1].x || flat.p[0].y != flat.p[1].y)
        command->color[2] = command->color[3] = line->p[1].rgbc.r | ((uint32)line->p[1].rgbc.g << 8) | ((uint32)line->p[1].rgbc.b << 16);
}

void hd_ui_queue(const SPRT *source)
{
    HdUiCommand *command = hd_ui_append(0);
    if (command != 0)
    {
        command->sourceKind = 1;
        command->source = source;
    }
}

void hd_ui_queue(const POLY_FT4 *source)
{
    HdUiCommand *command = hd_ui_append(0);
    if (command != 0)
    {
        command->sourceKind = 2;
        command->source = source;
    }
}

void hd_ui_queue(const POLY_GT4 *source)
{
    HdUiCommand *command = hd_ui_append(0);
    if (command != 0)
    {
        command->sourceKind = 3;
        command->source = source;
    }
}

void hd_ui_queue(const POLY_F4 *source)
{
    HdUiCommand *command = hd_ui_append(0);
    if (command != 0)
    {
        command->sourceKind = 4;
        command->source = source;
    }
}

void hd_ui_queue(const POLY_G4 *source)
{
    HdUiCommand *command = hd_ui_append(0);
    if (command != 0)
    {
        command->sourceKind = 5;
        command->source = source;
    }
}

void hd_ui_queue(const POLY_F3 *source)
{
    HdUiCommand *command = hd_ui_append(0);
    if (command != 0)
    {
        command->sourceKind = 6;
        command->source = source;
    }
}

void hd_ui_queue(const POLY_G3 *source)
{
    HdUiCommand *command = hd_ui_append(0);
    if (command != 0)
    {
        command->sourceKind = 9;
        command->source = source;
    }
}

void hd_ui_queue(const LINE_G2 *source)
{
    HdUiCommand *command = hd_ui_append(0);
    if (command != 0)
    {
        command->sourceKind = 10;
        command->source = source;
    }
}

void hd_ui_queue(const LINE_F2 *source)
{
    HdUiCommand *command = hd_ui_append(0);
    if (command != 0)
    {
        command->sourceKind = 7;
        command->source = source;
    }
}

void hd_ui_queue(const DR_MODE *source)
{
    HdUiCommand *command = hd_ui_append(1);
    if (command != 0)
    {
        command->sourceKind = 8;
        command->source = source;
    }
}

void hd_ui_tach_reset(bool hold)
{
    for (sint32 player = 0; player < 2; ++player)
    {
        if (hold)
        {
            uiComplete.tach[player].previous = uiComplete.tach[player].current;
            uiTachSamples[player].previous = uiTachSamples[player].current;
            uiTachSamples[player].velocity = 0;
        }
        else
        {
            uiComplete.tach[player].valid = uiBuild.tach[player].valid = false;
            uiTachSamples[player].valid = false;
        }
    }
}

void hd_ui_offset_last(float x, float y)
{
    if (!uiActive || uiBuild.count == 0)
        return;
    HdUiCommand *command = uiBuild.commands + uiBuild.count - 1;
    command->offset[0] += x;
    command->offset[1] += y;
}

void hd_ui_tach_sample(sint32 player, float rpm, const void *source, uint32 tick)
{
    if (player < 0 || player >= 2)
        return;
    HdUiTachSample *sample = uiTachSamples + player;
    if (!sample->valid || sample->source != source || tick < sample->renderTick || tick - sample->tick > 16)
    {
        sample->previous = sample->current = rpm;
        sample->velocity = 0;
        sample->source = source;
        sample->tick = tick;
        sample->valid = source != 0;
    }
    else if (tick != sample->tick)
    {
        for (uint32 step = sample->tick; step < tick; ++step)
        {
            sample->previous = sample->current;
            float difference = sample->current - rpm;
            float change = (sample->velocity + 48 * difference) / 64;
            sample->current = rpm + (difference + change) * 0.472366553f;
            sample->velocity = (sample->velocity - 48 * change) * 0.472366553f;
        }
        sample->tick = tick;
    }
    sample->renderTick = tick;
}

static float hd_ui_tach_angle(float rpm)
{
    float angle = rpm * (65536.0f / 10800) + 0x5999;
    if (angle < 0x5999)
        angle = 0x5999;
    if (angle > 0x13334)
        angle = 0x13334;
    return angle * (6.28318530718f / 65536);
}

void hd_ui_tach(sint32 player, float rpm, const void *source, const Draw::tPixMap *pixmap)
{
    if (!uiActive || player < 0 || player >= 2 || uiBuild.count < 4)
        return;
    HdUiCommand *commands = uiBuild.commands + uiBuild.count - 4;
    for (sint32 i = 0; i < 4; ++i)
        if (commands[i].kind != 0 || commands[i].view != uiView)
            return;
    HdUiTach *tach = uiBuild.tach + player;
    const HdUiTach *previous = uiComplete.tach + player;
    tach->current = hd_ui_tach_angle(rpm);
    tach->previous = uiComplete.valid && !uiComplete.paused && previous->valid && previous->source == source ? previous->current : tach->current;
    tach->phaseOffset = 0;
    tach->phaseScale = 1;
    const HdUiTachSample *sample = uiTachSamples + player;
    if (sample->valid && sample->source == source)
    {
        tach->previous = hd_ui_tach_angle(sample->previous);
        tach->current = hd_ui_tach_angle(sample->current);
        tach->phaseOffset = (float)(sample->renderTick - sample->tick);
        tach->phaseScale = 1;
    }
    tach->source = source;
    tach->offsetX = uiBuild.views[uiView].offsetX;
    tach->offsetY = uiBuild.views[uiView].offsetY;
    tach->valid = true;
    for (sint32 i = 0; i < 4; ++i)
    {
        commands[i].tachPart = (uint8)(i + 1);
        commands[i].tachPlayer = (uint8)player;
    }
    hd_texture_region(pixmap, &commands[3].image);
    commands[3].imagePage = pixmap->tpage & 0x19f;
}

static void hd_ui_tach_command(HdUiCommand *command, const HdUiTach *tach, float phase)
{
    float previous = tach->previous;
    float current = tach->current;
    float phaseOffset = tach->phaseOffset;
    float phaseScale = tach->phaseScale;
    const HdUiTachSample *sample = uiTachSamples + command->tachPlayer;
    if (!uiComplete.paused && sample->valid && sample->source == tach->source)
    {
        previous = hd_ui_tach_angle(sample->previous);
        current = hd_ui_tach_angle(sample->current);
        phaseOffset = (float)(sample->renderTick - sample->tick);
        phaseScale = 1;
    }
    phase = (phase + phaseOffset) * phaseScale;
    if (phase < 0)
        phase = 0;
    if (phase > 1)
        phase = 1;
    float angle = previous + (current - previous) * phase;
    float cosine = cosf(angle), sine = sinf(angle);
    if (command->tachPart == 4)
    {
        for (sint32 i = 0; i < 4; ++i)
        {
            command->u[i] = cosine * 29 + (command->tachPlayer == 0 ? 29 : 117) + ((i & 1) != 0 ? 28 : 0);
            command->v[i] = sine * 29 + 157 + (i >= 2 ? 28 : 0);
        }
    }
    else if (command->tachPart == 2)
    {
        for (sint32 i = 0; i < 4; ++i)
        {
            float side = (i & 1) != 0 ? 0.5f : -0.5f;
            float end = i >= 2 ? 39.5f : -0.5f;
            command->x[i] = tach->offsetX + 14 - cosine * 29 + 0.5f + end * cosine - side * sine;
            command->y[i] = tach->offsetY + 14 - sine * 29 + 0.5f + end * sine + side * cosine;
        }
    }
    else
    {
        float shadow = command->tachPart == 3 ? 2.0f : 0.0f;
        command->x[0] = tach->offsetX + 14 + cosine * 10;
        command->y[0] = tach->offsetY + 14 + sine * 10 + shadow;
        for (sint32 i = 1; i < 3; ++i)
        {
            float tip = angle + (i == 1 ? -1 : 1) * (6.28318530718f / 128);
            command->x[i] = tach->offsetX + 14 - cosf(tip) * 32;
            command->y[i] = tach->offsetY + 14 - sinf(tip) * 32 + shadow;
        }
    }
}

static int hd_ui_order(const void *left, const void *right)
{
    const HdUiCommand *a = (const HdUiCommand *)left;
    const HdUiCommand *b = (const HdUiCommand *)right;
    if (a->view != b->view)
        return a->view < b->view ? -1 : 1;
    return a->order > b->order ? -1 : a->order < b->order ? 1 : 0;
}

void hd_ui_end_frame(void)
{
    if (!uiActive)
        return;
    uiActive = false;
    hd_frontend_end_frame();
    for (uint32 i = 0; i < uiBuild.count; ++i)
    {
        HdUiCommand *command = uiBuild.commands + i;
        switch (command->sourceKind)
        {
            case 1:
                hd_ui_read(command, (const SPRT *)command->source);
                break;
            case 2:
                hd_ui_read(command, (const POLY_FT4 *)command->source);
                break;
            case 3:
                hd_ui_read(command, (const POLY_GT4 *)command->source);
                break;
            case 4:
                hd_ui_read(command, (const POLY_F4 *)command->source);
                break;
            case 5:
                hd_ui_read(command, (const POLY_G4 *)command->source);
                break;
            case 6:
                hd_ui_read(command, (const POLY_F3 *)command->source);
                break;
            case 7:
                hd_ui_read(command, (const LINE_F2 *)command->source);
                break;
            case 8:
                command->page = (uint16)(((const DR_MODE *)command->source)->code[0] & 0x1ff);
                break;
            case 9:
                hd_ui_read(command, (const POLY_G3 *)command->source);
                break;
            case 10:
                hd_ui_read(command, (const LINE_G2 *)command->source);
                break;
        }
        command->source = 0;
        command->sourceKind = 0;
        for (sint32 vertex = 0; vertex < 4; ++vertex)
        {
            command->x[vertex] += command->offset[0];
            command->y[vertex] += command->offset[1];
        }
    }
    qsortPSX(uiBuild.commands, uiBuild.count, sizeof(*uiBuild.commands), hd_ui_order);
    sint32 currentView = -1;
    VID_RECT clip = {0, 0, 0, 0};
    uint16 page = 0;
    bool pageKnown = true;
    uint32 used = 0;
    for (uint32 i = 0; i < uiBuild.count; ++i)
    {
        HdUiCommand command = uiBuild.commands[i];
        const HdUiView *view = uiBuild.views + command.view;
        if (currentView != command.view)
        {
            currentView = command.view;
            clip = view->clip;
            page = view->page;
            pageKnown = true;
        }
        if (command.kind == 1)
        {
            page = command.page;
            pageKnown = true;
            continue;
        }
        if (command.kind == 2)
        {
            clip = command.clip;
            continue;
        }
        if (command.kind == 3)
        {
            pageKnown = hd_frontend_page_ui(command.clut, &page);
            command.clip = clip;
            command.x[0] = (float)view->offsetX;
            command.y[0] = (float)view->offsetY;
            uiBuild.commands[used++] = command;
            continue;
        }
        if (command.explicitPage)
        {
            page = command.page;
            pageKnown = true;
        }
        else
        {
            command.page = page;
            if (!pageKnown && (command.textured || command.semi))
            {
                uiBuild.valid = false;
                ++hd_ui_unknown_pages;
            }
        }
        command.clip = clip;
        for (sint32 point = 0; point < 4; ++point)
        {
            command.x[point] += view->offsetX;
            command.y[point] += view->offsetY;
        }
        uiBuild.commands[used++] = command;
    }
    uiBuild.count = used;
    HdUiFrame saved = uiComplete;
    uiComplete = uiBuild;
    uiBuild = saved;
    hd_ui_command_count = uiComplete.count;
}

static HdUiCanvas hd_ui_canvas(sint32 width, sint32 height, uint8 anchor)
{
    float fitWidth = (float)width, fitHeight = width * 0.75f;
    if (fitHeight > height)
    {
        fitHeight = (float)height;
        fitWidth = height * (4.0f / 3);
    }
    HdUiCanvas canvas;
    canvas.x = anchor == HdUiLayout::Left || anchor == HdUiLayout::Stretch ? 0 : anchor == HdUiLayout::Right ? width - fitWidth : (width - fitWidth) * 0.5f;
    canvas.y = (height - fitHeight) * 0.5f;
    canvas.scaleX = (anchor == HdUiLayout::Stretch ? width : fitWidth) / uiComplete.width;
    canvas.scaleY = fitHeight / uiComplete.height;
    return canvas;
}

static sint32 hd_ui_pixel_edge(float position)
{
    sint32 edge = (sint32)position;
    return edge + (position > edge);
}

static VID_RECT hd_ui_clip(const VID_RECT *clip, const HdUiCanvas *canvas)
{
    float left = clip->x > 0 ? (float)clip->x : 0;
    float top = clip->y > 0 ? (float)clip->y : 0;
    float right = (float)(clip->x + clip->w);
    float bottom = (float)(clip->y + clip->h);
    if (right > uiComplete.width)
        right = (float)uiComplete.width;
    if (bottom > uiComplete.height)
        bottom = (float)uiComplete.height;
    VID_RECT viewport;
    viewport.x = hd_ui_pixel_edge(canvas->x + left * canvas->scaleX - 0.5f);
    viewport.y = hd_ui_pixel_edge(canvas->y + top * canvas->scaleY - 0.5f);
    viewport.w = hd_ui_pixel_edge(canvas->x + right * canvas->scaleX - 0.5f) - viewport.x;
    viewport.h = hd_ui_pixel_edge(canvas->y + bottom * canvas->scaleY - 0.5f) - viewport.y;
    return viewport;
}

static void hd_ui_frontend_mapping(sint32 width, sint32 height, const VID_RECT *viewport, float mapping[4], float offsetX = 0, float offsetY = 0)
{
    HdUiCanvas canvas = hd_ui_canvas(width, height, HdUiLayout::Center);
    float fitWidth = canvas.scaleX * uiComplete.width, fitHeight = canvas.scaleY * uiComplete.height;
    float originX = canvas.x + offsetX * canvas.scaleX, originY = canvas.y + offsetY * canvas.scaleY;
    mapping[0] = fitWidth / viewport->w;
    mapping[1] = fitHeight / viewport->h;
    mapping[2] = (2 * (originX - viewport->x) + fitWidth) / viewport->w - 1;
    mapping[3] = 1 - (2 * (originY - viewport->y) + fitHeight) / viewport->h;
}

static const char uiVertex[] = "layout(location=0)in vec4 aPos;layout(location=1)in vec2 aUV;layout(location=2)in vec4 aColor;layout(location=4)in float aAlpha;flat out float vUiAlpha;\n"
                               "layout(location=5)in uvec4 aTex;layout(location=6)in uvec2 aRect;out vec2 vUV;out vec4 vColor;out float vDepth;out vec2 vFog;flat out uvec4 vUiTex;flat out ivec4 vRegion;\n"
                               "void main(){gl_Position=aPos;vUV=aUV;vColor=aColor/255.0;vUiAlpha=aAlpha;vDepth=0.0;vFog=vec2(0.0);vUiTex=aTex;vRegion=ivec4(ivec2((aTex.z>>1)&255u,(aTex.w>>1)&255u),ivec2(aRect));}\n";

static const char uiFragment[] = "flat in float vUiAlpha;flat in uvec4 vUiTex;flat in ivec4 vRegion;layout(location=1)out vec4 outSurface;\n" VID_PSX_SAMPLING_GLSL HD_VRAM_WORD_GLSL HD_PSX_COLOR_GLSL HD_PSX_PREMULTIPLIED_GLSL "void main(){bool maskOnly=uParams[0].z>0.5;bool composite=uParams[0].w>0.5;outSurface=vec4(0.0,0.0,0.0,1.0);"
                                 "if((vUiTex.w&1u)!=0u){outColor=composite?hdPsxPremultiplied(vColor.rgb,(vUiTex.x>>5)&3u,vUiAlpha<0.75):vec4(vColor.rgb,maskOnly?0.0:uParams[0].y);return;}"
                                 "ivec2 pixel=ivec2(floor(vUV));bool bounded=all(greaterThan(vRegion.zw,ivec2(0)));"
                                 "if(bounded)pixel=clamp(pixel,vRegion.xy,vRegion.xy+vRegion.zw-1);"
                                 "uint word=vidPsxDecode(vUiTex.x,vUiTex.y,pixel);"
                                 "uint stp=composite?(vUiAlpha<0.75?((word&32768u)!=0u?2u:1u):0u):uint(uParams[0].x);"
                                 "vec4 color=(vUiTex.w&512u)!=0u?hdPsxColor(vUV,vUiTex.x,vUiTex.y,vRegion,stp,word):vidPsxColor(word,stp,false);if(color.a==0.0)discard;"
                                 "outSurface.r=(word&32768u)!=0u?1.0:0.0;vec3 rgb=(vUiTex.z&1u)!=0u?color.rgb:color.rgb*vColor.rgb*(255.0/128.0);"
                                 "outColor=composite?hdPsxPremultiplied(clamp(rgb,0.0,1.0),(vUiTex.x>>5)&3u,vUiAlpha<0.75&&(word&32768u)!=0u):vec4(clamp(rgb,0.0,1.0),maskOnly?0.0:uParams[0].y);}";

static bool hd_ui_override_material(uint16 language)
{
    if (uiOverrideMaterials[language] != 0)
        return true;
    if (uiOverrideShader == 0)
        uiOverrideShader = vid_shader_create(uiVertex, uiOverrideFragment);
    if (uiOverrideShader == 0)
        return false;
    VID_MATERIAL *material = vid_mat_create();
    if (material == 0)
        return false;
    VID_MATERIAL_DATA *parameters = vid_mat_data(material);
    parameters->texture = uiOverrideTextures[language];
    parameters->shader = uiOverrideShader;
    parameters->blend = VID_BLEND_ALPHA;
    parameters->filter = VID_FILTER_LINEAR;
    parameters->depth_test = parameters->depth_write = 0;
    vid_mat_commit(material);
    uiOverrideMaterials[language] = material;
    return true;
}

bool hd_ui_prepare(sint32 width, sint32 height, float phase)
{
    if (!uiComplete.valid || width <= 0 || height <= 0)
        return false;
    const bool backdropFilter = (hd_texture_filtering_enabled & HD_FILTER_BACKDROP) != 0;
    const bool layoutChanged = uiPreparedWidth != width || uiPreparedHeight != height || uiPreparedBackdropFilter != backdropFilter;
    uiPreparedBackdropFilter = backdropFilter;
    uiPreparedWidth = width;
    uiPreparedHeight = height;
    if (uiComplete.count == 0)
        return true;
    if (hd_ui_frontend_models != 0 && uiComplete.frontend3d && !hd_frontend_prepare_ui())
        return false;
    VID_TEXTURE *vram = hd_vram_texture();
    if (vram == 0)
        return false;
    if (uiShader == 0)
        uiShader = vid_shader_create(uiVertex, uiFragment);
    if (uiShader == 0)
        return false;
    for (sint32 pass = 0; pass < 6; ++pass)
        if (uiMaterials[pass] == 0)
        {
            uiMaterials[pass] = vid_mat_create();
            if (uiMaterials[pass] == 0)
                return false;
            VID_MATERIAL_DATA *material = vid_mat_data(uiMaterials[pass]);
            material->texture = vram;
            material->shader = uiShader;
            material->params[0] = pass == 0 ? 0.0f : pass == 1 ? 1.0f : 2.0f;
            material->params[1] = pass == 2 ? 0.5f : pass == 5 ? 0.25f : 1.0f;
            material->blend = pass < 2 ? VID_BLEND_NONE : pass == 2 ? VID_BLEND_ALPHA : pass == 4 ? VID_BLEND_SUBTRACT : VID_BLEND_ADD;
            material->filter = VID_FILTER_NEAREST;
            material->depth_test = 0;
            material->depth_write = 0;
            vid_mat_commit(uiMaterials[pass]);
        }
    if (uiSurfaceMaterial == 0)
    {
        uiSurfaceMaterial = vid_mat_create();
        if (uiSurfaceMaterial == 0)
            return false;
        VID_MATERIAL_DATA *material = vid_mat_data(uiSurfaceMaterial);
        material->texture = vram;
        material->shader = uiShader;
        material->params[2] = 1;
        material->blend = VID_BLEND_ALPHA;
        material->surface_write = 1;
        material->filter = VID_FILTER_NEAREST;
        material->depth_test = material->depth_write = 0;
        vid_mat_commit(uiSurfaceMaterial);
    }
    for (sint32 surface = 0; surface < 2; ++surface)
        if (uiCompositeMaterials[surface] == 0)
        {
            uiCompositeMaterials[surface] = vid_mat_create();
            if (uiCompositeMaterials[surface] == 0)
                return false;
            VID_MATERIAL_DATA *material = vid_mat_data(uiCompositeMaterials[surface]);
            *material = *vid_mat_read(uiMaterials[2]);
            material->params[3] = 1;
            material->blend = VID_BLEND_PREMULTIPLIED;
            material->surface_write = surface;
            vid_mat_commit(uiCompositeMaterials[surface]);
        }
    if (uiCapacity < uiComplete.count)
    {
        VID_RECT *viewports = (VID_RECT *)realloc(uiViewports, uiComplete.count * sizeof(*viewports));
        if (viewports == 0)
            return false;
        uiViewports = viewports;
        vid_mesh_free(uiMesh);
        vid_index_free(uiIndices);
        uiIndices = 0;
        free(uiVertexCache);
        uiVertexCache = (HdUiVertexCache *)calloc(uiComplete.count, sizeof(*uiVertexCache));
        uiMesh = vid_mesh_create_2d(uiComplete.count * 4);
        uiIndices = vid_index_create(uiComplete.count * 6);
        uiCapacity = uiMesh != 0 ? uiComplete.count : 0;
        if (uiMesh == 0 || uiIndices == 0 || uiVertexCache == 0)
            return false;
        uint32 *indices = vid_index_data(uiIndices);
        const uint32 order[6] = {0, 1, 2, 2, 1, 3};
        for (uint32 i = 0; i < uiCapacity; ++i)
            for (sint32 corner = 0; corner < 6; ++corner)
                indices[i * 6 + corner] = i * 4 + order[corner];
        vid_index_commit(uiIndices, uiCapacity * 6);
        vid_index_static(uiIndices);
    }
    VID_VERTEX2D *vertices = vid_mesh_data_2d(uiMesh);
    HdUiCanvas canvases[4];
    for (sint32 i = 0; i < 4; ++i)
        canvases[i] = hd_ui_canvas(width, height, (uint8)i);
    for (uint32 i = 0; i < uiComplete.count; ++i)
    {
        const HdUiCommand *command = uiComplete.commands + i;
        HdUiCommand interpolated;
        if (command->kind == 4 && !hd_ui_override_material(command->clut))
            return false;
        if (command->tachPart != 0 && command->tachPlayer < 2 && uiComplete.tach[command->tachPlayer].valid)
        {
            interpolated = *command;
            hd_ui_tach_command(&interpolated, uiComplete.tach + command->tachPlayer, phase);
            command = &interpolated;
        }
        const HdUiCanvas *canvas = canvases + (command->anchor <= HdUiLayout::Stretch ? command->anchor : HdUiLayout::Center);
        VID_RECT *viewport = uiViewports + i;
        *viewport = hd_ui_clip(&command->clip, canvas);
        if (command->kind == 3)
        {
            uiVertexCache[i].valid = false;
            continue;
        }
        HdUiVertexCache *cached = uiVertexCache + i;
        if (!layoutChanged && cached->valid && memcmp(&cached->command, command, sizeof(*command)) == 0 && memcmp(&cached->viewport, viewport, sizeof(*viewport)) == 0)
            continue;
        cached->command = *command;
        cached->viewport = *viewport;
        cached->valid = true;
        const bool squareCorner = command->kind == 4 && command->clut == uiCornerSlot;
        const float cornerHeight = (command->y[2] - command->y[0]) * canvas->scaleY;
        VID_VERTEX2D updated[4];
        for (sint32 vertex = 0; vertex < 4; ++vertex)
        {
            sint32 corner = command->vertices == 3 && vertex == 3 ? 1 : vertex;
            VID_VERTEX2D *out = updated + vertex;
            memset(out, 0, sizeof(*out));
            if (viewport->w > 0 && viewport->h > 0)
            {
                // The PS1 canvas has non-square pixels. Keep the HD cap square
                // in output pixels, anchored to the edge of the button fill.
                const float x = squareCorner ? command->x[0] * canvas->scaleX + command->u[corner] * cornerHeight
                                             : command->x[corner] * canvas->scaleX;
                out->pos[0] = (canvas->x + x - viewport->x) * 2 / viewport->w - 1;
                out->pos[1] = 1 - (canvas->y + command->y[corner] * canvas->scaleY - viewport->y) * 2 / viewport->h;
            }
            out->pos[3] = 1;
            out->uv[0] = command->u[corner];
            out->uv[1] = command->v[corner];
            out->color[0] = (uint8)command->color[corner];
            out->color[1] = (uint8)(command->color[corner] >> 8);
            out->color[2] = (uint8)(command->color[corner] >> 16);
            out->color[3] = 255;
            out->alpha = command->semi ? 0.5f : 1.0f;
            out->tex[0] = command->page;
            out->tex[1] = command->clut;
            out->tex[2] = command->raw | (command->reflectionShade ? 2u : 0u);
            out->tex[3] = !command->textured;
            if (command->textured && command->image.width != 0 && (command->page & 0x19f) == command->imagePage)
            {
                out->tex[2] |= command->image.x << 1;
                out->tex[3] |= command->image.y << 1;
                // Bits 1-8 store V, and bit 9 keeps filtering independent of the bounds.
                if (backdropFilter)
                    out->tex[3] |= 1u << 9;
                out->rect[0] = command->image.width;
                out->rect[1] = command->image.height;
            }
        }
        if (memcmp(vertices + i * 4, updated, sizeof(updated)) != 0)
        {
            memcpy(vertices + i * 4, updated, sizeof(updated));
            vid_mesh_commit_range(uiMesh, i * 4, 4);
        }
    }
    return true;
}

bool hd_ui_render(bool surface)
{
    if (!uiComplete.valid)
        return false;
    bool success = true;
    hd_ui_draws = 0;
    memset(hd_ui_draws_by_view, 0, sizeof(hd_ui_draws_by_view));
    if (hd_ui_enabled == 0)
        return true;
    if (hd_ui_frontend_models != 0 && uiComplete.frontend3d)
        hd_frontend_begin_ui();
    for (uint32 i = 0; i < uiComplete.count; ++i)
    {
        const HdUiCommand *command = uiComplete.commands + i;
        if ((hd_ui_view_mask & (1 << command->view)) == 0 || uiViewports[i].w <= 0 || uiViewports[i].h <= 0)
            continue;
        vid_viewport(uiViewports[i]);
        if (command->kind == 4)
        {
            vid_pass(uiOverrideMaterials[command->clut]);
            success = vid_submit(uiMesh, uiIndices, i * 6, 6) != 0 && success;
            ++hd_ui_draws;
            ++hd_ui_draws_by_view[command->view];
            continue;
        }
        if (command->kind == 3)
        {
            if (hd_ui_frontend_models != 0)
            {
                if (surface)
                    return false;
                float mapping[4];
                hd_ui_frontend_mapping(uiPreparedWidth, uiPreparedHeight, uiViewports + i, mapping, command->x[0], command->y[0]);
                success = hd_frontend_draw_ui(command->clut, mapping) && success;
                ++hd_ui_draws;
                ++hd_ui_draws_by_view[command->view];
            }
            continue;
        }
        if (command->vertices == 0)
            continue;
        vid_uniforms(0, 0);
        if (!command->semi || ((command->page >> 5) & 3) != 2)
        {
            uint32 last = i;
            uint32 views = 1 << command->view;
            while (last + 1 < uiComplete.count)
            {
                const HdUiCommand *next = uiComplete.commands + last + 1;
                // Only ordinary PSX primitives share the composite material.
                if (next->kind != 0 || next->vertices == 0 || (hd_ui_view_mask & (1 << next->view)) == 0 || uiViewports[last + 1].w <= 0 || uiViewports[last + 1].h <= 0 || (next->semi && ((next->page >> 5) & 3) == 2) || memcmp(uiViewports + i, uiViewports + last + 1, sizeof(VID_RECT)) != 0)
                    break;
                ++last;
                views |= 1 << next->view;
            }
            vid_pass(uiCompositeMaterials[surface ? 1 : 0]);
            success = vid_submit(uiMesh, uiIndices, i * 6, (last - i + 1) * 6) != 0 && success;
            ++hd_ui_draws;
            for (sint32 view = 0; view < 10; ++view)
                if ((views & (1 << view)) != 0)
                    ++hd_ui_draws_by_view[view];
            i = last;
            continue;
        }
        vid_pass(uiMaterials[!command->semi ? 0 : command->textured ? 1 : 2 + ((command->page >> 5) & 3)]);
        success = vid_submit(uiMesh, uiIndices, i * 6, command->vertices == 3 ? 3 : 6) != 0 && success;
        ++hd_ui_draws;
        ++hd_ui_draws_by_view[command->view];
        if (command->semi && command->textured)
        {
            vid_pass(uiMaterials[2 + ((command->page >> 5) & 3)]);
            success = vid_submit(uiMesh, uiIndices, i * 6, command->vertices == 3 ? 3 : 6) != 0 && success;
            ++hd_ui_draws;
            ++hd_ui_draws_by_view[command->view];
        }
        if (surface)
        {
            vid_pass(uiSurfaceMaterial);
            success = vid_submit(uiMesh, uiIndices, i * 6, command->vertices == 3 ? 3 : 6) != 0 && success;
            ++hd_ui_draws;
            ++hd_ui_draws_by_view[command->view];
        }
    }
    return success;
}

bool hd_ui_present(void)
{
    sint32 width, height;
    vid_resize(&width, &height);
    if (!hd_ui_frontend_ready() || !hd_ui_prepare(width, height) || !vid_begin(0, 0, 0))
        return false;
    if (!hd_ui_render(false))
    {
        vid_cancel();
        return false;
    }
    return vid_end() != 0;
}

void hd_ui_startup_background(void)
{
    if (xport_hd == 0 || xport_is_headless() || hd_ui_enabled == 0 || uiStartupBackgroundDeadline != 0)
        return;
    if (!uiOverrideChecked[uiStartupBackgroundSlot])
        hd_ui_load_image(uiStartupBackgroundSlot);
    if (uiOverrideTextures[uiStartupBackgroundSlot] == 0)
        return;

    hd_ui_begin_frame(0);
    hd_ui_frontend_frame(true);
    const bool added = hd_ui_append_image(uiStartupBackgroundSlot, 0, 0, 512, 256, 0xffffff);
    hd_ui_end_frame();
    if (added && hd_ui_present())
    {
        // Keep vblank scanout from replacing the title during front-end startup.
        gpu_frame_begin();
        uiStartupBackgroundDeadline = xport_timer_get() + 2000000;
    }
}

void hd_ui_end_startup_background(bool waitForTitle)
{
    if (uiStartupBackgroundDeadline != 0)
    {
        // Front-end initialization counts toward the title's display time.
        while (waitForTitle && xport_timer_get() < uiStartupBackgroundDeadline && xport_poll())
        {
            systemtask(0);
            xport_timer_wait_frame(xport_frame() + 1);
        }
        gpu_frame_end();
        uiStartupBackgroundDeadline = 0;
    }
}

bool hd_ui_preview(void)
{
    hd_frontend_sample(1);
    if (!uiComplete.valid || uiComplete.count == 0)
        return false;
    sint32 width, height;
    vid_resize(&width, &height);
    if (width <= 0 || height <= 0 || !hd_ui_prepare(width, height))
        return false;
    VID_SAMPLE *samples[80 * 60];
    for (sint32 i = 0; i < 80 * 60; ++i)
        samples[i] = vid_sample_create();
    if (!vid_begin(0, 0, 0))
    {
        for (sint32 i = 0; i < 80 * 60; ++i)
            vid_sample_free(samples[i]);
        return false;
    }
    if (!hd_ui_render(false))
    {
        vid_cancel();
        for (sint32 i = 0; i < 80 * 60; ++i)
            vid_sample_free(samples[i]);
        return false;
    }
    VID_RECT viewport = {0, 0, width, height};
    vid_viewport(viewport);
    for (sint32 y = 0; y < 60; ++y)
        for (sint32 x = 0; x < 80; ++x)
            vid_sample(samples[y * 80 + x], (x + 0.5f) / 80, (y + 0.5f) / 60);
    bool result = vid_end() != 0;
#if defined(_DEBUG)
    FILE *file = result ? xport_fopen("../status/enhance/ui-preview.ppm", "wb") : 0;
    if (file != 0)
        fprintf(file, "P6\n80 60\n255\n");
#endif
    hd_ui_preview_hash = 2166136261;
    hd_ui_preview_pixels = 0;
    for (sint32 i = 0; i < 80 * 60; ++i)
    {
        uint32 color = vid_sample_color(samples[i]);
        hd_ui_preview_hash = (hd_ui_preview_hash ^ color) * 16777619;
        if (color != 0)
            ++hd_ui_preview_pixels;
#if defined(_DEBUG)
        uint8 rgb[3] = {(uint8)(color >> 16), (uint8)(color >> 8), (uint8)color};
        if (file != 0)
            fwrite(rgb, 1, 3, file);
#endif
        vid_sample_free(samples[i]);
    }
#if defined(_DEBUG)
    if (file != 0)
        fclose(file);
#endif
    return result;
}

void hd_ui_release(void)
{
    hd_ui_end_startup_background(false);
    hd_ui_invalidate();
    FramePresentation::ReleaseOriginal();
    free(uiBuild.commands);
    free(uiComplete.commands);
    free(uiViewports);
    memset(&uiBuild, 0, sizeof(uiBuild));
    memset(&uiComplete, 0, sizeof(uiComplete));
    uiViewports = 0;
    uiActive = false;
    vid_mesh_free(uiMesh);
    uiMesh = 0;
    vid_index_free(uiIndices);
    uiIndices = 0;
    free(uiVertexCache);
    uiVertexCache = 0;
    uiCapacity = 0;
    for (sint32 i = 0; i < 6; ++i)
    {
        vid_mat_free(uiMaterials[i]);
        uiMaterials[i] = 0;
    }
    vid_mat_free(uiSurfaceMaterial);
    for (sint32 surface = 0; surface < 2; ++surface)
    {
        vid_mat_free(uiCompositeMaterials[surface]);
        uiCompositeMaterials[surface] = 0;
    }
    uiSurfaceMaterial = 0;
    for (sint32 i = 0; i < uiImageSlots; ++i)
    {
        vid_mat_free(uiOverrideMaterials[i]);
        vid_tex_free(uiOverrideTextures[i]);
        uiOverrideMaterials[i] = 0;
        uiOverrideTextures[i] = 0;
        uiOverrideChecked[i] = false;
    }
    memset(uiGarageTVSlots, 0, sizeof(uiGarageTVSlots));
    vid_shader_free(uiOverrideShader);
    uiOverrideShader = 0;
    vid_shader_free(uiShader);
    uiShader = 0;
}
