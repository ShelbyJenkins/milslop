[ComponentEditorProps(category: "GameScripted/Baiae Bridge", description: "Male half owns one clevis joint's health and wrench actions; its female mate shares damage and visibility. Inert until the hinge joins. The last destroyed joint breaks the hinge; overload destroys both. Reset repairs this joint in place while another holds, or pulls the retained dock back within Snap Distance.")]
class BB_DockClevisComponentClass : PM_FittingComponentClass {}

//! Only bound joints are visible, damageable and available for wrench work.
class BB_DockClevisComponent : PM_FittingComponent
{
	[RplProp(onRplName: "ShowState")]
	protected bool m_bBound;

	// Authority-only links; each half replicates its own presentation.
	protected BB_DockCouplerComponent m_Coupler;
	protected BB_DockClevisHalfComponent m_Half;
	protected SCR_HitZone m_HealthZone;
	protected float m_fSnapCheckTime;

	bool IsBound()
	{
		return m_bBound;
	}

	void Bind(BB_DockCouplerComponent coupler, BB_DockClevisHalfComponent half)
	{
		m_Coupler = coupler;
		if (m_Half && m_Half != half)
			m_Half.Link(null);
		m_Half = half;
		if (m_Half)
			m_Half.Link(this);
		m_bBound = true;
		Replication.BumpMe();
		ShowState();
	}

	void Unbind()
	{
		if (!m_bBound)
			return;

		FinishReset(false);
		if (m_Half && !m_Half.GetOwner().IsDeleted())
			m_Half.Link(null);
		m_Half = null;
		m_bBound = false;
		SetHealth01(1);
		Replication.BumpMe();
		ShowState();
	}

	protected BB_DockCouplerComponent GetCoupler()
	{
		if (!m_Coupler)
			m_Coupler = BB_DockCouplerComponent.FindOnDock(GetOwner().GetParent());
		return m_Coupler;
	}

	override bool CanDismantle()
	{
		return m_bBound && super.CanDismantle();
	}

	override bool CanRepair()
	{
		return m_bBound && super.CanRepair();
	}

	override bool CanReset()
	{
		return m_bBound && super.CanReset();
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		SetEventMask(owner, EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
		if (SCR_Global.IsEditMode())
			return;

		m_HealthZone = SCR_HitZone.Cast(GetHealthZone());
		if (m_HealthZone)
			m_HealthZone.GetOnDamageStateChanged().Insert(OnDamageStateChanged);
		ShowState();
	}

	protected void OnDamageStateChanged(SCR_HitZone zone)
	{
		ShowState();
		if (Replication.IsClient() || zone.GetDamageState() != EDamageState.DESTROYED)
			return;

		UpdateSnapDistance();
		SetEventMask(GetOwner(), EntityEvent.FRAME);
		GetOwner().SetFlags(EntityFlags.ACTIVE);
		BB_DockCouplerComponent coupler = GetCoupler();
		if (coupler)
			coupler.BreakForClevis(this);
	}

	protected void ShowState()
	{
		IEntity owner = GetOwner();
		bool destroyed = IsDestroyed();
		bool shown = m_bBound && !destroyed;
		BB_DockClevisHalfComponent.ShowChildren(owner, shown);

		BB_FittingHitBoxesComponent boxes = BB_FittingHitBoxesComponent.Cast(owner.FindComponent(BB_FittingHitBoxesComponent));
		// Destroyed male boxes remain interaction-only; unbound joints have none.
		if (boxes)
		{
			if (m_bBound)
				boxes.SetStopsBullets(!destroyed);
			else
				boxes.RemoveBoxes();
		}

		if (Replication.IsClient())
			return;

		DamageManagerComponent damage = GetDamage();
		if (damage)
			damage.EnableDamageHandling(m_bBound);
		if (m_Half)
			m_Half.SetShown(shown);
	}

	override void OnDelete(IEntity owner)
	{
		if (m_HealthZone)
			m_HealthZone.GetOnDamageStateChanged().Remove(OnDamageStateChanged);
		// Leave teardown bodies alone; merged hit-box layer changes require a live parent.
		IEntity halfDock;
		if (m_Half && !m_Half.GetOwner().IsDeleted())
			halfDock = m_Half.GetOwner().GetParent();
		if (!Replication.IsClient() && halfDock && !halfDock.IsDeleted())
			m_Half.Link(null);
		m_Half = null;
		super.OnDelete(owner);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!IsDestroyed())
		{
			ClearEventMask(owner, EntityEvent.FRAME);
			return;
		}

		m_fSnapCheckTime += timeSlice;
		if (m_fSnapCheckTime < 1)
			return;

		m_fSnapCheckTime = 0;
		UpdateSnapDistance();
	}

