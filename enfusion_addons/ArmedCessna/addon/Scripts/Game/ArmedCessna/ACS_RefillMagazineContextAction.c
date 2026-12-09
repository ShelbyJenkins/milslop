// Game Master's turret rearm fills a belt to its capacity; an armed Cessna's guns go back to Rounds Per Gun.
[BaseContainerProps(), SCR_BaseContainerCustomTitleUIInfo("m_Info")]
modded class SCR_RefillMagazineContextAction
{
	override bool CanBePerformed(SCR_EditableEntityComponent selectedEntity, vector cursorWorldPosition, int flags)
	{
		ACS_CessnaGunMountsComponent mounts = ACS_CessnaGunMountsComponent.Cast(selectedEntity.GetOwner().FindComponent(ACS_CessnaGunMountsComponent));
		if (mounts)
			return RefillCessnaGuns(selectedEntity, mounts.GetRoundsPerGun(), false);
		return super.CanBePerformed(selectedEntity, cursorWorldPosition, flags);
	}

	override void Perform(SCR_EditableEntityComponent selectedEntity, vector cursorWorldPosition)
	{
		ACS_CessnaGunMountsComponent mounts = ACS_CessnaGunMountsComponent.Cast(selectedEntity.GetOwner().FindComponent(ACS_CessnaGunMountsComponent));
		if (mounts)
			RefillCessnaGuns(selectedEntity, mounts.GetRoundsPerGun(), true);
		else
			super.Perform(selectedEntity, cursorWorldPosition);
	}

	// Whether a gun holds fewer rounds than it spawned with. A gun's count includes its chambered round.
	protected bool RefillCessnaGuns(SCR_EditableEntityComponent selectedEntity, int rounds, bool refill)
	{
		array<Turret> turrets;
		if (!FindTurrets(selectedEntity, turrets))
			return false;

		bool low;
		foreach (Turret turret : turrets)
		{
			array<Managed> slots = {};
			turret.FindComponents(WeaponSlotComponent, slots);
			foreach (Managed slot : slots)
			{
				BaseMuzzleComponent muzzle = WeaponSlotComponent.Cast(slot).GetCurrentMuzzle();
				if (!muzzle || !muzzle.GetMagazine())
					continue;
				BaseMagazineComponent belt = muzzle.GetMagazine();
				int full = Math.Min(rounds, belt.GetMaxAmmoCount());
				if (muzzle.GetAmmoCount() >= full)
					continue;
				low = true;
				if (refill)
					belt.SetAmmoCount(full - muzzle.GetAmmoCount() + belt.GetAmmoCount());
			}
		}
		return low;
	}
}
