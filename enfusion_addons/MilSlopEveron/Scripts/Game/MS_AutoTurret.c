// AutoTurretCore applies Search Radius only when choosing a target; this drops a held target that leaves it.
// A switched-off turret runs no target search, animation or faction, so it costs no frames and AI ignores it.
modded class BON_AutoTurretTargetingComponent
{
	// Keep AutoTurretCore's target selection without its debug spheres.
	override BON_AutoTurretTarget FindTarget()
	{
		array<ref BON_AutoTurretTarget> sortedTargets = {};
		GetGame().GetAutoTurretGrid().FindSortedTargetsInRage(GetOwner(), sortedTargets, GetOwner().GetOrigin(), m_iSearchRadius, m_eTargetFlags);

		foreach (BON_AutoTurretTarget target : sortedTargets)
		{
			if (m_AimingComp.IsWithinLimitsPos(target) && IsEnemy(target) && LineOfSightTo(target))
				return target;
		}

		return null;
	}

	override bool CheckTarget()
	{
		if (!super.CheckTarget())
			return false;

		if (vector.DistanceSq(GetOwner().GetOrigin(), m_CurrentTarget.m_Ent.GetOrigin()) <= m_iSearchRadius * m_iSearchRadius)
			return true;

		return CleanupTarget();
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		ClearEventMask(owner, EntityEvent.FRAME);
	}
}

modded class BON_AutoTurretAimingComponent
{
	void MS_SetLimits(vector limitHorizontal, float minElevation)
	{
		m_vLimitHorizontal = limitHorizontal;
		m_vLimitVertical[0] = Math.Max(m_vLimitVertical[0], minElevation);
	}
}

modded class BON_AutoTurretComponent
{
	protected Faction m_MS_Faction;

	override void EOnInit(IEntity owner)
	{
		super.EOnInit(owner);
		if (!m_TargetingComp)
			return;

		if (m_FactionComp)
			m_MS_Faction = m_FactionComp.GetAffiliatedFaction();

		UpdateSystemState();
		if (!m_bActive)
			// A slot turret's ship is attached after this init.
			GetGame().GetCallqueue().Call(MS_SwitchOnWithShip);
	}

	protected void MS_SwitchOnWithShip()
	{
		MS_ShipWeaponsComponent weapons = MS_ShipWeaponsComponent.FindEnabled(GetOwner());
		if (m_bActive || !weapons)
			return;

		MS_ShipTurretArc arc = weapons.GetArc(GetOwner());
		if (arc)
			m_AimingComp.MS_SetLimits(arc.m_vLimitHorizontal, arc.m_fMinElevation);

		// The turret fights for the faction authored on its ship.
		FactionAffiliationComponent shipFaction = FactionAffiliationComponent.Cast(weapons.GetOwner().FindComponent(FactionAffiliationComponent));
		if (shipFaction && shipFaction.GetDefaultAffiliatedFaction())
			m_MS_Faction = shipFaction.GetDefaultAffiliatedFaction();

		m_bActive = true;
		UpdateSystemState();
	}

	override void UpdateSystemState()
	{
		super.UpdateSystemState();
		IEntity owner = GetOwner();
		if (m_TargetingComp && Replication.IsServer())
		{
			if (m_bActive)
				m_TargetingComp.SetEventMask(owner, EntityEvent.FRAME);
			else
				m_TargetingComp.ClearEventMask(owner, EntityEvent.FRAME);
		}

		if (m_AnimationController)
			m_AnimationController.EnableUpdate(owner, m_bActive);

		if (m_FactionComp)
		{
			if (m_bActive)
				m_FactionComp.SetAffiliatedFaction(m_MS_Faction);
			else
				m_FactionComp.SetAffiliatedFaction(null);
		}
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(MS_SwitchOnWithShip);
		super.OnDelete(owner);
	}
}
