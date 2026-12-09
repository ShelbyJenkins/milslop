// Starting ammunition of one fitted muzzle, including the round in the chamber.
class MS_RaceMuzzleAmmo
{
	protected int m_iRounds;
	protected ref array<ResourceName> m_aRockets;

	void MS_RaceMuzzleAmmo(BaseMuzzleComponent muzzle)
	{
		RocketEjectorMuzzleComponent pod = RocketEjectorMuzzleComponent.Cast(muzzle);
		if (!pod)
		{
			m_iRounds = muzzle.GetAmmoCount();
			return;
		}

		m_aRockets = {};
		for (int tube = 0; tube < pod.GetBarrelsCount(); tube++)
		{
			ResourceName prefab = ResourceName.Empty;
			IEntity rocket = pod.GetBarrelProjectile(tube);
			if (rocket && rocket.GetPrefabData()) prefab = rocket.GetPrefabData().GetPrefabName();
			m_aRockets.Insert(prefab);
		}
	}

	void Refill(BaseMuzzleComponent muzzle)
	{
		if (!m_aRockets)
		{
			BaseMagazineComponent mag = muzzle.GetMagazine();
			int deficit = m_iRounds - muzzle.GetAmmoCount();
			if (mag && deficit > 0)
				mag.SetAmmoCount(Math.Min(mag.GetMaxAmmoCount(), mag.GetAmmoCount() + deficit));
			return;
		}

		RocketEjectorMuzzleComponent pod = RocketEjectorMuzzleComponent.Cast(muzzle);
		foreach (int tube, ResourceName prefab : m_aRockets)
		{
			if (prefab.IsEmpty() || !pod.CanReloadBarrel(tube)) continue;
			Resource resource = Resource.Load(prefab);
			if (!resource || !resource.IsValid()) continue;
			IEntity rocket = GetGame().SpawnEntityPrefab(resource);
			if (rocket) pod.ReloadBarrel(tube, rocket);
		}
	}
}

// Owned by the server-side racer for the lifetime of this vehicle.
class MS_RaceVehicleAmmo
{
	protected IEntity m_Vehicle;
	protected ref map<BaseMuzzleComponent, ref MS_RaceMuzzleAmmo> m_mAmmo = new map<BaseMuzzleComponent, ref MS_RaceMuzzleAmmo>();

	void MS_RaceVehicleAmmo(IEntity vehicle)
	{
		m_Vehicle = vehicle;
		VisitMounts(vehicle, true);
		// Some hardpoints register their fitted weapons on the first simulation frame.
		GetGame().GetCallqueue().Call(CaptureAfterSpawn, vehicle.GetWorld().GetFrameNumber());
	}

	IEntity GetVehicle() { return m_Vehicle; }

	protected void CaptureAfterSpawn(int spawnFrame)
	{
		if (!m_Vehicle || m_Vehicle.IsDeleted()) return;
		if (m_Vehicle.GetWorld().GetFrameNumber() <= spawnFrame + 1)
		{
			GetGame().GetCallqueue().Call(CaptureAfterSpawn, spawnFrame);
			return;
		}
		VisitMounts(m_Vehicle, true);
	}

	void Rearm()
	{
		if (!m_mAmmo.IsEmpty() && m_Vehicle && !m_Vehicle.IsDeleted()) VisitMounts(m_Vehicle, false);
	}

	protected void VisitMounts(IEntity mount, bool capture)
	{
		if (!capture && mount != m_Vehicle && IsDamaged(mount)) return;
		array<Managed> weapons = {};
		mount.FindComponents(BaseWeaponComponent, weapons);
		foreach (Managed component : weapons)
		{
			BaseWeaponComponent weapon = BaseWeaponComponent.Cast(component);
			WeaponSlotComponent slot = WeaponSlotComponent.Cast(component);
			if (slot)
			{
				IEntity fitted = slot.GetWeaponEntity();
				if (!fitted || (!capture && IsDamaged(fitted))) continue;
				weapon = BaseWeaponComponent.Cast(fitted.FindComponent(BaseWeaponComponent));
			}
			if (weapon) VisitWeapon(weapon, capture);
		}

		array<EntitySlotInfo> slots = {};
		EntitySlotInfo.GetSlotInfos(mount, slots);
		foreach (EntitySlotInfo attachment : slots)
		{
			IEntity child = attachment.GetAttachedEntity();
			if (child && (Turret.Cast(child) || RegisteringComponentSlotInfo.Cast(attachment)))
				VisitMounts(child, capture);
		}
	}

	void VisitWeapon(BaseWeaponComponent weapon, bool capture)
	{
		array<BaseMuzzleComponent> muzzles = {};
		weapon.GetMuzzlesList(muzzles);
		foreach (BaseMuzzleComponent muzzle : muzzles)
		{
			if (!muzzle) continue;
			MS_RaceMuzzleAmmo ammo = m_mAmmo.Get(muzzle);
			if (capture && !ammo && (muzzle.GetMagazine() || RocketEjectorMuzzleComponent.Cast(muzzle)))
				m_mAmmo.Insert(muzzle, new MS_RaceMuzzleAmmo(muzzle));
			else if (!capture && ammo) ammo.Refill(muzzle);
		}
	}

	protected bool IsDamaged(IEntity mount)
	{
		DamageManagerComponent damage = DamageManagerComponent.Cast(mount.FindComponent(DamageManagerComponent));
		HitZone zone;
		if (damage) zone = damage.GetDefaultHitZone();
		return zone && zone.GetDamageState() != EDamageState.UNDAMAGED;
	}
}
