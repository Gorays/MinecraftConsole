#include "../../../../stdafx.h"
#include "../entity/player.h"
#include "../entity/projectile.h"
#include "../item.h"
#include "../level.h"
#include "SnowballItem.h"
#include "../level/block/SoundTypes.h"

SnowballItem::SnowballItem(int id) : Item(id)
{
	this->maxStackSize = 16;
}

shared_ptr<ItemInstance> SnowballItem::use(shared_ptr<ItemInstance> instance, Level *level, shared_ptr<Player> player)
{
	if (!player->abilities.instabuild)
	{
		instance->count--;
	}
	level->playEntitySound((shared_ptr<Entity> ) player, eSoundType_RANDOM_BOW, 0.5f, 0.4f / (random->nextFloat() * 0.4f + 0.8f));
	if (!level->isClientSide) level->addEntity(std::make_shared<Snowball>(level, player));
	return instance;
}