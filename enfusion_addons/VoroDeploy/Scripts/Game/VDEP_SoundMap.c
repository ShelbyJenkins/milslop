// Character spawn filters from the world's sound map, which Workbench bakes
// from tree and house density: dense woods or town read 1 and open ground 0.
// Bushes and scattered trees read 0, and trees felled during play still count.

enum VDEP_ESoundMapCoverage
{
	SPAWNABLE,
	NO_SPAWN,
	// No sound map, or one not loaded, as in World Editor's Edit mode.
	NO_DATA
}

class VDEP_SoundMap
{
	// Start coverage samples at most this many points along each side.
	protected static const int COVERAGE_GRID_CELLS = 64;
	protected static const float COVERAGE_MINIMUM_SPACING = 2.5;

	// Test seam: the VoroDeploy test worlds have no sound map, so two circles
	// stand in for its forest and town.
	protected static bool s_bStandInActive;
	protected static vector s_vStandInForestCentre;
	protected static float s_fStandInForestRadius;
	protected static vector s_vStandInCityCentre;
	protected static float s_fStandInCityRadius;

	static bool IsActive(float minimumForest, float minimumCity)
	{
		return minimumForest > 0 || minimumCity > 0;
	}

	// False without a sound map. A loaded map gives every spot a nonzero sea,
	// forest, town or meadow value, so four zeros mean it is not loaded.
	protected static bool Read(BaseWorld world, vector position, out float forest, out float city, out bool loaded)
	{
		forest = 0;
		city = 0;
		loaded = true;
		if (s_bStandInActive)
		{
			if (vector.DistanceXZ(position, s_vStandInForestCentre) <= s_fStandInForestRadius)
				forest = 1;
			if (vector.DistanceXZ(position, s_vStandInCityCentre) <= s_fStandInCityRadius)
				city = 1;
			return true;
		}
		ChimeraWorld chimeraWorld = ChimeraWorld.CastFrom(world);
		if (!chimeraWorld || !chimeraWorld.GetSoundWorld())
			return false;
		float sea, meadow;
		chimeraWorld.GetSoundWorld().GetMapValuesAtPos(position, sea, forest, city, meadow);
		loaded = sea + forest + city + meadow > 0;
		return true;
	}

	protected static bool PassesValues(float forest, float city, float minimumForest, float minimumCity, bool matchAny)
	{
		if (matchAny)
			return (minimumForest > 0 && forest >= minimumForest)
				|| (minimumCity > 0 && city >= minimumCity);
		return forest >= minimumForest && city >= minimumCity;
	}

	static bool Passes(BaseWorld world, vector position, float minimumForest, float minimumCity, bool matchAny = false)
	{
		if (!IsActive(minimumForest, minimumCity))
			return true;
		float forest, city;
		bool loaded;
		return Read(world, position, forest, city, loaded)
			&& PassesValues(forest, city, minimumForest, minimumCity, matchAny);
	}

	// Whether the area holds a sampled point outside every exclusion that
	// passes the filters and ground validation.
	static VDEP_ESoundMapCoverage FindSpawnablePoint(BaseWorld world, VDEP_PlayArea area,
		float minimumForest, float minimumCity, VDEP_GroundValidator validator,
		notnull array<ref VDEP_PlayArea> exclusions, bool matchAny = false)
	{
		if (!world || !area)
			return VDEP_ESoundMapCoverage.NO_SPAWN;
		area.BeginQuery();
		if (!area.IsValid())
			return VDEP_ESoundMapCoverage.NO_SPAWN;
		foreach (VDEP_PlayArea exclusion : exclusions)
			exclusion.BeginQuery();
		bool sampled, anyLoaded;
		vector centre = area.GetCentre();
		float extent = area.GetBoundingRadius();
		float spacing = Math.Max(COVERAGE_MINIMUM_SPACING, extent * 2 / COVERAGE_GRID_CELLS);
		int cells = Math.Ceil(extent * 2 / spacing);
		for (int column = 0; column < cells; column++)
		{
			for (int row = 0; row < cells; row++)
			{
				float x = centre[0] - extent + (column + 0.5) * spacing;
				float z = centre[2] - extent + (row + 0.5) * spacing;
				vector point = Vector(x, world.GetSurfaceY(x, z), z);
				if (!area.Contains(point) || IsExcluded(point, exclusions))
					continue;
				float forest, city;
				bool loaded;
				if (!Read(world, point, forest, city, loaded))
					return VDEP_ESoundMapCoverage.NO_DATA;
				sampled = true;
				anyLoaded = anyLoaded || loaded;
				vector resolved;
				VDEP_EGroundValidationFailure failure;
				if ((!IsActive(minimumForest, minimumCity)
					|| PassesValues(forest, city, minimumForest, minimumCity, matchAny))
					&& (!validator || validator.ValidateForActor(world, point, null, null, resolved, failure)))
				{
					return VDEP_ESoundMapCoverage.SPAWNABLE;
				}
			}
		}
		if (sampled && !anyLoaded)
			return VDEP_ESoundMapCoverage.NO_DATA;
		return VDEP_ESoundMapCoverage.NO_SPAWN;
	}

	protected static bool IsExcluded(vector point, array<ref VDEP_PlayArea> exclusions)
	{
		foreach (VDEP_PlayArea exclusion : exclusions)
		{
			if (exclusion.Contains(point))
				return true;
		}
		return false;
	}

	static void BeginStandInForTests(vector forestCentre, float forestRadius, vector cityCentre, float cityRadius)
	{
		s_bStandInActive = true;
		s_vStandInForestCentre = forestCentre;
		s_fStandInForestRadius = forestRadius;
		s_vStandInCityCentre = cityCentre;
		s_fStandInCityRadius = cityRadius;
	}

	static void EndStandInForTests()
	{
		s_bStandInActive = false;
	}
}
