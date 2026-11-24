[ComponentEditorProps(category: "GameScripted/Baiae Bridge", description: "Damage gradually floods the hull; repairs let it drain. Retained water removes buoyant reserve. Destroyed hulls use BB_SupportBoxesComponent's wreck lifetime for garbage collection.")]
class BB_DockFloodingComponentClass : BB_DockFloodingSettingsComponentClass
{
}

//! Native buoyancy cannot change during play. The server instead applies a continuous downward
//! impulse at the centre of mass; stopping it would let even a destroyed hull float back up.
class BB_DockFloodingComponent : BB_DockFloodingSettingsComponent
{
	protected DamageManagerComponent m_DamageManager;
	protected float m_fFlood;
	protected float m_fLogTime;
	protected bool m_bWrecked;
	protected bool m_bSettingsInitialized;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		SetEventMask(owner, EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
		if (!SCR_Global.IsEditMode() && !Replication.IsClient())
			SetEventMask(owner, EntityEvent.SIMULATE);
	}

	protected void InitializeFlooding(IEntity owner)
	{
		m_bSettingsInitialized = true;
		BB_DockConfigurationComponent.Apply(owner);
		m_DamageManager = DamageManagerComponent.Cast(owner.FindComponent(DamageManagerComponent));
		if (!m_DamageManager)
		{
			Print("BB_DockFloodingComponent: " + owner.GetName() + " has no damage manager, so it cannot flood", LogLevel.WARNING);
			ClearEventMask(owner, EntityEvent.SIMULATE);
			return;
		}

		m_fSinkMargin = Math.Max(0, m_fSinkMargin);
		m_fFloodSeconds = Math.Max(0.1, m_fFloodSeconds);
		m_fDrainSeconds = Math.Max(0.1, m_fDrainSeconds);
		if (m_fReserve > 0)
			return;

		BuoyancyComponent buoyancy = BuoyancyComponent.Cast(owner.FindComponent(BuoyancyComponent));
		BaseContainer source;
		if (buoyancy)
			source = buoyancy.GetComponentSource(owner);

		if (!source || !source.Get("Buoyancy", m_fReserve) || m_fReserve <= 0)
		{
			Print("BB_DockFloodingComponent: " + owner.GetName() + " has no readable Buoyancy above zero; set Reserve on the component", LogLevel.WARNING);
			m_DamageManager = null;
			ClearEventMask(owner, EntityEvent.SIMULATE);
		}
	}

	override void EOnSimulate(IEntity owner, float timeSlice)
	{
		if (!m_bSettingsInitialized)
			InitializeFlooding(owner);
		if (!m_DamageManager || timeSlice <= 0)
			return;

		float health = m_DamageManager.GetHealthScaled();
		if (m_DamageManager.IsDestroyed())
			health = 0;
		float target = Math.Clamp(1 - health, 0, 1);
		if (m_fFlood < target)
			m_fFlood = Math.Min(target, m_fFlood + timeSlice / m_fFloodSeconds);
		else if (m_fFlood > target)
			m_fFlood = Math.Max(target, m_fFlood - timeSlice / m_fDrainSeconds);

		if (m_fFlood <= 0)
			return;

		Physics physics = owner.GetPhysics();
		if (!physics || !physics.IsDynamic() || physics.GetMass() <= 0)
			return;

		float pull = m_fFlood * m_fReserve;
		pull += m_fSinkMargin * Math.Clamp((m_fFlood - 0.75) * 4, 0, 1);

		float weight = physics.GetMass() * -PhysicsWorld.GetGravity(owner)[1];
		physics.ApplyImpulse(Vector(0, -pull * weight * timeSlice, 0));

		if (m_bLog)
		{
			m_fLogTime += timeSlice;
			if (m_fLogTime >= 1)
			{
				m_fLogTime = 0;
				Print(string.Format("BB_DockFloodingComponent: %1 health=%2 water=%3 pull=%4 weights origin=%5", owner.GetName(), health, m_fFlood, pull, owner.GetOrigin()), LogLevel.NORMAL);
			}
		}

		if (m_bWrecked || health > 0)
			return;

		m_bWrecked = true;
		Print(string.Format("BB_DockFloodingComponent: %1 is destroyed at %2 and sinking", owner.GetName(), owner.GetOrigin()), LogLevel.WARNING);
		BB_SupportBoxesComponent supportBoxes = BB_SupportBoxesComponent.Cast(owner.FindComponent(BB_SupportBoxesComponent));
		if (supportBoxes)
			supportBoxes.HandOverWreck(owner);
		else
			Print("BB_DockFloodingComponent: " + owner.GetName() + " has no BB_SupportBoxesComponent, so its wreck is not handed to the garbage system", LogLevel.WARNING);
	}
}
