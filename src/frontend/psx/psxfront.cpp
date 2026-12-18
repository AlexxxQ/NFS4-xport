#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "xport.h"
#include "hd_frontend.h"
#include "hd_ui.h"
#include "psx.h"
#include "psx_gpu.h"
#include "eaclib/psx/eaclib.h"
#include "eaclib/psx/globals.h"
#include "eaclib/psx/pad.h"
#include "frontend/common/fescreen.h"
#include "frontend/common/fetextrender.h"
#include "frontend/common/fetools.h"
#include "frontend/common/front.h"
#include "frontend/psx/fetexture.h"
#include "frontend/psx/movie.h"
#include "frontend/psx/psxfront.h"
#include "game/common/audiocmn.h"
#include "game/common/car.h"
#include "game/common/carobj.h"
#include "game/common/frame.h"
#include "game/common/nfs3.h"
#include "game/common/paths.h"
#include "game/common/r3dcar.h"
#include "game/common/render.h"
#include "game/common/renderview.h"
#include "game/common/textsys.h"
#include "game/psx/audio.h"
#include "game/psx/cario.h"
#include "game/psx/draw.h"
#include "game/psx/drawc.h"
#include "game/psx/fe3dmenu.h"
#include "game/psx/font.h"
#include "game/psx/platform.h"
#include "game/psx/rendercache.h"
#include "game/psx/texture.h"
#include "lib/psx/blkfill.h"
#include "lib/psx/fixdmult.h"

struct shapetbl;

static const char *STR_FRMT = "%sz%s";
static char rendering3DEnvironmentInitialized;
char titleScreenDisplayed;
sint16 gFadeBrightness = 128;
char *creditShapeFile;
tTexture::ShapeInfo *gHelpShapes;
Car::tObj *gCarObj[2];
static uint16 ofs[2];

void Quick_DD(sint32 a, sint32 b, sint32 c)
{
    FUNCTION_MARKER(0x8004D778, "FRONT.BIN");
    Draw::DirectSetEnvironment(0, 0, 512, 240, a, b, c, 0, 0, 0);
}

void InitializeSpinningCars(void)
{
    FUNCTION_MARKER(0x8004D850, "FRONT.BIN");
    if ((uint8)rendering3DEnvironmentInitialized != 0)
        return;
    R3DCar::InMenu = 1;
    Platform::ResetDCTBuffer();
    Texture::InitMenuTexture();
    inFrontEnd = 1;
    CarIO::StartUp();
    R3DCar::StartUp();
    inFrontEnd = 0;
    DrawC::ReadeMapData();
    Fe3D::InitShowroom();
    GameSetup::gData.Weather = 0;
    for (sint32 i = 0; i < 2; ++i)
    {
        Car::tObj *car = static_cast<Car::tObj *>(reservememadr("carObj", sizeof(Car::tObj), 0));
        gCarObj[i] = car;
        blockclear(car, sizeof(*car));
        car->carInfo = &GameSetup::gData.carInfo[i];
        car->carInfo->carType = 1;
        strcpy(car->carName, GameSetup::gCarNames[car->carInfo->carType]);
        car->N.objID = i | 0x100;
        R3DCar::Instantiate3DCar(car, i);
        car->N.active = 1;
    }
    R3DCar::PostStartUp();
    gMenuRotate[1] = 0;
    gMenuRotate[0] = 0;
    blockclear(&gCView, sizeof(gCView));
    DrawC::gMenuColor[1] = -1;
    DrawC::gMenuColor[0] = -1;
    DrawC::gMenuLights = 0;
    DrawC::gMenuLightsDirection = 0;
    rendering3DEnvironmentInitialized = 1;
}

alignas(4) static char frontendDrawPackets[2][512 * 1024];

void PSXFront::AllocateDrawMemory(void)
{
    FUNCTION_MARKER(0x8004D7BC, "FRONT.BIN");
    Draw::InitViewOT();
    // Keep menu packets outside the game's managed heap
    if (!gpu_register_packet_range(frontendDrawPackets, sizeof(frontendDrawPackets)))
        abort();
    gTotalMem = sizeof(frontendDrawPackets[0]);
    gEnviro[0].server = frontendDrawPackets[0];
    gEnviro[1].server = frontendDrawPackets[1];
    Draw::SetViewMemBudget(Draw::gPlayer1View, gTotalMem);
}

void PSXFront::FreeDrawMemory(void)
{
    FUNCTION_MARKER(0x8004D830, "FRONT.BIN");
    hd_ui_invalidate();
    ClearPrimitivesBuffer();
}

