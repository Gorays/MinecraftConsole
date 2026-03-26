#pragma once
#include "../../../client/renderer/entity/MinecartRenderer.h"

class MinecartSpawner;

class MinecartSpawnerRenderer : public MinecartRenderer
{
protected:
    void renderMinecartContents(shared_ptr<MinecartSpawner> cart, float a, Tile *tile, int tileData);
};