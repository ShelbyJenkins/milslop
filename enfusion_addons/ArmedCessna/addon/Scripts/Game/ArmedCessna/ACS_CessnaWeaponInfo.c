// Use the stock gunship HUD, adding exact counts for the two wing guns.
class ACS_CessnaWeaponInfo : SCR_WeaponInfo_MultiWeaponTurret
{
	[Attribute("PilotCompartment", UIWidgets.EditBox, "Only the occupant of this compartment sees the weapons HUD.")]
	protected string m_sPilotCompartment;

	[Attribute("0.2", UIWidgets.Slider, "Warn when a gun has less than this fraction of its ammunition capacity.", "0 1 0.05")]
	protected float m_fLowAmmoFraction;

	[Attribute("1", UIWidgets.CheckBox, "Mark where the wing guns' rounds cross in first person.")]
	protected bool m_bGunCrossFirstPerson;

	[Attribute("1", UIWidgets.CheckBox, "Mark where the wing guns' rounds cross in third person.")]
	protected bool m_bGunCrossThirdPerson;

	protected float m_fRefreshElapsed;
	protected ACS_CessnaGunMountsComponent m_GunMounts;
	protected ACS_CessnaSmokeComponent m_Smoke;
	protected ProgressBarWidget m_SmokeBar;
	protected Widget m_wGunCross;
	protected Widget m_wGunCrossMark;
	protected MagazineUIInfo m_AmmoInfo[2];
	protected UIInfo m_RocketInfo[2];
	protected string m_AmmoDescriptions[2];
	protected string m_sAmmoLabel;
	protected string m_sCountLabel;

	override protected bool DisplayStartDrawInit(IEntity owner)
	{
		// The Cessna's weapon manager belongs to its attached hardpoint.
		SlotManagerComponent slots = SlotManagerComponent.Cast(owner.FindComponent(SlotManagerComponent));
		if (!slots)
			return false;
		EntitySlotInfo slot = slots.GetSlotByName(m_sTurretSlot);
		if (!slot || !slot.GetAttachedEntity())
			return false;
		m_WeaponManager = BaseWeaponManagerComponent.Cast(slot.GetAttachedEntity().FindComponent(BaseWeaponManagerComponent));
		if (!m_WeaponManager)
			return false;
		m_GunMounts = ACS_CessnaGunMountsComponent.Cast(owner.FindComponent(ACS_CessnaGunMountsComponent));
		if (!m_GunMounts)
		{
			PrintFormat("Armed Cessna weapon info: %1 has no gun mounts", owner, level: LogLevel.ERROR);
			return false;
		}

		m_DataHolder = new SCR_MultiWeaponTurretDataHolder();
		m_DataHolder.Init();
		AddEventHandlers(owner);
		return true;
	}

	override protected void DisplayStartDraw(IEntity owner)
	{
		m_sAmmoLabel = "";
		m_sCountLabel = "";
		super.DisplayStartDraw(owner);
		if (!m_Widgets)
			return;

		// The counts, the label and the smoke bar share one centered column, 10 apart.
		Widget label = m_Widgets.m_wWeaponName.GetParent();
		AlignableSlot.SetHorizontalAlign(m_Widgets.m_wMagazinesHolder, LayoutHorizontalAlign.Center);
		AlignableSlot.SetPadding(m_Widgets.m_wMagazinesHolder, 0, 20, 10, 0);
		AlignableSlot.SetHorizontalAlign(label, LayoutHorizontalAlign.Center);
		AlignableSlot.SetPadding(label, 0, 10, 10, 0);
		m_Widgets.m_wWeaponName.SetExactFontSize(18);
		m_Smoke = ACS_CessnaSmokeComponent.Cast(owner.FindComponent(ACS_CessnaSmokeComponent));
		if (m_Smoke)
		{
			Widget row = GetGame().GetWorkspace().CreateWidgets("{D9815B0D857B467A}UI/layouts/HUD/ACS_CessnaSmokeBar.layout", m_Widgets.m_wWeaponInfoPanel);
			if (row)
				m_SmokeBar = ProgressBarWidget.Cast(row.FindAnyWidget("SmokeCharge"));
		}
		if (m_bGunCrossFirstPerson || m_bGunCrossThirdPerson)
			m_wGunCross = m_HUDManager.CreateLayout("{CC1018B2245CEAF0}UI/layouts/HUD/ACS_CessnaGunCross.layout", EHudLayers.LOW);
		if (m_wGunCross)
		{
			m_wGunCrossMark = m_wGunCross.FindAnyWidget("Cross");
			m_wGunCross.SetVisible(false);
		}
	}