	protected void UpdateSnapDistance()
	{
		float gap = -1;
		BB_DockCouplerComponent coupler = GetCoupler();
		if (coupler)
			gap = coupler.GetPinGap(GetOwner());
		SetWithinSnapDistance(gap >= 0 && gap <= m_fSnapDistance);
	}

	override protected void StartReset()
	{
		// Recheck the replicated distance because its last update may be a second old.
		UpdateSnapDistance();
		BB_DockCouplerComponent coupler = GetCoupler();
		if (!m_bWithinSnapDistance || !coupler)
			FinishReset(false);
		else if (coupler.IsJoined())
			FinishReset(true);
		else if (!coupler.StartReset(this))
			FinishReset(false);
	}
}

[ComponentEditorProps(category: "GameScripted/Baiae Bridge", description: "The female half of a dock hinge's clevis joint, on the -Z end of the dock the hinge joins. It has no health of its own: the joint on the male half holds it, and this half shows and hides with the joint.")]
class BB_DockClevisHalfComponentClass : ScriptComponentClass {}

class BB_DockClevisHalfComponent : ScriptComponent
{
	[RplProp(onRplName: "ShowState")]
	protected bool m_bShown;

	protected BB_DockClevisComponent m_Joint;

	static void ShowChildren(IEntity owner, bool shown)
	{
		IEntity child = owner.GetChildren();
		while (child)
		{
			if (shown)
				child.SetFlags(EntityFlags.VISIBLE);
			else
				child.ClearFlags(EntityFlags.VISIBLE);
			child = child.GetSibling();
		}
	}

	BB_DockClevisComponent GetJoint()
	{
		return m_Joint;
	}

	void Link(BB_DockClevisComponent joint)
	{
		m_Joint = joint;
		if (!joint)
			SetShown(false);
	}

	void SetShown(bool shown)
	{
		if (shown == m_bShown)
			return;

		m_bShown = shown;
		Replication.BumpMe();
		ShowState();
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		SetEventMask(owner, EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
		if (!SCR_Global.IsEditMode())
			ShowState();
	}

	protected void ShowState()
	{
		IEntity owner = GetOwner();
		ShowChildren(owner, m_bShown);
		BB_FittingHitBoxesComponent boxes = BB_FittingHitBoxesComponent.Cast(owner.FindComponent(BB_FittingHitBoxesComponent));
		if (!boxes)
			return;

		if (m_bShown)
			boxes.SetStopsBullets(true);
		else
			boxes.RemoveBoxes();
	}
}

[ComponentEditorProps(category: "GameScripted/Baiae Bridge", description: "Damage manager for a clevis joint. Repeated hits from the same projectile and damage type in one tick apply the larger hit. Blasts have no projectile source and damage each reached half.")]
class BB_DockClevisDamageManagerComponentClass : PM_FittingDamageManagerComponentClass {}

//! Forwarded female hits share the male joint; null blast sources cannot be deduplicated.
class BB_DockClevisDamageManagerComponent : PM_FittingDamageManagerComponent
{
	protected float m_fDamageTime = -1;
	protected ref map<IEntity, ref map<int, float>> m_mTickDamage = new map<IEntity, ref map<int, float>>();

