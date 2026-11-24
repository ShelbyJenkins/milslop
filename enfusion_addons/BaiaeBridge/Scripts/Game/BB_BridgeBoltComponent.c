[ComponentEditorProps(category: "GameScripted/Baiae Bridge", description: "Hides a destroyed or unfastened bridge bolt. A destroyed bolt keeps interaction traces for reset; an unfastened one has no boxes.")]
class BB_BridgeBoltComponentClass : ScriptComponentClass
{
}

//! Damage-manager and mooring-point replication drive the presentation on every machine.
class BB_BridgeBoltComponent : ScriptComponent
{
	protected SCR_HitZone m_HealthZone;
	protected PM_MooringPointComponent m_Point;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		SetEventMask(owner, EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
		if (SCR_Global.IsEditMode())
			return;

		PM_FittingComponent fitting = PM_FittingComponent.Cast(owner.FindComponent(PM_FittingComponent));
		if (!fitting)
			return;

		m_HealthZone = SCR_HitZone.Cast(fitting.GetHealthZone());
		if (!m_HealthZone)
			return;

		m_HealthZone.GetOnDamageStateChanged().Insert(OnDamageStateChanged);
		m_Point = PM_MooringPointComponent.Cast(fitting);
		if (m_Point)
			m_Point.GetOnUnfastenedChanged().Insert(ShowState);
		ShowState();
	}

	protected void OnDamageStateChanged(SCR_HitZone zone)
	{
		ShowState();
	}

	protected void ShowState()
	{
		IEntity owner = GetOwner();
		if (!owner || owner.IsDeleted())
			return;
		bool destroyed = m_HealthZone.GetDamageState() == EDamageState.DESTROYED;
		bool unfastened = m_Point && m_Point.IsUnfastened();
		if (destroyed || unfastened)
			owner.ClearFlags(EntityFlags.VISIBLE, false);
		else
			owner.SetFlags(EntityFlags.VISIBLE, false);

		BB_FittingHitBoxesComponent boxes = BB_FittingHitBoxesComponent.Cast(owner.FindComponent(BB_FittingHitBoxesComponent));
		if (!boxes)
			return;
		if (unfastened && !destroyed)
			boxes.RemoveBoxes();
		else
			boxes.SetStopsBullets(!destroyed);
	}

	override void OnDelete(IEntity owner)
	{
		if (m_HealthZone)
			m_HealthZone.GetOnDamageStateChanged().Remove(OnDamageStateChanged);
		if (m_Point)
			m_Point.GetOnUnfastenedChanged().Remove(ShowState);
		super.OnDelete(owner);
	}
}
