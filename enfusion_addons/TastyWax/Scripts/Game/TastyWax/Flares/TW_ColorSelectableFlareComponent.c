[ComponentEditorProps(category: "GameScripted/TastyWax/Flares", description: "Choose a handheld flare's color before firing, using the shared smoke controls.")]
class TW_ColorSelectableFlareComponentClass : TW_ColorSelectableWeaponComponentClass {}

class TW_ColorSelectableFlareComponent : TW_ColorSelectableWeaponComponent
{
	[RplProp(onRplName: "OnFired")]
	protected bool m_bFired;

	override bool IsColorLocked() { return m_bFired; }

	// Round the 5% brightness floor up to the first supported RGB30 level.
	// Apply it during HSV conversion so the darkest setting retains its hue.
	override protected int GetMinimumQuantizedBrightness() { return 2; }

	// Called synchronously by the native OnProjectileShot event on authority.
	// The rocket keeps this snapshot even if the launcher is discarded or a
	// different flare is selected while the two-second deployment fuse burns.
	bool CommitShot(IEntity projectile)
	{
		if (m_bFired || m_bIsProxy || Replication.IsClient() || !projectile) return false;
		TW_FlareProjectileColorComponent color = TW_FlareProjectileColorComponent.Cast(projectile.FindComponent(TW_FlareProjectileColorComponent));
		if (!color || !color.ConfigureColor(GetPackedColor())) return false;
		m_bFired = true;
		OnFired();
		Replication.BumpMe();
		return true;
	}

	protected void OnFired()
	{
		StopLocalInput();
		ClearEventMask(GetOwner(), EntityEvent.FRAME);
	}

	override protected void RememberPlayerColor(int playerId, int redQuantized, int greenQuantized, int blueQuantized)
	{
		PlayerManager manager = GetGame().GetPlayerManager();
		if (!manager) return;
		ChimeraCharacter character = ChimeraCharacter.Cast(manager.GetPlayerControlledEntity(playerId));
		if (!character) return;
		SCR_CharacterControllerComponent controller = SCR_CharacterControllerComponent.Cast(character.GetCharacterController());
		if (controller) controller.TW_RememberFlareColor(redQuantized, greenQuantized, blueQuantized);
	}
}

modded class SCR_CharacterControllerComponent
{
	protected EventHandlerManagerComponent m_TWFlareEvents;
	protected bool m_bTWFlareColorRemembered;
	protected int m_iTWFlareRed;
	protected int m_iTWFlareGreen;
	protected int m_iTWFlareBlue;

	override void OnInit(IEntity owner)
	{
		super.OnInit(owner);
		m_TWFlareEvents = EventHandlerManagerComponent.Cast(owner.FindComponent(EventHandlerManagerComponent));
		if (!m_TWFlareEvents) return;
		m_TWFlareEvents.RegisterScriptHandler("OnProjectileShot", this, TW_OnFlareShot);
		m_TWFlareEvents.RegisterScriptHandler("OnWeaponChanged", this, TW_OnFlareWeaponChanged, true);
	}

	override void OnDelete(IEntity owner)
	{
		if (m_TWFlareEvents)
		{
			m_TWFlareEvents.RemoveScriptHandler("OnProjectileShot", this, TW_OnFlareShot);
			m_TWFlareEvents.RemoveScriptHandler("OnWeaponChanged", this, TW_OnFlareWeaponChanged, true);
		}
		super.OnDelete(owner);
	}

	void TW_RememberFlareColor(int red, int green, int blue)
	{
		if (Replication.IsClient() || !TW_SmokeColorMath.IsQuantizedRGBValid(red, green, blue)) return;
		m_iTWFlareRed = red;
		m_iTWFlareGreen = green;
		m_iTWFlareBlue = blue;
		m_bTWFlareColorRemembered = true;
	}

	protected TW_ColorSelectableFlareComponent TW_FindFlareSelection(BaseWeaponComponent weapon)
	{
		if (!weapon) return null;
		IEntity owner = weapon.GetOwner();
		WeaponSlotComponent slot = WeaponSlotComponent.Cast(weapon);
		if (slot && slot.GetWeaponEntity()) owner = slot.GetWeaponEntity();
		if (!owner) return null;
		return TW_ColorSelectableFlareComponent.Cast(owner.FindComponent(TW_ColorSelectableFlareComponent));
	}

	protected void TW_OnFlareShot(int playerId, BaseWeaponComponent weapon, IEntity projectile)
	{
		if (Replication.IsClient()) return;
		TW_ColorSelectableFlareComponent selection = TW_FindFlareSelection(weapon);
		if (selection) selection.CommitShot(projectile);
	}

	protected void TW_OnFlareWeaponChanged(BaseWeaponComponent weapon, BaseWeaponComponent previousWeapon)
	{
		if (Replication.IsClient() || !m_bTWFlareColorRemembered) return;
		TW_ColorSelectableFlareComponent selection = TW_FindFlareSelection(weapon);
		if (selection) selection.ApplyRememberedColor(m_iTWFlareRed, m_iTWFlareGreen, m_iTWFlareBlue);
	}
}
