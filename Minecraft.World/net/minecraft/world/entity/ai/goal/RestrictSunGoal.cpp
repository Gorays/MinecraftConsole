#include "../../../../../../stdafx.h"
#include "../navigation.h"
#include "../../../entity.h"
#include "../../../level.h"
#include "RestrictSunGoal.h"

RestrictSunGoal::RestrictSunGoal(PathfinderMob *mob)
{
	this->mob = mob;
}

bool RestrictSunGoal::canUse()
{
	return mob->level->isDay();
}

void RestrictSunGoal::start()
{
	mob->getNavigation()->setAvoidSun(true);
}

void RestrictSunGoal::stop()
{
	mob->getNavigation()->setAvoidSun(false);
}