	override protected void DisplayStopDraw(IEntity owner)
	{
		StopGunCross();
		super.DisplayStopDraw(owner);
	}

	override protected bool IsPilot(IEntity ownerVehicle)
	{
		if (!m_PlayerController)
			return false;

		ChimeraCharacter character = ChimeraCharacter.Cast(m_PlayerController.GetControlledEntity());
		if (!character || !character.GetCompartmentAccessComponent())
			return false;

		BaseCompartmentSlot compartment = character.GetCompartmentAccessComponent().GetCompartment();
		return compartment && compartment.GetOwner() == ownerVehicle && compartment.GetCompartmentName() == m_sPilotCompartment;
	}

	override protected void DisplayUpdate(IEntity owner, float timeSlice)
	{
		super.DisplayUpdate(owner, timeSlice);
		UpdateGunCross(owner);
		m_fRefreshElapsed += timeSlice;
		if (m_fRefreshElapsed < 0.1)
			return;

		m_fRefreshElapsed = 0;
		bool pilot = IsPilot(owner);
		if (pilot != m_bShown)
			Show(pilot);
		if (pilot)
		{
			if (m_Smoke && m_SmokeBar)
				m_SmokeBar.SetCurrent(m_Smoke.GetSupplyFraction());
			// Damage raises no weapon event.
			UpdateWeaponNames();
		}
	}

	// Neither camera sits on the guns' axes, so the mark follows the rounds'
	// crossing point instead of the screen center.
	protected void UpdateGunCross(IEntity owner)
	{
		if (!m_wGunCross)
			return;

		m_wGunCross.SetVisible(false);
		if (!m_bShown || !m_DataHolder || !IsGunCrossEnabled())
			return;

		vector crossing;
		if (!GetRoundsCrossing(crossing))
			return;

		BaseWorld world = owner.GetWorld();
		vector camera[4];
		world.GetCurrentCamera(camera);
		if (vector.Dot(crossing - camera[3], camera[2]) <= 0)
			return;

		vector screen = GetGame().GetWorkspace().ProjWorldToScreen(crossing, world);
		FrameSlot.SetPos(m_wGunCrossMark, screen[0], screen[1]);
		m_wGunCross.SetVisible(true);
	}

