[ComponentEditorProps(category: "GameScripted/MotorPool/Automation", description: "An assigned AI pilot fires fixed vehicle weapons in bursts at enemy vehicles in the forward cone, which it checks at most once a second. Uses native weapons and faction hostility; does not aim or steer.")]
class MP_VehicleGunfireComponentClass : ScriptComponentClass {}

class MP_VehicleGunfireComponent : ScriptComponent
{
	[Attribute("1", UIWidgets.CheckBox, "Allow an assigned bot pilot to fire automatically.")]
	protected bool m_bEnabled;
	[Attribute("", UIWidgets.EditBox, "Attachment slot containing the TurretControllerComponent. Empty uses the vehicle's own turret controller.")]
	protected string m_sWeaponSlot;
	[Attribute("", UIWidgets.EditBox, "Required component class on target vehicles. Empty accepts any vehicle. An unknown class disables targeting.")]
	protected string m_sTargetComponent;
	[Attribute("1", UIWidgets.CheckBox, "Only target vehicles with a living pilot. Otherwise an empty vehicle uses its own faction affiliation.")]
	protected bool m_bRequireTargetPilot;
	[Attribute("0", UIWidgets.EditBox, "Minimum speed in m/s of this vehicle before firing. Zero also permits firing while parked.", "0 200 1")]
	protected float m_fMinimumSpeed;
	[Attribute("0", UIWidgets.EditBox, "Minimum speed in m/s of target vehicles.", "0 200 1")]
	protected float m_fMinimumTargetSpeed;
	[Attribute("500", UIWidgets.EditBox, "Maximum target distance in metres.", "50 1000 10")]
	protected float m_fRange;
	[Attribute("15", UIWidgets.EditBox, "Cone half-angle in degrees: 15 means a 30-degree-wide cone. Bullet spread stays unchanged.", "1 45 1")]
	protected float m_fConeHalfAngle;
	[Attribute("0.25", UIWidgets.EditBox, "Seconds to hold the trigger per burst.", "0.1 3 0.05")]
	protected float m_fBurstSeconds;
	[Attribute("3.75", UIWidgets.EditBox, "Minimum seconds between bursts.", "0.1 10 0.05")]
	protected float m_fPauseSeconds;

	protected ChimeraCharacter m_Pilot;
	protected IEntity m_Target;
	protected Faction m_Faction;
	protected TurretControllerComponent m_Turret;
	protected vector m_vScanOrigin;
	protected vector m_vScanForward;
	protected float m_fScanConeCosine;
	protected float m_fTargetDistance;
	protected float m_fNextScan;
	protected float m_fBurstUntil;
	protected float m_fNextBurst;
	protected bool m_bFiring;
	protected bool m_bPollPilot;
	protected typename m_TargetComponentType;

	void SetBotPilot(IEntity pilot)
	{
		if (SCR_Global.IsEditMode() || Replication.IsClient())
			return;

		GetGame().GetCallqueue().Remove(UpdateGunfire);
		ClearEventMask(GetOwner(), EntityEvent.FRAME);
		if (m_bFiring)
			SetFiring(false);
		if (m_Pilot)
			WatchPilot(false);
		m_Pilot = ChimeraCharacter.Cast(pilot);
		m_Target = null;
		if (!m_Pilot || !m_bEnabled || !CanControlTrigger())
		{
			m_Pilot = null;
			return;
		}
		m_TargetComponentType = m_sTargetComponent.ToType();
		if (!m_sTargetComponent.IsEmpty() && (!m_TargetComponentType || !m_TargetComponentType.IsInherited(GenericComponent)))
		{
			PrintFormat("MotorPool gunfire: invalid target component %1", m_sTargetComponent, level: LogLevel.ERROR);
			m_Pilot = null;
			return;
		}

		WatchPilot(true);
		m_fNextBurst = 0;
		m_fNextScan = 0;
		GetGame().GetCallqueue().CallLater(UpdateGunfire, Math.RandomInt(1, 1001));
	}

	protected bool CanControlTrigger()
	{
		return MP_VehicleCrew.IsConscious(m_Pilot) && !MP_VehicleCrew.IsPlayer(m_Pilot) && MP_VehicleCrew.IsPilotSeated(GetOwner(), m_Pilot);
	}

