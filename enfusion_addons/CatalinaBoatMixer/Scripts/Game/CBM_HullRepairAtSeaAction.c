//! Movable hull repair access point. Every instance restores the same hull pool;
//! engine health stays reserved for the native engine repair action.
class CBM_HullRepairAtSeaAction : CBM_RepairAtSeaAction
{
	protected CBM_FloodingComponent GetFlooding()
	{
		IEntity owner = GetOwner();
		if (!owner) return null;
		return CBM_FloodingComponent.Cast(owner.FindComponent(CBM_FloodingComponent));
	}

	protected override float GetAtSeaRepairableHealth()
	{
		CBM_FloodingComponent flooding = GetFlooding();
		if (!flooding) return 0;
		return flooding.GetHullRepairableHealth();
	}

	protected override void ApplyAtSeaRepair(float healthPoints)
	{
		CBM_FloodingComponent flooding = GetFlooding();
		if (flooding) flooding.RepairHullCompartments(healthPoints);
	}

	override bool CanBeShownScript(IEntity user)
	{
		if (!super.CanBeShownScript(user)) return false;
		if (m_OnFireCheckDamageManager && m_OnFireCheckDamageManager.IsOnFire(m_aHitZonesToHeal)) return true;
		return GetAtSeaRepairableHealth() > 0;
	}
}
