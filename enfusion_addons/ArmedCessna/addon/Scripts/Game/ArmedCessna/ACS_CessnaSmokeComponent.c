[ComponentEditorProps(category: "GameScripted/ArmedCessna", description: "Pilot horn toggles smoke on/off; empty supply switches it off. Recharges in whole seconds while idle.")]
class ACS_CessnaSmokeComponentClass : ScriptComponentClass {}

class ACS_CessnaSmokeComponent : ScriptComponent
{
	[Attribute("15", UIWidgets.EditBox, "Maximum seconds of smoke carried.", "1 60 1")]
	protected int m_iCapacity;

	[Attribute("60", UIWidgets.EditBox, "Seconds of idle time needed to refill an empty supply.", "1 600 1")]
	protected float m_fRechargeTime;

	[Attribute("0 0.65 3.1", UIWidgets.Coords, "Smoke outlet below the engine, relative to the aircraft.")]
	protected vector m_vOutlet;

	[Attribute("{AB29D493C2054F81}Particles/Vehicles/Cessna172/ACS_CessnaSmoke.ptc", UIWidgets.ResourceNamePicker, "World-space smoke trail. Edit cloud size and lifetime in the particle resource.", "ptc")]
	protected ResourceName m_sParticle;

	[Attribute("{499E687F1CF05ACD}Particles/Vehicles/Cessna172/ACS_CessnaStaticColorSmokes.conf", UIWidgets.ResourceNamePicker, "TastyWax palette of the particle resource baked in every catalog color, used when the airplane has a color. Run its static color smoke generation after editing the particle resource.", "conf")]
	protected ResourceName m_rColorSmokes;

	[RplProp()]
	protected float m_fSupplySeconds;
	[RplProp()]
	protected bool m_bEmitting;
	[RplProp()]
	protected WorldTimestamp m_ReleaseUntil;

