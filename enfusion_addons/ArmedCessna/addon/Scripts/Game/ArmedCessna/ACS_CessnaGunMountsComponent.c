[ComponentEditorProps(category: "GameScripted/ArmedCessna", description: "Tracks damage and effects on a wing gun or pod.")]
class ACS_CessnaGunMountComponentClass : ScriptComponentClass {}

class ACS_CessnaGunMountComponent : ScriptComponent
{
	// The damage state of this gun's hit box, which only the server tracks.
	[RplProp(onRplName: "ApplyHitBoxState")]
	protected int m_iHitBoxState;

	// Tracers fired by this gun that have not started to burn yet.
	protected ref array<IEntity> m_aUnlitTracers = {};
	// A rocket pod's rockets on the last frame and on this one, and fired rockets whose flame has not lit yet.
	protected ref array<IEntity> m_aLoadedRockets = {};
	protected ref array<IEntity> m_aTubeRockets = {};
	protected ref array<IEntity> m_aUnlitRockets = {};

	protected ACS_CessnaHitBoxComponent m_HitBox;
	protected ref PointInfo m_RoundSpawn;

	override void OnPostInit(IEntity owner)
	{
		if (SCR_Global.IsEditMode(owner))
			return;
		GetGame().GetCallqueue().CallLater(InitMount);
		SCR_MuzzleEffectComponent muzzleEffect = SCR_MuzzleEffectComponent.Cast(owner.FindComponent(SCR_MuzzleEffectComponent));
		if (muzzleEffect && !System.IsConsoleApp())
			muzzleEffect.GetOnWeaponFired().Insert(OnWeaponFired);
	}

	// A fired rocket drops off the pod's list, and its flame lights a moment later in the plane's color. Its
	// parent is no signal: a client's pod can list a rocket for a frame after it leaves its tube.
	override void EOnFrame(IEntity owner, float timeSlice)
	{
		BaseWeaponComponent weapon = BaseWeaponComponent.Cast(owner.FindComponent(BaseWeaponComponent));
		RocketEjectorMuzzleComponent.Cast(weapon.GetCurrentMuzzle()).GetLoadedEntities(m_aTubeRockets);
		foreach (IEntity rocket : m_aLoadedRockets)
		{
			if (rocket && !m_aTubeRockets.Contains(rocket))
				m_aUnlitRockets.Insert(rocket);
		}
		m_aLoadedRockets.Copy(m_aTubeRockets);

		for (int i = m_aUnlitRockets.Count() - 1; i >= 0; i--)
		{
			IEntity rocket = m_aUnlitRockets[i];
			if (rocket)
			{
				RocketTraceEffectComponent trace = RocketTraceEffectComponent.Cast(rocket.FindComponent(RocketTraceEffectComponent));
				ParticleEffectEntity flame;
				if (trace)
					flame = ParticleEffectEntity.Cast(trace.GetParticleEntity());
				if (!flame)
					continue;
				// A playing effect ignores a new path, so the baked flame replaces it.
				ACS_CessnaGunMountsComponent mounts;
				int color;
				if (GetPlaneColor(mounts, color))
				{
					ParticleEffectEntitySpawnParams params = new ParticleEffectEntitySpawnParams();
					params.FollowParent = rocket;
					params.UseFrameEvent = true;
					params.UseParentAsVelocitySource = false;
					if (mounts.SpawnRocketFlame(color, params))
						flame.Stop();
				}
			}
			m_aUnlitRockets.Remove(i);
		}
	}

	// The slot's muzzle and hit box are ready the frame after spawn.
	protected void InitMount()
	{
		// A rocket pod raises no fired event, so it watches its tubes.
		BaseWeaponComponent weapon = BaseWeaponComponent.Cast(GetOwner().FindComponent(BaseWeaponComponent));
		if (!System.IsConsoleApp() && RocketEjectorMuzzleComponent.Cast(weapon.GetCurrentMuzzle()))
			SetEventMask(GetOwner(), EntityEvent.FRAME);
		if (Replication.IsClient())
			return;

		m_HitBox = ACS_CessnaHitBoxComponent.Find(GetOwner());
		SCR_HitZone zone;
		if (m_HitBox)
			zone = m_HitBox.GetHitZone();
		if (!zone)
		{
			PrintFormat("Armed Cessna gun mounts: %1 has no hit box", GetOwner(), level: LogLevel.ERROR);
			return;
		}
		zone.GetOnDamageStateChanged().Insert(OnHitBoxDamageState);
		OnHitBoxDamageState(zone);
	}

