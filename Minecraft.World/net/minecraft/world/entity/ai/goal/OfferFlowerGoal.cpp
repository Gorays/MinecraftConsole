#include "../../../../../../stdafx.h"
#include "../control.h"
#include "../../npc.h"
#include "../../animal.h"
#include "../../../level.h"
#include "../../../phys.h"
#include "OfferFlowerGoal.h"

OfferFlowerGoal::OfferFlowerGoal(VillagerGolem *golem)
{
	this->golem = golem;
	setRequiredControlFlags(Control::MoveControlFlag | Control::LookControlFlag);
}

bool OfferFlowerGoal::canUse()
{
	if (!golem->level->isDay()) return false;
	if (golem->getRandom()->nextInt(8000) != 0) return false;
	villager = weak_ptr<Villager>(dynamic_pointer_cast<Villager>( golem->level->getClosestEntityOfClass(typeid(Villager), golem->bb->grow(6, 2, 6), golem->shared_from_this()) ));
	return villager.lock() != nullptr;
}

bool OfferFlowerGoal::canContinueToUse()
{
	return _tick > 0 && villager.lock() != nullptr;
}

void OfferFlowerGoal::start()
{
	_tick = OFFER_TICKS;
	golem->offerFlower(true);
}

void OfferFlowerGoal::stop()
{
	golem->offerFlower(false);
	villager = weak_ptr<Villager>();
}

void OfferFlowerGoal::tick()
{
	golem->getLookControl()->setLookAt(villager.lock(), 30, 30);
	--_tick;
}