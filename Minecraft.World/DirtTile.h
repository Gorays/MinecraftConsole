#pragma once
#include "net/minecraft/world/level/block/Tile.h"

class DirtTile : public Tile
{
	friend class Tile;
protected:
	DirtTile(int id);
};