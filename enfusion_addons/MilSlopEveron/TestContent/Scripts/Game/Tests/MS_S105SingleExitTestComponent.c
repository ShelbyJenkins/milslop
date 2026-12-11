[ComponentEditorProps(category: "GameScripted/Mil Slop/Testing", description: "Compare one Get Out tap in stock and shooting S105 passenger seats.")]
class MS_S105SingleExitTestComponentClass : ScriptComponentClass {}

enum MS_S105ExitPhase
{
	BOARD,
	SETTLE,
	TAP
}

class MS_S105SingleExitTestComponent : ScriptComponent
{
	protected static const ref array<string> SEATS = {"Passenger_r02", "Passenger_r01", "Passenger_l02"};
	protected ref MS_S105ExitTap m_Tap = new MS_S105ExitTap();
	protected MS_S105ExitPhase m_Phase;
	protected int m_iPassenger;
	protected bool m_bShooting;
	protected bool m_bPhysical;
	protected float m_fPhaseStart;
	protected float m_fSettledSince;
	protected IEntity m_Car;
	protected ChimeraCharacter m_Player;
	protected BaseCompartmentSlot m_Slot;
	protected vector m_vStockExit;
	protected bool m_bExitAnimation;
	protected int m_iDoorsMoved;

	override void OnPostInit(IEntity owner)
	{
		SetEventMask(owner, EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
		if (!GetGame().InPlayMode() || RplSession.Mode() == RplMode.Dedicated) return;
		m_bPhysical = System.IsCLIParam("msS105PhysicalX");
		m_fPhaseStart = GetGame().GetWorld().GetWorldTime();
		GetGame().GetCallqueue().CallLater(Tick, 0, true);
	}

	protected void Stop()
	{
		GetGame().GetCallqueue().Remove(Tick);
		m_Tap.Stop();
	}

	override void OnDelete(IEntity owner)
	{
		Stop();
	}

	protected void Fail(string reason)
	{
		PrintFormat("MS_S105_EXIT_TEST FAIL seat=%1 shooting=%2 reason=%3", SEATS[m_iPassenger], m_bShooting, reason, level: LogLevel.ERROR);
		if (m_bPhysical) SCR_HintManagerComponent.ShowCustomHint(reason, "Single X check failed", 10, true);
		Stop();
	}

	protected bool FindShootingCar(IEntity entity)
	{
		if (!Vehicle.Cast(entity) || !entity.GetPrefabData()) return true;
		if (SCR_ResourceNameUtils.GetPrefabGUID(entity.GetPrefabData().GetPrefabName()) != "F15C1C00BDE5EA70") return true;
		m_Car = entity;
		return false;
	}

	protected void Tick()
	{
		float now = GetGame().GetWorld().GetWorldTime();
		if (m_Phase == MS_S105ExitPhase.BOARD)
		{
			if (now - m_fPhaseStart > 30000)
			{
				Fail("Could not arrange the local player and both S105s");
				return;
			}
			m_Player = ChimeraCharacter.Cast(SCR_PlayerController.GetLocalControlledEntity());
			if (!m_Player || m_Player.GetCharacterController().IsChangingItem()) return;
			if (m_bShooting)
			{
				m_Car = null;
				GetOwner().GetWorld().QueryEntitiesBySphere(GetOwner().GetOrigin(), 20, FindShootingCar);
			}
			else m_Car = GetOwner();
			if (!m_Car) return;
			BaseCompartmentManagerComponent manager = BaseCompartmentManagerComponent.Cast(m_Car.FindComponent(BaseCompartmentManagerComponent));
			m_Slot = manager.FindCompartmentByName(SEATS[m_iPassenger]);
			if (!m_Slot || (STS_VehicleComponent.FindSeat(m_Slot) != null) != m_bShooting)
			{
				Fail("Wrong passenger seat configuration");
				return;
			}
			if (!m_Player.GetCompartmentAccessComponent().GetInVehicle(m_Car, m_Slot, true, -1, ECloseDoorAfterActions.INVALID, false))
			{
				Fail("Could not board passenger seat");
				return;
			}
			m_Phase = MS_S105ExitPhase.SETTLE;
			m_fPhaseStart = now;
			m_fSettledSince = 0;
			return;
		}

		if (m_Player != SCR_PlayerController.GetLocalControlledEntity() || m_Player.GetCharacterController().IsDead())
		{
			Fail("Local rider was lost");
			return;
		}
		CompartmentAccessComponent access = m_Player.GetCompartmentAccessComponent();
		STS_Seat seat = STS_VehicleComponent.GetSeatOf(m_Player);
		int intermediate;
		int open = MS_S105DoorGeometry.Read(m_Car, intermediate);
		if (open < 0)
		{
			Fail("Could not read the S105 door model");
			return;
		}
		if (m_Phase == MS_S105ExitPhase.SETTLE)
		{
			if (now - m_fPhaseStart > 12000)
			{
				Fail("Passenger or closed doors did not settle");
				return;
			}
			bool ready = !seat && access.GetCompartment() == m_Slot && m_Slot.GetOccupant() == m_Player;
			if (m_bShooting) ready = seat && seat.GetCompartment() == m_Slot && seat.GetSlot().GetAttachedEntity() == m_Player && !access.IsInCompartment();
			if (!ready || access.IsGettingIn() || access.IsGettingOut() || open != 0 || intermediate != 0)
			{
				m_fSettledSince = 0;
				return;
			}
			if (m_fSettledSince == 0) m_fSettledSince = now;
			if (now - m_fSettledSince < 1000) return;
			m_bExitAnimation = false;
			m_iDoorsMoved = 0;
			m_fPhaseStart = now;
			m_fSettledSince = 0;
			m_Phase = MS_S105ExitPhase.TAP;
			if (m_bPhysical) SCR_HintManagerComponent.ShowCustomHint("Tap X once in " + SEATS[m_iPassenger] + ".", "Single X check", 30, true);
			m_Tap.Begin(m_bPhysical);
			return;
		}

		bool tapped;
		string error = m_Tap.Tick(tapped);
		if (!error.IsEmpty())
		{
			Fail(error);
			return;
		}
		m_bExitAnimation = m_bExitAnimation || access.IsGettingOut();
		m_iDoorsMoved |= open | intermediate;
		if (!tapped && m_bPhysical && now - m_fPhaseStart < 60000) return;
		if (tapped && m_fSettledSince == 0) m_fSettledSince = now;
		if ((!tapped && now - m_fPhaseStart > 8000) || (tapped && now - m_fSettledSince > 10000))
		{
			Fail(string.Format("One tap did not finish the exit (native=%1 mounted=%2 animation=%3 doorsMoved=%4)", access.IsInCompartment(), seat != null, m_bExitAnimation, m_iDoorsMoved));
			return;
		}
		if (!tapped || !m_bExitAnimation || seat || access.IsInCompartment() || access.IsGettingOut() || access.IsGettingIn() || m_Slot.GetOccupant() || open != 0 || intermediate != 0) return;
		int adjacent = 1 << MS_S105SeatDoorTest.DoorForSeat(m_Slot);
		vector position = m_Car.CoordToLocal(m_Player.GetOrigin());
		if (m_iDoorsMoved != adjacent || Math.AbsFloat(position[0]) < 0.8 || (m_bShooting && vector.Distance(position, m_vStockExit) > 0.5))
		{
			Fail(string.Format("Exit path differed: doorsMoved=%1 position=%2 stock=%3", m_iDoorsMoved, position, m_vStockExit));
			return;
		}
		m_Tap.Stop();
		PrintFormat("MS_S105_EXIT_TEST PASS seat=%1 shooting=%2 physicalX=%3 exit=%4", SEATS[m_iPassenger], m_bShooting, m_bPhysical, position);
		if (!m_bShooting) m_vStockExit = position;
		else m_iPassenger++;
		if (m_iPassenger == SEATS.Count())
		{
			Print("MS_S105_EXIT_TEST COMPLETE");
			if (m_bPhysical) SCR_HintManagerComponent.ShowCustomHint("All three passengers matched their stock exits.", "Single X check passed", 10, true);
			Stop();
			return;
		}
		m_bShooting = !m_bShooting;
		m_fPhaseStart = now;
		m_Phase = MS_S105ExitPhase.BOARD;
	}
}