void CleanupSpinningCars(void)
{
    FUNCTION_MARKER(0x8004D9CC, "FRONT.BIN");
    if ((uint8)rendering3DEnvironmentInitialized == 0)
        return;

    hd_frontend_release();
    DrawSync(0);
    for (sint32 i = 0; i < 2; ++i)
    {
        R3DCar::DeInstantiate3DCar(gCarObj[i]);
        purgememadr(gCarObj[i]);
    }
    inFrontEnd = 1;
    R3DCar::CleanUp();
    CarIO::CleanUp();
    inFrontEnd = 0;
    Texture::KillMenuTexture();
    PSXFront::FreeDrawMemory();
    R3DCar::InMenu = 0;
    gFlip = -1;
    rendering3DEnvironmentInitialized = 0;
    Platform::ResetDCTBuffer();

    char fname[60];
    sprintf(fname, "%sDCT.BIN", Paths_Paths[32]);
    uint32 handle = asyncloadfileat(fname, Platform::GetDCTBuffer(0, 0));
    while (getasyncreadstatus(handle) == 0)
        systemtask(0);
}

void CleanupSpinningCarsMenu(void)
{
    FUNCTION_MARKER(0x8004DAC4, "FRONT.BIN");
    if ((uint8)rendering3DEnvironmentInitialized != 0)
    {
        hd_frontend_release();
        DrawSync(0);
        for (sint32 i = 0; i < 2; ++i)
            R3DCar::DeInstantiate3DCarMenu(gCarObj[i]);
        Texture::CleanupMenuTexture();
        CarIO::ReStart();
    }
}

void DoTitleScreen(void)
{
    FUNCTION_MARKER(0x8004DB34, "FRONT.BIN");
    elapsedticks();
    if (creditShapeFile == 0)
    {
        char fileName[48];
        char artfilename[20];
        sprintf(artfilename, "title.psh");
        sprintf(fileName, STR_FRMT, Paths_Paths[32], artfilename);
        creditShapeFile = static_cast<char *>(loadshapeadr(fileName, 0));
        systemtask(0);
        if (creditShapeFile == 0)
            return;
    }
    shapetbl *tempShp2 = static_cast<shapetbl *>(locateshape(creditShapeFile, "back"));
    Quick_DD(1, 0, 1);
    settrans(0);
    movfxya(tempShp2, 0, 0);
    settrans(1);
    Quick_DD(0, 1, 0);
    hd_ui_startup_background();
    purgememadr(creditShapeFile);
    creditShapeFile = 0;
    titleScreenDisplayed = 1;
}

void DoLanguageScreen(void)
{
    FUNCTION_MARKER(0x8004DC34, "FRONT.BIN");
    Front::InitialMemCardCheck();
    if ((uint8)frontEnd.language == 0xFF)
        frontEnd.language = 0;
}

void PSXExitFrontend(void)
{
    FUNCTION_MARKER(0x8004DC70, "FRONT.BIN");
    CleanupSpinningCars();
    deltimer(PAD_update);
    Audio::DeInitDriver();
    if (gHelpShapes != 0)
    {
        purgememadr(gHelpShapes);
        gHelpShapes = 0;
    }
    ComingIntoTheFrontEndTheVeryFirstTime = 0;
}

void PSX_AllocShapes(void)
{
    FUNCTION_MARKER(0x8004DCC8, "FRONT.BIN");
    gHelpShapes = static_cast<tTexture::ShapeInfo *>(reservememadr("gHelpShapes", 59 * sizeof(*gHelpShapes), 0));
    blockclear(gHelpShapes, 59 * sizeof(*gHelpShapes));
}

void Init_RenderingEnvironment(void)
{
    FUNCTION_MARKER(0x8004DD0C, "FRONT.BIN");
    SetDefDispEnv(&gEnviro[0].disp, 0, 256, 512, 240);
    SetDefDispEnv(&gEnviro[1].disp, 0, 0, 512, 240);
    Draw::InitViews();
    Draw::gRearView = -1;
    Draw::gPlayer1View = Draw::SetView(0, 0, 0, 256, 512, 240, 0, 1, 10);
    blockclear(&gCView, sizeof(gCView));
    gCView.id = Draw::gPlayer1View;
    PSXFront::AllocateDrawMemory();
    Draw::gDoVSync = 1;
    FETextRender::SetABR(0, false);
    gFlip = 0;
}