	protected void OnHitBoxDamageState(SCR_HitZone zone)
	{
		m_iHitBoxState = zone.GetDamageState();
		Replication.BumpMe();
		ApplyHitBoxState();
	}

	// Without rounds the hardpoint passes this gun's turns to the other gun. A gun
	// that has not fired yet can fire with an empty chamber, so the belt goes too.
	protected void ApplyHitBoxState()
	{
		if (m_iHitBoxState != EDamageState.DESTROYED)
			return;
		BaseWeaponComponent weapon = BaseWeaponComponent.Cast(GetOwner().FindComponent(BaseWeaponComponent));
		BaseMuzzleComponent muzzle = weapon.GetCurrentMuzzle();
		RocketEjectorMuzzleComponent pod = RocketEjectorMuzzleComponent.Cast(muzzle);
		if (pod)
		{
			// Clients ignore this; the server deletes each tube's rocket.
			for (int tube = 0; tube < pod.GetBarrelsCount(); tube++)
			{
				pod.UnloadBarrel(tube);
			}
			return;
		}
		muzzle.ClearChamber(muzzle.GetCurrentBarrelIndex());
		if (!Replication.IsClient() && muzzle.GetMagazine())
			muzzle.GetMagazine().SetAmmoCount(0);
	}

	int GetHitBoxState()
	{
		return m_iHitBoxState;
	}

	// The line this gun's rounds leave along, at the muzzle's authored spawn angle.
	bool GetRoundLaunch(out vector origin, out vector direction, out float speed)
	{
		BaseWeaponComponent weapon = BaseWeaponComponent.Cast(GetOwner().FindComponent(BaseWeaponComponent));
		speed = weapon.GetInitialProjectileSpeed();
		// A rocket leaves its tube slowly and accelerates, so a constant-speed drop would mislead.
		if (RocketEjectorMuzzleComponent.Cast(weapon.GetCurrentMuzzle()))
			speed = 0;
		if (!m_RoundSpawn)
		{
			BaseContainerList spawns = weapon.GetCurrentMuzzle().GetComponentSource(GetOwner()).GetObjectArray("ProjectileSpawnPositions");
			if (!spawns || spawns.Count() == 0)
			{
				PrintFormat("Armed Cessna gun mounts: %1 has no projectile spawn position", GetOwner(), level: LogLevel.ERROR);
				return false;
			}
			m_RoundSpawn = PointInfo.Cast(BaseContainerTools.CreateInstanceFromContainer(spawns.Get(0)));
			m_RoundSpawn.Init(GetOwner());
		}
		vector transform[4];
		m_RoundSpawn.GetWorldTransform(transform);
		origin = transform[3];
		direction = transform[2];
		return true;
	}

	// Tracer rounds glow in the plane's color on every peer that draws them.
	protected void OnWeaponFired(IEntity effectEntity, BaseMuzzleComponent muzzle, IEntity projectileEntity)
	{
		if (!TracerProjectile.Cast(projectileEntity) || GetTracerMaterial().IsEmpty())
			return;

		m_aUnlitTracers.Insert(projectileEntity);
		SetEventMask(GetOwner(), EntityEvent.POSTFRAME);
	}

	// A tracer resets its mesh when it starts to burn, after the frame event, so
	// its color goes on in the post-frame of the first frame it is visible.
	override void EOnPostFrame(IEntity owner, float timeSlice)
	{
		for (int i = m_aUnlitTracers.Count() - 1; i >= 0; i--)
		{
			IEntity tracer = m_aUnlitTracers[i];
			if (tracer && !tracer.IsDeleted())
			{
				if ((tracer.GetFlags() & EntityFlags.VISIBLE) == 0)
					continue;
				PaintTracer(tracer);
			}
			m_aUnlitTracers.Remove(i);
		}
		if (m_aUnlitTracers.IsEmpty())
			ClearEventMask(owner, EntityEvent.POSTFRAME);
	}

