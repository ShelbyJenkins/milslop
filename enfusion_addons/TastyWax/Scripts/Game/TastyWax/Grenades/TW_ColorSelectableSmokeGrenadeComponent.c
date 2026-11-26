// Native grenade trigger and smoke deployment layered on the shared picker.
[ComponentEditorProps(category: "GameScripted/TastyWax/Grenades", description: "Replicated color selection and TastyWax smoke deployment for a compatible smoke grenade.")]
class TW_ColorSelectableSmokeGrenadeComponentClass : TW_ColorSelectableWeaponComponentClass {}

class TW_ColorSelectableSmokeGrenadeComponent : TW_ColorSelectableWeaponComponent
{
	protected TimerTriggerComponent m_TimerTrigger;
	protected TW_ChromaticSmokeEmitterComponent m_SmokeEmitter;
	protected bool m_bSmokeStarted;

	override protected void OnPostInit(IEntity owner)
	{
		m_TimerTrigger = TimerTriggerComponent.Cast(owner.FindComponent(TimerTriggerComponent));
		m_SmokeEmitter = TW_ChromaticSmokeEmitterComponent.Cast(owner.FindComponent(TW_ChromaticSmokeEmitterComponent));
		super.OnPostInit(owner);
	}

	override void OnDelete(IEntity owner)
	{
		m_TimerTrigger = null;
		m_SmokeEmitter = null;
		super.OnDelete(owner);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!m_bSmokeStarted && m_TimerTrigger && m_TimerTrigger.WasTriggered())
		{
			StartConfiguredSmoke();
			return;
		}
		super.EOnFrame(owner, timeSlice);
	}

	override bool IsColorLocked() { return m_bSmokeStarted; }

	override protected void ApplyCommittedColor()
	{
		ApplyColorToEmitter();
		super.ApplyCommittedColor();
	}

	bool HasSmokeStarted()
	{
		return m_bSmokeStarted;
	}

	override protected void RememberPlayerColor(
		int playerId,
		int redQuantized,
		int greenQuantized,
		int blueQuantized)
	{
		if (!GetGame())
			return;

		PlayerManager playerManager = GetGame().GetPlayerManager();
		if (!playerManager)
			return;

		ChimeraCharacter character = ChimeraCharacter.Cast(
			playerManager.GetPlayerControlledEntity(playerId)
		);
		if (!character)
			return;

		SCR_CharacterControllerComponent characterController =
			SCR_CharacterControllerComponent.Cast(
				character.GetCharacterController()
			);
		if (!characterController)
			return;

		characterController.TW_RememberSmokeGrenadeColor(
			redQuantized,
			greenQuantized,
			blueQuantized
		);
	}

	protected void ApplyColorToEmitter()
	{
		if (!m_SmokeEmitter && m_Owner)
		{
			m_SmokeEmitter = TW_ChromaticSmokeEmitterComponent.Cast(
				m_Owner.FindComponent(TW_ChromaticSmokeEmitterComponent)
			);
		}
		if (!m_SmokeEmitter)
			return;

		m_SmokeEmitter.SetColorRGB(
			TW_SmokeColorMath.ResolveRGB255Channel(m_iRedQuantized),
			TW_SmokeColorMath.ResolveRGB255Channel(m_iGreenQuantized),
			TW_SmokeColorMath.ResolveRGB255Channel(m_iBlueQuantized)
		);
	}

	protected void StartConfiguredSmoke()
	{
		m_bSmokeStarted = true;
		StopLocalInput();
		ApplyCommittedColor();
		if (m_SmokeEmitter)
			m_SmokeEmitter.StartEmission();
		if (m_Owner)
			ClearEventMask(m_Owner, EntityEvent.FRAME);

		PrintFormat(
			"TW_SMOKE_GRENADE event=smoke_started rgb30=%1,%2,%3",
			m_iRedQuantized,
			m_iGreenQuantized,
			m_iBlueQuantized,
			level: LogLevel.DEBUG
		);
	}

}
