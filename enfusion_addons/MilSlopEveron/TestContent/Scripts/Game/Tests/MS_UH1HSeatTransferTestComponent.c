[ComponentEditorProps(category: "GameScripted/Mil Slop/Testing", description: "Exercise the parked UH-1H's interior seat prompts.")]
class MS_UH1HSeatTransferTestComponentClass : ScriptComponentClass {}

enum MS_UH1HTransferPhase
{
	ARRANGE, BOARD, DOOR, SEARCH, ARRIVE
}

class MS_UH1HSeatTransferTestComponent : ScriptComponent
{
	protected static const ref array<string> FROM = {"Gunner_l", "Gunner_r", "Passenger_l02", "Passenger_r02", "Passenger_l03", "Gunner_l", "Passenger_r03", "Gunner_r", "Passenger_l01", "Passenger_r01"};
	protected static const ref array<string> TO = {"Passenger_r01", "Passenger_l01", "Passenger_l01", "Passenger_r01", "Gunner_l", "Passenger_l03", "Gunner_r", "Passenger_r03", "CopilotCompartment", "PilotCompartment"};
	protected ref set<BaseCompartmentSlot> m_CheckedDoors = new set<BaseCompartmentSlot>();
	protected ref MS_S105SeatPromptTest m_Prompt = new MS_S105SeatPromptTest();
	protected ref MS_UH1HDoorKeyTest m_Door;
	protected UserActionContext m_Context;
	protected SCR_InteractionHandlerComponent m_Interaction;
	protected ChimeraCharacter m_Player;
	protected Vehicle m_Helicopter;
	protected BaseCompartmentSlot m_From, m_To;
	protected BaseUserAction m_Action;
	protected MS_UH1HTransferPhase m_Phase;
	protected int m_iCase, m_iFailures, m_iDoorCases;
	protected float m_fStart, m_fSettled;
	protected bool m_bArrangingExit;

