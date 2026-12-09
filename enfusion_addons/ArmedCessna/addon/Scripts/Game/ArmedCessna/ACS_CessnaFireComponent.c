[ComponentEditorProps(category: "GameScripted/ArmedCessna", description: "A burning airplane wrecks its engine at a set pace and may go out while the engine is off. Fire spares the crew.")]
class ACS_CessnaFireComponentClass : ScriptComponentClass {}

// The native vehicle fire burns the Hull and spreads its rate over random parts, child entities
// included, so the engine's share of it is left to chance. The engine burns here instead.
class ACS_CessnaFireComponent : ScriptComponent
{
	[Attribute("90", UIWidgets.EditBox, "Seconds of fire that wreck an undamaged engine.", "1 600 1")]
	protected float m_fEngineBurnTime;

	[Attribute("0.1", UIWidgets.Slider, "Chance each second that the fire goes out while the engine is off.", "0 1 0.01")]
	protected float m_fExtinguishChance;

	[Attribute(desc: "Hint shown to the pilot while the airplane burns with the engine running.")]
	protected ref SCR_HintUIInfo m_EngineFireHint;

	protected SCR_FlammableHitZone m_Hull;
	protected HitZone m_Engine;
	protected C172_EngineController m_EngineController;
	protected float m_fSinceUpdate;
	protected bool m_bHintShown;

	override void OnPostInit(IEntity owner)
	{
		if (SCR_Global.IsEditMode(owner))
			return;
		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.Cast(owner.FindComponent(SCR_DamageManagerComponent));
		if (damage)
		{
			m_Hull = SCR_FlammableHitZone.Cast(damage.GetDefaultHitZone());
			m_Engine = damage.GetHitZoneByName("Engine_01");
		}
		m_EngineController = C172_EngineController.Cast(owner.FindComponent(C172_EngineController));
		if (!m_Hull || !m_Engine || !m_EngineController)
		{
			Print("ACS_CessnaFireComponent needs a flammable Hull, an Engine_01 hit zone and a C172_EngineController on " + owner.GetName(), LogLevel.ERROR);
			return;
		}
		SetEventMask(owner, EntityEvent.FRAME);
	}

	override void OnDelete(IEntity owner)
	{
		if (m_bHintShown)
			SCR_HintManagerComponent.HideHint(m_EngineFireHint);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		bool showHint = IsBurningWithEngineOn() && FindForOccupant(SCR_PlayerController.GetLocalControlledEntity(), true) == this;
		if (showHint != m_bHintShown)
		{
			m_bHintShown = showHint;
			if (showHint)
				SCR_HintManagerComponent.ShowHint(m_EngineFireHint, false, true);
			else
				SCR_HintManagerComponent.HideHint(m_EngineFireHint);
		}

		m_fSinceUpdate += timeSlice;
		if (m_fSinceUpdate < 1 || Replication.IsClient())
			return;
		m_fSinceUpdate = 0;
		if (IsBurning() && !m_EngineController.IsEngineOn() && Math.RandomFloat01() < m_fExtinguishChance)
			m_Hull.SetFireRate(0);
		float engineBurn;
		if (IsBurning())
			engineBurn = m_Engine.GetMaxHealth() / m_fEngineBurnTime;
		m_Engine.SetDamageOverTime(EDamageType.FIRE, engineBurn);
	}

	// A destroyed Hull's fire is the wreck burning out.
	protected bool IsBurning()
	{
		return m_Hull.GetFireState() == SCR_EBurningState.BURNING && m_Hull.GetDamageState() != EDamageState.DESTROYED;
	}

	bool IsBurningWithEngineOn()
	{
		return m_Hull && m_EngineController && IsBurning() && m_EngineController.IsEngineOn();
	}

	static ACS_CessnaFireComponent FindForOccupant(IEntity character, bool pilotOnly = false)
	{
		ChimeraCharacter occupant = ChimeraCharacter.Cast(character);
		if (!occupant || !occupant.GetCompartmentAccessComponent())
			return null;
		BaseCompartmentSlot seat = occupant.GetCompartmentAccessComponent().GetCompartment();
		if (!seat || (pilotOnly && seat.GetCompartmentName() != "PilotCompartment"))
			return null;
		ACS_CessnaFireComponent fire = ACS_CessnaFireComponent.Cast(seat.GetOwner().FindComponent(ACS_CessnaFireComponent));
		if (!fire || !fire.m_Hull || !fire.m_Engine || !fire.m_EngineController) return null;
		return fire;
	}

	// The Hull's burn damages occupants, and its fire warheads spare the airplane but not them.
	// A wreck's explosion still reaches them.
	static bool ShieldsFromFire(IEntity character, notnull BaseDamageContext damage)
	{
		return (damage.damageType == EDamageType.FIRE || SCR_VehicleFireDamageEffect.Cast(damage.damageEffect)) && FindForOccupant(character);
	}
}

modded class SCR_CharacterDamageManagerComponent
{
	override bool HijackDamageHandling(notnull BaseDamageContext damageContext)
	{
		return ACS_CessnaFireComponent.ShieldsFromFire(GetOwner(), damageContext) || super.HijackDamageHandling(damageContext);
	}
}
