#pragma once
#include "net/minecraft/world/entity/Entity.h"

class Level;

//class GlobalEntity : public Entity
class GlobalEntity : public Entity
{
public:
	GlobalEntity(Level *level) : Entity( level ) {};
};