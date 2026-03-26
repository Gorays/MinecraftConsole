#pragma once
#include "net/minecraft/world/level/levelgen/feature/Feature.h"

class HellPortalFeature : public Feature
{
public:
    virtual bool place(Level *level, Random *random, int x, int y, int z);
};