void Init_PSX_FrontEnd(void)
{
    FUNCTION_MARKER(0x8004DDF8, "FRONT.BIN");
    gFlip = -1;
    addtimer(PAD_update);
    InitGeom();
    PSX_AllocShapes();
    Texture::InitMenuClut();
    screenwidth = 512;
    sint32 firstTime = ComingIntoTheFrontEndTheVeryFirstTime;
    screenbpp = 16;
    if (firstTime != 0)
    {
#if !defined(AP_WEB)
        sint32 movieResult = play_movie(4);
        if (movieResult != 1)
#endif
            play_movie(0);
        initlinkmode(0, 1, 1);
        Init_RenderingEnvironment();
        initlinkmode(0, 20, 0);
        DoLanguageScreen();
        TextSys::LoadWords((uint8)frontEnd.language);
        DoTitleScreen();
        initlinkmode(0, 1, 1);
        Front::SecondaryMemCardCheck();
    }
    else
    {
        Init_RenderingEnvironment();
        TextSys::LoadWords((uint8)frontEnd.language);
    }
    FeTools::init();
    Audio::InitDriver(0xD800, 0x18000);
    SetPlayList(frontEnd.GotAPlayList);
    AudioCmn::LoadFESamples();
    LoadAllHelpShapes();
}

static void AdjustShapeDrawing(tTexture::ShapeInfo *tShp, sint32 &x, sint32 &y, sint32 &flags, sint32 bright, sint32 *color, tDrawShapeExtended *extra)
{
    FUNCTION_MARKER(0x8004DF38, "FRONT.BIN");
    if ((flags & 0x400) != 0)
    {
        x = (x - tShp->centerx);
        y = (y - tShp->centery);
    }
    else if (y <= 0)
    {
        x = (x - tShp->centerx);
        y = (-(tShp->centery + y));
    }
    if ((flags & 0x100) != 0)
    {
        x = (x - ((sint32)tShp->width >> 1));
        y = (y - ((sint32)tShp->height >> 1));
    }
    if ((flags & 0x20) != 0)
    {
        uint32 axis = ((sint32)extra->flip_axis);
        uint32 height = ((sint32)tShp->height);
        y = ((axis << 1) - (y + height) + 1U);
        flags |= 2;
    }
    sint32 activeFlags = flags;
    if ((activeFlags & 0x10) != 0)
    {
        sint32 b = (sint32)((((uint32)extra->tint[0] >> 16) & 255U) * bright) / 128;
        sint32 g = (sint32)((((uint32)extra->tint[0] >> 8) & 255U) * bright) / 128;
        sint32 r = (sint32)((extra->tint[0] & 255U) * bright) / 128;
        color[0] = (((uint32)b << 16) | ((uint32)g << 8) | r);
        return;
    }
    if ((activeFlags & 0x80) != 0)
    {
        for (sint32 i = 0; i < 4; ++i)
        {
            sint32 b = (sint32)((((uint32)extra->tint[i] >> 16) & 255U) * bright) / 128;
            sint32 g = (sint32)((((uint32)extra->tint[i] >> 8) & 255U) * bright) / 128;
            sint32 r = (sint32)((extra->tint[i] & 255U) * bright) / 128;
            color[i] = (((uint32)b << 16) | ((uint32)g << 8) | r);
        }
        return;
    }
    if ((activeFlags & 0x40) != 0)
    {
        uint32 axis = (uint16)extra->flip_axis;
        uint32 position = (uint16)y;
        sint32 difference = axis - position + 1;
        if ((sint16)difference < 0)
            difference = -difference;
        uint32 fadetop = (uint32)difference << 1;
        if ((sint16)fadetop > 128)
            fadetop = 128;
        difference = axis - (position + (uint16)tShp->height) + 1;
        if ((sint16)difference < 0)
            difference = -difference;
        uint32 fadebottom = (uint32)difference << 1;
        if ((sint16)fadebottom > 128)
            fadebottom = 128;
        sint32 fbot = 128 - ((sint16)fadebottom);
        uint32 rgb = ((uint32)fbot << 16) | ((uint32)fbot << 8) | fbot;
        sint32 ftop = 128 - ((sint16)fadetop);
        color[0] = rgb;
        color[1] = rgb;
        rgb = ((uint32)ftop << 16) | ((uint32)ftop << 8) | ftop;
        color[2] = rgb;
        color[3] = rgb;
        return;
    }
    color[0] = (((uint32)bright << 16) | ((uint32)bright << 8) | bright);
}

