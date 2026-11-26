// Shared input and per-item RGB30 state for smoke grenades and handheld flares.
// The server verifies the caller still holds this exact equipped item.
[ComponentEditorProps(category: "GameScripted/TastyWax", description: "Shared handheld color selection, input and authority validation.")]
class TW_ColorSelectableWeaponComponentClass : ScriptComponentClass
{
}

class TW_ColorSelectableWeaponComponent : ScriptComponent
{
	protected static const string COLOR_SELECTION_ACTION = "Freelook";
	protected static const string BRIGHTNESS_MODIFIER_ACTION =
		"CharacterSprint";
	protected static const string LOOK_LEFT_ACTION = "FreelookLeft";
	protected static const string LOOK_RIGHT_ACTION = "FreelookRight";
	protected static const string LOOK_UP_ACTION = "FreelookUp";
	protected static const string LOOK_DOWN_ACTION = "FreelookDown";
	protected static const string LOOK_GAMEPAD_LEFT_ACTION =
		"FreelookGamepadLeft";
	protected static const string LOOK_GAMEPAD_RIGHT_ACTION =
		"FreelookGamepadRight";
	protected static const string LOOK_GAMEPAD_UP_ACTION =
		"FreelookGamepadUp";
	protected static const string LOOK_GAMEPAD_DOWN_ACTION =
		"FreelookGamepadDown";
	// A 50% larger virtual wheel gives finer hue control for the same look input.
	protected static const float HUE_POINTER_RADIUS = 255;
	protected static const float HUE_POINTER_DEAD_ZONE = 18;
	protected static const float LOOK_POINTER_SCALE = 20;
	[Attribute("30", UIWidgets.EditBox, "Default RGB30 red channel.", "0 30 1", category: "Tasty Wax/Color")]
	protected int m_iInitialRedQuantized;

	[Attribute("0", UIWidgets.EditBox, "Default RGB30 green channel.", "0 30 1", category: "Tasty Wax/Color")]
	protected int m_iInitialGreenQuantized;

	[Attribute("0", UIWidgets.EditBox, "Default RGB30 blue channel.", "0 30 1", category: "Tasty Wax/Color")]
	protected int m_iInitialBlueQuantized;

	protected int m_iRedQuantized = 30;
	protected int m_iGreenQuantized;
	protected int m_iBlueQuantized;
	[RplProp(onRplName: "OnColorReplicated")]
	protected int m_iPackedQuantized = 30 << 10;

	protected IEntity m_Owner;
	protected RplComponent m_Replication;
	protected ParametricMaterialInstanceComponent m_MaterialInstance;
	protected bool m_bIsProxy;
	protected bool m_bInputListening;
	protected bool m_bColorSelectionActive;
	protected float m_fPreviousWheelValue;
	protected float m_fHuePointerX;
	protected float m_fHuePointerY;
	protected int m_iLocalHueStep;
	protected int m_iLocalSaturationStep;
	protected int m_iLocalValueStep;
	// Packed RGB30 of this client's latest selection since input started, or
	// -1. Its request may still be in flight when the next session begins.
	protected int m_iLastLocalSelectionPacked = -1;

	override protected void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_Owner = owner;
		m_Replication = RplComponent.Cast(
			owner.FindComponent(RplComponent)
		);
		m_MaterialInstance = ParametricMaterialInstanceComponent.Cast(
			owner.FindComponent(ParametricMaterialInstanceComponent)
		);
		m_bIsProxy = m_Replication && m_Replication.IsProxy();

		if (!m_bIsProxy)
		{
			m_iRedQuantized = Math.Clamp(
				m_iInitialRedQuantized,
				0,
				TW_SmokeColorMath.RGB_UNIT_COUNT
			);
			m_iGreenQuantized = Math.Clamp(
				m_iInitialGreenQuantized,
				0,
				TW_SmokeColorMath.RGB_UNIT_COUNT
			);
			m_iBlueQuantized = Math.Clamp(
				m_iInitialBlueQuantized,
				0,
				TW_SmokeColorMath.RGB_UNIT_COUNT
			);
		}