	protected void WatchPilot(bool enable)
	{
		SCR_CharacterControllerComponent controller = SCR_CharacterControllerComponent.Cast(m_Pilot.GetCharacterController());
		SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(m_Pilot.GetCompartmentAccessComponent());
		if (enable)
		{
			m_bPollPilot = !access || !controller;
			if (access) access.GetOnCompartmentLeft().Insert(OnPilotLeft);
			if (!controller) return;
			controller.m_OnLifeStateChanged.Insert(OnPilotLifeState);
			controller.m_OnControlledByPlayer.Insert(OnPilotControl);
		}
		else
		{
			if (access) access.GetOnCompartmentLeft().Remove(OnPilotLeft);
			if (!controller) return;
			controller.m_OnLifeStateChanged.Remove(OnPilotLifeState);
			controller.m_OnControlledByPlayer.Remove(OnPilotControl);
		}
	}

	protected void OnPilotLeft(IEntity vehicle, BaseCompartmentManagerComponent manager, int managerId, int slotId, bool move)
	{
		if (vehicle == GetOwner()) SetBotPilot(null);
	}

	protected void OnPilotLifeState(ECharacterLifeState previous, ECharacterLifeState current, bool isJIP)
	{
		if (current != ECharacterLifeState.ALIVE) SetBotPilot(null);
	}

	protected void OnPilotControl(IEntity character, bool controlled)
	{
		if (controlled && character == m_Pilot) SetBotPilot(null);
	}

	protected ChimeraCharacter PilotOf(IEntity vehicle)
	{
		BaseCompartmentSlot seat = MP_VehicleCrew.PilotSeat(vehicle);
		if (!seat)
			return null;
		ChimeraCharacter pilot = ChimeraCharacter.Cast(seat.GetOccupant());
		if (!MP_VehicleCrew.IsAlive(pilot))
			return null;
		return pilot;
	}

	protected Faction FactionOf(IEntity entity)
	{
		if (!entity) return null;
		FactionAffiliationComponent affiliation = FactionAffiliationComponent.Cast(entity.FindComponent(FactionAffiliationComponent));
		if (affiliation)
			return affiliation.GetAffiliatedFaction();
		return null;
	}

	// Extend this predicate for a mod's target policy without changing burst control.
	protected bool IsEligibleTarget(IEntity entity)
	{
		if (!Vehicle.Cast(entity) || entity.GetRootParent() == GetOwner().GetRootParent() || !MP_VehicleCrew.IsAlive(entity)) return false;
		if (m_TargetComponentType && !entity.FindComponent(m_TargetComponentType)) return false;
		if (!entity.GetPhysics() || entity.GetPhysics().GetVelocity().Length() < m_fMinimumTargetSpeed) return false;
		ChimeraCharacter pilot = PilotOf(entity);
		if (m_bRequireTargetPilot && !pilot) return false;
		Faction faction;
		if (pilot) faction = FactionOf(pilot);
		else faction = FactionOf(entity);
		return m_Faction && faction && m_Faction.IsFactionEnemy(faction);
	}

	protected bool ConsiderTarget(IEntity entity)
	{
		if (!Vehicle.Cast(entity))
			return true;
		vector offset = entity.GetOrigin() - m_vScanOrigin;
		float distance = offset.Length();
		if (distance < 1 || distance > m_fTargetDistance)
			return true;
		if (vector.Dot(m_vScanForward, offset / distance) < m_fScanConeCosine)
			return true;
		if (!IsEligibleTarget(entity))
			return true;
		m_Target = entity;
		m_fTargetDistance = distance;
		return true;
	}

	protected void FindTarget(IEntity owner)
	{
		m_Faction = FactionOf(m_Pilot);
		if (!m_Faction)
			return;
		m_vScanOrigin = owner.GetOrigin();
		m_vScanForward = owner.VectorToParent(vector.Forward);
		m_fScanConeCosine = Math.Cos(m_fConeHalfAngle * Math.DEG2RAD);
		m_fTargetDistance = m_fRange;
		owner.GetWorld().QueryEntitiesBySphere(m_vScanOrigin, m_fRange, ConsiderTarget, null, EQueryEntitiesFlags.DYNAMIC);
	}

