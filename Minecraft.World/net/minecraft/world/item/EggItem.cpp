using namespace std;

#include "../../../../stdafx.h"
#include "../../nbt.h"
#include "../level/tile.h"
#include "../phys.h"
#include "../level.h"
#include "../item.h"
#include "../entity/player.h"
#include "../item.h"
#include "../entity/global.h"
#include "../entity/projectile.h"
#include "EggItem.h"
#include "../level/block/SoundTypes.h"


EggItem::EggItem(int id) : Item( id )
{
	maxStackSize = 16;
}

shared_ptr<ItemInstance> EggItem::use(shared_ptr<ItemInstance> instance, Level *level, shared_ptr<Player> player)
{
	if (!player->abilities.instabuild)
	{
		instance->count--;
	}
	level->playEntitySound( player, eSoundType_RANDOM_BOW, 0.5f, 0.4f / (random->nextFloat() * 0.4f + 0.8f));
	if (!level->isClientSide) level->addEntity(std::make_shared<ThrownEgg>(level, player));
	return instance;
}
