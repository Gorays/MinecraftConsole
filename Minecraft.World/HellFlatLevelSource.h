#pragma once
#include "net/minecraft/world/level/chunk/ChunkSource.h"
#include "net/minecraft/world/level/levelgen/synth/PerlinNoise.h"
#include "net/minecraft/world/level/levelgen/feature/LargeFeature.h"
#include "LargeHellCaveFeature.h"
#include "net/minecraft/world/level/chunk/LevelChunk.h"
#include "net/minecraft/world/level/levelgen/feature/HellFireFeature.h"
#include "LightGemFeature.h"
#include "HellPortalFeature.h"
#include "net/minecraft/world/level/levelgen/feature/FlowerFeature.h"
#include "net/minecraft/world/level/levelgen/feature/HellSpringFeature.h"

class ProgressListener;

class HellFlatLevelSource : public ChunkSource
{
public:
	static const int CHUNK_HEIGHT = 8;
	static const int CHUNK_WIDTH = 4;

private:
	Random *random;
	Random *pprandom;

private:
	Level *level;

public:
	HellFlatLevelSource(Level *level, int64_t seed);
	~HellFlatLevelSource();

private:
	void prepareHeights(int xOffs, int zOffs, byteArray blocks);

public:
	void buildSurfaces(int xOffs, int zOffs, byteArray blocks);

	LevelChunk *create(int x, int z);
	LevelChunk *getChunk(int xOffs, int zOffs);
	virtual void lightChunk(LevelChunk *lc);	// 4J added

public:
	virtual bool hasChunk(int x, int y);
	void postProcess(ChunkSource *parent, int xt, int zt);
	bool save(bool force, ProgressListener *progressListener);
	bool tick();
	bool shouldSave();
	wstring gatherStats();
	virtual vector<Biome::MobSpawnerData *> *getMobsAt(MobCategory *mobCategory, int x, int y, int z);
	virtual TilePos *findNearestMapFeature(Level *level, const wstring& featureName, int x, int y, int z);
	virtual void recreateLogicStructuresForChunk(int chunkX, int chunkZ);
};