	protected void PaintTracer(IEntity tracer)
	{
		ResourceName material = GetTracerMaterial();
		VObject mesh = tracer.GetVObject();
		if (material.IsEmpty() || !mesh)
			return;

		string materials[16];
		int count = mesh.GetMaterials(materials);
		string remap;
		for (int i = 0; i < count; i++)
		{
			remap += string.Format("$remap '%1' '%2';", materials[i], material);
		}
		tracer.SetObject(mesh, remap);
	}

	// The tracer material for the plane's color; empty when the plane has no color.
	protected ResourceName GetTracerMaterial()
	{
		ACS_CessnaGunMountsComponent mounts;
		int color;
		if (!GetPlaneColor(mounts, color))
			return ResourceName.Empty;
		return mounts.GetTracerMaterial(color);
	}

	// The plane's gun mounts and color; false when the plane has no color.
	protected bool GetPlaneColor(out ACS_CessnaGunMountsComponent mounts, out int color)
	{
		IEntity vehicle = GetOwner().GetRootParent();
		ACS_CessnaColorComponent vehicleColor = ACS_CessnaColorComponent.Cast(vehicle.FindComponent(ACS_CessnaColorComponent));
		mounts = ACS_CessnaGunMountsComponent.Cast(vehicle.FindComponent(ACS_CessnaGunMountsComponent));
		if (!vehicleColor || vehicleColor.GetColor() == 0 || !mounts)
			return false;
		color = vehicleColor.GetColor();
		return true;
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(InitMount);
		if (m_HitBox && m_HitBox.GetHitZone())
			m_HitBox.GetHitZone().GetOnDamageStateChanged().Remove(OnHitBoxDamageState);
		SCR_MuzzleEffectComponent muzzleEffect = SCR_MuzzleEffectComponent.Cast(owner.FindComponent(SCR_MuzzleEffectComponent));
		if (muzzleEffect)
			muzzleEffect.GetOnWeaponFired().Remove(OnWeaponFired);
	}
}

[ComponentEditorProps(category: "GameScripted/ArmedCessna", description: "Sets the initial belt size and effect colors for the wing slots.")]
class ACS_CessnaGunMountsComponentClass : ScriptComponentClass {}

class ACS_CessnaGunMountsComponent : ScriptComponent
{
	[Attribute("{C6BD39CDC20F1485}Assets/Weapons/Ammo/Tracers/ACS_CessnaTracerStaticColorSmokes.conf", UIWidgets.ResourceNamePicker, "TastyWax palette of the tracer material baked in every catalog color, used when the airplane has a color. Run its static color smoke generation after editing the material.", "conf")]
	protected ResourceName m_rColorTracers;

	[Attribute("{D9223AB862919AE3}Particles/Weapons/ACS_RocketFlameStaticColorSmokes.conf", UIWidgets.ResourceNamePicker, "TastyWax palette of the rocket flame baked in every tracer palette color, used when the airplane has a color. Run its static color smoke generation after editing ACS_RocketFlame.ptc.", "conf")]
	protected ResourceName m_rColorFlames;

	[Attribute("250", UIWidgets.Slider, "Rounds in each gun's belt when the airplane spawns.", "1 2000 1")]
	protected int m_iRoundsPerGun;

	protected ref TW_StaticColorSmokeManifest m_ColorTracers;
	protected ref TW_StaticColorSmokeManifest m_ColorFlames;

	int GetRoundsPerGun()
	{
		return m_iRoundsPerGun;
	}

	// The baked tracer material nearest a packed sRGB color.
	ResourceName GetTracerMaterial(int packedColor)
	{
		string reason;
		if (!m_ColorTracers)
			m_ColorTracers = TW_StaticColorSmokeManifest.Load(m_rColorTracers, reason);
		vector rgb = GetGlowColor(packedColor);
		ResourceName material;
		if (m_ColorTracers)
			material = m_ColorTracers.GetClosestOutput(rgb[0], rgb[1], rgb[2]);
		if (material.IsEmpty())
			PrintFormat("ACS_CESSNA_TRACER event=color_unavailable reason=palette_missing palette=%1", m_rColorTracers, level: LogLevel.ERROR);
		return material;
	}

