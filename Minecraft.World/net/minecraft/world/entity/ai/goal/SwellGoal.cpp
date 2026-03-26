#include "../../../../../../stdafx.h"
#include "../control.h"
#include "../sensing.h"
#include "../navigation.h"
#include "../../monster.h"
#include "SwellGoal.h"

SwellGoal::SwellGoal(Creeper *creeper)
{
	target = weak_ptr<LivingEntity>();

	this->creeper = creeper;
	setRequiredControlFlags(Control::MoveControlFlag);
}

bool SwellGoal::canUse()
{
	shared_ptr<LivingEntity> target = creeper->getTarget();
	return creeper->getSwellDir() > 0 || (target != nullptr && (creeper->distanceToSqr(target) < 3 * 3));
}

void SwellGoal::start()
{
	creeper->getNavigation()->stop();
	target = weak_ptr<LivingEntity>(creeper->getTarget());
}

void SwellGoal::stop()
{
	target = weak_ptr<LivingEntity>();
}

void SwellGoal::tick()
{
	if (target.lock() == nullptr)
	{
		creeper->setSwellDir(-1);
		return;
	}

	if (creeper->distanceToSqr(target.lock()) > 7 * 7)
	{
		creeper->setSwellDir(-1);
		return;
	}

	if (!creeper->getSensing()->canSee(target.lock()))
	{
		creeper->setSwellDir(-1);
		return;
	}

	creeper->setSwellDir(1);
}
