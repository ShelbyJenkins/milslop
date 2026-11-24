[ComponentEditorProps(category: "GameScripted/Baiae Bridge", description: "Applies starting hull or deck health and optional broken mooring mounts once after spawn.")]
class BB_SpawnDamageComponentClass : ScriptComponentClass {}

class BB_SpawnDamageComponent : ScriptComponent
{
	[Attribute("100", UIWidgets.Slider, "Starting hull or deck health percent. 100 leaves health unchanged; 0 destroys it. Partial dock hull damage reduces buoyant reserve. Bridge bolts, hinges and mooring mounts keep their own health.", params: "0 100 1")]
	protected float m_fStartingHealthPercent;

	[Attribute("0", UIWidgets.CheckBox, "Break the mooring at local +X/+Z (right/front). Front is the dock's +Z hinge-owning end. Releases its cable; the wrench can reset it.", category: "Starting Mooring Damage")]
	protected bool m_bBreakRightFront;

	[Attribute("0", UIWidgets.CheckBox, "Break the mooring at local -X/+Z (left/front). Front is the dock's +Z hinge-owning end. Releases its cable; the wrench can reset it.", category: "Starting Mooring Damage")]
	protected bool m_bBreakLeftFront;

	[Attribute("0", UIWidgets.CheckBox, "Break the mooring at local +X/-Z (right/rear). Releases its cable; the wrench can reset it.", category: "Starting Mooring Damage")]
	protected bool m_bBreakRightRear;

	[Attribute("0", UIWidgets.CheckBox, "Break the mooring at local -X/-Z (left/rear). Releases its cable; the wrench can reset it.", category: "Starting Mooring Damage")]
	protected bool m_bBreakLeftRear;

	protected bool HasBrokenMoorings()
	{
		return m_bBreakRightFront || m_bBreakLeftFront || m_bBreakRightRear || m_bBreakLeftRear;
	}

	protected bool ShouldBreakMooring(IEntity owner, IEntity mount)
	{
		vector position = owner.CoordToLocal(mount.GetOrigin());
		if (position[2] >= 0)
		{
			if (position[0] >= 0)
				return m_bBreakRightFront;
			return m_bBreakLeftFront;
		}
		if (position[0] >= 0)
			return m_bBreakRightRear;
		return m_bBreakLeftRear;
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!SCR_Global.IsEditMode() && !Replication.IsClient() && (m_fStartingHealthPercent < 100 || HasBrokenMoorings()))
			SetEventMask(owner, EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
		// Wait until all native damage components have initialized.
		SetEventMask(owner, EntityEvent.FRAME);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		ClearEventMask(owner, EntityEvent.FRAME);
		if (SCR_Global.IsEditMode() || Replication.IsClient())
			return;
		if (HasBrokenMoorings())
		{
			IEntity child = owner.GetChildren();
			while (child)
			{
				if (child.FindComponent(BB_MooringMountDamageComponent) && ShouldBreakMooring(owner, child))
				{
					PM_MooringPointComponent fitting = PM_MooringPointComponent.Cast(child.FindComponent(PM_MooringPointComponent));
					if (fitting)
						fitting.Dismantle();
				}
				child = child.GetSibling();
			}
		}
		if (m_fStartingHealthPercent >= 100)
			return;
		DamageManagerComponent damage = DamageManagerComponent.Cast(owner.FindComponent(DamageManagerComponent));
		HitZone hull;
		if (damage)
			hull = damage.GetDefaultHitZone();
		if (!hull)
		{
			Print("BB_SPAWN_DAMAGE missing default hit zone on " + owner.GetName(), LogLevel.ERROR);
			return;
		}
		// Never heal damage received between creation and the first frame.
		hull.SetHealthScaled(Math.Min(hull.GetHealthScaled(), Math.Clamp(m_fStartingHealthPercent, 0, 100) * 0.01));
		Physics physics = owner.GetPhysics();
		if (physics && physics.IsDynamic() && !physics.IsActive())
			physics.SetActive(ActiveState.ACTIVE);
	}
}
