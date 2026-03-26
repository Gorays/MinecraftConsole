#pragma once
#include "net/minecraft/world/level/levelgen/feature/Feature.h"
#include "net/minecraft/world/level/material/Material.h"

class Level;

class CaveFeature : public Feature
{
	virtual bool place(Level *level, Random *random, int x, int y, int z);
};