static void submit_frontend_shape(Draw::PrimStruct *cprim, const sint16 x[4], const sint16 y[4], const uint8 u[4], const uint8 v[4], const sint32 colors[4], uint16 clut, uint16 page, uint8 code)
{
    uint32 position[4];
    uint32 texture[4];
    uint32 color[4];
    for (sint32 i = 0; i < 4; ++i)
    {
        position[i] = (uint16)x[i] | ((uint32)(uint16)y[i] << 16);
        texture[i] = u[i] | ((uint32)v[i] << 8);
        color[i] = (uint32)colors[i];
    }
    texture[0] |= (uint32)clut << 16;
    texture[1] |= (uint32)page << 16;
    uint32 *marker = (uint32 *)cprim->PrimPtr;
    if (FramePresentation::DeferQuad(marker, position, color, code, texture))
        *marker = getaddr(cprim->LastPrim);
    else
    {
        POLY_GT4 *prim = (POLY_GT4 *)marker;
        prim->tag = 0x0C000000 | getaddr(cprim->LastPrim);
        for (sint32 i = 0; i < 4; ++i)
        {
            memcpy(&prim->p[i].rgbc, color + i, sizeof(uint32));
            memcpy(&prim->p[i].xy, position + i, sizeof(uint32));
            prim->p[i].uv_attr = texture[i];
        }
        prim->p[0].rgbc.code = code;
        hd_ui_gt4(prim);
    }
    setaddr(cprim->LastPrim, marker);
    cprim->PrimPtr += sizeof(POLY_GT4);
}

static void DrawGouraudShape(tTexture::ShapeInfo *shp, sint32 flags, sint32 x, sint32 y, sint32 *color, sint32 abr)
{
    FUNCTION_MARKER(0x8004E264, "FRONT.BIN");
    sint32 height = (uint16)shp->height;
    uint32 width = (uint16)shp->width;
    sint32 bpp = (uint8)shp->depth;
    if ((flags & 2) != 0)
    {
        y = (y + ((sint16)height));
        height = -height;
    }
    sint32 v = (uint8)shp->shapey;
    uint32 vh = (uint16)shp->height;
    if ((flags & 2) != 0)
        --v;
    uint8 baseV = (uint8)v;
    uint32 bottom = (uint32)height + y;
    sint32 i = 0;
    for (;;)
    {
        sint32 offset = (sint16)i;
        sint32 currentWidth = shp->width;
        if (offset >= currentWidth)
            break;
        sint32 pixelOffset = offset * bpp / 16;
        uint32 shapeX = (uint16)shp->shapex;
        sint32 baseNumerator = ((sint16)shapeX) * 16;
        if (bpp == 0)
            abort();
        sint32 baseU = baseNumerator / bpp;
        uint32 pageX = shapeX + pixelOffset;
        sint32 pageNumerator = ((sint16)(pageX & ~63U)) * 16;
        sint32 pageU = pageNumerator / bpp;
        sint32 u = ((i + baseU) - pageU);
        sint32 w = 255 - ((sint16)u);
        sint32 remaining = currentWidth - offset;
        if (remaining < w)
            w = remaining;
        Draw::PrimStruct *cprim = &DrawC::carCache.head.cprim;
        sint16 vertexX[4], vertexY[4];
        uint8 textureU[4], textureV[4];
        uint16 clut, page;
        sint32 clutID = shp->clutID;
        clut = GetClut((clutID & 63) << 4, clutID >> 6);
        uint32 pageY = (uint16)shp->shapey;
        page = (uint16)(((shp->type & 3U) << 7) | ((abr & 3U) << 5) | ((pageY & 0x100U) >> 4) | ((pageX & 0x3C0U) >> 6) | ((pageY & 0x200U) << 2));
        sint32 addw = 0;
        if ((flags & 4) != 0 && shp->width < 255)
        {
            u = (u - 1);
            addw = 1;
        }
        textureU[0] = (uint8)u;
        textureV[0] = (uint8)v;
        textureU[1] = (uint8)(u + (uint32)w);
        textureV[1] = (uint8)v;
        textureU[2] = (uint8)u;
        textureU[3] = (uint8)(u + (uint32)w);
        textureV[2] = (uint8)(vh + baseV);
        textureV[3] = (uint8)(vh + baseV);
        if ((sint16)w <= 0)
            w = 1;
        uint32 adjust = addw - 1U;
        if ((flags & 4) != 0)
        {
            vertexX[0] = (sint16)(width + x - i + adjust);
            vertexY[0] = (sint16)y;
            uint32 shapeWidth = (uint16)shp->width;
            uint32 next = i + (uint32)w;
            vertexY[1] = (sint16)y;
            vertexX[1] = (sint16)(shapeWidth + x - next + adjust);
            shapeWidth = (uint16)shp->width;
            vertexY[2] = (sint16)bottom;
            vertexX[2] = (sint16)(shapeWidth + x - i + adjust);
            shapeWidth = (uint16)shp->width;
            vertexY[3] = (sint16)bottom;
            vertexX[3] = (sint16)(shapeWidth + x - next + adjust);
        }
        else
        {
            uint32 left = i + (uint32)x;
            uint32 right = left + w;
            vertexX[0] = (sint16)left;
            vertexY[0] = (sint16)y;
            vertexX[1] = (sint16)right;
            vertexY[1] = (sint16)y;
            vertexX[2] = (sint16)left;
            vertexY[2] = (sint16)bottom;
            vertexX[3] = (sint16)right;
            vertexY[3] = (sint16)bottom;
        }
        submit_frontend_shape(cprim, vertexX, vertexY, textureU, textureV, color, clut, page, (uint8)(0x3C + ((flags & 1) << 1)));
        i = (i + w);
    }
}

