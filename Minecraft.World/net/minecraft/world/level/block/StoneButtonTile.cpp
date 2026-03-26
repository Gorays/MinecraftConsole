#include "../../../../../stdafx.h"
#include "../../../../minecraft.h"
#include "StoneButtonTile.h"

StoneButtonTile::StoneButtonTile(int id) : ButtonTile(id, false)
{
}

Icon *StoneButtonTile::getTexture(int face, int data)
{
	return Tile::stone->getTexture(Facing::UP);
}