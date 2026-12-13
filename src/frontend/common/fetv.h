#ifndef FETV_H
#define FETV_H

#include "xport.h"
#include "frontend/common/screenpinkslips.h"

void DrawTVLines(tTVConfig &tv);
struct HdUiGarageTV;
void DrawTV(tTVConfig &tv, sint32 picture = -1, const HdUiGarageTV *garage = 0);
void InitTV(tTVConfig &tv, tTexture::ShapeInfo *textures, sint16 index);
void TurnOffTV(tTVConfig &tv);
void TurnOnTV(tTVConfig &tv);

#endif