static void DrawFlatShape(tTexture::ShapeInfo *shp, sint32 flags, sint32 x, sint32 y, sint32 *color, sint32 abr)
{
    FUNCTION_MARKER(0x8004E638, "FRONT.BIN");
    sint32 value = color[0];
    color[3] = value;
    color[2] = value;
    color[1] = value;
    DrawGouraudShape(shp, flags, x, y, color, abr);
}

void DrawShapeExtended(sint32 index, sint32 flags, sint32 x, sint32 y, sint32 fade, sint32 abr, tDrawShapeExtended *extra)
{
    FUNCTION_MARKER(0x8004E678, "FRONT.BIN");
    tTexture::ShapeInfo *shapes = (flags & 8) != 0 ? gHelpShapes : gCurrentShapes;
    sint32 bright = (sint16)(128 - (uint32)fade);
    if ((flags & 0x200) != 0)
        shapes = extra->custom_shapes;
    tTexture::ShapeInfo *tShp = shapes + index;
    sint32 color[4];
    AdjustShapeDrawing(tShp, x, y, flags, bright, color, extra);
    const bool menuCorner = index == 30 && flags == 8;
    const uint32 imageStart = menuCorner ? hd_ui_image_start() : 0;
    if ((flags & 0xc0) == 0)
        DrawFlatShape(tShp, flags, x, y, color, abr);
    else
        DrawGouraudShape(tShp, flags, x, y, color, abr);
    if (menuCorner)
        hd_ui_menu_corner(imageStart, x, y, tShp->width, tShp->height, fade);
}

static void ScaleGouraudShape(tTexture::ShapeInfo *shp, sint32 flags, sint32 x, sint32 y, sint32 scalex, sint32 scaley, sint32 *color, sint32 abr)
{
    FUNCTION_MARKER(0x8004E77C, "FRONT.BIN");
    sint32 width = (uint16)shp->width;
    sint32 height = (uint16)shp->height;
    sint32 bpp = (uint8)shp->depth;
    Draw::PrimStruct *cprim = &DrawC::carCache.head.cprim;
    sint16 vertexX[4], vertexY[4];
    uint8 textureU[4], textureV[4];
    uint16 clut, page;
    sint32 clutID = shp->clutID;
    clut = GetClut((clutID & 63) << 4, clutID >> 6);
    uint32 pageY = (uint16)shp->shapey;
    uint32 pageX = (uint16)shp->shapex;
    page = (uint16)(((shp->type & 3U) << 7) | ((abr & 3U) << 5) | ((pageY & 0x100U) >> 4) | ((pageX & 0x3C0U) >> 6) | ((pageY & 0x200U) << 2));
    if ((flags & 4) != 0)
    {
        x = (x + fixedmult(scalex, (sint16)width));
        width = -width;
    }
    if ((flags & 2) != 0)
    {
        y = (y + fixedmult(scaley, (sint16)height));
        height = -height;
    }
    width = (sint16)width;
    vertexX[0] = (sint16)x;
    vertexY[0] = (sint16)y;
    sint32 scaled = fixedmult(scalex, width);
    height = (sint16)height;
    uint32 right = x - 1U;
    vertexX[1] = (sint16)(right + scaled);
    vertexY[1] = (sint16)y;
    vertexX[2] = (sint16)x;
    scaled = fixedmult(scaley, height);
    vertexY[2] = (sint16)(y + (uint32)scaled);
    scaled = fixedmult(scalex, width);
    right += (uint32)scaled;
    vertexX[3] = (sint16)right;
    scaled = fixedmult(scaley, height);
    vertexY[3] = (sint16)(y + (uint32)scaled);
    sint32 numerator = ((uint16)shp->shapex & 63) << 4;
    if (bpp == 0)
        abort();
    sint32 u = numerator / bpp;
    sint32 uw = (uint8)shp->width;
    sint32 vh = (uint8)shp->height;
    sint32 v = (uint8)shp->shapey;
    if ((flags & 4) != 0)
        --u;
    if ((flags & 2) != 0)
        --v;
    textureV[0] = (uint8)v;
    textureV[1] = (uint8)v;
    textureU[0] = (uint8)u;
    textureU[1] = (uint8)(u + uw);
    textureU[2] = (uint8)u;
    textureV[2] = (uint8)(v + vh);
    textureU[3] = (uint8)(u + uw);
    textureV[3] = (uint8)(v + vh);
    submit_frontend_shape(cprim, vertexX, vertexY, textureU, textureV, color, clut, page, (uint8)(0x3C + ((flags & 1) << 1)));
}

