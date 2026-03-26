#include "../../../../../../stdafx.h"
#include "../../player.h"
#include "../../npc.h"
#include "LookAtTradingPlayerGoal.h"

LookAtTradingPlayerGoal::LookAtTradingPlayerGoal(Villager *villager) : LookAtPlayerGoal(static_cast<Mob *>(villager), typeid(Player), 8)
{
	this->villager = villager;
}

bool LookAtTradingPlayerGoal::canUse()
{
	if (villager->isTrading())
	{
		lookAt = weak_ptr<Entity>(dynamic_pointer_cast<Entity>(villager->getTradingPlayer()));
		return true;
	}
	return false;
}