#ifndef HD_CAR_NORMALS_H
#define HD_CAR_NORMALS_H

#include "xport.h"
#include "vid.h"
#include "game/common/transformer.h"

void hd_car_normals_capture(const Transformer::zScene *scene, sint32 part, const Transformer::zObj *object);
void hd_car_normals_forget(const Transformer::zScene *scene);
const VEC3F *hd_car_normals_read(const Transformer::zObj *object);

inline bool hd_car_upright(sint32 part)
{
    return part == 9 || part == 11;
}

uint8 hd_car_render_flags(sint32 part);
void hd_car_upright_normals(VID_VERTEXHD *triangle, const Transformer::zObj *object, sint32 type);

#endif