static void ScaleFlatShape(tTexture::ShapeInfo *shp, sint32 flags, sint32 x, sint32 y, sint32 scalex, sint32 scaley, sint32 *color, sint32 abr)
{
    FUNCTION_MARKER(0x8004EA38, "FRONT.BIN");
    sint32 value = color[0];
    color[3] = value;
    color[2] = value;
    color[1] = value;
    ScaleGouraudShape(shp, flags, x, y, scalex, scaley, color, abr);
}

void ScaleShapeExtended(sint32 index, sint32 flags, sint32 x, sint32 y, sint32 fade, sint32 abr, tDrawShapeExtended *extra)
{
    FUNCTION_MARKER(0x8004EA88, "FRONT.BIN");
    sint32 scalex = 131072;
    sint32 scaley = 65536;
    tTexture::ShapeInfo *shapes = (flags & 8) != 0 ? gHelpShapes : gCurrentShapes;
    sint32 bright = (sint16)(128 - (uint32)fade);
    if ((flags & 0x200) != 0)
        shapes = extra->custom_shapes;
    tTexture::ShapeInfo *tShp = shapes + index;
    sint32 color[4];
    AdjustShapeDrawing(tShp, x, y, flags, bright, color, extra);
    if ((flags & 0xc0) == 0)
        ScaleFlatShape(tShp, flags, x, y, scalex, scaley, color, abr);
    else
        ScaleGouraudShape(tShp, flags, x, y, scalex, scaley, color, abr);
}

void LoadAllHelpShapes(void)
{
    FUNCTION_MARKER(0x8004EBB4, "FRONT.BIN");
    char fullName[48];
    sprintf(fullName, "%szperm.psh", Paths_Paths[32]);
    char *permFile = static_cast<char *>(loadshapeadr(fullName, 0));
    if (permFile != 0)
    {
        for (sint32 i = 0; i < 59; ++i)
            FETexture::LoadPmx(permFile, i, &gHelpShapes[i]);
        purgememadr(permFile);
    }
}

static bool defer_frontend_quad(Draw::PrimStruct *cprim, const uint32 position[4], const uint32 color[4], uint8 code)
{
    uint32 *marker = (uint32 *)cprim->PrimPtr;
    if (!FramePresentation::DeferQuad(marker, position, color, code))
        return false;
    *marker = getaddr(cprim->LastPrim);
    setaddr(cprim->LastPrim, marker);
    cprim->PrimPtr += (code & 16) != 0 ? sizeof(POLY_G4) : sizeof(POLY_F4);
    return true;
}

static void frontend_square_positions(uint32 position[4], sint32 x, sint32 y, sint32 w, sint32 h)
{
    uint32 right = x + (uint32)w;
    uint32 bottom = y + (uint32)h;
    position[0] = (uint16)x | ((uint32)(uint16)y << 16);
    position[1] = (uint16)right | ((uint32)(uint16)y << 16);
    position[2] = (uint16)x | ((uint32)(uint16)bottom << 16);
    position[3] = (uint16)right | ((uint32)(uint16)bottom << 16);
}

void PSXDrawSquare(sint32 col, sint32 x, sint32 y, sint32 w, sint32 h)
{
    FUNCTION_MARKER(0x8004EC44, "FRONT.BIN");
    uint32 position[4];
    frontend_square_positions(position, x, y, w, h);
    uint32 colors[4] = {(uint32)col, (uint32)col, (uint32)col, (uint32)col};
    Draw::PrimStruct *cprim = &DrawC::carCache.head.cprim;
    if (defer_frontend_quad(cprim, position, colors, 0x28))
        return;
    POLY_F4 *prim = reinterpret_cast<POLY_F4 *>(cprim->PrimPtr);
    uint32 *ot = cprim->LastPrim;
    setaddr(prim, getaddr(ot));
    cprim->PrimPtr = reinterpret_cast<char *>(prim + 1);
    setaddr(ot, prim);
    uint32 color = col;
    memcpy(&prim->rgbc, &color, sizeof(color));
    setcode(prim, 0x28);
    prim->p[0].y = (sint16)y;
    prim->p[1].y = (sint16)y;
    uint32 right = x + (uint32)w;
    uint32 bottom = y + (uint32)h;
    setlen(prim, 5);
    prim->p[0].x = (sint16)x;
    prim->p[1].x = (sint16)right;
    prim->p[2].x = (sint16)x;
    prim->p[2].y = (sint16)bottom;
    prim->p[3].x = (sint16)right;
    prim->p[3].y = (sint16)bottom;
    hd_ui_f4(prim);
}

