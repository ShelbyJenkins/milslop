//! The hull is the default hit zone; the engine cannot heal it after destruction.
class BB_RepairDockHullAction : PM_WrenchAction
{
	[Attribute("0.25", UIWidgets.EditBox, "Fraction of full hull health that splits the repair into steps: each completed loop restores health up to the next multiple of it. 1 restores full health at once.", params: "0.01 1", category: "Repair")]
	protected float m_fRepairStep;

	protected HitZone FindHull()
	{
		IEntity owner = GetOwner();
		if (!owner || owner.IsDeleted())
			return null;
		DamageManagerComponent damage = DamageManagerComponent.Cast(owner.FindComponent(DamageManagerComponent));
		if (!damage)
			return null;
		return damage.GetDefaultHitZone();
	}

	override protected bool CanWork()
	{
		HitZone hull = FindHull();
		return hull && m_fRepairStep > 0 && hull.GetDamageState() != EDamageState.DESTROYED && hull.GetHealthScaled() < 1;
	}

	override protected void DoWork()
	{
		HitZone hull = FindHull();
		if (!hull || hull.GetDamageState() == EDamageState.DESTROYED || m_fRepairStep <= 0)
			return;

		// A health just short of a step boundary counts as on it, so float error never costs a loop.
		float steps = Math.Floor(hull.GetHealthScaled() / m_fRepairStep + 0.001) + 1;
		hull.SetHealthScaled(Math.Min(1, steps * m_fRepairStep));
	}

	override protected string GetNoWorkReason()
	{
		return "The hull needs no repair";
	}
}
