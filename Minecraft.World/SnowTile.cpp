#include "stdafx.h"
#include "net.minecraft.world.level.h"

#include "net.minecraft.world.item.h"
#include "SnowTile.h"

#if defined(_WINDOWS64) && defined(MINECRAFT_SERVER_BUILD)
#include "../Minecraft.Server/FourKitBridge.h"
#include "Dimension.h"
#endif

SnowTile::SnowTile(int id) : Tile(id, Material::snow)
{
	setTicking(true);
}


int SnowTile::getResource(int data, Random *random, int playerBonusLevel)
{
	return Item::snowBall->id;
}

int SnowTile::getResourceCount(Random *random)
{
	return 4;
}

void SnowTile::tick(Level *level, int x, int y, int z, Random *random)
{
	if (level->getBrightness(LightLayer::Block, x, y, z) > 11)
    {
#if defined(_WINDOWS64) && defined(MINECRAFT_SERVER_BUILD)
		if (FourKitBridge::FireBlockFade(level->dimension->id, x, y, z, 0, 0))
			return;
#endif
		this->spawnResources(level, x, y, z, level->getData(x, y, z), 0);
		level->removeTile(x, y, z);
	}
}

bool SnowTile::shouldTileTick(Level *level, int x,int y,int z)
{
	return level->getBrightness(LightLayer::Block, x, y, z) > 11;
}