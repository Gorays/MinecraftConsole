#include "../../../../../../stdafx.h"
#include "../../../entity.h"
#include "../control.h"
#include "../navigation.h"
#include "FloatGoal.h"

FloatGoal::FloatGoal(Mob *mob)
{
	this->mob = mob;
	setRequiredControlFlags(Control::JumpControlFlag);
	mob->getNavigation()->setCanFloat(true);
}

bool FloatGoal::canUse()
{
	return (mob->isInWater() || mob->isInLava());
}

void FloatGoal::tick()
{
	if (mob->getRandom()->nextFloat() < 0.8f) mob->getJumpControl()->jump();
}