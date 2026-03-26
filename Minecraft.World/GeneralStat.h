#pragma once
using namespace std;

#include "net/minecraft/stats/Stat.h"

class GeneralStat : public Stat 
{
public:
	GeneralStat(int id, const wstring& name, StatFormatter *formatter);
	GeneralStat(int id, const wstring& name);
	Stat *postConstruct();
};
