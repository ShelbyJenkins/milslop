[ComponentEditorProps(category: "GameScripted/Mil Slop/Testing", description: "Observes Z taps in manual play. Automatic checks cover seat entry, free-look transfers, the door action, exit/re-entry and rider placement.")]
class MS_S105ShootingSeatTestComponentClass : ScriptComponentClass {}

class MS_S105ShootingSeatTestComponent : ScriptComponent
{
	protected static const int SELECT_SEAT_PROMPT = 15;
	protected static const int CHECK_DOOR_ACTION = 16;
	protected static const int RESTORE_DOORS = 17;
	[Attribute("1", desc: "Run the seat checks automatically; disable for manual testing"), RplProp()]
	protected bool m_bEnabled;
	protected ChimeraCharacter m_Player;
	protected SCR_CompartmentAccessComponent m_Access;
	protected SCR_InteractionHandlerComponent m_Interaction;
	protected SCR_CharacterControllerComponent m_Rider;
	protected STS_VehicleComponent m_Seats;
	protected ref array<BaseCompartmentSlot> m_Slots = {};
	protected ref array<string> m_Names = {"Passenger_l02", "Passenger_r01", "Passenger_r02"};
	protected int m_iStage;
	protected int m_iPassenger;
	protected float m_fTime;
	protected float m_fLastTick;
	protected float m_fNextPlacementCheck;
	protected bool m_bDirectTransfer;
	protected int m_iEntryDoor = -1;
	protected bool m_bSawEntryAnimation;
	protected bool m_bSawOpenEntryDoor;
	protected int m_iRiderDoor;
	protected int m_iInitialDoorPose;
	protected BaseWeaponComponent m_TransferWeapon;
	protected BaseCompartmentSlot m_SourceCompartment;
	protected int m_iTransfer;
	//! Start in the rear right. This visits each directed passenger-to-passenger transfer once.
	protected ref array<int> m_Transfers = {0, 1, 0, 2, 1, 2};
	protected BaseCompartmentSlot m_PromptSource;
	protected BaseCompartmentSlot m_PromptTarget;
	protected UserActionContext m_PromptContext;
	protected UserActionContext m_PromptAim;
	protected int m_iAfterPrompt;
	protected ref set<string> m_ReportedTransfers = new set<string>();
	protected ref set<string> m_FailedCases = new set<string>();
	protected ref MS_S105SeatPromptTest m_SeatPrompt = new MS_S105SeatPromptTest();
	protected ref MS_S105SeatDoorTest m_DoorTest;
	protected ref MS_S105DoorKeyObservation m_KeyboardTest;
	[RplProp()]
	protected bool m_bHostComplete;

