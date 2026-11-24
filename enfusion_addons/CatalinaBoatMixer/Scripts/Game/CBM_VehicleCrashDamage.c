//! Treat an opted-in ship or its parts as a moving wall for vehicle crash damage.
//! Use the contacting vehicle's mass and its closing speed along the surface normal;
//! a single contact impulse can represent only part of an impact spread across several points.
modded class SCR_VehicleDamageManagerComponent
{
	override void ProcessCollision(notnull SCR_CollisionDamageContainer collision)
	{
		// This runs after native impulse filtering, contact aggregation and continued-contact
		// suppression. Resting deck contacts need no additional callback or per-frame work.
		if (CBM_HelmComponent.UsesSurfaceRelativeCrashDamage(collision.m_Other))
		{
			vector relativeVelocity = collision.GetOwnerVelocityBefore() - collision.GetOtherVelocityBefore();
			float closingSpeed = Math.Max(0, -vector.Dot(relativeVelocity, collision.m_vImpactNormal));
			collision.m_fTotalMomentumOwner = GetOwner().GetPhysics().GetMass() * closingSpeed;
			collision.m_fTotalMomentumOther = 0;
			collision.m_fDamageShare = 1;
		}

		super.ProcessCollision(collision);
	}

	//! Terrain-free demo oceans supply the static collision body for water-entry damage.
	override protected void OnWaterEnter()
	{
		GenericWorldEntity world = GetGame().GetWorldEntity();
		if (!world || world.GetTerrain(0, 0))
		{
			super.OnWaterEnter();
			return;
		}
		Physics physics = GetOwner().GetPhysics();
		if (!physics || Math.AbsFloat(physics.GetVelocity()[1]) < m_fMinWaterFallDamageVelocity)
			return;
		vector before = Vector(0, physics.GetVelocity()[1], 0);
		ProcessCollision(new SCR_CollisionDamageContainer(GetOwner(), world, 0, before, before * m_fVelocityMultiplierOnWaterEnter, vector.Zero, vector.Zero, GetOwner().GetOrigin(), vector.Zero));
	}
}