	protected IEntity m_Pilot;
	protected float m_fRechargeElapsed;
	protected ParticleEffectEntity m_Effect;
	protected ref TW_StaticColorSmokeManifest m_ColorSmokes;
	protected ACS_CessnaHitBoxComponent m_Emitter;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode())
			return;
		m_iCapacity = Math.Max(1, m_iCapacity);
		m_fRechargeTime = Math.Max(1, m_fRechargeTime);
		if (!Replication.IsClient())
			m_fSupplySeconds = m_iCapacity;
		SetEventMask(owner, EntityEvent.FRAME);
	}

	static ACS_CessnaSmokeComponent FindForPilot(IEntity entity)
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(entity);
		if (!character || !character.GetCompartmentAccessComponent() || character.GetCharacterController().IsDead())
			return null;
		BaseCompartmentSlot seat = character.GetCompartmentAccessComponent().GetCompartment();
		if (!seat || seat.GetCompartmentName() != "PilotCompartment")
			return null;
		return ACS_CessnaSmokeComponent.Cast(seat.GetOwner().FindComponent(ACS_CessnaSmokeComponent));
	}

	// Called on the server through the requesting player's owned controller.
	void ToggleSmoke(IEntity pilot)
	{
		if (Replication.IsClient() || FindForPilot(pilot) != this || IsDestroyed())
			return;
		if (m_Pilot != pilot)
			StopRelease();
		if (m_bEmitting)
		{
			StopRelease();
			return;
		}
		if (m_fSupplySeconds <= 0)
			return;

		m_Pilot = pilot;
		ChimeraWorld world = GetOwner().GetWorld();
		m_ReleaseUntil = world.GetServerTimestamp().PlusSeconds(m_fSupplySeconds);
		m_bEmitting = true;
		m_fRechargeElapsed = 0;
		Replication.BumpMe();
	}

	bool IsEmitting()
	{
		return m_bEmitting;
	}

	// Server only: the airplane, or the emitter box bullets reach in its tail.
	protected bool IsDestroyed()
	{
		if (!m_Emitter)
			m_Emitter = ACS_CessnaHitBoxComponent.Find(GetOwner());
		if (m_Emitter && m_Emitter.IsDestroyed())
			return true;
		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.Cast(GetOwner().FindComponent(SCR_DamageManagerComponent));
		return damage && damage.IsDestroyed();
	}

	protected void StopRelease()
	{
		m_Pilot = null;
		if (!m_bEmitting)
			return;
		m_fSupplySeconds = GetRemainingSeconds();
		m_bEmitting = false;
		m_fRechargeElapsed = 0;
		Replication.BumpMe();
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!Replication.IsClient())
			UpdateSupply(timeSlice);
		UpdateEffect();
	}

	protected void UpdateSupply(float timeSlice)
	{
		if (IsDestroyed() || (m_bEmitting && FindForPilot(m_Pilot) != this))
			StopRelease();
		// The pilot's bar reads the replicated supply.
		if (m_fSupplySeconds > 0 && IsDestroyed())
		{
			m_fSupplySeconds = 0;
			Replication.BumpMe();
		}

		ChimeraWorld world = GetOwner().GetWorld();
		WorldTimestamp now = world.GetServerTimestamp();
		if (m_bEmitting)
		{
			if (now.GreaterEqual(m_ReleaseUntil))
				StopRelease();
			return;
		}
		if (m_fSupplySeconds >= m_iCapacity || IsDestroyed())
			return;

		m_fRechargeElapsed += timeSlice;
		float interval = m_fRechargeTime / m_iCapacity;
		while (m_fRechargeElapsed >= interval && m_fSupplySeconds < m_iCapacity)
		{
			m_fRechargeElapsed -= interval;
			m_fSupplySeconds = Math.Min(m_fSupplySeconds + 1, m_iCapacity);
			Replication.BumpMe();
		}
	}

	protected float GetRemainingSeconds()
	{
		if (!m_bEmitting)
			return m_fSupplySeconds;
		ChimeraWorld world = GetOwner().GetWorld();
		return Math.Clamp(m_ReleaseUntil.DiffSeconds(world.GetServerTimestamp()), 0, m_iCapacity);
	}

	float GetSupplyFraction()
	{
		return GetRemainingSeconds() / m_iCapacity;
	}

	protected void UpdateEffect()
	{
		if (System.IsConsoleApp())
			return;
		if (!m_bEmitting)
		{
			StopEffect();
			return;
		}
		if (m_Effect)
			return;

		ParticleEffectEntitySpawnParams params = new ParticleEffectEntitySpawnParams();
		params.TargetWorld = GetOwner().GetWorld();
		params.FollowParent = GetOwner();
		params.Transform[3] = m_vOutlet;
		params.UseFrameEvent = true;
		params.UseParentAsVelocitySource = false;
		m_Effect = SpawnColoredParticle(params);
	}

	// The baked palette color nearest the airplane's color, or the master when it has none.
	protected ParticleEffectEntity SpawnColoredParticle(ParticleEffectEntitySpawnParams params)
	{
		ACS_CessnaColorComponent vehicleColor = ACS_CessnaColorComponent.Cast(GetOwner().FindComponent(ACS_CessnaColorComponent));
		if (!vehicleColor || vehicleColor.GetColor() == 0)
			return ParticleEffectEntity.SpawnParticleEffect(m_sParticle, params);

		string reason;
		if (!m_ColorSmokes)
			m_ColorSmokes = TW_StaticColorSmokeManifest.Load(m_rColorSmokes, reason);
		int packedColor = vehicleColor.GetColor();
		ParticleEffectEntity swatch;
		if (m_ColorSmokes)
			swatch = m_ColorSmokes.SpawnClosestOutput((packedColor >> 16) & 0xFF, (packedColor >> 8) & 0xFF, packedColor & 0xFF, params);
		if (!swatch)
		{
			PrintFormat("ACS_CESSNA_SMOKE event=color_unavailable reason=palette_missing palette=%1", m_rColorSmokes, level: LogLevel.ERROR);
			return ParticleEffectEntity.SpawnParticleEffect(m_sParticle, params);
		}
		return swatch;
	}

	protected void StopEffect()
	{
		if (!m_Effect)
			return;
		// FollowParent lets the existing world-space clouds finish after the plane disappears.
		m_Effect.StopEmission();
		m_Effect = null;
	}

	override void OnDelete(IEntity owner)
	{
		StopEffect();
		super.OnDelete(owner);
	}
}