	// Spawns the baked rocket flame nearest a packed sRGB color.
	ParticleEffectEntity SpawnRocketFlame(int packedColor, ParticleEffectEntitySpawnParams params)
	{
		string reason;
		if (!m_ColorFlames)
			m_ColorFlames = TW_StaticColorSmokeManifest.Load(m_rColorFlames, reason);
		vector rgb = GetGlowColor(packedColor);
		ParticleEffectEntity flame;
		if (m_ColorFlames)
			flame = m_ColorFlames.SpawnClosestOutput(rgb[0], rgb[1], rgb[2], params);
		if (!flame)
			PrintFormat("ACS_CESSNA_TRACER event=color_unavailable reason=palette_missing palette=%1", m_rColorFlames, level: LogLevel.ERROR);
		return flame;
	}

	// A color darker than half value glows at half value in its own hue and saturation.
	protected vector GetGlowColor(int packedColor)
	{
		int red = (packedColor >> 16) & 0xFF;
		int green = (packedColor >> 8) & 0xFF;
		int blue = packedColor & 0xFF;
		vector rgb = Vector(red, green, blue);
		float brightest = Math.Max(rgb[0], Math.Max(rgb[1], rgb[2]));
		if (brightest == 0)
			rgb = "128 128 128";
		else if (brightest < 128)
			rgb = rgb * (128 / brightest);
		return Vector(Math.Round(rgb[0]), Math.Round(rgb[1]), Math.Round(rgb[2]));
	}

	override void OnPostInit(IEntity owner)
	{
		if (!SCR_Global.IsEditMode(owner) && !Replication.IsClient())
			SetEventMask(owner, EntityEvent.FRAME);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		SlotManagerComponent manager = SlotManagerComponent.Cast(owner.FindComponent(SlotManagerComponent));
		if (!manager)
			return;
		EntitySlotInfo hardpointSlot = manager.GetSlotByName("ACS_WingGuns");
		if (!hardpointSlot || !hardpointSlot.GetAttachedEntity())
			return;
		IEntity hardpoint = hardpointSlot.GetAttachedEntity();
		ClearEventMask(owner, EntityEvent.FRAME);

		array<Managed> slots = {};
		hardpoint.FindComponents(WeaponSlotComponent, slots);
		foreach (Managed component : slots)
		{
			WeaponSlotComponent slot = WeaponSlotComponent.Cast(component);
			IEntity gun = slot.GetWeaponEntity();
			if (gun)
				LoadBelt(gun);
			else
				PrintFormat("Armed Cessna gun mounts: empty slot %1", slot.GetWeaponSlotIndex(), level: LogLevel.ERROR);
		}
	}

	// The belt prefab holds the most rounds the slider allows.
	protected void LoadBelt(IEntity gun)
	{
		BaseWeaponComponent weapon = BaseWeaponComponent.Cast(gun.FindComponent(BaseWeaponComponent));
		// A rocket pod spawns with its own rockets in its tubes.
		BaseMuzzleComponent muzzle = weapon.GetCurrentMuzzle();
		if (RocketEjectorMuzzleComponent.Cast(muzzle))
			return;
		BaseMagazineComponent belt = muzzle.GetMagazine();
		if (!belt)
		{
			PrintFormat("Armed Cessna gun mounts: %1 has no belt", gun, level: LogLevel.ERROR);
			return;
		}
		if (m_iRoundsPerGun > belt.GetMaxAmmoCount())
			PrintFormat("Armed Cessna gun mounts: %1 rounds per gun exceed the belt's %2", m_iRoundsPerGun, belt.GetMaxAmmoCount(), level: LogLevel.ERROR);
		int chambered = muzzle.GetAmmoCount() - belt.GetAmmoCount();
		belt.SetAmmoCount(Math.Min(m_iRoundsPerGun, belt.GetMaxAmmoCount()) - chambered);
	}
}
