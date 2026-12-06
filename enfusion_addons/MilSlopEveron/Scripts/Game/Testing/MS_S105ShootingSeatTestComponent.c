[ComponentEditorProps(category: "GameScripted/Mil Slop/Testing", description: "Checks S105 automatic drive-by entry, transfers, U, exit/re-entry and body/camera placement; runs on the host, then the connected player")]
class MS_S105ShootingSeatTestComponentClass : ScriptComponentClass {}

class MS_S105ShootingSeatTestComponent : ScriptComponent
{
	[Attribute("1", desc: "Run the seat checks automatically; disable for manual testing"), RplProp()]
	protected bool m_bEnabled;
	protected ChimeraCharacter m_Player;
	protected SCR_CompartmentAccessComponent m_Access;
	protected SCR_InteractionHandlerComponent m_Interaction;
	protected SHS_ShootingSeatManagerComponent m_Seat;
	protected ref array<BaseCompartmentSlot> m_Slots = {};
	protected ref array<string> m_Names = {"Passenger_l02", "Passenger_r01", "Passenger_r02"};
	protected int m_iStage;
	protected int m_iPassenger;
	protected float m_fTime;
	protected float m_fLastTick;
	protected float m_fNextPlacementCheck;
	protected bool m_bDirectEntry;
	protected BaseWeaponComponent m_TransferWeapon;
	protected BaseCompartmentSlot m_SourceCompartment;
	protected int m_iTransfer;
	protected ref array<int> m_Transfers = {0, 1, 0, 2, 1, 2};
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
		if (!m_bEnabled) return;
		BaseCompartmentManagerComponent.Cast(owner.FindComponent(BaseCompartmentManagerComponent)).GetCompartments(m_Slots);
		m_fLastTick = GetGame().GetWorld().GetWorldTime();
		GetGame().GetCallqueue().CallLater(Tick, 0, true);
	}

	protected BaseCompartmentSlot Seat(string name)
	{
		foreach (BaseCompartmentSlot slot : m_Slots)
			if (slot.GetCompartmentName() == name) return slot;
		return null;
	}

	protected void Finish()
	{
		GetGame().GetInputManager().SetActionValue("JumpOut", 0);
		GetGame().GetInputManager().SetActionValue("PerformAction", 0);
		GetGame().GetCallqueue().Remove(Tick);
	}

	protected bool Check(bool condition, string name)
	{
		if (condition) return true;
		PrintFormat("MS_S105_SHOOTING_TEST FAIL %1 stage=%2 passenger=%3", name, m_iStage, m_iPassenger, level: LogLevel.ERROR);
		if (m_Player && m_Access && m_Seat) PrintFormat("MS_S105_TEST_STATE native=%1 shooting=%2 gettingIn=%3 gettingOut=%4 position=%5 car=%6", m_Access.GetCompartment(), m_Seat.m_ActiveSeat, m_Access.IsGettingIn(), m_Access.IsGettingOut(), m_Player.GetOrigin(), GetOwner().GetOrigin());
		System.MakeScreenshot("$logs:MS_S105_failure");
		Finish();
		return false;
	}

	protected bool Enter(string name, int nextStage)
	{
		BaseCompartmentSlot slot = Seat(name);
		if (!Check(slot != null, "seat_exists_" + name)) return false;
		m_TransferWeapon = null;
		m_bDirectEntry = CargoCompartmentSlot.Cast(slot) != null;
		m_SourceCompartment = m_Access.GetCompartment();
		if (m_bDirectEntry)
		{
			SCR_GetInUserAction action = SCR_GetInUserAction.Cast(slot.GetGetInAction());
			if (m_Seat.m_ActiveSeat || m_Access.IsInCompartment())
			{
				action = SCR_GetInUserAction.Cast(slot.GetSwitchSeatAction());
				if (m_Seat.m_ActiveSeat) m_TransferWeapon = m_Player.GetWeaponManager().GetCurrentWeapon();
			}
			action.SetCompartmentDoorInfoIndex(slot.PickDoorIndexForPoint(m_Player.GetOrigin()));
			if (!Check(action.CanBePerformedScript(m_Player), "boarding_prompt_available_" + name)) return false;
			action.PerformAction(slot.GetOwner(), m_Player);
			if (!Check(m_Seat.SHS_IsTransitioning() || m_Seat.m_ActiveSeat != null, "entry_" + name)) return false;
		}
		else if (m_Seat.m_ActiveSeat)
			GetGame().GetInputManager().SetActionValue("PerformAction", 1);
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

	protected bool DriverPromptInView()
	{
		BaseActionsManagerComponent actions = BaseActionsManagerComponent.Cast(GetOwner().FindComponent(BaseActionsManagerComponent));
		if (!actions) return false;
		UserActionContext driver = actions.GetContext("driver");
		if (!driver) return false;
		vector direction = vector.Direction(m_Player.EyePosition(), driver.GetOrigin());
		vector parent[4];
		m_Player.GetAnimationComponent().PhysicsGetParentTransform(parent);
		m_Player.GetCharacterController().GetInputContext().SetAimingAngles(direction.InvMultiply3(parent).VectorToAngles() * Math.DEG2RAD);

		BaseUserAction action = Seat("PilotCompartment").GetSwitchSeatAction();
		return action && m_Interaction.GetSelectedAction() == action && action.CanBePerformed(m_Player);
	}

	protected bool CheckPassenger()
	{
		BaseCompartmentSlot slot = Seat(m_Names[m_iPassenger]);
		if (!CheckPlacement()) return false;
		if (!Check(m_Seat.m_ActiveSeat && m_Seat.m_ActiveSeat == slot.SHS_GetEntitySlotInfoSeat() && !m_Seat.SHS_IsTransitioning(), "automatic_shooting")) return false;
		vector seat[4];
		m_Seat.m_ActiveSeat.GetWorldTransform(seat);
		if (!Check(m_Player.GetParent() == GetOwner() && vector.Distance(m_Player.GetOrigin(), seat[3]) < 0.1, "seat_attachment")) return false;
		vector muzzle[4];
		if (!Check(m_Player.GetWeaponManager().GetCurrentWeapon() && m_Player.GetWeaponManager().GetCurrentMuzzleTransform(muzzle), "weapon_drawn")) return false;
		if (!Check(!slot.GetSwitchSeatAction().CanBeShownScript(m_Player), "current_seat_prompt_hidden")) return false;
		foreach (BaseCompartmentSlot other : m_Slots)
		{
			SHS_EntitySlotInfoSeat paired = other.SHS_GetEntitySlotInfoSeat();
			if (other != slot && paired && !Check(paired.m_SHS_ClaimedOccupant != m_Player, "previous_claim_released")) return false;
		}
		SHS_ShootingSeatAction action = m_Seat.m_ActiveSeat.m_ShootingSeatAction;
		return Check(!action || !action.CanBeShownScript(m_Player), "duplicate_shooting_prompt_hidden");
	}

	override void OnDelete(IEntity owner)
	{
		GetGame().GetCallqueue().Remove(Tick);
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
			m_Seat = SHS_ShootingSeatManagerComponent.Cast(m_Player.FindComponent(SHS_ShootingSeatManagerComponent));
			m_Interaction = SCR_InteractionHandlerComponent.Cast(controller.FindComponent(SCR_InteractionHandlerComponent));
			if (!Check(m_Access && m_Seat && m_Interaction, "player_components")) return;
			m_Player.GetCharacterController().GetCameraHandlerComponent().SetThirdPerson(!Replication.IsServer());
			if (!CheckPlacement()) return;
			Enter("PilotCompartment", 1);
			return;
		}
		if (!Check(!m_Player.GetCharacterController().IsDead(), "alive")) return;
		// Check throughout each settled seat/exit, so a later checkpoint cannot hide a sunken pose.
		if (m_fTime >= 1 && now >= m_fNextPlacementCheck && !m_Access.IsGettingIn() && !m_Access.IsGettingOut() && !m_Seat.SHS_IsTransitioning())
		{
			m_fNextPlacementCheck = now + 250;
			if (!CheckPlacement(false)) return;
		}
		if (m_bDirectEntry && !Check((!m_Access.IsInCompartment() || m_Access.GetCompartment() == m_SourceCompartment) && !m_Access.IsGettingIn(), "direct_entry_without_passenger_hop")) return;
		if (m_TransferWeapon && !Check(m_Player.GetParent() == owner && m_Player.GetWeaponManager().GetCurrentWeapon() == m_TransferWeapon, "transfer_keeps_attachment_and_weapon")) return;
		if (m_iStage == 4 || m_iStage == 10 || m_iStage == 12)
		{
			GetGame().GetInputManager().SetActionValue("JumpOut", m_Seat.m_ActiveSeat && !m_Seat.SHS_IsTransitioning() && m_fTime < 1);
			if (m_fTime < 8 || m_Seat.SHS_IsTransitioning() || m_Access.IsGettingIn() || m_Access.IsGettingOut() || m_Player.GetCharacterController().IsChangingItem()) return;
			if (!CheckPlacement() || !Check(!m_Seat.m_ActiveSeat && !m_Access.IsInCompartment(), "exit_stays_out")) return;
		}
		if (m_iStage == 1 && m_fTime >= 8)
		{
			if (!CheckPlacement() || !Check(!m_Seat.m_ActiveSeat && m_Access.GetCompartment() == Seat("PilotCompartment"), "driver_stays_driver")) return;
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
			SCR_PlayerController.Cast(GetGame().GetPlayerController()).CBM_TestGunnerSeatKey();
			m_iStage = 3;
			m_fTime = 0;
		}
		else if (m_iStage == 3 && m_fTime >= 1)
		{
			if (!CheckPassenger()) return;
			m_bDirectEntry = false;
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
			PrintFormat("MS_S105_SHOOTING_TEST PASS seat=%1 entry_u_exit_reentry", m_Names[m_iPassenger]);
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
			GetGame().GetInputManager().SetActionValue("PerformAction", m_Seat.m_ActiveSeat && m_fTime < 2);
			if (m_fTime < 8) return;
			if (!CheckPlacement() || !Check(!m_Seat.m_ActiveSeat && m_Access.GetCompartment() == Seat("PilotCompartment"), "return_to_driver")) return;
			PrintFormat("MS_S105_SHOOTING_TEST PASS driver_from=%1", m_Names[m_iPassenger]);
			m_iPassenger++;
			if (m_iPassenger < m_Names.Count()) Enter(m_Names[m_iPassenger], 7);
			else
			{
				if (!Check(m_Access.GetOutVehicle(EGetOutType.TELEPORT, -1, ECloseDoorAfterActions.RETURN_TO_PREVIOUS_STATE, false), "leave_driver")) return;
				m_Player.GetCharacterController().GetCameraHandlerComponent().SetThirdPerson(false);
				m_iPassenger = 0;
				m_iStage = 8;
				m_fTime = 0;
			}
		}
		else if (m_iStage == 7 && m_fTime >= 5)
		{
			bool available = DriverPromptInView();
			if (m_fTime < 8 || (!available && m_fTime < 14)) return;
			if (!Check(available, "driver_prompt_in_view_" + m_Names[m_iPassenger])) return;
			if (!CheckPassenger()) return;
			PrintFormat("MS_S105_SHOOTING_TEST PASS driver_to=%1", m_Names[m_iPassenger]);
			Enter("PilotCompartment", 6);
		}
		else if (m_iStage == 9 && m_fTime >= 4)
		{
			if (!CheckPassenger()) return;
			PrintFormat("MS_S105_SHOOTING_TEST PASS directed_transfer=%1 target=%2", m_iTransfer, m_Names[m_iPassenger]);
			m_iTransfer++;
			if (m_iTransfer < m_Transfers.Count())
			{
				m_iPassenger = m_Transfers[m_iTransfer];
				Enter(m_Names[m_iPassenger], 9);
			}
			else
			{
				m_bDirectEntry = false;
				m_TransferWeapon = null;
				GetGame().GetInputManager().SetActionValue("JumpOut", 1);
				m_iStage = 10;
				m_fTime = 0;
			}
		}
		else if (m_iStage == 10)
		{
			m_iPassenger = 1;
			m_SourceCompartment = null;
			m_bDirectEntry = true;
			if (!Check(m_Access.MoveInVehicle(owner, ECompartmentType.CARGO, false, Seat(m_Names[m_iPassenger])), "scripted_placement_requested")) return;
			m_iStage = 11;
			m_fTime = 0;
		}
		else if (m_iStage == 11 && m_fTime >= 8)
		{
			if (!CheckPassenger()) return;
			Print("MS_S105_SHOOTING_TEST PASS scripted_placement");
			m_bDirectEntry = false;
			GetGame().GetInputManager().SetActionValue("JumpOut", 1);
			m_iStage = 12;
			m_fTime = 0;
		}
		else if (m_iStage == 12)
		{
			Finish();
			PrintFormat("MS_S105_SHOOTING_TEST COMPLETE server=%1", Replication.IsServer());
			if (Replication.IsServer())
			{
				m_bHostComplete = true;
				Replication.BumpMe();
			}
		}
	}
}