void PSXDrawGouraudSquare(sint32 x, sint32 y, sint32 w, sint32 h, sint32 c1, sint32 c2, sint32 c3, sint32 c4)
{
    FUNCTION_MARKER(0x8004ECDC, "FRONT.BIN");
    uint32 position[4];
    frontend_square_positions(position, x, y, w, h);
    uint32 colors[4] = {(uint32)c1, (uint32)c2, (uint32)c3, (uint32)c4};
    Draw::PrimStruct *cprim = &DrawC::carCache.head.cprim;
    if (defer_frontend_quad(cprim, position, colors, 0x38))
        return;
    POLY_G4 *prim = reinterpret_cast<POLY_G4 *>(cprim->PrimPtr);
    uint32 *ot = cprim->LastPrim;
    setaddr(prim, getaddr(ot));
    cprim->PrimPtr = reinterpret_cast<char *>(prim + 1);
    setaddr(ot, prim);
    uint32 color = c1;
    memcpy(&prim->p[0].rgbc, &color, sizeof(color));
    color = c2;
    memcpy(&prim->p[1].rgbc, &color, sizeof(color));
    color = c3;
    memcpy(&prim->p[2].rgbc, &color, sizeof(color));
    color = c4;
    memcpy(&prim->p[3].rgbc, &color, sizeof(color));
    SetPolyG4(prim);
    uint32 right = x + (uint32)w;
    uint32 bottom = y + (uint32)h;
    prim->p[0].xy.y = (sint16)y;
    prim->p[1].xy.y = (sint16)y;
    prim->p[0].xy.x = (sint16)x;
    prim->p[1].xy.x = (sint16)right;
    prim->p[2].xy.x = (sint16)x;
    prim->p[2].xy.y = (sint16)bottom;
    prim->p[3].xy.x = (sint16)right;
    prim->p[3].xy.y = (sint16)bottom;
    hd_ui_g4(prim);
}

void PSXDrawTransGouraudSquare(sint32 x, sint32 y, sint32 w, sint32 h, sint32 opacity, sint32 c1, sint32 c2, sint32 c3, sint32 c4)
{
    FUNCTION_MARKER(0x8004EDCC, "FRONT.BIN");
    if (opacity <= 0)
        return;
    uint32 top = (uint32)y << 16;
    uint32 bottom = (y + (uint32)h) << 16;
    uint32 right = x + (uint32)w;
    uint32 xy0 = top | x;
    uint32 xy1 = top | right;
    uint32 xy2 = bottom | x;
    uint32 xy3 = bottom | right;
    uint32 position[4] = {xy0, xy1, xy2, xy3};
    uint32 colors[4] = {(uint32)c1, (uint32)c2, (uint32)c3, (uint32)c4};
    for (sint32 i = 0; i < opacity; ++i)
    {
        Draw::PrimStruct *cprim = &DrawC::carCache.head.cprim;
        if (defer_frontend_quad(cprim, position, colors, 0x39))
            continue;
        POLY_G4 *prim = reinterpret_cast<POLY_G4 *>(cprim->PrimPtr);
        uint32 *ot = cprim->LastPrim;
        setaddr(prim, getaddr(ot));
        cprim->PrimPtr = reinterpret_cast<char *>(prim + 1);
        setaddr(ot, prim);
        memcpy(&prim->p[0].xy, &xy0, sizeof(xy0));
        memcpy(&prim->p[2].xy, &xy2, sizeof(xy2));
        uint32 color = c1;
        memcpy(&prim->p[0].rgbc, &color, sizeof(color));
        color = c2;
        memcpy(&prim->p[1].rgbc, &color, sizeof(color));
        color = c3;
        memcpy(&prim->p[2].rgbc, &color, sizeof(color));
        color = c4;
        memcpy(&prim->p[3].rgbc, &color, sizeof(color));
        setcode(prim, 0x39);
        setlen(prim, 8);
        memcpy(&prim->p[1].xy, &xy1, sizeof(xy1));
        memcpy(&prim->p[3].xy, &xy3, sizeof(xy3));
        hd_ui_g4(prim);
    }
}

