#include "../../../../stdafx.h"
#include "../../network/packet.h"
#include "../entity.h"
#include "../entity/player.h"
#include "../level.h"
#include "../level/chunk.h"
#include "../level/material.h"
#include "../level/saveddata.h"
#include "../level/tile.h"
#include "../entity/projectile.h"
#include "../../world.h"
#include "../../../../ItemInstance.h"
#include "FishingRodItem.h"
#include "../level/block/SoundTypes.h"

FishingRodItem::FishingRodItem(int id) : Item(id)
{
	setMaxDamage(64);
	setMaxStackSize(1);
	emptyIcon = nullptr;
}

bool FishingRodItem::isHandEquipped() 
{
	return true;
}

bool FishingRodItem::isMirroredArt() 
{
	return true;
}

shared_ptr<ItemInstance> FishingRodItem::use(shared_ptr<ItemInstance> instance, Level *level, shared_ptr<Player> player) 
{
	if (player->fishing != nullptr) 
	{
		int dmg = player->fishing->retrieve();
		instance->hurtAndBreak(dmg, player);
		player->swing();
	} 
	else 
	{
		level->playEntitySound(player, eSoundType_RANDOM_BOW, 0.5f, 0.4f / (random->nextFloat() * 0.4f + 0.8f));
		if (!level->isClientSide) 
		{
			// 4J Stu - Move the player->fishing out of the ctor as we cannot reference 'this'
			shared_ptr<FishingHook> hook = std::make_shared<FishingHook>(level, player);
			player->fishing = hook;
			level->addEntity( shared_ptr<FishingHook>( hook ) );
		}
		player->swing();
	}
	return instance;
}

void FishingRodItem::registerIcons(IconRegister *iconRegister)
{
        icon = iconRegister->registerIcon(getIconName() + L"_uncast");
	emptyIcon = iconRegister->registerIcon(getIconName() + L"_cast");
}

Icon *FishingRodItem::getEmptyIcon()
{
	return emptyIcon;
}