	override void OnPostInit(IEntity owner)
	{
		SetEventMask(owner, EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
		if (!GetGame().InPlayMode() || RplSession.Mode() == RplMode.Dedicated) return;
		m_fStart = owner.GetWorld().GetWorldTime();
		GetGame().GetCallqueue().CallLater(Tick, 0, true);
	}

	override void OnDelete(IEntity owner)
	{
		GetGame().GetCallqueue().Remove(Tick);
		if (m_Interaction) m_Prompt.ResetSeatPrompt();
		if (m_Door) GetGame().GetInputManager().SetActionValue("VehicleDoorToggle", 0);
	}

	protected BaseCompartmentSlot Slot(string name)
	{
		foreach (STS_Seat seat : STS_VehicleComponent.Find(m_Helicopter).GetSeats())
		{
			BaseCompartmentSlot slot = seat.GetCompartment();
			if (slot && slot.GetCompartmentName() == name) return slot;
		}
		BaseCompartmentManagerComponent manager = BaseCompartmentManagerComponent.Cast(m_Helicopter.FindComponent(BaseCompartmentManagerComponent));
		return manager.FindCompartmentByName(name);
	}

	protected bool Occupies(BaseCompartmentSlot slot)
	{
		if (slot.GetType() == ECompartmentType.PILOT)
			return !STS_VehicleComponent.GetSeatOf(m_Player) && m_Player.GetCompartmentAccessComponent().GetCompartment() == slot && slot.GetOccupant() == m_Player;
		STS_Seat seat = STS_VehicleComponent.FindSeat(slot);
		if (seat) return seat == STS_VehicleComponent.GetSeatOf(m_Player) && seat.GetSlot().GetAttachedEntity() == m_Player;
		return m_Player.GetCompartmentAccessComponent().GetCompartment() == slot && slot.GetOccupant() == m_Player;
	}

	protected void Advance(MS_UH1HTransferPhase phase, float now)
	{
		m_Phase = phase;
		m_fStart = now;
		m_fSettled = 0;
	}

	protected void Result(bool passed, string reason)
	{
		if (passed) PrintFormat("MS_UH1H_TRANSFER PASS from=%1 to=%2 reason=%3", FROM[m_iCase], TO[m_iCase], reason);
		else
		{
			m_iFailures++;
			PrintFormat("MS_UH1H_TRANSFER FAIL from=%1 to=%2 reason=%3", FROM[m_iCase], TO[m_iCase], reason, level: LogLevel.ERROR);
		}
		m_Prompt.ResetSeatPrompt();
		m_bArrangingExit = false;
		m_iCase++;
		if (m_iCase == FROM.Count())
		{
			PrintFormat("MS_UH1H_TRANSFER COMPLETE cases=%1 failures=%2 doorCases=%3", m_iCase, m_iFailures, m_iDoorCases);
			GetGame().GetCallqueue().Remove(Tick);
			return;
		}
		Advance(MS_UH1HTransferPhase.ARRANGE, GetOwner().GetWorld().GetWorldTime());
	}

	protected void Tick()
	{
		float now = GetOwner().GetWorld().GetWorldTime();
		if (now - m_fStart > 30000 && !m_Prompt.IsPressing())
		{
			if (m_Phase == MS_UH1HTransferPhase.ARRIVE)
			{
				STS_Seat riding = STS_VehicleComponent.GetSeatOf(m_Player);
				BaseCompartmentSlot actual = m_Player.GetCompartmentAccessComponent().GetCompartment();
				if (riding) actual = riding.GetCompartment();
				if (actual) PrintFormat("MS_UH1H_TRANSFER OCCUPANT actual=%1", actual.GetCompartmentName());
			}
			Result(false, "timeout_" + typename.EnumToString(MS_UH1HTransferPhase, m_Phase));
			return;
		}
		if (!m_Player)
		{
			PlayerController controller = GetGame().GetPlayerController();
			if (!controller) return;
			m_Player = ChimeraCharacter.Cast(controller.GetControlledEntity());
			if (!m_Player) return;
			m_Interaction = SCR_InteractionHandlerComponent.Cast(controller.FindComponent(SCR_InteractionHandlerComponent));
			m_Player.GetCharacterController().GetCameraHandlerComponent().SetThirdPerson(false);
			m_Helicopter = Vehicle.Cast(GetOwner().GetWorld().FindEntityByName("MS_UH1H"));
		}
		if (!m_Helicopter || !m_Interaction || m_Player.GetCharacterController().IsChangingItem()) return;

		CompartmentAccessComponent access = m_Player.GetCompartmentAccessComponent();
		if (m_Phase == MS_UH1HTransferPhase.ARRANGE)
		{
			m_From = Slot(FROM[m_iCase]);
			m_To = Slot(TO[m_iCase]);
			if (!m_From || !m_To || !STS_VehicleComponent.FindSeat(m_From)) { Result(false,"missing shooting source or destination compartment"); return; }
			if (access.IsGettingIn() || access.IsGettingOut()) return;
			if (Occupies(m_From)) { Advance(MS_UH1HTransferPhase.BOARD, now); return; }
			if (STS_VehicleComponent.GetSeatOf(m_Player) || access.IsInCompartment())
			{
				m_fSettled = 0;
				if (m_bArrangingExit) return;
				if (STS_VehicleComponent.GetSeatOf(m_Player))
					m_bArrangingExit = SCR_CharacterControllerComponent.Cast(m_Player.GetCharacterController()).STS_GetOff();
				else
				{
					vector transform[4];
					m_Player.GetWorldTransform(transform);
					transform[3] = m_Helicopter.CoordToParent("4 0 0");
					m_bArrangingExit = access.GetOutVehicle_NoDoor(transform, false, false, true);
				}
				return;
			}
			if (m_bArrangingExit)
			{
				if (!m_fSettled) m_fSettled = now;
				if (now - m_fSettled < 1000) return;
			}
			if (access.GetInVehicle(m_From.GetOwner(), m_From, true, -1, ECloseDoorAfterActions.INVALID, false))
				Advance(MS_UH1HTransferPhase.BOARD, now);
			return;
		}
		if (m_Phase == MS_UH1HTransferPhase.BOARD)
		{
			if (!Occupies(m_From) || access.IsGettingIn() || access.IsGettingOut()) { m_fSettled = 0; return; }
			if (!m_fSettled) m_fSettled = now;
			if (now - m_fSettled < 750) return;
			m_Action = m_To.GetSwitchSeatAction();
			if (!m_Action) { Result(false,"missing interior action"); return; }
			PrintFormat("MS_UH1H_TRANSFER SOURCE from=%1 to=%2 sections=%3,%4 shown=%5", FROM[m_iCase], TO[m_iCase], m_From.GetCompartmentSection(), m_To.GetCompartmentSection(), m_Action.CanBeShown(m_Player));
			if (m_From.GetCompartmentSection() != m_To.GetCompartmentSection())
			{
				Result(false,"expected targets in the same cabin section");
				return;
			}
			string contextName = TO[m_iCase];
			contextName.ToLower();
			contextName.Replace("compartment", "");
			BaseActionsManagerComponent manager = BaseActionsManagerComponent.Cast(m_Helicopter.FindComponent(BaseActionsManagerComponent));
			m_Context = manager.GetContext(contextName);
			if (!m_Context) { Result(false,"missing interior context " + contextName); return; }
			if (!m_CheckedDoors.Contains(m_From))
			{
				m_CheckedDoors.Insert(m_From);
				m_Door = new MS_UH1HDoorKeyTest();
				Advance(MS_UH1HTransferPhase.DOOR, now);
			}
			else Advance(MS_UH1HTransferPhase.SEARCH, now);
		}
		if (m_Phase == MS_UH1HTransferPhase.DOOR)
		{
			string reason;
			int result = m_Door.Tick(m_Helicopter, FROM[m_iCase], Occupies(m_From), now, reason);
			if (!result) return;
			GetGame().GetInputManager().SetActionValue("VehicleDoorToggle", 0);
			if (result > 0) PrintFormat("MS_UH1H_DOOR PASS seat=%1 %2", FROM[m_iCase], reason);
			else
			{
				m_iFailures++;
				PrintFormat("MS_UH1H_DOOR FAIL seat=%1 %2", FROM[m_iCase], reason, level: LogLevel.ERROR);
			}
			m_iDoorCases++;
			m_Door = null;
			Advance(MS_UH1HTransferPhase.SEARCH, now);
		}
		if (m_Phase == MS_UH1HTransferPhase.SEARCH)
		{
			if (!m_Prompt.IsPressing() && !Occupies(m_From)) { Result(false,"left source before pressing"); return; }
			if (!m_Prompt.IsPressing() && now - m_fStart >= MS_S105SeatPromptTest.SEARCH_SECONDS * 1000)
			{
				UserActionContext current = m_Interaction.GetCurrentContext();
				string currentName;
				if (current) currentName = current.GetContextName();
				vector camera[4];
				GetOwner().GetWorld().GetCurrentCamera(camera);
				vector point = m_Context.GetOrigin();
				vector direction = vector.Direction(camera[3], point).Normalized();
				PrintFormat("MS_UH1H_TRANSFER SEARCH context=%1 selected=%2 enabled=%3 cameraDot=%4 bodyRange=%5 maxRange=%6 cameraInAngle=%7 bodyInAngle=%8 checkLOS=%9", m_Context.GetContextName(), currentName, m_Action.CanBePerformed(m_Player), vector.Dot(camera[2], direction), vector.Distance(m_Player.GetOrigin(), point), m_Context.GetVisibilityRange(m_Interaction.GetVisibilityRange()), m_Context.IsInVisibilityAngle(camera[3]), m_Context.IsInVisibilityAngle(m_Player.GetOrigin()), m_Context.ShouldCheckLineOfSight());
				CharacterInputContext input = m_Player.GetCharacterController().GetInputContext();
				vector parent[4];
				m_Player.GetAnimationComponent().PhysicsGetParentTransform(parent);
				PrintFormat("MS_UH1H_TRANSFER VIEW wanted=%1 actual=%2 heading=%3 aim=%4 look=%5", direction.InvMultiply3(parent).VectorToAngles(), camera[2].InvMultiply3(parent).VectorToAngles(), input.GetHeadingAngle() * Math.RAD2DEG, input.GetAimingAngles() * Math.RAD2DEG, input.GetLookAtAngles() * Math.RAD2DEG);
				Result(false,"interior prompt not selected");
				return;
			}
			if (!m_Prompt.PressSeatPrompt(m_To, m_Player, m_Interaction, m_Context, m_Action)) return;
			m_Prompt.ResetSeatPrompt();
			Advance(MS_UH1HTransferPhase.ARRIVE, now);
		}
		if (m_Phase == MS_UH1HTransferPhase.ARRIVE)
		{
			if (!Occupies(m_To) || Occupies(m_From) || access.IsGettingIn() || access.IsGettingOut()) { m_fSettled = 0; return; }
			if (!m_fSettled) m_fSettled = now;
			if (now - m_fSettled >= 750) Result(true,"selected interior prompt and occupied target");
		}
	}
}