	override void OnPostInit(IEntity owner)
	{
		SetEventMask(owner, EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
		if (!GetGame().InPlayMode()) return;
		if (Replication.IsServer()) Print("MS_S105_SHOOTING_TEST READY");
		if (!m_bEnabled && !System.IsCLIParam("msS105SeatValidation"))
		{
			if (RplSession.Mode() != RplMode.Dedicated)
			{
				m_KeyboardTest = new MS_S105DoorKeyObservation();
				GetGame().GetCallqueue().CallLater(ObserveDoorKey, 0, true);
			}
			return;
		}
		BaseCompartmentManagerComponent.Cast(owner.FindComponent(BaseCompartmentManagerComponent)).GetCompartments(m_Slots);
		m_fLastTick = GetGame().GetWorld().GetWorldTime();
		GetGame().GetCallqueue().CallLater(Tick, 0, true);
	}

	protected void ObserveDoorKey()
	{
		m_KeyboardTest.Tick(GetOwner(), ChimeraCharacter.Cast(SCR_PlayerController.GetLocalControlledEntity()));
	}

	protected BaseCompartmentSlot Seat(string name)
	{
		foreach (BaseCompartmentSlot slot : m_Slots)
			if (slot.GetCompartmentName() == name) return slot;
		return null;
	}

	protected void Finish()
	{
		m_SeatPrompt.ResetSeatPrompt();
		GetGame().GetInputManager().SetActionValue("JumpOut", 0);
		GetGame().GetInputManager().SetActionValue("VehicleDoorToggle", 0);
		GetGame().GetCallqueue().Remove(Tick);
	}

	protected bool Check(bool condition, string name)
	{
		if (condition) return true;
		PrintFormat("MS_S105_SHOOTING_TEST FAIL %1 stage=%2 passenger=%3", name, m_iStage, m_iPassenger, level: LogLevel.ERROR);
		if (m_PromptSource && m_PromptTarget) PrintFormat("MS_S105_TEST_PROMPT from=%1 target=%2 selected=%3", m_PromptSource.GetCompartmentName(), m_PromptTarget.GetCompartmentName(), m_Interaction.GetSelectedAction());
		if (m_Player && m_Access && m_Rider) PrintFormat("MS_S105_TEST_STATE native=%1 shooting=%2 gettingIn=%3 gettingOut=%4 position=%5 car=%6", m_Access.GetCompartment(), m_Rider.STS_GetSeat(), m_Access.IsGettingIn(), m_Access.IsGettingOut(), m_Player.GetOrigin(), GetOwner().GetOrigin());
		System.MakeScreenshot("$logs:MS_S105_failure");
		Finish();
		return false;
	}

	protected bool Enter(string name, int nextStage)
	{
		BaseCompartmentSlot slot = Seat(name);
		if (!Check(slot != null, "seat_exists_" + name)) return false;
		m_TransferWeapon = null;
		m_SourceCompartment = m_Access.GetCompartment();
		m_bDirectTransfer = false;
		m_iEntryDoor = -1;
		STS_Seat source = m_Rider.STS_GetSeat();
		if (source)
		{
			m_PromptSource = source.GetCompartment();
			m_PromptTarget = slot;
			m_iAfterPrompt = nextStage;
			if (!Check(m_PromptSource && m_PromptSource != slot, "different_seat_requested")) return false;
			string contextName = name;
			contextName.ToLower();
			if (slot.GetType() == ECompartmentType.PILOT) contextName = "driver";
			BaseActionsManagerComponent manager = BaseActionsManagerComponent.Cast(GetOwner().FindComponent(BaseActionsManagerComponent));
			m_PromptContext = manager.GetContext(contextName);
			m_PromptAim = m_PromptContext;
			// From the front, the rear-right seat prompt is visible around the door side of the backrest.
			if (m_PromptSource.GetCompartmentName() == "Passenger_r01" && name == "Passenger_r02")
				m_PromptAim = manager.GetContext("door_r02");
			if (!Check(m_PromptContext && m_PromptAim && slot.GetSwitchSeatAction(), "interior_switch_prompt_" + name)) return false;
			m_bDirectTransfer = CargoCompartmentSlot.Cast(slot) != null;
			if (m_bDirectTransfer) m_TransferWeapon = m_Player.GetWeaponManager().GetCurrentWeapon();
			m_iStage = SELECT_SEAT_PROMPT;
			m_fTime = 0;
			return true;
		}
		if (CargoCompartmentSlot.Cast(slot))
		{
			SCR_GetInUserAction action = SCR_GetInUserAction.Cast(slot.GetGetInAction());
			if (m_Access.IsInCompartment()) action = SCR_GetInUserAction.Cast(slot.GetSwitchSeatAction());
			int door = slot.PickDoorIndexForPoint(m_Player.GetOrigin());
			m_bDirectTransfer = m_SourceCompartment != null;
			if (!m_bDirectTransfer)
			{
				if (!Check(door >= 0, "exterior_entry_door_" + name)) return false;
				m_iEntryDoor = door;
				m_bSawEntryAnimation = false;
				m_bSawOpenEntryDoor = false;
			}
			action.SetCompartmentDoorInfoIndex(door);
			if (!Check(action.CanBePerformedScript(m_Player), "boarding_prompt_available_" + name)) return false;
			action.PerformAction(slot.GetOwner(), m_Player);
		}
		else if (!Check(m_Access.GetInVehicle(slot.GetOwner(), slot, !m_Access.IsInCompartment(), slot.PickDoorIndexForPoint(m_Player.GetOrigin()), ECloseDoorAfterActions.RETURN_TO_PREVIOUS_STATE, false), "entry_" + name)) return false;
		m_iStage = nextStage;
		m_fTime = 0;
		return true;
	}

	protected bool CheckPlacement(bool report = true)
	{
		string metrics;
		string failure = CBM_ShootingSeatPlacement.Check(m_Player, metrics);
		if (report || failure != "") PrintFormat("MS_S105_PLACEMENT stage=%1 %2", m_iStage, metrics);
		return Check(failure == "", failure);
	}

	protected void RecordPromptArrival(BaseCompartmentSlot arrived)
	{
		if (!m_PromptSource || m_PromptTarget != arrived) return;
		string from = m_PromptSource.GetCompartmentName();
		string to = arrived.GetCompartmentName();
		string pair = from + ">" + to;
		if (!m_ReportedTransfers.Contains(pair))
		{
			m_ReportedTransfers.Insert(pair);
			PrintFormat("MS_S105_SHOOTING_TEST PASS free_look from=%1 to=%2", from, to);
		}
		m_PromptSource = null;
		m_PromptTarget = null;
	}

	protected void ContinueAfterFailedTransfer(string reason)
	{
		string from = m_PromptSource.GetCompartmentName();
		string to = m_PromptTarget.GetCompartmentName();
		PrintFormat("MS_S105_SHOOTING_TEST CASE_FAIL free_look from=%1 to=%2 reason=%3", from, to, reason, level: LogLevel.ERROR);
		m_FailedCases.Insert(from + ">" + to);
		m_ReportedTransfers.Insert(from + ">" + to);
		BaseCompartmentSlot destination = m_PromptTarget;
		m_PromptSource = null;
		m_PromptTarget = null;
		m_SeatPrompt.ResetSeatPrompt();
		// Arrange the next case only after recording this failure and disarming its arrival check.
		if (!Check(m_Rider.STS_GetSeat() && m_Rider.STS_Board(destination), "arrange_after_failed_transfer_" + to)) return;
		m_iStage = m_iAfterPrompt;
		m_fTime = 0;
	}

	protected bool CheckPassenger()
	{
		BaseCompartmentSlot slot = Seat(m_Names[m_iPassenger]);
		if (!CheckPlacement()) return false;
		if (m_iEntryDoor >= 0 && !Check(m_bSawEntryAnimation && m_bSawOpenEntryDoor, "animated_entry_through_door_" + slot.GetCompartmentName())) return false;
		STS_Seat seat = STS_VehicleComponent.FindSeat(slot);
		if (!Check(seat && m_Rider.STS_GetSeat() == seat && !IsChangingSeat(), "automatic_shooting")) return false;
		vector transform[4];
		seat.GetSeatTransform(transform);
		if (!Check(seat.GetSlot().GetAttachedEntity() == m_Player && m_Player.GetRootParent() != GetOwner().GetRootParent() && vector.Distance(m_Player.GetOrigin(), transform[3]) < 0.1, "seat_attachment")) return false;
		vector muzzle[4];
		if (!Check(m_Player.GetWeaponManager().GetCurrentWeapon() && m_Player.GetWeaponManager().GetCurrentMuzzleTransform(muzzle), "weapon_drawn")) return false;
		if (!Check(!slot.GetSwitchSeatAction().CanBeShownScript(m_Player), "current_seat_prompt_hidden")) return false;
		foreach (STS_Seat other : m_Seats.GetSeats())
		{
			if (other != seat && !Check(other.GetRider() != m_Player, "previous_claim_released")) return false;
		}
		if (!Check(!slot.GetGetInAction().CanBeShownScript(m_Player), "duplicate_shooting_prompt_hidden")) return false;
		RecordPromptArrival(slot);
		return true;
	}

	protected bool UsePassengerDoorHandle()
	{
		string contextName = "door_r01_int_handle";
		if ((m_iInitialDoorPose & (1 << m_iRiderDoor)) != 0) contextName = "door_r01_int";
		BaseActionsManagerComponent manager = BaseActionsManagerComponent.Cast(GetOwner().FindComponent(BaseActionsManagerComponent));
		UserActionContext context = manager.GetContext(contextName);
		if (!context) return false;
		array<BaseUserAction> actions = {};
		context.GetActionsList(actions);
		foreach (BaseUserAction action : actions)
		{
			VehicleDoorUserAction door = VehicleDoorUserAction.Cast(action);
			if (!door || door.GetDoorIndex() != m_iRiderDoor || !door.CanBeShown(m_Player) || !door.CanBePerformed(m_Player)) continue;
			door.PerformAction(GetOwner(), m_Player);
			return true;
		}
		return false;
	}

	//! Between a compartment and a seat: the rider is getting off, or the server's record and this machine's attachment disagree.
	protected bool IsChangingSeat()
	{
		return m_Rider.STS_IsLeaving() || m_Seats.FindSeatOf(m_Player) != m_Rider.STS_GetSeat();
	}

	override void OnDelete(IEntity owner)
	{
		GetGame().GetCallqueue().Remove(ObserveDoorKey);
		if (m_Player) Finish();
		else GetGame().GetCallqueue().Remove(Tick);
	}

	protected void Tick()
	{
		IEntity owner = GetOwner();
		float now = GetGame().GetWorld().GetWorldTime();
		float timeSlice = (now - m_fLastTick) * 0.001;
		m_fLastTick = now;
		if (m_iStage == 0 && !Replication.IsServer() && !m_bHostComplete) return;
		m_fTime += timeSlice;
		if (!Check(m_fTime < 45, "timeout")) return;
		if (m_iStage == 0)
		{
			PlayerController controller = GetGame().GetPlayerController();
			if (!controller || m_fTime < 10) return;
			m_Player = ChimeraCharacter.Cast(controller.GetControlledEntity());
			if (!m_Player) return;
			if (m_Player.GetCharacterController().IsChangingItem()) return;
			m_Access = SCR_CompartmentAccessComponent.Cast(m_Player.GetCompartmentAccessComponent());
			m_Rider = SCR_CharacterControllerComponent.Cast(m_Player.GetCharacterController());
			m_Seats = STS_VehicleComponent.Find(owner);
			m_Interaction = SCR_InteractionHandlerComponent.Cast(controller.FindComponent(SCR_InteractionHandlerComponent));
			if (!Check(m_Access && m_Rider && m_Seats && m_Interaction, "player_components")) return;
			m_Player.GetCharacterController().GetCameraHandlerComponent().SetThirdPerson(!Replication.IsServer());
			if (!CheckPlacement()) return;
			Enter("PilotCompartment", 1);
			return;
		}
		if (!Check(!m_Player.GetCharacterController().IsDead(), "alive")) return;
		// Check throughout each settled seat/exit, so a later checkpoint cannot hide a sunken pose.
		if (m_fTime >= 1 && now >= m_fNextPlacementCheck && !m_Access.IsGettingIn() && !m_Access.IsGettingOut() && !IsChangingSeat())
		{
			m_fNextPlacementCheck = now + 250;
			if (!CheckPlacement(false)) return;
		}
		if (m_iEntryDoor >= 0)
		{
			if (m_Access.IsGettingIn()) m_bSawEntryAnimation = true;
			if (Seat(m_Names[m_iPassenger]).GetManager().IsDoorOpen(m_iEntryDoor)) m_bSawOpenEntryDoor = true;
		}
		if (m_bDirectTransfer && !Check((!m_Access.IsInCompartment() || m_Access.GetCompartment() == m_SourceCompartment) && !m_Access.IsGettingIn(), "direct_transfer_without_passenger_hop")) return;
		if (m_TransferWeapon)
		{
			STS_Seat riding = m_Rider.STS_GetSeat();
			if (!Check(riding && riding.GetVehicle() == owner && riding.GetSlot().GetAttachedEntity() == m_Player && m_Player.GetWeaponManager().GetCurrentWeapon() == m_TransferWeapon, "transfer_keeps_attachment_and_weapon")) return;
		}
		if (m_iStage == SELECT_SEAT_PROMPT)
		{
			if (!m_SeatPrompt.PressSeatPrompt(m_PromptTarget, m_Player, m_Interaction, m_PromptContext, m_PromptTarget.GetSwitchSeatAction(), m_PromptAim))
			{
				if (m_fTime >= MS_S105SeatPromptTest.SEARCH_SECONDS && !m_SeatPrompt.IsPressing())
					ContinueAfterFailedTransfer("prompt_not_activated");
				return;
			}
			m_SeatPrompt.ResetSeatPrompt();
			m_iStage = m_iAfterPrompt;
			m_fTime = 0;
			return;
		}
		if (m_PromptTarget && m_Access.GetCompartment() != m_PromptTarget)
		{
			STS_Seat arrived = m_Rider.STS_GetSeat();
			if (!arrived || arrived.GetCompartment() != m_PromptTarget)
			{
				if (m_fTime >= 8) ContinueAfterFailedTransfer("did_not_arrive");
				return;
			}
		}
		if (m_iStage == 4 || m_iStage == 10 || m_iStage == 12)
		{
			GetGame().GetInputManager().SetActionValue("JumpOut", m_Rider.STS_GetSeat() && !IsChangingSeat() && m_fTime < 1);
			if (m_fTime < 8 || IsChangingSeat() || m_Access.IsGettingIn() || m_Access.IsGettingOut() || m_Player.GetCharacterController().IsChangingItem()) return;
			if (!CheckPlacement() || !Check(!m_Rider.STS_GetSeat() && !m_Access.IsInCompartment(), "exit_stays_out")) return;
		}
		if (m_iStage == 1 && m_fTime >= 8)
		{
			if (!CheckPlacement() || !Check(!m_Rider.STS_GetSeat() && m_Access.GetCompartment() == Seat("PilotCompartment"), "driver_stays_driver")) return;
			foreach (string name : m_Names)
			{
				BaseCompartmentSlot slot = Seat(name);
				if (!Check(slot && slot.GetSwitchSeatAction().CanBeShownScript(m_Player), "unused_seat_selectable_" + name)) return;
			}
			Enter(m_Names[m_iPassenger], 7);
		}
		else if (m_iStage == 8 && m_fTime >= 2)
		{
			Enter(m_Names[0], 2);
		}
		else if (m_iStage == 2 && m_fTime >= 8)
		{
			if (!CheckPassenger()) return;
			m_bDirectTransfer = false;
			m_TransferWeapon = null;
			GetGame().GetInputManager().SetActionValue("JumpOut", 1);
			m_iStage = 4;
			m_fTime = 0;
		}
		else if (m_iStage == 4)
		{
			Enter(m_Names[m_iPassenger], 5);
		}
		else if (m_iStage == 5 && m_fTime >= 8)
		{
			if (!CheckPassenger()) return;
			PrintFormat("MS_S105_SHOOTING_TEST PASS seat=%1 entry_exit_reentry", m_Names[m_iPassenger]);
			m_iPassenger++;
			if (m_iPassenger < m_Names.Count()) Enter(m_Names[m_iPassenger], 2);
			else
			{
				m_iPassenger = m_Transfers[0];
				Enter(m_Names[m_iPassenger], 9);
			}
		}
		else if (m_iStage == 6)
		{
			if (m_fTime < 8) return;
			if (!CheckPlacement() || !Check(!m_Rider.STS_GetSeat() && m_Access.GetCompartment() == Seat("PilotCompartment"), "return_to_driver")) return;
			RecordPromptArrival(m_Access.GetCompartment());
			m_iPassenger++;
			if (m_iPassenger < m_Names.Count())
			{
				m_Player.GetCharacterController().GetCameraHandlerComponent().SetThirdPerson(!Replication.IsServer());
				Enter(m_Names[m_iPassenger], 7);
			}
			else
			{
				if (!Check(m_Access.GetOutVehicle(EGetOutType.TELEPORT, -1, ECloseDoorAfterActions.RETURN_TO_PREVIOUS_STATE, false), "leave_driver")) return;
				m_Player.GetCharacterController().GetCameraHandlerComponent().SetThirdPerson(false);
				m_iPassenger = 0;
				m_iStage = 8;
				m_fTime = 0;
			}
		}
		else if (m_iStage == 7 && m_fTime >= 8)
		{
			if (!CheckPassenger()) return;
			PrintFormat("MS_S105_SHOOTING_TEST PASS driver_to=%1", m_Names[m_iPassenger]);
			m_bDirectTransfer = false;
			m_DoorTest = new MS_S105SeatDoorTest();
			m_iStage = CHECK_DOOR_ACTION;
			m_fTime = 0;
		}
		else if (m_iStage == CHECK_DOOR_ACTION || m_iStage == RESTORE_DOORS)
		{
			BaseCompartmentSlot doorSeat = Seat(m_Names[m_iPassenger]);
			if (m_iStage == RESTORE_DOORS)
			{
				if (!Check(m_fTime < 6, "could_not_restore_doors")) return;
				if (m_fTime < 1.5 || !m_DoorTest.RestoreAfterFailure(m_Player, doorSeat)) return;
			}
			else
			{
				bool complete;
				string failure = m_DoorTest.Tick(m_Player, STS_VehicleComponent.FindSeat(doorSeat), complete);
				if (!failure.IsEmpty())
				{
					GetGame().GetInputManager().SetActionValue("VehicleDoorToggle", 0);
					PrintFormat("MS_S105_SHOOTING_TEST CASE_FAIL door_action seat=%1 reason=%2", m_Names[m_iPassenger], failure, level: LogLevel.ERROR);
					m_FailedCases.Insert("door " + m_Names[m_iPassenger]);
					m_iStage = RESTORE_DOORS;
					m_fTime = 0;
					return;
				}
				if (!complete) return;
				PrintFormat("MS_S105_SHOOTING_TEST PASS door_action seat=%1", m_Names[m_iPassenger]);
			}
			m_DoorTest = null;
			m_Player.GetCharacterController().GetCameraHandlerComponent().SetThirdPerson(false);
			Enter("PilotCompartment", 6);
		}
		else if (m_iStage == 9 && m_fTime >= 4)
		{
			if (!CheckPassenger()) return;
			m_iTransfer++;
			if (m_iTransfer < m_Transfers.Count())
			{
				m_iPassenger = m_Transfers[m_iTransfer];
				Enter(m_Names[m_iPassenger], 9);
			}
			else
			{
				m_bDirectTransfer = false;
				m_TransferWeapon = null;
				GetGame().GetInputManager().SetActionValue("JumpOut", 1);
				m_iStage = 10;
				m_fTime = 0;
			}
		}
		else if (m_iStage == 10)
		{
			m_iPassenger = 1;
			// Scripted placement seats the character in the compartment, and they move onto the seat from there.
			if (!Check(m_Access.MoveInVehicle(owner, ECompartmentType.CARGO, false, Seat(m_Names[m_iPassenger])), "scripted_placement_requested")) return;
			m_iStage = 11;
			m_fTime = 0;
		}
		else if (m_iStage == 11 && m_fTime >= 8)
		{
			if (!CheckPassenger()) return;
			Print("MS_S105_SHOOTING_TEST PASS scripted_placement");
			BaseCompartmentSlot passenger = Seat("Passenger_r01");
			array<int> doors = {};
			if (!Check(passenger.GetAvailableDoorIndices(doors) > 0, "passenger_door_exists")) return;
			m_iRiderDoor = doors[0];
			int intermediate;
			m_iInitialDoorPose = MS_S105DoorGeometry.Read(owner, intermediate);
			if (!Check(m_iInitialDoorPose >= 0 && intermediate == 0, "settled_model_before_door_action")) return;
			GetGame().GetInputManager().SetActionValue("VehicleDoorToggle", 1);
			m_iStage = 13;
			m_fTime = 0;
		}
		else if (m_iStage == 13 && m_fTime >= 2)
		{
			GetGame().GetInputManager().SetActionValue("VehicleDoorToggle", 0);
			int intermediate;
			int pose = MS_S105DoorGeometry.Read(owner, intermediate);
			if (!CheckPassenger() || !Check(intermediate == 0 && pose == (m_iInitialDoorPose ^ (1 << m_iRiderDoor)), "seated_door_action")) return;
			if (!Check(UsePassengerDoorHandle(), "interior_door_handle_available")) return;
			m_iStage = 14;
			m_fTime = 0;
		}
		else if (m_iStage == 14 && m_fTime >= 2)
		{
			int intermediate;
			int pose = MS_S105DoorGeometry.Read(owner, intermediate);
			if (!CheckPassenger() || !Check(intermediate == 0 && pose == m_iInitialDoorPose, "seated_door_handle")) return;
			Print("MS_S105_SHOOTING_TEST PASS seated_door_action_and_handle");
			GetGame().GetInputManager().SetActionValue("JumpOut", 1);
			m_iStage = 12;
			m_fTime = 0;
		}
		else if (m_iStage == 12)
		{
			foreach (string from : m_Names)
			{
				foreach (BaseCompartmentSlot target : m_Slots)
				{
					string to = target.GetCompartmentName();
					if (from != to && !Check(m_ReportedTransfers.Contains(from + ">" + to), "missing_free_look_transfer_" + from + "_" + to)) return;
				}
			}
			Finish();
			PrintFormat("MS_S105_SHOOTING_TEST COMPLETE server=%1 failedCases=%2", Replication.IsServer(), m_FailedCases.Count());
			if (Replication.IsServer())
			{
				m_bHostComplete = true;
				Replication.BumpMe();
			}
		}
	}
}
