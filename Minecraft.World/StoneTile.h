#pragma once
#include "net/minecraft/world/level/block/Tile.h"

class Random;

class StoneTile : public Tile
{
public:
	StoneTile(int id);
    virtual int getResource(int data, Random *random, int playerBonusLevel);
};