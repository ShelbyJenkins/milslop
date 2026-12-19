// AutoTurretCore applies Search Radius only when choosing a target; this drops a held target that leaves it.
modded class BON_AutoTurretTargetingComponent
{
	IEntity m_MS_DefendedShip;

	protected bool MS_IsIncoming(vector position, MissileMoveComponent missile)
	{
		vector velocity = missile.GetVelocity();
		if (velocity == vector.Zero)
			return false;

		vector mins, maxs;
		m_MS_DefendedShip.GetBounds(mins, maxs);
		vector start = m_MS_DefendedShip.CoordToLocal(position);
		vector relative = m_MS_DefendedShip.VectorToLocal(velocity - m_MS_DefendedShip.GetPhysics().GetVelocity());
		vector end = start + relative.Normalized() * (m_iSearchRadius + vector.Distance(mins, maxs));
		return Math3D.IntersectionRayBox(start, end, mins, maxs) > 0;
	}

	protected BON_AutoTurretTarget MS_FindIncoming()
	{
		array<ref BON_AutoTurretTarget> projectiles = {};
		GetGame().GetAutoTurretGrid().FindSortedTargetsInRage(GetOwner(), projectiles, GetOwner().GetOrigin(), m_iSearchRadius, BON_TurretTargetFilterFlags.PROJECTILES);
		foreach (BON_AutoTurretTarget target : projectiles)
		{
			MissileMoveComponent missile = MissileMoveComponent.Cast(target.m_Ent.FindComponent(MissileMoveComponent));
			if (missile && MS_IsIncoming(target.m_Ent.GetOrigin(), missile) && m_AimingComp.IsWithinLimitsPos(target) && LineOfSightTo(target))
				return target;
		}

		return null;
	}

	// Mil Slop vehicles keep their crew's faction as their perceived faction.
	override bool IsEnemy(BON_AutoTurretTarget target)
	{
		if (!BaseVehicle.Cast(target.m_Ent))
			return super.IsEnemy(target);
		Faction faction = SCR_AIFactionHandling.GetEntityPerceivedFaction(target.m_Ent);
		return faction && faction.IsFactionEnemy(m_FactionComp.GetAffiliatedFaction());
	}

	// Keep AutoTurretCore's target selection without its debug spheres.
	override BON_AutoTurretTarget FindTarget()
	{
		if (m_MS_DefendedShip)
		{
			BON_AutoTurretTarget incoming = MS_FindIncoming();
			if (incoming || !m_FactionComp.GetAffiliatedFaction())
				return incoming;
		}

		array<ref BON_AutoTurretTarget> sortedTargets = {};
		GetGame().GetAutoTurretGrid().FindSortedTargetsInRage(GetOwner(), sortedTargets, GetOwner().GetOrigin(), m_iSearchRadius, m_eTargetFlags);

		foreach (BON_AutoTurretTarget target : sortedTargets)
		{
			if (m_MS_DefendedShip && target.m_Ent.FindComponent(MissileMoveComponent))
				continue;

			if (m_AimingComp.IsWithinLimitsPos(target) && IsEnemy(target) && LineOfSightTo(target))
				return target;
		}

		return null;
	}

	override bool CheckTarget()
	{
		if (!super.CheckTarget())
			return false;

		if (vector.DistanceSq(GetOwner().GetOrigin(), m_CurrentTarget.m_Ent.GetOrigin()) > m_iSearchRadius * m_iSearchRadius)
			return CleanupTarget();

		if (m_MS_DefendedShip)
		{
			MissileMoveComponent missile = MissileMoveComponent.Cast(m_CurrentTarget.m_Ent.FindComponent(MissileMoveComponent));
			if (missile && !MS_IsIncoming(m_CurrentTarget.m_Ent.GetOrigin(), missile))
				return CleanupTarget();
			if (!missile && MS_FindIncoming())
				return CleanupTarget();
		}

		return true;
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
		IEntity ship = GetOwner().GetParent();
		if (!ship || !EntitySlotInfo.GetSlotInfo(GetOwner()))
			return;

		MS_ShipWeaponsComponent weapons = MS_ShipWeaponsComponent.Cast(ship.FindComponent(MS_ShipWeaponsComponent));
		if (!weapons)
			return;

		MS_ShipTurretArc arc = weapons.GetArc(GetOwner());
		if (arc)
			m_AimingComp.MS_SetLimits(arc.m_vLimitHorizontal, arc.m_fMinElevation);

		m_TargetingComp.m_MS_DefendedShip = ship;
		m_MS_Faction = weapons.GetEngagementFaction();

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
