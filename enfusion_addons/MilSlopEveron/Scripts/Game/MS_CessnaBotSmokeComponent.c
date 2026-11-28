[ComponentEditorProps(category: "GameScripted/Mil Slop/Everon", description: "A bot pilot turns the Armed Cessna's smoke on when rounds from another armed Cessna pass close by or damage the airplane.")]
class MS_CessnaBotSmokeComponentClass : ScriptComponentClass {}

class MS_CessnaBotSmokeComponent : ScriptComponent
{
	// A round passing this close is fired at the airplane. The base game's AI uses the same distance.
	protected static const float PASSING_ROUND_DISTANCE = 13;
	// Match the base AI's audible distance for unsuppressed gunfire.
	protected static const float GUNSHOT_DISTANCE = 500;

	// Server only: the armed Cessnas, whose bot pilots watch for gunfire.
	protected static ref array<MS_CessnaBotSmokeComponent> s_aAirplanes = {};

	protected ACS_CessnaSmokeComponent m_Smoke;

	override void OnPostInit(IEntity owner)
	{
		if (SCR_Global.IsEditMode() || Replication.IsClient())
			return;
		m_Smoke = ACS_CessnaSmokeComponent.Cast(owner.FindComponent(ACS_CessnaSmokeComponent));
		s_aAirplanes.Insert(this);
		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.Cast(owner.FindComponent(SCR_DamageManagerComponent));
		if (damage)
			damage.GetOnDamage().Insert(OnAirplaneDamage);
	}

	// Predict a close pass within the firing range. Confirm the airplane is still there when the round would arrive.
	// A rocket leaves slowly and accelerates, so its line is tested against the airplane where it is now.
	static void OnRoundFired(IEntity shooter, vector origin, vector direction, float speed)
	{
		foreach (MS_CessnaBotSmokeComponent airplane : s_aAirplanes)
		{
			IEntity target = airplane.GetOwner();
			if (target == shooter || airplane.m_Smoke.IsEmitting()) continue;
			vector offset = target.GetOrigin() - origin;
			float seconds;
			float along = vector.Dot(offset, direction);
			vector closest = direction * along;
			if (speed > 0)
			{
				vector relativeVelocity = direction * speed;
				if (target.GetPhysics()) relativeVelocity -= target.GetPhysics().GetVelocity();
				float speedSq = relativeVelocity.LengthSq();
				if (speedSq == 0) continue;
				seconds = vector.Dot(offset, relativeVelocity) / speedSq;
				along = seconds * speed;
				closest = relativeVelocity * seconds;
			}
			if (along <= 0 || along > GUNSHOT_DISTANCE) continue;
			if (vector.DistanceSq(offset, closest) >= PASSING_ROUND_DISTANCE * PASSING_ROUND_DISTANCE) continue;

			TraceParam trace = new TraceParam();
			trace.Start = origin;
			trace.End = origin + direction * along;
			trace.Exclude = shooter;
			trace.Flags = TraceFlags.WORLD | TraceFlags.ENTS;
			trace.LayerMask = EPhysicsLayerPresets.Projectile;
			if (target.GetWorld().TraceMove(trace, null) < 1 && (!trace.TraceEnt || trace.TraceEnt.GetRootParent() != target)) continue;
			if (speed > 0) GetGame().GetCallqueue().CallLater(airplane.ConfirmPass, Math.Max(1, Math.Round(seconds * 1000)), false, trace.End);
			else airplane.ReleaseForBot();
		}
	}

	protected void ConfirmPass(vector point)
	{
		if (vector.DistanceSq(GetOwner().GetOrigin(), point) < PASSING_ROUND_DISTANCE * PASSING_ROUND_DISTANCE)
			ReleaseForBot();
	}

	// A round can also reach an airplane it was not aimed near, such as one led across its path.
	protected void OnAirplaneDamage(notnull BaseDamageContext context)
	{
		if (context.damageType != EDamageType.KINETIC || !context.instigator)
			return;
		ACS_CessnaSmokeComponent shooter = ACS_CessnaSmokeComponent.FindForPilot(context.instigator.GetInstigatorEntity());
		if (shooter && shooter != m_Smoke)
			ReleaseForBot();
	}

	protected void ReleaseForBot()
	{
		BaseCompartmentSlot seat = MP_VehicleCrew.PilotSeat(GetOwner());
		if (!m_Smoke.IsEmitting() && seat && !MP_VehicleCrew.IsPlayer(seat.GetOccupant()))
			m_Smoke.ToggleSmoke(seat.GetOccupant());
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame()) GetGame().GetCallqueue().Remove(ConfirmPass);
		s_aAirplanes.RemoveItem(this);
		super.OnDelete(owner);
	}
}

// Mount registration and initial loading happen on the server. Take the first reading after the belt is loaded.
modded class ACS_CessnaGunMountsComponent
{
	override protected void LoadBelt(IEntity gun)
	{
		super.LoadBelt(gun);
		ACS_CessnaGunMountComponent.Cast(gun.FindComponent(ACS_CessnaGunMountComponent)).MS_WatchAmmunition();
	}
}

modded class ACS_CessnaGunMountComponent
{
	protected EventHandlerManagerComponent m_MSHardpointEvents;
	protected int m_iMSBeltRounds;

	void MS_WatchAmmunition()
	{
		BaseWeaponComponent weapon = BaseWeaponComponent.Cast(GetOwner().FindComponent(BaseWeaponComponent));
		m_iMSBeltRounds = weapon.GetCurrentMuzzle().GetAmmoCount();
		if (m_MSHardpointEvents) return;
		m_MSHardpointEvents = EventHandlerManagerComponent.Cast(GetOwner().GetParent().FindComponent(EventHandlerManagerComponent));
		if (m_MSHardpointEvents) m_MSHardpointEvents.RegisterScriptHandler("OnAmmoCountChanged", this, MS_OnAmmoChanged);
	}

	protected void MS_OnAmmoChanged(BaseWeaponComponent weapon, BaseMuzzleComponent muzzle, BaseMagazineComponent magazine, int ammo, bool chambered)
	{
		if (!weapon || weapon.GetOwner() != GetOwner() || !muzzle) return;
		int rounds = muzzle.GetAmmoCount();
		bool spent = rounds < m_iMSBeltRounds;
		m_iMSBeltRounds = rounds;
		if (!spent || m_iHitBoxState == EDamageState.DESTROYED) return;
		vector origin, direction;
		float speed;
		if (!GetRoundLaunch(origin, direction, speed)) return;
		MS_CessnaBotSmokeComponent.OnRoundFired(GetOwner().GetRootParent(), origin, direction, speed);
	}

	override void OnDelete(IEntity owner)
	{
		if (m_MSHardpointEvents) m_MSHardpointEvents.RemoveScriptHandler("OnAmmoCountChanged", this, MS_OnAmmoChanged);
		super.OnDelete(owner);
	}
}

modded class MS_StartupContext
{
	override void ValidatePrefab(string owner, Resource prefab)
	{
		super.ValidatePrefab(owner, prefab);
		RequireComponentWith(owner, prefab, MS_CessnaBotSmokeComponent, ACS_CessnaSmokeComponent);
	}
}
