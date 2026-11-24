//! Manual controls authored only on the flooding test prefab. They pass through the same
//! authoritative damage manager as gameplay hits; they never write the flooding state.
class CBM_FloodingTestAction : ScriptedUserAction
{
	protected CBM_FloodingComponent GetFlooding()
	{
		IEntity owner = GetOwner();
		if (!owner)
			return null;

		return CBM_FloodingComponent.Cast(owner.FindComponent(CBM_FloodingComponent));
	}

	override bool CanBeShownScript(IEntity user)
	{
		CBM_FloodingComponent flooding = GetFlooding();
		return flooding && flooding.IsReady();
	}

	override bool HasLocalEffectOnlyScript() { return false; }
	override bool CanBroadcastScript() { return false; }
}

class CBM_FloodDamageUserAction : CBM_FloodingTestAction
{
	[Attribute("0", UIWidgets.EditBox, "Zero-based flooding compartment index.")]
	protected int m_iCompartment;

	[Attribute("625", UIWidgets.EditBox, "Hull health points removed through native TRUE damage.")]
	protected float m_fDamage;

	[Attribute("0 0 0", UIWidgets.EditBox, "Optional impact offset in the selected compartment's local box axes; the hit must select that compartment.")]
	protected vector m_vImpactOffset;

	protected vector GetImpactPoint(CBM_FloodCompartmentComponent volume)
	{
		vector transform[4];
		volume.GetWorldTransform(transform);
		return transform[3] + transform[0] * m_vImpactOffset[0] + transform[1] * m_vImpactOffset[1] + transform[2] * m_vImpactOffset[2];
	}

	override bool GetActionNameScript(out string outName)
	{
		CBM_FloodingComponent flooding = GetFlooding();
		if (!flooding || m_iCompartment < 0 || m_iCompartment >= flooding.GetCompartmentCount())
			return false;

		outName = string.Format("Test: %1 -%2 HP (damage %3 pct, water %4 pct)", flooding.GetCompartmentName(m_iCompartment), Math.Round(m_fDamage), Math.Round(100 * flooding.GetDamage(m_iCompartment)), Math.Round(100 * flooding.GetFlooding(m_iCompartment)));
		return true;
	}

	override bool CanBePerformedScript(IEntity user)
	{
		CBM_FloodingComponent flooding = GetFlooding();
		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.Cast(GetOwner().FindComponent(SCR_DamageManagerComponent));
		// Keep saturated regions hittable so damage passing to the next region can be tested.
		if (!flooding || !flooding.IsReady() || !damage || damage.IsDestroyed() || m_iCompartment < 0 || m_iCompartment >= flooding.GetCompartmentCount() || m_fDamage <= 0)
			return false;
		if (m_vImpactOffset == vector.Zero)
			return true;

		CBM_FloodCompartmentComponent volume = flooding.GetCompartmentVolume(m_iCompartment);
		if (!volume)
			return false;
		vector point = GetImpactPoint(volume);
		return volume.ContainsWorldPoint(point) && flooding.FindCompartment(point) == m_iCompartment;
	}

	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		if (Replication.IsClient() || !CanBePerformedScript(pUserEntity))
			return;

		CBM_FloodingComponent flooding = GetFlooding();
		if (m_vImpactOffset == vector.Zero)
		{
			flooding.DamageCompartment(m_iCompartment, m_fDamage);
			return;
		}

		CBM_FloodCompartmentComponent volume = flooding.GetCompartmentVolume(m_iCompartment);
		if (volume)
			flooding.DamageAtPosition(GetImpactPoint(volume), m_fDamage);
	}
}

class CBM_FloodRepairUserAction : CBM_FloodingTestAction
{
	override bool GetActionNameScript(out string outName)
	{
		outName = "Test: repair hull (water drains gradually)";
		return true;
	}

	override bool CanBePerformedScript(IEntity user)
	{
		CBM_FloodingComponent flooding = GetFlooding();
		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.Cast(GetOwner().FindComponent(SCR_DamageManagerComponent));
		return flooding && flooding.IsReady() && damage && !damage.IsDestroyed() && damage.GetHealthScaled() < 1;
	}

	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		if (Replication.IsClient() || !CanBePerformedScript(pUserEntity))
			return;

		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.Cast(pOwnerEntity.FindComponent(SCR_DamageManagerComponent));
		damage.FullHeal();
		// FullHeal skips zones still classified UNDAMAGED even when they have lost health.
		HitZone hull = damage.GetDefaultHitZone();
		if (hull)
			hull.SetHealthScaled(1);
	}
}

class CBM_FloodStatusUserAction : CBM_FloodingTestAction
{
	override bool GetActionNameScript(out string outName)
	{
		CBM_FloodingComponent flooding = GetFlooding();
		if (!flooding)
			return false;

		outName = string.Format("Test: flooding %1 pct - log compartment report", Math.Round(100 * flooding.GetTotalFlooding()));
		return true;
	}

	override bool CanBePerformedScript(IEntity user) { return CanBeShownScript(user); }

	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		if (Replication.IsClient() || !CanBePerformedScript(pUserEntity))
			return;

		CBM_FloodingComponent flooding = GetFlooding();
		Print(string.Format("CBM_FLOOD_MANUAL boat=%1 engine_flooded=%2 buoyancy_flooding=%3", pOwnerEntity.GetName(), flooding.IsEngineFlooded(), flooding.GetTotalFlooding()), LogLevel.NORMAL);
		for (int i = 0; i < flooding.GetCompartmentCount(); i++)
		{
			Print(string.Format("CBM_FLOOD_MANUAL boat=%1 compartment=%2 name=%3 damage=%4 water=%5 overtopped=%6 exposure=%7", pOwnerEntity.GetName(), i, flooding.GetCompartmentName(i), flooding.GetDamage(i), flooding.GetFlooding(i), flooding.IsOvertopped(i), flooding.GetOvertopExposure(i)), LogLevel.NORMAL);
		}
	}
}
