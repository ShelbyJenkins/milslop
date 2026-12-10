//! Movable hull repair access point. Every instance restores the same hull pool;
//! engine health stays reserved for the native engine repair action. A boat whose
//! flooding is missing or disabled repairs its hit zones natively.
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
		if (!flooding || !flooding.IsReady()) return super.GetAtSeaRepairableHealth();
		return flooding.GetHullRepairableHealth();
	}

	protected override void ApplyAtSeaRepair(float healthPoints)
	{
		CBM_FloodingComponent flooding = GetFlooding();
		if (!flooding || !flooding.IsReady()) super.ApplyAtSeaRepair(healthPoints);
		else flooding.RepairHullCompartments(healthPoints);
	}

	override bool CanBeShownScript(IEntity user)
	{
		if (!super.CanBeShownScript(user)) return false;
		if (m_OnFireCheckDamageManager && m_OnFireCheckDamageManager.IsOnFire(m_aHitZonesToHeal)) return true;
		return GetAtSeaRepairableHealth() > 0;
	}
}