		if (!m_bIsProxy) m_iPackedQuantized = (m_iRedQuantized << 10) | (m_iGreenQuantized << 5) | m_iBlueQuantized;
		OnColorReplicated();
		SetEventMask(owner, EntityEvent.FRAME);
	}

	override void OnDelete(IEntity owner)
	{
		StopLocalInput();
		ClearEventMask(owner, EntityEvent.FRAME);
		m_MaterialInstance = null;
		m_Replication = null;
		m_Owner = null;
		super.OnDelete(owner);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (System.IsConsoleApp())
			return;

		bool localPlayerCanConfigure = CanLocalPlayerConfigure();
		if (!localPlayerCanConfigure)
		{
			if (m_bInputListening)
				StopLocalInput();
			return;
		}

		if (!m_bInputListening)
			StartLocalInput();

		PollFreelookColorInput();
		PollColorAdjustmentInput();
	}

	bool IsColorLocked() { return false; }

	int GetPackedColor()
	{
		return (TW_SmokeColorMath.ResolveRGB255Channel(m_iRedQuantized) << 16)
			| (TW_SmokeColorMath.ResolveRGB255Channel(m_iGreenQuantized) << 8)
			| TW_SmokeColorMath.ResolveRGB255Channel(m_iBlueQuantized);
	}

	protected void RememberPlayerColor(int playerId, int redQuantized, int greenQuantized, int blueQuantized) {}

	void GetQuantizedColor(out int red, out int green, out int blue)
	{
		red = m_iRedQuantized;
		green = m_iGreenQuantized;
		blue = m_iBlueQuantized;
	}


	// Authority-only copy between color-selectable items.
	bool CopyColorFrom(TW_ColorSelectableWeaponComponent source)
	{
		if (!source || source == this || Replication.IsClient() || m_bIsProxy || IsColorLocked())
			return false;

		int red;
		int green;
		int blue;
		source.GetQuantizedColor(red, green, blue);
		return SetQuantizedColorAuthority(red, green, blue);
	}

	// Authority-only initial color or remembered selection.
	bool ApplyRememberedColor(
		int redQuantized,
		int greenQuantized,
		int blueQuantized)
	{
		return SetQuantizedColorAuthority(
			redQuantized,
			greenQuantized,
			blueQuantized
		);
	}

	// Entry point reached only from the requesting player's owned network
	// component. Inventory containment and exact-equipped identity are checked
	// again on authority to reject stale wheels and arbitrary entity IDs.
	bool ApplyPlayerColorRequest(
		int playerId,
		int redQuantized,
		int greenQuantized,
		int blueQuantized)
	{
		if (Replication.IsClient() || m_bIsProxy || IsColorLocked()
			|| !TW_SmokeColorMath.IsQuantizedRGBValid(
				redQuantized,
				greenQuantized,
				blueQuantized
			)
			|| !CanPlayerConfigure(playerId))
		{
			return false;
		}

		if (!SetQuantizedColorAuthority(
			redQuantized,
			greenQuantized,
			blueQuantized
		))
		{
			return false;
		}

		RememberPlayerColor(
			playerId,
			redQuantized,
			greenQuantized,
			blueQuantized
		);
		return true;
	}


	protected bool SetQuantizedColorAuthority(
		int redQuantized,
		int greenQuantized,
		int blueQuantized)
	{
		if (Replication.IsClient() || m_bIsProxy || IsColorLocked()
			|| !TW_SmokeColorMath.IsQuantizedRGBValid(
				redQuantized,
				greenQuantized,
				blueQuantized
			))
		{
			return false;
		}

		bool changed = m_iRedQuantized != redQuantized
			|| m_iGreenQuantized != greenQuantized
			|| m_iBlueQuantized != blueQuantized;
		m_iRedQuantized = redQuantized;
		m_iGreenQuantized = greenQuantized;
		m_iBlueQuantized = blueQuantized;
		m_iPackedQuantized = (redQuantized << 10) | (greenQuantized << 5) | blueQuantized;
		ApplyCommittedColor();
		SyncListeningInputToCommittedColor();
		if (changed && m_Replication)
		{
			Replication.BumpMe();
		}
		return true;
	}

	protected void OnColorReplicated()
	{
		m_iRedQuantized = (m_iPackedQuantized >> 10) & 31;
		m_iGreenQuantized = (m_iPackedQuantized >> 5) & 31;
		m_iBlueQuantized = m_iPackedQuantized & 31;
		ApplyCommittedColor();
		SyncListeningInputToCommittedColor();
	}

	protected void ApplyCommittedColor()
	{
		ApplyColorToWeapon(
			m_iRedQuantized,
			m_iGreenQuantized,
			m_iBlueQuantized
		);
	}


	protected void ApplyColorToWeapon(
		int redQuantized,
		int greenQuantized,
		int blueQuantized)
	{
		if (!m_MaterialInstance && m_Owner)
		{
			m_MaterialInstance = ParametricMaterialInstanceComponent.Cast(
				m_Owner.FindComponent(
					ParametricMaterialInstanceComponent
				)
			);
		}
		if (!m_MaterialInstance)
			return;

		m_MaterialInstance.SetColor(
			Color.FromRGBA(
				TW_SmokeColorMath.ResolveRGB255Channel(redQuantized),
				TW_SmokeColorMath.ResolveRGB255Channel(greenQuantized),
				TW_SmokeColorMath.ResolveRGB255Channel(blueQuantized),
				255
			).PackToInt()
		);
	}


	protected bool CanPlayerConfigure(int playerId)
	{
		if (playerId <= 0 || !GetGame() || !m_Owner)
			return false;

		PlayerManager playerManager = GetGame().GetPlayerManager();
		if (!playerManager)
			return false;
		IEntity character = playerManager.GetPlayerControlledEntity(playerId);
		return CanCharacterConfigure(character);
	}

	protected bool CanLocalPlayerConfigure()
	{
		if (IsColorLocked() || !m_Owner || !GetGame())
			return false;
		MenuManager menuManager = GetGame().GetMenuManager();
		if (menuManager && (menuManager.IsAnyMenuOpen()
			|| menuManager.IsAnyDialogOpen()))
		{
			return false;
		}

		return CanCharacterConfigure(
			SCR_PlayerController.GetLocalControlledEntity()
		);
	}

	protected bool CanCharacterConfigure(IEntity character)
	{
		ChimeraCharacter chimeraCharacter = ChimeraCharacter.Cast(character);
		if (!chimeraCharacter || !m_Owner)
			return false;

		SCR_CharacterControllerComponent characterController =
			SCR_CharacterControllerComponent.Cast(
				chimeraCharacter.GetCharacterController()
			);
		if (!characterController
			|| characterController.GetLifeState() != ECharacterLifeState.ALIVE)
		{
			return false;
		}

		SCR_CompartmentAccessComponent compartment =
			SCR_CompartmentAccessComponent.Cast(
				character.FindComponent(SCR_CompartmentAccessComponent)
			);
		if (compartment && compartment.IsInCompartment())
			return false;

		SCR_InventoryStorageManagerComponent inventory =
			SCR_InventoryStorageManagerComponent.Cast(
				character.FindComponent(
					SCR_InventoryStorageManagerComponent
				)
			);
		if (!inventory || !inventory.Contains(m_Owner))
			return false;

		BaseWeaponManagerComponent weaponManager =
			characterController.GetWeaponManagerComponent();
		if (!weaponManager)
			return false;
		BaseWeaponComponent currentWeapon =
			SCR_WeaponLib.GetCurrentWeaponComponent(weaponManager);
		return currentWeapon && currentWeapon.GetOwner() == m_Owner;
	}

	protected void StartLocalInput()
	{
		m_fPreviousWheelValue = GetMouseWheelValue();
		m_iLastLocalSelectionPacked = -1;
		SyncLocalStepsToCommittedColor();
		m_bInputListening = true;
		m_bColorSelectionActive = false;
		SetHuePointerFromSelection();
	}

	// The committed color can change while input listens: authority applies a
	// remembered color to a newly equipped item. Every selection session
	// therefore starts from the committed color, unless the steps still hold
	// this client's own latest selection, whose echo may not have arrived.
	// Steps that already produce the committed color are kept, so grey and
	// black keep their hue. Returns whether the steps were re-derived.
	protected bool SyncLocalStepsToCommittedColor()
	{
		int redQuantized;
		int greenQuantized;
		int blueQuantized;
		TW_SmokeColorMath.ResolveQuantizedRGB(
			m_iLocalHueStep,
			m_iLocalSaturationStep,
			m_iLocalValueStep,
			redQuantized,
			greenQuantized,
			blueQuantized,
			GetMinimumQuantizedBrightness()
		);
		int localPacked = (redQuantized << 10) | (greenQuantized << 5) | blueQuantized;
		if (localPacked == m_iLastLocalSelectionPacked
			|| (redQuantized == m_iRedQuantized
			&& greenQuantized == m_iGreenQuantized
			&& blueQuantized == m_iBlueQuantized))
		{
			return false;
		}

		TW_SmokeColorMath.FindClosestHueSaturationValue(
			m_iRedQuantized,
			m_iGreenQuantized,
			m_iBlueQuantized,
			m_iLocalHueStep,
			m_iLocalSaturationStep,
			m_iLocalValueStep,
			GetMinimumQuantizedBrightness()
		);
		return true;
	}

	// A committed color that arrives while Freelook is already held would
	// otherwise wait for the next press.
	protected void SyncListeningInputToCommittedColor()
	{
		if (m_bInputListening && SyncLocalStepsToCommittedColor())
			SetHuePointerFromSelection();
	}

	protected void StopLocalInput()
	{
		m_bInputListening = false;
		m_bColorSelectionActive = false;
		m_fPreviousWheelValue = 0;
	}

	protected float GetInputActionValue(string actionName)
	{
		if (!GetGame())
			return 0;

		InputManager inputManager = GetGame().GetInputManager();
		if (!inputManager)
			return 0;

		return inputManager.GetActionValue(actionName);
	}

	protected float GetMouseWheelValue()
	{
		return GetInputActionValue("MouseWheel");
	}

	protected void PollFreelookColorInput()
	{
		bool isSelecting = GetInputActionValue(
			COLOR_SELECTION_ACTION
		) > 0;
		if (!isSelecting)
		{
			m_bColorSelectionActive = false;
			return;
		}

		if (!m_bColorSelectionActive)
		{
			m_bColorSelectionActive = true;
			SyncLocalStepsToCommittedColor();
			SetHuePointerFromSelection();
		}

		float deltaX = (
			GetInputActionValue(LOOK_RIGHT_ACTION)
			- GetInputActionValue(LOOK_LEFT_ACTION)
			+ GetInputActionValue(LOOK_GAMEPAD_RIGHT_ACTION)
			- GetInputActionValue(LOOK_GAMEPAD_LEFT_ACTION)
		) * LOOK_POINTER_SCALE;
		float deltaY = (
			GetInputActionValue(LOOK_DOWN_ACTION)
			- GetInputActionValue(LOOK_UP_ACTION)
			+ GetInputActionValue(LOOK_GAMEPAD_DOWN_ACTION)
			- GetInputActionValue(LOOK_GAMEPAD_UP_ACTION)
		) * LOOK_POINTER_SCALE;
		if (deltaX == 0 && deltaY == 0)
			return;

		m_fHuePointerX += deltaX;
		m_fHuePointerY += deltaY;
		float pointerLength = Math.Sqrt(
			m_fHuePointerX * m_fHuePointerX
			+ m_fHuePointerY * m_fHuePointerY
		);
		if (pointerLength > HUE_POINTER_RADIUS)
		{
			float radiusScale = HUE_POINTER_RADIUS
				/ pointerLength;
			m_fHuePointerX *= radiusScale;
			m_fHuePointerY *= radiusScale;
			pointerLength = HUE_POINTER_RADIUS;
		}
		if (pointerLength < HUE_POINTER_DEAD_ZONE)
			return;

		float angleDegrees = Math.Atan2(
			m_fHuePointerX,
			-m_fHuePointerY
		) * Math.RAD2DEG;
		if (angleDegrees < 0)
			angleDegrees += 360;

		int nextHue = TW_SmokeColorMath.GetHueStep(angleDegrees);
		if (nextHue == m_iLocalHueStep)
			return;

		m_iLocalHueStep = nextHue;
		ApplyLocalColorSelection();
	}

	protected void SetHuePointerFromSelection()
	{
		float angle = TW_SmokeColorMath.GetHueDegrees(m_iLocalHueStep)
			* Math.DEG2RAD;
		m_fHuePointerX = Math.Sin(angle) * HUE_POINTER_RADIUS;
		m_fHuePointerY = -Math.Cos(angle) * HUE_POINTER_RADIUS;
	}

	protected void PollColorAdjustmentInput()
	{
		float wheelValue = GetMouseWheelValue();
		if (wheelValue == m_fPreviousWheelValue)
			return;

		m_fPreviousWheelValue = wheelValue;
		if (!m_bColorSelectionActive || wheelValue == 0)
			return;

		int delta;
		if (wheelValue > 0)
			delta = 1;
		else
			delta = -1;

		if (GetInputActionValue(BRIGHTNESS_MODIFIER_ACTION) > 0)
		{
			AdjustLocalBrightness(delta);
			return;
		}

		AdjustLocalSaturation(delta);
	}

	protected void AdjustLocalSaturation(int delta)
	{
		int nextSaturation = TW_SmokeColorMath.ClampSaturationStep(
			m_iLocalSaturationStep + delta
		);
		if (nextSaturation == m_iLocalSaturationStep)
			return;

		m_iLocalSaturationStep = nextSaturation;
		ApplyLocalColorSelection();
	}

	protected void AdjustLocalBrightness(int delta)
	{
		int nextValue = TW_SmokeColorMath.ClampValueStep(
			m_iLocalValueStep + delta
		);
		if (nextValue == m_iLocalValueStep)
			return;

		m_iLocalValueStep = nextValue;
		ApplyLocalColorSelection();
	}

	protected void ApplyLocalColorSelection()
	{
		int redQuantized;
		int greenQuantized;
		int blueQuantized;
		TW_SmokeColorMath.ResolveQuantizedRGB(
			m_iLocalHueStep,
			m_iLocalSaturationStep,
			m_iLocalValueStep,
			redQuantized,
			greenQuantized,
			blueQuantized,
			GetMinimumQuantizedBrightness()
		);
		m_iLastLocalSelectionPacked = (redQuantized << 10) | (greenQuantized << 5) | blueQuantized;
		ApplyColorToWeapon(
			redQuantized,
			greenQuantized,
			blueQuantized
		);
		SubmitLocalColorRequest(
			redQuantized,
			greenQuantized,
			blueQuantized
		);
	}

	protected int GetMinimumQuantizedBrightness() { return 0; }

	protected void SubmitLocalColorRequest(
		int redQuantized,
		int greenQuantized,
		int blueQuantized)
	{
		if (!CanLocalPlayerConfigure() || !m_Replication)
			return;

		PlayerController playerController = GetGame().GetPlayerController();
		SCR_PlayerFactionAffiliationComponent affiliation;
		if (playerController)
		{
			affiliation = SCR_PlayerFactionAffiliationComponent.Cast(
				playerController.FindComponent(
					SCR_PlayerFactionAffiliationComponent
				)
			);
		}
		if (!affiliation)
			return;

		affiliation.TW_RequestSelectableWeaponColor(
			m_Replication.Id(),
			redQuantized,
			greenQuantized,
			blueQuantized
		);
	}
}

