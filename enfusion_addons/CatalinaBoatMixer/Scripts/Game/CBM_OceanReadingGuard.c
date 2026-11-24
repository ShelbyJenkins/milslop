//! Tells apart a calm sea from the installed engine's flat-patch fault: in a rough sea the ocean
//! height query returns exactly the ocean's base height across a whole hull for up to a few
//! seconds, at places that travel with the waves, while the boat sits in a visible trough or
//! under a crest. The native buoyancy reads the same fault, which no script can mend. A
//! base-height reading is a fault while any reading of the last
//! ROUGH_SECONDS stood clear of the base; in a sea the dedicated server has flattened every
//! reading is the base and none is suspect. Each scripted consumer keeps its own guard and leaves
//! a suspect reading out, as it does a point with no water, rather than acting on a surface 7 m
//! from the real one.
class CBM_OceanReadingGuard
{
	//! Seconds after a reading clear of the base height during which a base-height reading is a fault.
	static const float ROUGH_SECONDS = 5;
	//! Metres from the base height from which a reading shows a sea rather than flat water.
	static const float ROUGH_HEIGHT = 0.05;

	protected float m_fRoughUntilMs = -float.MAX;

	//------------------------------------------------------------------------------------------------
	//! Records one ocean height reading and tells whether it is a flat-patch fault.
	//! \param height the sampled water height at a point over the ocean
	bool Suspect(BaseWorld world, float height)
	{
		if (!world.IsOcean())
			return false;

		return SuspectAt(height, world.GetOceanBaseHeight(), world.GetWorldTime());
	}

	//------------------------------------------------------------------------------------------------
	//! Suspect for a world with an ocean, with its base height and time read once for many readings.
	//! \param base the ocean's base height
	//! \param now the world's time, ms
	bool SuspectAt(float height, float base, float now)
	{
		if (Math.AbsFloat(height - base) > ROUGH_HEIGHT)
		{
			m_fRoughUntilMs = now + ROUGH_SECONDS * 1000;
			return false;
		}

		return height == base && now < m_fRoughUntilMs;
	}
}
