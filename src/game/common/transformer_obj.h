#ifndef TRANSFORMER_OBJ_H
#define TRANSFORMER_OBJ_H

#include "xport.h"
#include "game/common/mathnfs.h"
#include "game/common/transformer.h"

struct Transformer::zObj
{
    uint16 numVertex;
    uint16 numFacet;
    coorddef translation;
    COORD16 *vertex;
    COORD16 *Nvertex;
    Transformer::zFacet *facet;
    const uint16 *uv16;
    const float *uv32;
    const float *vertex32;
    const uint16 *indices16;

    void faceIndices(const Transformer::zFacet *face, uint16 out[3]) const
    {
        if (indices16)
        {
            const uint16 *ids = indices16 + 3 * (face - facet);
            for (int i = 0; i < 3; ++i) out[i] = ids[i];
            return;
        }
        out[0] = face->vertexId0;
        out[1] = face->vertexId1;
        out[2] = face->vertexId2;
    }
};

#endif
