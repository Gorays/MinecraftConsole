#include "../../../../stdafx.h"
#include "../entity/animal.h"
#include "../entity/player.h"
#include "../entity/ai/goal.h"
#include "../item.h"
#include "CarrotOnAStickItem.h"

CarrotOnAStickItem::CarrotOnAStickItem(int id) : Item(id)
{
	setMaxStackSize(1);
	setMaxDamage(25);
}

bool CarrotOnAStickItem::isHandEquipped()
{
	return true;
}

bool CarrotOnAStickItem::isMirroredArt()
{
	return true;
}

shared_ptr<ItemInstance> CarrotOnAStickItem::use(shared_ptr<ItemInstance> itemInstance, Level *level, shared_ptr<Player> player)
{
	if (player->isRiding())
	{
		shared_ptr<Pig> pig = dynamic_pointer_cast<Pig>(player->riding);
		if(pig)
		{
			if (pig->getControlGoal()->canBoost() && itemInstance->getMaxDamage() - itemInstance->getAuxValue() >= 7)
			{
				pig->getControlGoal()->boost();
				itemInstance->hurtAndBreak(7, player);

				if (itemInstance->count == 0)
				{
					shared_ptr<ItemInstance> replacement = std::make_shared<ItemInstance>(Item::fishingRod);
					replacement->setTag(itemInstance->tag);
					return replacement;
				}
			}
		}
	}

	return itemInstance;
}