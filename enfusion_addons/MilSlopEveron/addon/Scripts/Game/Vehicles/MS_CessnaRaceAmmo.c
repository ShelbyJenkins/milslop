// The hardpoint can register its guns after the race has received the plane.
modded class ACS_CessnaGunMountsComponent
{
	MS_RaceVehicleAmmo m_MSRaceAmmo;

	override protected void LoadBelt(IEntity gun)
	{
		super.LoadBelt(gun);
		if (m_MSRaceAmmo)
			m_MSRaceAmmo.CaptureLoadedGun(gun);
	}
}

modded class MS_RaceVehicleAmmo
{
	void MS_RaceVehicleAmmo(IEntity vehicle)
	{
		ACS_CessnaGunMountsComponent mounts = ACS_CessnaGunMountsComponent.Cast(vehicle.FindComponent(ACS_CessnaGunMountsComponent));
		if (mounts) mounts.m_MSRaceAmmo = this;
	}

	// The race may have captured the full prefab belt before LoadBelt ran.
	void CaptureLoadedGun(IEntity gun)
	{
		BaseMuzzleComponent muzzle = BaseWeaponComponent.Cast(gun.FindComponent(BaseWeaponComponent)).GetCurrentMuzzle();
		if (muzzle && (muzzle.GetMagazine() || RocketEjectorMuzzleComponent.Cast(muzzle)))
			m_mAmmo.Set(muzzle, new MS_RaceMuzzleAmmo(muzzle));
	}

	override protected bool IsDamaged(IEntity mount)
	{
		ACS_CessnaGunMountComponent gun = ACS_CessnaGunMountComponent.Cast(mount.FindComponent(ACS_CessnaGunMountComponent));
		return (gun && gun.GetHitBoxState() != EDamageState.UNDAMAGED) || super.IsDamaged(mount);
	}
}
