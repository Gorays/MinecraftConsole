#include "../../../../../stdafx.h"
#include "MinecartSpawnerRenderer.h"
#include "../../../../../../Minecraft.World/net/minecraft/world/level/block/Tile.h"
#include "../../../../../../Minecraft.World/net/minecraft/world/item.h"
#include "../../../client/renderer/blockentity/MobSpawnerRenderer.h"

void MinecartSpawnerRenderer::renderMinecartContents(shared_ptr<MinecartSpawner> cart, float a, Tile *tile, int tileData)
{
    MinecartRenderer::renderMinecartContents(cart, a, tile, tileData);

    if (tile == Tile::mobSpawner)
	{
        MobSpawnerRenderer::render(cart->getSpawner(), cart->x, cart->y, cart->z, a);
    }
}