	override bool HijackDamageHandling(notnull BaseDamageContext damageContext)
	{
		IEntity source = damageContext.damageSource;
		if (source)
		{
			float now = GetGame().GetWorld().GetWorldTime();
			if (now != m_fDamageTime)
			{
				m_fDamageTime = now;
				m_mTickDamage.Clear();
			}

			map<int, float> sourceDamage = m_mTickDamage.Get(source);
			if (!sourceDamage)
			{
				sourceDamage = new map<int, float>();
				m_mTickDamage.Set(source, sourceDamage);
			}
			float applied = sourceDamage.Get(damageContext.damageType);
			if (damageContext.damageValue <= applied)
				return true;

			sourceDamage.Set(damageContext.damageType, damageContext.damageValue);
			damageContext.damageValue -= applied;
		}
		return super.HijackDamageHandling(damageContext);
	}
}

[ComponentEditorProps(category: "GameScripted/Baiae Bridge", description: "Damage manager for a clevis joint's female half. Every hit on the half goes to its joint; the half never takes damage itself.")]
class BB_DockClevisHalfDamageManagerComponentClass : SCR_DamageManagerComponentClass {}

class BB_DockClevisHalfDamageManagerComponent : SCR_DamageManagerComponent
{
	override bool HijackDamageHandling(notnull BaseDamageContext damageContext)
	{
		BB_DockClevisHalfComponent half = BB_DockClevisHalfComponent.Cast(GetOwner().FindComponent(BB_DockClevisHalfComponent));
		BB_DockClevisComponent joint;
		if (half)
			joint = half.GetJoint();
		if (!joint)
			return true;

		PM_FittingDamageManagerComponent jointDamage = PM_FittingDamageManagerComponent.Cast(joint.GetDamage());
		if (!jointDamage || !jointDamage.IsDamageHandlingEnabled())
			return true;

		damageContext.hitEntity = joint.GetOwner();
		damageContext.struckHitZone = jointDamage.GetFittingHitZone();
		jointDamage.HandleDamage(damageContext);
		return true;
	}
}

[ComponentEditorProps(category: "GameScripted/Baiae Bridge", description: "Damage manager for the mesh entity of a clevis half. A blast finds a fitting by the bounds of its mesh, and only this entity carries the half's mesh, so this is the entity a blast reaches. Every hit goes to the half it belongs to.")]
class BB_DockClevisMeshDamageManagerComponentClass : SCR_DamageManagerComponentClass {}

class BB_DockClevisMeshDamageManagerComponent : SCR_DamageManagerComponent
{
	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode() || owner.GetPhysics())
			return;

		// Blasts require a mesh and physics. A layerless ghost lets this child be found
		// from its mesh bounds without adding contacts. Its default explosive multiplier must be positive.
		PhysicsGeomDef ghost[1];
		ghost[0] = new PhysicsGeomDef("BB_BlastTarget", PhysicsGeom.CreateBox("0.01 0.01 0.01"), BB_FittingHitBoxesComponent.METAL, 0);
		Math3D.MatrixIdentity4(ghost[0].Frame);
		if (!Physics.CreateGhostEx(owner, ghost))
			Print("BB_DockClevisMeshDamageManagerComponent: could not create the blast target of " + owner.GetName(), LogLevel.ERROR);
	}

	override bool HijackDamageHandling(notnull BaseDamageContext damageContext)
	{
		IEntity half = GetOwner().GetParent();
		SCR_DamageManagerComponent halfDamage;
		if (half)
			halfDamage = SCR_DamageManagerComponent.Cast(half.FindComponent(SCR_DamageManagerComponent));
		if (!halfDamage || !halfDamage.IsDamageHandlingEnabled())
			return true;

		damageContext.hitEntity = half;
		damageContext.struckHitZone = halfDamage.GetDefaultHitZone();
		PM_FittingDamageManagerComponent fittingDamage = PM_FittingDamageManagerComponent.Cast(halfDamage);
		if (fittingDamage && fittingDamage.GetFittingHitZone())
			damageContext.struckHitZone = fittingDamage.GetFittingHitZone();
		halfDamage.HandleDamage(damageContext);
		return true;
	}
}
