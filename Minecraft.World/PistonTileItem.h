#pragma once
using namespace std;

#include "net/minecraft/world/item/TileItem.h"

class PistonTileItem : public TileItem 
{
public:
	PistonTileItem(int id);

	virtual int getLevelDataForAuxValue(int auxValue);
};