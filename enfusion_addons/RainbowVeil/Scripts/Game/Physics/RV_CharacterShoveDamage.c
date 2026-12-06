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
			Rpc(RpcAsk_RVWallShove);
		}
		RV_BeginWallShove();
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void RpcAsk_RVWallShove()
	{
		if (IsDestroyed() || CompartmentAccessComponent.GetVehicleIn(GetOwner())) return;
		IEntity features = RV_RuntimeComponent.ResolveFeatureOwner(GetGame().GetGameMode());
		if (!features) return;
		RV_BoundaryCurtainComponent curtain = RV_BoundaryCurtainComponent.Cast(features.FindComponent(RV_BoundaryCurtainComponent));
		if (curtain && curtain.CanConfirmShove(GetOwner())) RV_BeginWallShove();
	}

	protected void RV_BeginWallShove()
	{
		m_bRVWallShoved = true;
		m_vRVLastHips = GetOwner().GetOrigin();
		GetGame().GetCallqueue().Remove(RV_CheckShoveLanding);
		GetGame().GetCallqueue().Remove(RV_EndWallShove);
		GetGame().GetCallqueue().CallLater(RV_CheckShoveLanding, RV_LANDING_CHECK_MS);
	}

	protected void RV_CheckShoveLanding()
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
		if (animation.IsRagdollActive() && animation.GetRagdollBone(0, hips))
		{
			airborne = vector.DistanceSq(hips[3], m_vRVLastHips) > 0.01;
			m_vRVLastHips = hips[3];
		}

		if (airborne)
			GetGame().GetCallqueue().CallLater(RV_CheckShoveLanding, RV_LANDING_CHECK_MS);
		else
			// The authority can see a grounded pose before it processes the landing damage.
			GetGame().GetCallqueue().CallLater(RV_EndWallShove, RV_LANDING_CHECK_MS);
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
		if (m_bRVWallShoved && !IsFallingVehicle(owner, other, contact))
		{
			// Stock contacts need over 3 m/s of closing speed. A body moving into
			// the character at that speed can still cause an independent collision.
			float otherSpeed = vector.Dot(contact.VelocityBefore2, contact.Normal);
			float closing = vector.Dot(contact.VelocityBefore1, contact.Normal) - otherSpeed;
			if (closing * otherSpeed >= 0 || Math.AbsFloat(otherSpeed) <= 3) return false;
		}

		return super.FilterContact(owner, other, contact);
	}
}
