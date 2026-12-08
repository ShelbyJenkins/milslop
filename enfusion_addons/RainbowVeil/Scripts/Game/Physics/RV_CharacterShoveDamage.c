modded class SCR_CharacterDamageManagerComponent
{
	protected static const int RV_LANDING_CHECK_MS = 250;
	protected bool m_bRVWallShoved;
	protected vector m_vRVLastHips;

	void RV_OnWallShove()
	{
		if (Replication.IsClient())
		{
			RplComponent replication = RplComponent.Cast(GetOwner().FindComponent(RplComponent));
			if (!replication || !replication.IsOwner()) return;
			Rpc(RpcAsk_RVWallShove, ChimeraWorld.CastFrom(GetOwner().GetWorld()).GetServerTimestamp());
		}
		RV_BeginWallShove();
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void RpcAsk_RVWallShove(WorldTimestamp at)
	{
		if (!at || IsDestroyed() || CompartmentAccessComponent.GetVehicleIn(GetOwner())) return;
		float age = ChimeraWorld.CastFrom(GetOwner().GetWorld()).GetServerTimestamp().DiffSeconds(at);
		if (age < -0.25 || age > 1) return;
		array<IEntity> hosts = {RV_RuntimeComponent.ResolveFeatureOwner(GetGame().GetGameMode())};
		RV_RuntimeComponent runtime = RV_RuntimeComponent.Find();
		if (runtime) hosts.Insert(runtime.GetLinkedWallRuntimeEntity());
		foreach (IEntity features : hosts)
		{
			RV_BoundaryCurtainComponent curtain;
			if (features) curtain = RV_BoundaryCurtainComponent.Cast(features.FindComponent(RV_BoundaryCurtainComponent));
			if (curtain && curtain.CanConfirmShove(GetOwner(), at, age))
			{
				RV_BeginWallShove();
				return;
			}
		}
	}

	protected void RV_BeginWallShove()
	{
		if (m_bRVWallShoved)
		{
			GetGame().GetCallqueue().Remove(RV_CheckShoveLanding);
			GetGame().GetCallqueue().Remove(RV_EndWallShove);
		}
		m_bRVWallShoved = true;
		m_vRVLastHips = GetOwner().GetOrigin();
		GetGame().GetCallqueue().CallLater(RV_CheckShoveLanding, RV_LANDING_CHECK_MS, false, false, false);
	}

	protected void RV_CheckShoveLanding(bool sawFlight, bool wasStill)
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(GetOwner());
		if (!character || IsDestroyed() || CompartmentAccessComponent.GetVehicleIn(character))
		{
			RV_EndWallShove();
			return;
		}

		CharacterAnimationComponent animation = character.GetAnimationComponent();
		bool airborne = animation.PhysicsIsFalling() && !character.GetCharacterController().IsSwimming();
		vector hips[4];
		bool ragdoll = animation.IsRagdollActive() && animation.GetRagdollBone(0, hips);
		if (ragdoll)
		{
			vector position = hips[3];
			IEntity support = animation.GetLinkedEntity();
			if (support) position = support.CoordToLocal(position);
			airborne = vector.DistanceSq(position, m_vRVLastHips) > 0.01;
			m_vRVLastHips = position;
		}

		// Allow late landing damage. Recheck an unconfirmed takeoff or a ragdoll
		// at its apex, but do not carry a completed landing into a new jump.
		if (!airborne && wasStill)
			RV_EndWallShove();
		else if (!airborne && sawFlight && !ragdoll)
			GetGame().GetCallqueue().CallLater(RV_EndWallShove, RV_LANDING_CHECK_MS);
		else
			GetGame().GetCallqueue().CallLater(RV_CheckShoveLanding, RV_LANDING_CHECK_MS, false, sawFlight || airborne, !airborne);
	}

	protected void RV_EndWallShove()
	{
		m_bRVWallShoved = false;
	}

	override void HandleAnimatedFallDamage(float damage)
	{
		if (!m_bRVWallShoved) super.HandleAnimatedFallDamage(damage);
	}

	override void HandleRagdollFallDamage(notnull HitZone contactingHitZone, float damage)
	{
		if (!m_bRVWallShoved) super.HandleRagdollFallDamage(contactingHitZone, damage);
	}

	override protected void OnWaterEnter()
	{
		if (!m_bRVWallShoved) super.OnWaterEnter();
	}

	override bool FilterContact(IEntity owner, IEntity other, Contact contact)
	{
		if (!m_bRVWallShoved || IsFallingVehicle(owner, other, contact))
			return super.FilterContact(owner, other, contact);

		float otherSpeed = vector.Dot(contact.VelocityBefore2, contact.Normal);
		float closing = vector.Dot(contact.VelocityBefore1, contact.Normal) - otherSpeed;
		float impact = Math.Min(Math.AbsFloat(closing), Math.AbsFloat(otherSpeed));
		if (closing * otherSpeed >= 0 || impact <= 3 || impact < m_fHighestContact) return false;
		if (!super.FilterContact(owner, other, contact)) return false;
		// Stock batches collisions by their highest closing speed. Use the
		// incoming body's contribution for both that comparison and the injury.
		m_fHighestContact = impact;
		return true;
	}

	override protected void CalculateCollisionDamage(IEntity owner, IEntity other, vector collisionPosition, float highestCachedImpulse = 0, bool instantUnconsciousness = true)
	{
		if (m_bRVWallShoved && other) highestCachedImpulse = Math.Min(highestCachedImpulse, m_fHighestContact);
		super.CalculateCollisionDamage(owner, other, collisionPosition, highestCachedImpulse, instantUnconsciousness);
	}
}