	protected bool IsGunCrossEnabled()
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(m_PlayerController.GetControlledEntity());
		if (!character)
			return false;
		if (character.GetCharacterController().IsInThirdPersonView())
			return m_bGunCrossThirdPerson;
		return m_bGunCrossFirstPerson;
	}

	// Where the two guns' rounds cross, lowered by their drop on the way there.
	protected bool GetRoundsCrossing(out vector crossing)
	{
		ACS_CessnaGunMountComponent left = FindGunMount(0);
		ACS_CessnaGunMountComponent right = FindGunMount(1);
		if (!left || !right)
			return false;

		vector leftOrigin, leftDirection, rightOrigin, rightDirection;
		float leftSpeed, rightSpeed;
		if (!left.GetRoundLaunch(leftOrigin, leftDirection, leftSpeed) || !right.GetRoundLaunch(rightOrigin, rightDirection, rightSpeed))
		{
			StopGunCross();
			return false;
		}

		// Closest points of the two lines.
		vector offset = leftOrigin - rightOrigin;
		float alignment = vector.Dot(leftDirection, rightDirection);
		float leftAlong = vector.Dot(leftDirection, offset);
		float rightAlong = vector.Dot(rightDirection, offset);
		float spread = 1 - alignment * alignment;
		float leftRange = -1;
		float rightRange = -1;
		if (spread > 0.000001)
		{
			leftRange = (alignment * rightAlong - leftAlong) / spread;
			rightRange = (rightAlong - alignment * leftAlong) / spread;
		}
		if (leftRange <= 0 || rightRange <= 0)
		{
			Print("Armed Cessna weapon info: the wing guns' rounds never cross", LogLevel.ERROR);
			StopGunCross();
			return false;
		}

		crossing = (leftOrigin + leftDirection * leftRange + rightOrigin + rightDirection * rightRange) * 0.5;
		float speed = Math.Max(leftSpeed, rightSpeed);
		if (speed > 0)
		{
			float flightTime = (leftRange + rightRange) * 0.5 / speed;
			crossing[1] = crossing[1] - 0.5 * Physics.STANDARD_GRAVITY * flightTime * flightTime;
		}
		return true;
	}

	protected ACS_CessnaGunMountComponent FindGunMount(int index)
	{
		foreach (WeaponSlotComponent slot : m_DataHolder.m_aWeaponslots)
		{
			IEntity gun = slot.GetWeaponEntity();
			if (gun && slot.GetWeaponSlotIndex() == index)
				return ACS_CessnaGunMountComponent.Cast(gun.FindComponent(ACS_CessnaGunMountComponent));
		}
		return null;
	}

	protected void StopGunCross()
	{
		if (m_wGunCross)
			m_wGunCross.RemoveFromHierarchy();
		m_wGunCross = null;
	}

	override protected void OnNewWeaponAttached(IEntity newWeapon)
	{
		super.OnNewWeaponAttached(newWeapon);
		UpdateWeaponNames();
	}

	override protected void OnNewWeaponDetached(IEntity newWeapon)
	{
		super.OnNewWeaponDetached(newWeapon);
		UpdateWeaponNames();
	}

	override protected void UpdateQuantityIndicator(EWeaponGroupFireMode fireMode, int quantity, int weaponGroupId = 0)
	{
		UpdateWeaponNames();
	}

	override protected void UpdateFireModeIndicator(EWeaponGroupFireMode newFiremode)
	{
		if (m_Widgets)
			m_Widgets.m_wFiremode.SetVisible(false);
	}

	override protected void UpdateWeaponNames()
	{
		if (!m_Widgets || !m_DataHolder)
			return;

		string leftCount, rightCount, leftAmmo, rightAmmo;
		ReadGun(0, leftCount, leftAmmo);
		ReadGun(1, rightCount, rightAmmo);
		m_Widgets.m_wAmmoType.SetVisible(false);
		m_Widgets.m_wProjectileQuantityText.SetVisible(true);
		string counts = string.Format("%1   %2", leftCount, rightCount);
		if (counts != m_sCountLabel)
		{
			m_Widgets.m_wProjectileQuantityText.SetText(counts);
			m_sCountLabel = counts;
		}
		if (leftAmmo.IsEmpty())
			leftAmmo = rightAmmo;
		else if (!rightAmmo.IsEmpty() && leftAmmo != rightAmmo)
			leftAmmo += " / " + rightAmmo;
		if (leftAmmo.IsEmpty())
			leftAmmo = "--";
		if (leftAmmo != m_sAmmoLabel)
		{
			// A rocket pod has no name of its own.
			string gun = GetGunName();
			if (gun.IsEmpty())
				m_Widgets.m_wWeaponName.SetText(leftAmmo);
			else
				m_Widgets.m_wWeaponName.SetTextFormat("%1 - %2", gun, leftAmmo);
			m_sAmmoLabel = leftAmmo;
		}
	}

	protected string GetGunName()
	{
		foreach (WeaponSlotComponent slot : m_DataHolder.m_aWeaponslots)
		{
			IEntity gun = slot.GetWeaponEntity();
			if (!gun)
				continue;
			BaseWeaponComponent weapon = BaseWeaponComponent.Cast(gun.FindComponent(BaseWeaponComponent));
			if (weapon && weapon.GetUIInfo())
				return weapon.GetUIInfo().GetName();
		}
		return string.Empty;
	}

	protected void ReadGun(int index, out string countText, out string ammoText)
	{
		countText = "--";
		ammoText = "";
		foreach (WeaponSlotComponent slot : m_DataHolder.m_aWeaponslots)
		{
			if (slot.GetWeaponSlotIndex() != index)
				continue;

			IEntity gun = slot.GetWeaponEntity();
			if (!gun)
				return;

			BaseMuzzleComponent muzzle = slot.GetCurrentMuzzle();
			if (!muzzle)
				return;

			ammoText = GetAmmoDescription(muzzle, index);
			int count = muzzle.GetAmmoCount();
			// A belt holds more rounds than it is loaded with; a rocket pod holds only its tubes.
			float loaded = Math.Min(m_GunMounts.GetRoundsPerGun(), muzzle.GetMaxAmmoCount());
			int gunState;
			ACS_CessnaGunMountComponent mount = ACS_CessnaGunMountComponent.Cast(gun.FindComponent(ACS_CessnaGunMountComponent));
			if (mount)
				gunState = mount.GetHitBoxState();
			countText = count.ToString();
			if (count <= 0 || gunState == EDamageState.DESTROYED)
			{
				countText = "<color rgba='235,95,85,255'>" + countText + "</color>";
			}
			else if (gunState != EDamageState.UNDAMAGED || count < loaded * Math.Clamp(m_fLowAmmoFraction, 0, 1))
			{
				countText = "<color rgba='226,168,79,255'>" + countText + "</color>";
			}
			FillAmmoBar(slot, count / loaded);

			return;
		}
	}

	// The native bar measures the belt's capacity, not the rounds it was loaded with.
	protected void FillAmmoBar(WeaponSlotComponent slot, float fraction)
	{
		SCR_SingleMagazineWidgetComponent_Base bar = m_DataHolder.m_mWeaponMags.Get(slot);
		if (!bar || !bar.GetRootWidget())
			return;

		ImageWidget progress = ImageWidget.Cast(bar.GetRootWidget().FindAnyWidget("m_MagazineProgress"));
		if (progress)
			progress.SetMaskProgress(Math.Clamp(fraction, 0, 1));
	}

	protected string GetAmmoDescription(BaseMuzzleComponent muzzle, int index)
	{
		RocketEjectorMuzzleComponent pod = RocketEjectorMuzzleComponent.Cast(muzzle);
		if (pod)
			return GetRocketName(pod, index);

		BaseMagazineComponent magazine = muzzle.GetMagazine();
		MagazineUIInfo info;
		if (magazine)
			info = MagazineUIInfo.Cast(magazine.GetUIInfo());
		if (!info)
		{
			m_AmmoInfo[index] = null;
			m_AmmoDescriptions[index] = "";
			return "";
		}
		// Ammo metadata is immutable for a magazine type; translate it only when it changes.
		if (info == m_AmmoInfo[index])
			return m_AmmoDescriptions[index];
		m_AmmoInfo[index] = info;

		string ammoType = WidgetManager.Translate(info.GetAmmoType());
		if (ammoType.IsEmpty())
		{
			foreach (SCR_AmmoTypeInfoConfigEntry entry : m_AmmoTypeIcons.m_aAmmoTypes)
			{
				if (!(info.GetAmmoTypeFlags() & entry.m_eAmmoType))
					continue;
				if (!ammoType.IsEmpty())
					ammoType += " / ";
				ammoType += WidgetManager.Translate(entry.m_sDescription);
			}
		}
		string description = WidgetManager.Translate(info.GetAmmoCaliber());
		if (!description.IsEmpty() && !ammoType.IsEmpty())
			description += " ";
		m_AmmoDescriptions[index] = description + ammoType;
		return m_AmmoDescriptions[index];
	}

	// The next rocket's name, as on the stock helicopter HUD; an empty pod keeps the last one.
	protected string GetRocketName(RocketEjectorMuzzleComponent pod, int index)
	{
		IEntity rocket = pod.GetBarrelProjectile(pod.GetCurrentBarrelIndex());
		InventoryItemComponent item;
		if (rocket)
			item = InventoryItemComponent.Cast(rocket.FindComponent(InventoryItemComponent));
		if (!item || !item.GetUIInfo() || item.GetUIInfo() == m_RocketInfo[index])
			return m_AmmoDescriptions[index];

		m_RocketInfo[index] = item.GetUIInfo();
		m_AmmoDescriptions[index] = WidgetManager.Translate(item.GetUIInfo().GetName());
		return m_AmmoDescriptions[index];
	}
}