// The request travels on a player-owned component so authority derives the
// caller identity instead of trusting a player ID supplied by the client.
modded class SCR_PlayerFactionAffiliationComponent
{
	// Compatibility entry point for existing smoke grenade callers.
	void TW_RequestSmokeGrenadeColor(RplId grenadeId, int redQuantized, int greenQuantized, int blueQuantized)
	{
		TW_RequestSelectableWeaponColor(grenadeId, redQuantized, greenQuantized, blueQuantized);
	}

	void TW_RequestSelectableWeaponColor(
		RplId weaponId,
		int redQuantized,
		int greenQuantized,
		int blueQuantized)
	{
		if (!IsOwner()
			|| weaponId == RplId.Invalid()
			|| !TW_SmokeColorMath.IsQuantizedRGBValid(
				redQuantized,
				greenQuantized,
				blueQuantized
			))
		{
			return;
		}

		Rpc(
			TW_RpcRequestSelectableWeaponColor_S,
			weaponId,
			redQuantized,
			greenQuantized,
			blueQuantized
		);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void TW_RpcRequestSelectableWeaponColor_S(
		RplId weaponId,
		int redQuantized,
		int greenQuantized,
		int blueQuantized)
	{
		RplComponent weaponReplication = RplComponent.Cast(
			Replication.FindItem(weaponId)
		);
		if (!weaponReplication)
			return;

		IEntity weapon = weaponReplication.GetEntity();
		TW_ColorSelectableWeaponComponent selection;
		if (weapon)
		{
			selection = TW_ColorSelectableWeaponComponent.Cast(
				weapon.FindComponent(
					TW_ColorSelectableWeaponComponent
				)
			);
		}
		if (!selection || !selection.ApplyPlayerColorRequest(
			GetPlayerId(),
			redQuantized,
			greenQuantized,
			blueQuantized
		))
		{
			PrintFormat(
				"TW_WEAPON_COLOR event=color_request_rejected playerId=%1 rgb30=%2,%3,%4",
				GetPlayerId(),
				redQuantized,
				greenQuantized,
				blueQuantized,
				level: LogLevel.WARNING
			);
			return;
		}

		PrintFormat(
			"TW_WEAPON_COLOR event=color_committed playerId=%1 rgb30=%2,%3,%4",
			GetPlayerId(),
			redQuantized,
			greenQuantized,
			blueQuantized,
			level: LogLevel.DEBUG
		);
	}
}
