// Which TornadoAndEarthquake prefab a spawn uses. RANDOM rolls one of the
// three configured prefabs per tornado rather than once per match.
enum RV_ETornadoVariant
{
	RANDOM = 0,
	LIGHT = 1,
	MEDIUM = 2,
	HEAVY = 3
}

// Authored tornado values; geometry and containment come from the play-zone
// snapshot at runtime.
class RV_TornadoSettings
{
	bool m_bTornadoesEnabled;
	RV_ETornadoVariant m_eTornadoVariant;
	ResourceName m_rTornadoLightPrefab;
	ResourceName m_rTornadoMediumPrefab;
	ResourceName m_rTornadoHeavyPrefab;
	int m_iTornadoMaximumCount;
	float m_fTornadoSpawnChancePercent;
	float m_fTornadoMinimumLifetimeSeconds;
	float m_fTornadoMaximumLifetimeSeconds;
	float m_fTornadoMinimumSpeed;
	float m_fTornadoMaximumSpeed;
	bool m_bTornadoAllowWanderingIntoPlayArea;
	float m_fTornadoWallClearance;
	float m_fTornadoMinimumSeparation;
	float m_fTornadoPlayerProximityMetres;
	float m_fTornadoSpawnAttemptSeconds;

	// Authored ranges are read as an unordered pair so a reversed min/max in
	// Workbench stays usable instead of collapsing to one value.
	float ResolveLifetimeSeconds()
	{
		return ResolveRange(m_fTornadoMinimumLifetimeSeconds, m_fTornadoMaximumLifetimeSeconds, 1);
	}

	float ResolveSpeed()
	{
		return ResolveRange(m_fTornadoMinimumSpeed, m_fTornadoMaximumSpeed, 0);
	}

	// One independent draw per spawn attempt. A failed roll spawns nothing and
	// nothing is owed later, so the gaps between funnels are geometric rather
	// than a fixed cadence.
	bool RollSpawnChance()
	{
		float chance = Math.Clamp(m_fTornadoSpawnChancePercent, 0, 100);
		if (chance <= 0)
			return false;
		if (chance >= 100)
			return true;

		return Math.RandomFloat(0, 100) < chance;
	}

	int GetMaximumCount()
	{
		return Math.Max(0, m_iTornadoMaximumCount);
	}

	// Zero spawns anywhere the band allows, which a world without players needs.
	float GetPlayerProximityRadius()
	{
		return Math.Max(0, m_fTornadoPlayerProximityMetres);
	}

	bool RequiresPlayerProximity()
	{
		return GetPlayerProximityRadius() > 0;
	}

	protected static float ResolveRange(float first, float second, float floorValue)
	{
		float minimum = Math.Max(floorValue, Math.Min(first, second));
		float maximum = Math.Max(minimum, Math.Max(first, second));
		if (maximum - minimum <= 0.001)
			return minimum;

		return Math.RandomFloat(minimum, maximum);
	}
}