void PSXDrawTransSquare(sint32 col, sint32 x, sint32 y, sint32 w, sint32 h, sint16 opacity)
{
    FUNCTION_MARKER(0x8004EED0, "FRONT.BIN");
    if (opacity <= 0)
        return;
    uint32 right = x + (uint32)w;
    uint32 bottom = y + (uint32)h;
    uint32 position[4];
    frontend_square_positions(position, x, y, w, h);
    uint32 colors[4] = {(uint32)col, (uint32)col, (uint32)col, (uint32)col};
    for (sint32 i = 0; i < opacity; ++i)
    {
        Draw::PrimStruct *cprim = &DrawC::carCache.head.cprim;
        if (defer_frontend_quad(cprim, position, colors, 0x2a))
            continue;
        POLY_F4 *prim = reinterpret_cast<POLY_F4 *>(cprim->PrimPtr);
        uint32 *ot = cprim->LastPrim;
        setaddr(prim, getaddr(ot));
        cprim->PrimPtr = reinterpret_cast<char *>(prim + 1);
        setaddr(ot, prim);
        uint32 color = col;
        memcpy(&prim->rgbc, &color, sizeof(color));
        setcode(prim, 0x2A);
        setlen(prim, 5);
        prim->p[0].x = (sint16)x;
        prim->p[0].y = (sint16)y;
        prim->p[1].x = (sint16)right;
        prim->p[1].y = (sint16)y;
        prim->p[2].x = (sint16)x;
        prim->p[2].y = (sint16)bottom;
        prim->p[3].x = (sint16)right;
        prim->p[3].y = (sint16)bottom;
        hd_ui_f4(prim);
    }
}

void FontUpsideDownBlit(sint32 x, sint32 y, void *src, sint32 u, sint32 v, charactertbl *ch, sint32)
{
    FUNCTION_MARKER(0x8004EFB4, "FRONT.BIN");
    Draw::PrimStruct *cprim = &DrawC::carCache.head.cprim;
    POLY_FT4 *prim = reinterpret_cast<POLY_FT4 *>(cprim->PrimPtr);
    sint32 width = ch->width;
    sint32 height = ch->height;
    sint32 yoffset = (sint8)ch->yoffset;
    cprim->PrimPtr = reinterpret_cast<char *>(prim + 1);
    uint32 *ot = cprim->LastPrim;
    uint32 packed;
    memcpy(&packed, static_cast<const char *>(src) + 12, sizeof(packed));
    sint32 dv = (sint32)(packed << 4) >> 20;
    sint32 row = ((dv + (uint32)v) & 255U) - 1;
    setaddr(prim, getaddr(ot));
    uint32 tint = font::tint;
    setaddr(ot, prim);
    memcpy(&prim->rgbc, &tint, sizeof(tint));
    setlen(prim, 9);
    setcode(prim, 0x2C);
    uint32 upper = y - yoffset * 2U + 5U - (uint32)height;
    prim->p[0].attr = gFontClut;
    uint32 type = *static_cast<const uint8 *>(src);
    memcpy(&packed, static_cast<const char *>(src) + 12, sizeof(packed));
    prim->p[0].uv.v = (uint8)row;
    prim->p[1].uv.v = (uint8)row;
    prim->p[0].uv.u = (uint8)u;
    prim->p[1].uv.u = (uint8)(u + (uint32)width);
    prim->p[2].uv.u = (uint8)u;
    prim->p[2].uv.v = (uint8)(row + height);
    prim->p[3].uv.u = (uint8)(u + (uint32)width);
    prim->p[3].uv.v = (uint8)(row + height);
    prim->p[0].xy.x = (sint16)x;
    prim->p[1].attr = (uint16)(((type & 3) << 7) | ((packed >> 20) & 16U) | ((packed & 0x3FFU) >> 6));
    uint32 right = x + (uint32)width;
    uint32 lower = upper + height;
    prim->p[0].xy.y = (sint16)lower;
    prim->p[1].xy.x = (sint16)right;
    prim->p[1].xy.y = (sint16)lower;
    prim->p[2].xy.x = (sint16)x;
    prim->p[2].xy.y = (sint16)upper;
    prim->p[3].xy.x = (sint16)right;
    prim->p[3].xy.y = (sint16)upper;
    hd_ui_ft4(prim);
}

void PSXFront::ResetOverlayGraphics(void)
{
    rendering3DEnvironmentInitialized = 0;
    gCarObj[0] = gCarObj[1] = 0;
    gHelpShapes = 0;
    gCurrentShapes = 0;
    creditShapeFile = 0;
    titleScreenDisplayed = 0;
    gFadeBrightness = 128;
    ofs[0] = ofs[1] = 0;
    showRoomFlag = 0;
    gMenuRotate[0] = gMenuRotate[1] = 0;
    gShowroomLights = 0;
    font12 = font18 = fontTitle = 0;
    currentSize = 0;
}
