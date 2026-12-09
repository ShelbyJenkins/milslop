// The hardpoint can register its guns after the race has received the plane.
modded class ACS_CessnaGunMountsComponent
{
	MS_RaceVehicleAmmo m_MSRaceAmmo;

	override protected void LoadBelt(IEntity gun)
	{
		super.LoadBelt(gun);
		if (m_MSRaceAmmo)
			m_MSRaceAmmo.VisitWeapon(BaseWeaponComponent.Cast(gun.FindComponent(BaseWeaponComponent)), true);
	}
}

modded class MS_RaceVehicleAmmo
{
	void MS_RaceVehicleAmmo(IEntity vehicle)
	{
		ACS_CessnaGunMountsComponent mounts = ACS_CessnaGunMountsComponent.Cast(vehicle.FindComponent(ACS_CessnaGunMountsComponent));
		if (mounts) mounts.m_MSRaceAmmo = this;
	}

	override protected bool IsDamaged(IEntity mount)
	{
		ACS_CessnaGunMountComponent gun = ACS_CessnaGunMountComponent.Cast(mount.FindComponent(ACS_CessnaGunMountComponent));
		return (gun && gun.GetHitBoxState() != EDamageState.UNDAMAGED) || super.IsDamaged(mount);
	}
}
