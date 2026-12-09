//! A vehicle's water-entry splash sits on the water where the vehicle lands. The base game
//! spawns the water-entry particles at SCR_WorldTools.GetWaterSurfaceY of the vehicle's origin,
//! which returns the water surface query's position without checking that a surface was found.
//! A boat's origin is still above the sea when its lowest lift point first touches, the query
//! finds no surface there, and the splash spawns at height 0, the ocean's base height: up to a
//! wave height above a boat landing in a trough, and a wave height under one landing on a crest.
//! Here a failed query falls back to the ocean height under the origin, so the splash sits on the
//! wave, or to the vehicle's own height where the world has no ocean. The surface found for a
//! lake or a river is used as before; one not found there in a world with an ocean still puts
//! the splash at the sea's height, as the base game does. Nothing else changes: the same
//! particles, sounds and broadcast as the base game's.
modded class SCR_ImpactEffectComponent
{
	override protected void OnWaterEnter()
	{
		if (GetWaterParticles().IsEmpty())
			return;

		Physics physics = GetOwner().GetPhysics();
		if (!physics)
			return;

		// Only the vertical axis is measured, as in the base game: water particles only go up.
		float impulse = Math.AbsFloat(physics.GetVelocity()[1]) * m_fMass;
		if (impulse < MIN_TINY_IMPULSE)
			return;

		int magnitude;
		if (impulse < MIN_SMALL_IMPULSE)
			magnitude = 0;
		else if (impulse < MIN_MEDIUM_IMPULSE)
			magnitude = 1;
		else if (impulse < MIN_BIG_IMPULSE)
			magnitude = 2;
		else
			magnitude = 3;

		vector origin = GetOwner().GetOrigin();
		BaseWorld world = GetOwner().GetWorld();
		vector surface;
		EWaterSurfaceType surfaceType;
		vector surfaceTransform[4];
		vector surfaceExtents;
		float waterHeight = origin[1];
		if (ChimeraWorldUtils.TryGetWaterSurface(world, origin, surface, surfaceType, surfaceTransform, surfaceExtents))
			waterHeight = surface[1];
		else if (world.IsOcean())
			waterHeight = world.GetOceanHeight(origin[0], origin[2]);

		vector transform[4];
		Math3D.MatrixIdentity3(transform);
		transform[3] = Vector(origin[0], waterHeight, origin[2]);

		ResourceName resourceName = GetWaterParticles()[magnitude];
		if (resourceName.IsEmpty())
			resourceName = GetWaterParticles()[0];

		EmitParticles(transform, resourceName);
		PlaySound(WATER_SOUNDS[magnitude]);
		Rpc(RPC_OnWaterEnterBroadcast, transform, magnitude);
	}
}