	protected void SetFiring(bool firing)
	{
		if (firing && !m_bFiring && m_Target)
			PrintFormat("MP_VEHICLE_GUNFIRE event=burst vehicle=%1 target=%2 range=%3", GetOwner().GetID(), m_Target.GetID(), m_fTargetDistance, level: LogLevel.DEBUG);
		m_bFiring = firing;
		if (m_Turret)
			m_Turret.SetFireWeaponWanted(firing);
	}

	protected bool HasAmmo()
	{
		BaseWeaponManagerComponent weapons = m_Turret.GetWeaponManager();
		if (!weapons) return false;
		array<WeaponSlotComponent> slots = {};
		weapons.GetWeaponsSlots(slots);
		foreach (WeaponSlotComponent slot : slots)
		{
			BaseMuzzleComponent muzzle = slot.GetCurrentMuzzle();
			if (muzzle && muzzle.GetAmmoCount() > 0) return true;
		}
		return false;
	}

	protected void EndBurst(float now)
	{
		SetFiring(false);
		ClearEventMask(GetOwner(), EntityEvent.FRAME);
		m_fNextBurst = now + m_fPauseSeconds;
	}

	protected void UpdateGunfire()
	{
		IEntity owner = GetOwner();
		if (!m_Pilot || m_Pilot.IsDeleted() || (m_bPollPilot && !CanControlTrigger()))
		{
			SetBotPilot(null);
			return;
		}
		float now = owner.GetWorld().GetWorldTime() / 1000.0;
		if (!MP_VehicleCrew.IsAlive(owner) || !owner.GetPhysics() || owner.GetPhysics().GetVelocity().Length() < m_fMinimumSpeed)
		{
			m_Target = null;
			if (m_bFiring) EndBurst(now);
			GetGame().GetCallqueue().CallLater(UpdateGunfire, 1000);
			return;
		}
		if (!m_Turret)
		{
			IEntity mount = owner;
			if (!m_sWeaponSlot.IsEmpty())
			{
				SlotManagerComponent slots = SlotManagerComponent.Cast(owner.FindComponent(SlotManagerComponent));
				EntitySlotInfo hardpoint;
				if (slots) hardpoint = slots.GetSlotByName(m_sWeaponSlot);
				if (!hardpoint)
				{
					PrintFormat("MotorPool gunfire: %1 has no weapon slot %2", owner, m_sWeaponSlot, level: LogLevel.ERROR);
					SetBotPilot(null);
					return;
				}
				mount = hardpoint.GetAttachedEntity();
				if (!mount)
				{
					GetGame().GetCallqueue().CallLater(UpdateGunfire, 1000);
					return;
				}
			}
			m_Turret = TurretControllerComponent.Cast(mount.FindComponent(TurretControllerComponent));
			if (!m_Turret)
			{
				PrintFormat("MotorPool gunfire: %1 has no turret controller", mount, level: LogLevel.ERROR);
				SetBotPilot(null);
				return;
			}
		}
		if (now >= m_fNextScan)
		{
			m_fNextScan = now + 1;
			m_Target = null;
			if (m_bFiring || m_fNextBurst < m_fNextScan)
				FindTarget(owner);
		}
		if (m_bFiring)
		{
			if (m_Target && now < m_fBurstUntil)
			{
				m_Turret.SetFireWeaponWanted(true);
				return;
			}
			EndBurst(now);
		}
		if (m_Target && now >= m_fNextBurst)
		{
			if (!m_bPollPilot && !CanControlTrigger())
			{
				SetBotPilot(null);
				return;
			}
			if (HasAmmo())
			{
				m_fBurstUntil = now + m_fBurstSeconds;
				SetFiring(true);
				SetEventMask(owner, EntityEvent.FRAME);
				return;
			}
			m_Target = null;
		}
		float next = m_fNextScan;
		if (m_Target) next = Math.Min(next, m_fNextBurst);
		GetGame().GetCallqueue().CallLater(UpdateGunfire, Math.Max(1, Math.Ceil((next - now) * 1000)));
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		UpdateGunfire();
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame()) SetBotPilot(null);
		super.OnDelete(owner);
	}
}
