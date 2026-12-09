//! Restrict a vehicle's native crash effects to stops against fixed obstacles when it enables Hard Stops Only.
modded class SCR_ImpactEffectComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Only emit crash effects when a fixed obstacle substantially slows the hull. Excludes vehicles, characters, dynamic bodies and destructible props.", category: "Hull impacts")]
	protected bool m_bCBM_HardStopsOnly;

	[Attribute("0", UIWidgets.CheckBox, "With Hard Stops Only, a lighter hit against a fixed obstacle still plays the crash sound, without the crash particles.", category: "Hull impacts")]
	protected bool m_bCBM_LightHitSounds;

	[Attribute("2", UIWidgets.EditBox, "Minimum horizontal speed before a hull crash, in m/s.", category: "Hull impacts", params: "0.8 inf")]
	protected float m_fCBM_MinCrashSpeed;

	[Attribute("0.5", UIWidgets.Slider, "Maximum fraction of horizontal speed remaining after contact. 0.5 requires losing at least 50 percent of speed.", category: "Hull impacts", params: "0 1 0.05")]
	protected float m_fCBM_MaxRemainingSpeed;

	protected bool m_bCBM_LightHit;

	override void OnImpact(notnull IEntity other, float impulse, vector impactPosition, vector impactNormal, GameMaterial mat, vector velocityBefore = vector.Zero, vector velocityAfter = vector.Zero)
	{
		if (m_bCBM_HardStopsOnly && !CBM_IsHardStop(other, velocityBefore, velocityAfter, impactNormal))
		{
			// Below the native 0.8 m/s change, the native code takes a heavy contact for a small object and plays it loud.
			if (!m_bCBM_LightHitSounds || !CBM_IsFixedObstacle(other) || !CBM_ChangesNormalSpeed(velocityBefore, velocityAfter, impactNormal))
				return;

			m_bCBM_LightHit = true;
			super.OnImpact(other, impulse, impactPosition, impactNormal, mat, velocityBefore, velocityAfter);
			m_bCBM_LightHit = false;
			return;
		}

		super.OnImpact(other, impulse, impactPosition, impactNormal, mat, velocityBefore, velocityAfter);
	}

	// A light hit keeps the native sound and leaves out the crash particles.
	override protected void UpdateParticlesMagnitude(notnull IEntity other, float impulse)
	{
		if (!m_bCBM_LightHit)
			super.UpdateParticlesMagnitude(other, impulse);
	}

	protected bool CBM_IsHardStop(IEntity other, vector velocityBefore, vector velocityAfter, vector impactNormal)
	{
		if (!CBM_IsFixedObstacle(other))
			return false;

		// Ignore wave heave and require actual loss of travel speed, not a change of heading.
		velocityBefore[1] = 0;
		velocityAfter[1] = 0;
		float speedBefore = velocityBefore.Length();
		if (speedBefore < Math.Max(VELOCITY_IMPACT_THRESHOLD, m_fCBM_MinCrashSpeed))
			return false;

		if (velocityAfter.Length() > speedBefore * Math.Clamp(m_fCBM_MaxRemainingSpeed, 0, 1))
			return false;

		return CBM_ChangesNormalSpeed(velocityBefore, velocityAfter, impactNormal);
	}

	protected bool CBM_IsFixedObstacle(IEntity other)
	{
		// Inspect parents too: a vehicle's static collision parts are still vehicle contacts.
		IEntity entity = other;
		while (entity)
		{
			if (Vehicle.Cast(entity) || ChimeraCharacter.Cast(entity))
				return false;

			Physics physics = entity.GetPhysics();
			if (physics)
			{
				if (physics.IsDynamic())
					return false;

				int response = physics.GetResponseIndex();
				if (response >= SCR_EPhysicsResponseIndex.TINY_DESTRUCTIBLE)
					return false;
			}

			entity = entity.GetParent();
		}

		return true;
	}

	protected bool CBM_ChangesNormalSpeed(vector velocityBefore, vector velocityAfter, vector impactNormal)
	{
		return Math.AbsFloat(vector.Dot(velocityBefore - velocityAfter, impactNormal)) >= VELOCITY_IMPACT_THRESHOLD;
	}
}
