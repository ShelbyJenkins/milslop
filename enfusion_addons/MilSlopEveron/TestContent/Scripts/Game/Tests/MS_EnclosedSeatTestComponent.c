[ComponentEditorProps(category: "GameScripted/Mil Slop/Testing", description: "Exercises passenger controls on parked enclosed light vehicles.")]
class MS_EnclosedSeatTestComponentClass : ScriptComponentClass {}

enum MS_EnclosedPhase { VEHICLE, ARRANGE, BOARD, RETURN_SOURCE, SETTLE, DOOR, EXIT, AIM, ARRIVE, RELEASE, FINISH }

class MS_EnclosedSeatTestComponent : ScriptComponent
{
	protected ref array<string> m_Cars = {"MS_M151A2_Transport", "MS_UAZ469_Covered", "MS_M998_Covered", "MS_M998_CoveredLong", "MS_M1025_Hardtop"};
	protected ref array<BaseCompartmentSlot> m_Sources = {}, m_Slots = {};
	protected ref array<UserActionContext> m_Contexts = {};
	protected ref MS_S105SeatPromptTest m_Prompt = new MS_S105SeatPromptTest();
	protected ref MS_EnclosedDoorKeyTest m_Door;
	protected ref MS_EnclosedSingleExitTest m_Exit;
	protected ChimeraCharacter m_Player;
	protected SCR_CharacterControllerComponent m_Controller;
	protected CompartmentAccessComponent m_Access;
	protected SCR_InteractionHandlerComponent m_Interaction;
	protected Vehicle m_Car, m_Stock;
	protected BaseCompartmentSlot m_From, m_To;
	protected MS_EnclosedPhase m_Phase;
	protected float m_fStart, m_fSettled;
	protected bool m_bExitRequested, m_bSawGetIn, m_bReentry, m_bInitialChecks, m_bSourceSwitch;
	protected bool m_bTransfersOnly;
	protected int m_iCar, m_iSource, m_iTarget, m_iVehicles, m_iSeats, m_iChecks, m_iFailures;
	[RplProp()]
	protected int m_iAuthorityProgress;
	[RplProp()]
	protected ref array<RplId> m_TestCarIds = {};
	[RplProp()]
	protected ref array<RplId> m_StockCarIds = {};
	protected float m_fWaitForCars;
	protected ref MS_SeatWindowMeleeTest m_WindowMelee;

	override void OnPostInit(IEntity owner) { SetEventMask(owner, EntityEvent.INIT); }

	override void EOnInit(IEntity owner)
	{
		if (!GetGame().InPlayMode() || RplSession.Mode() == RplMode.Dedicated) return;
		if (System.IsCLIParam("msWindowMeleeValidation"))
		{
			m_WindowMelee = new MS_SeatWindowMeleeTest();
			m_Cars.Set(0, "S105_LightBlue");
			if (Replication.IsServer()) Print("MS_WINDOW_MELEE READY");
			GetGame().GetCallqueue().CallLater(TickWindowMelee, 0, true);
			return;
		}
		m_Cars.Insert("MS_M998_uncovered");
		string only;
		if (System.GetCLIParam("msSeatVehicle", only)) m_Cars = {only};
		if (Replication.IsServer()) Print("MS_ENCLOSED_SEATS READY");
		GetGame().GetCallqueue().CallLater(Tick, 0, true);
	}

	override void OnDelete(IEntity owner)
	{
		if (m_WindowMelee)
		{
			GetGame().GetCallqueue().Remove(TickWindowMelee);
			m_WindowMelee.Stop();
		}
		GetGame().GetCallqueue().Remove(Tick);
		if (m_Interaction) m_Prompt.ResetSeatPrompt();
		if (m_Door) m_Door.Stop();
	}

	protected void TickWindowMelee()
	{
		if (Replication.IsServer() && m_TestCarIds.IsEmpty())
		{
			foreach (string carName : m_Cars)
				m_TestCarIds.Insert(CarId(Vehicle.Cast(GetOwner().GetWorld().FindEntityByName(carName))));
			m_StockCarIds.Insert(CarId(Vehicle.Cast(GetOwner().GetWorld().FindEntityByName("MS_M1025_Hardtop_Native"))));
			Replication.BumpMe();
		}
		int step = m_WindowMelee.GetCaseIndex();
		m_iCar = m_WindowMelee.GetCarIndex();
		bool finished = m_WindowMelee.Tick(StreamedCar(m_TestCarIds), m_Cars[m_iCar], m_iAuthorityProgress, StreamedCar(m_StockCarIds, 0));
		if (Replication.IsServer() && step != m_WindowMelee.GetCaseIndex())
		{
			m_iAuthorityProgress = m_WindowMelee.GetCaseIndex();
			Replication.BumpMe();
		}
		if (finished)
		{
			m_WindowMelee.Stop();
			GetGame().GetCallqueue().Remove(TickWindowMelee);
		}
	}

	protected void Advance(MS_EnclosedPhase phase)
	{
		m_Phase = phase;
		m_fStart = GetOwner().GetWorld().GetWorldTime();
		m_fSettled = 0;
		m_bExitRequested = false;
	}

	protected void Record(bool passed, string check, string reason = "")
	{
		string from, to;
		if (m_From) from = m_From.GetCompartmentName();
		if (m_To) to = m_To.GetCompartmentName();
		m_iChecks++;
		if (passed) PrintFormat("MS_ENCLOSED_SEATS PASS vehicle=%1 check=%2 from=%3 to=%4", m_Cars[m_iCar], check, from, to);
		else
		{
			m_iFailures++;
			PrintFormat("MS_ENCLOSED_SEATS CASE_FAIL vehicle=%1 check=%2 from=%3 to=%4 reason=%5", m_Cars[m_iCar], check, from, to, reason, level: LogLevel.ERROR);
		}
	}

	protected void CollectSlots(IEntity entity)
	{
		BaseCompartmentManagerComponent manager = BaseCompartmentManagerComponent.Cast(entity.FindComponent(BaseCompartmentManagerComponent));
		if (manager)
		{
			array<BaseCompartmentSlot> slots = {};
			manager.GetCompartments(slots);
			foreach (BaseCompartmentSlot slot : slots)
				if (!m_Slots.Contains(slot)) m_Slots.Insert(slot);
		}
		for (IEntity child = entity.GetChildren(); child; child = child.GetSibling()) CollectSlots(child);
	}

	protected bool Occupies(BaseCompartmentSlot slot)
	{
		STS_Seat seat = STS_VehicleComponent.FindSeat(slot);
		if (seat) return m_Controller.STS_GetSeat() == seat && seat.GetSlot().GetAttachedEntity() == m_Player
			&& STS_VehicleComponent.Find(m_Car).FindSeatOf(m_Player) == seat;
		return !m_Controller.STS_GetSeat() && m_Access.GetCompartment() == slot && slot.GetOccupant() == m_Player;
	}

	protected bool OnFoot()
	{
		if (m_Access.IsGettingIn() || m_Access.IsGettingOut()) { m_fSettled = 0; return false; }
		if (m_Controller.STS_GetSeat() || m_Access.IsInCompartment())
		{
			m_fSettled = 0;
			if (!m_bExitRequested)
			{
				if (m_Controller.STS_GetSeat()) m_bExitRequested = m_Controller.STS_GetOff();
				else m_bExitRequested = m_Access.GetOutVehicle(EGetOutType.TELEPORT, -1, ECloseDoorAfterActions.RETURN_TO_PREVIOUS_STATE, false);
			}
			return false;
		}
		if (m_Controller.IsChangingItem()) { m_fSettled = 0; return false; }
		float now = GetOwner().GetWorld().GetWorldTime();
		if (!m_fSettled) m_fSettled = now;
		return now - m_fSettled >= 750;
	}

	protected void NextSource()
	{
		m_To = null;
		if (m_iSource == m_Sources.Count()) { Advance(MS_EnclosedPhase.RELEASE); return; }
		m_From = m_Sources[m_iSource++];
		m_iSeats++;
		m_bReentry = false;
		m_iTarget = 0;
		m_bInitialChecks = !m_bTransfersOnly && m_From.GetCompartmentName() != "Passenger_m02";
		if (!m_bInitialChecks) { NextTarget(); return; }
		CheckWindow();
		Advance(MS_EnclosedPhase.ARRANGE);
	}

	protected void CheckWindow()
	{
		STS_WindowSeat fit = STS_WindowSeat.Cast(STS_VehicleComponent.FindSeat(m_From));
		if (m_Cars[m_iCar] == "MS_M151A2_Transport") { Record(!fit, "open_canvas"); return; }
		IEntity window;
		if (fit) window = fit.GetWindow();
		if (!window || !window.FindComponent(DamageManagerComponent)) { Record(false, "window", "missing breakable side pane"); return; }
		vector mins, maxs, seat[4];
		window.GetBounds(mins, maxs);
		vector center = m_Car.CoordToLocal(window.CoordToParent((mins + maxs) * 0.5));
		fit.GetSeatTransform(seat);
		vector beside = m_Car.CoordToLocal(seat[3]);
		bool adjacent = center[0] * beside[0] > 0 && Math.AbsFloat(center[2] - beside[2]) < 0.85;
		if (m_Cars[m_iCar] == "MS_UAZ469_Covered")
		{
			EntitySlotInfo glass = EntitySlotInfo.GetSlotInfo(window);
			string pane = "Glass02";
			if (m_From.GetCompartmentName() == "Passenger_r02") pane = "Glass01";
			adjacent = adjacent && glass && glass.GetSourceName() == pane;
		}
		Record(adjacent, "window", string.Format("pane center %1 versus seat %2", center, beside));
	}

	protected void NextTarget()
	{
		m_Prompt.ResetSeatPrompt();
		while (m_iTarget < m_Slots.Count())
		{
			m_To = m_Slots[m_iTarget++];
			if (m_bTransfersOnly && !m_Sources.Contains(m_To)) continue;
			if (m_From == m_To || m_From.GetCompartmentSection() != m_To.GetCompartmentSection()) continue;
			m_bSourceSwitch = false;
			Advance(MS_EnclosedPhase.ARRANGE);
			return;
		}
		NextSource();
	}

	protected void LoadVehicle()
	{
		if (m_iCar == m_Cars.Count()) { Advance(MS_EnclosedPhase.FINISH); return; }
		if (!Replication.IsServer() && m_iCar >= m_iAuthorityProgress) return;
		string name = m_Cars[m_iCar];
		m_bTransfersOnly = name == "MS_M998_uncovered";
		BaseWorld world = GetOwner().GetWorld();
		if (Replication.IsServer())
		{
			m_Car = Vehicle.Cast(world.FindEntityByName(name));
			m_Stock = Vehicle.Cast(world.FindEntityByName(name + "_Native"));
			m_TestCarIds.Insert(CarId(m_Car));
			m_StockCarIds.Insert(CarId(m_Stock));
		}
		else
		{
			m_Car = StreamedCar(m_TestCarIds);
			m_Stock = StreamedCar(m_StockCarIds);
			if (!m_fWaitForCars) m_fWaitForCars = world.GetWorldTime();
			if ((!m_Car || (!m_bTransfersOnly && !m_Stock)) && world.GetWorldTime() - m_fWaitForCars < 20000) return;
			m_fWaitForCars = 0;
		}
		m_From = null;
		m_To = null;
		m_iVehicles++;
		m_iSource = 0;
		m_Sources.Clear();
		m_Slots.Clear();
		if (!m_Car || (!m_bTransfersOnly && !m_Stock)) { Record(false, "layout", "missing test vehicle or stock control"); Advance(MS_EnclosedPhase.RELEASE); return; }
		CollectSlots(m_Car);
		STS_VehicleComponent seats = STS_VehicleComponent.Find(m_Car);
		if (seats)
			foreach (STS_Seat seat : seats.GetSeats())
				if (seat.GetCompartment()) m_Sources.Insert(seat.GetCompartment());
		array<string> expected = {"Passenger_r01", "Passenger_l02", "Passenger_r02"};
		if (name == "MS_UAZ469_Covered") expected.Insert("Passenger_m02");
		int matched;
		bool driver;
		bool covered = m_Sources.Count() == expected.Count();
		foreach (BaseCompartmentSlot nativeSlot : m_Slots)
		{
			bool eligible = expected.Contains(nativeSlot.GetCompartmentName());
			if (nativeSlot.GetType() == ECompartmentType.PILOT) driver = true;
			if (eligible) matched++;
			if (eligible != m_Sources.Contains(nativeSlot)) covered = false;
		}
		Record(driver && covered && matched == expected.Count(), "layout", "native slot eligibility differed from expected passenger roster");
		NextSource();
	}

	protected RplId CarId(Vehicle car)
	{
		if (!car) return RplId.Invalid();
		RplComponent rpl = RplComponent.Cast(car.FindComponent(RplComponent));
		if (!rpl) return RplId.Invalid();
		return rpl.Id();
	}

	protected Vehicle StreamedCar(array<RplId> ids, int index = -1)
	{
		if (index < 0) index = m_iCar;
		if (index >= ids.Count() || ids[index] == RplId.Invalid()) return null;
		RplComponent rpl = RplComponent.Cast(Replication.FindItem(ids[index]));
		if (!rpl) return null;
		return Vehicle.Cast(rpl.GetEntity());
	}

	protected void FindContexts(BaseActionsManagerComponent manager, BaseUserAction action)
	{
		if (!manager || !action) return;
		array<UserActionContext> contexts = {};
		manager.GetContextList(contexts);
		foreach (UserActionContext context : contexts)
		{
			if (m_Contexts.Contains(context)) continue;
			array<BaseUserAction> actions = {};
			context.GetActionsList(actions);
			if (actions.Contains(action) || action.GetContextIndex(context.GetContextName()) >= 0) m_Contexts.Insert(context);
		}
	}

	protected void StartPrompt()
	{
		m_Contexts.Clear();
		BaseUserAction action = m_To.GetSwitchSeatAction();
		FindContexts(BaseActionsManagerComponent.Cast(m_Car.FindComponent(BaseActionsManagerComponent)), action);
		if (m_To.GetOwner() != m_Car) FindContexts(BaseActionsManagerComponent.Cast(m_To.GetOwner().FindComponent(BaseActionsManagerComponent)), action);
		if (m_Contexts.IsEmpty()) { Record(false, "free_look", "target has no registered Switch Seat context"); NextTarget(); return; }
		Advance(MS_EnclosedPhase.AIM);
	}

	protected void StartExit()
	{
		m_Door.Stop();
		m_Exit = new MS_EnclosedSingleExitTest();
		m_Exit.Begin(m_Car, m_From, m_Player, m_Stock, m_Door.GetHandles());
		m_Door = null;
		Advance(MS_EnclosedPhase.EXIT);
	}

	protected void Tick()
	{
		if (!m_Player)
		{
			PlayerController controller = GetGame().GetPlayerController();
			if (!controller) return;
			m_Player = ChimeraCharacter.Cast(controller.GetControlledEntity());
			if (!m_Player) return;
			m_Controller = SCR_CharacterControllerComponent.Cast(m_Player.GetCharacterController());
			m_Access = m_Player.GetCompartmentAccessComponent();
			m_Interaction = SCR_InteractionHandlerComponent.Cast(controller.FindComponent(SCR_InteractionHandlerComponent));
			m_Controller.GetCameraHandlerComponent().SetThirdPerson(false);
		}
		float now = GetOwner().GetWorld().GetWorldTime();
		float elapsed = now - m_fStart;
		if (m_Phase == MS_EnclosedPhase.VEHICLE) { LoadVehicle(); return; }
		if (m_Phase == MS_EnclosedPhase.RELEASE)
		{
			if (!OnFoot())
			{
				if (elapsed < 16000) return;
				PrintFormat("MS_ENCLOSED_SEATS FAIL vehicle=%1 could not release last occupied seat", m_Cars[m_iCar], level: LogLevel.ERROR);
				GetGame().GetCallqueue().Remove(Tick);
				return;
			}
			m_iCar++;
			if (Replication.IsServer())
			{
				m_iAuthorityProgress = m_iCar;
				Replication.BumpMe();
				PrintFormat("MS_ENCLOSED_SEATS VEHICLE_RELEASED server=1 vehicle=%1 count=%2", m_Cars[m_iCar - 1], m_iCar);
			}
			Advance(MS_EnclosedPhase.VEHICLE);
			return;
		}
		if (m_Phase == MS_EnclosedPhase.FINISH)
		{
			PrintFormat("MS_ENCLOSED_SEATS COMPLETE server=%1 failures=%2 vehicles=%3 seats=%4 checks=%5", Replication.IsServer(), m_iFailures, m_iVehicles, m_iSeats, m_iChecks);
			GetGame().GetCallqueue().Remove(Tick);
			return;
		}
		if (m_Phase == MS_EnclosedPhase.EXIT)
		{
			string why;
			int verdict = m_Exit.Tick(why);
			if (!verdict) return;
			Record(verdict > 0, "single_x", why);
			m_Exit = null;
			m_bReentry = true;
			Advance(MS_EnclosedPhase.ARRANGE);
			return;
		}
		if (m_Phase == MS_EnclosedPhase.DOOR)
		{
			string detail;
			int result = m_Door.Tick(m_Car, Occupies(m_From), detail);
			if (!result) return;
			Record(result > 0, "door_key", detail);
			StartExit();
			return;
		}
		if (m_Phase == MS_EnclosedPhase.AIM)
		{
			if (!m_Prompt.IsPressing() && !Occupies(m_From))
			{
				Record(false, "free_look", "lost source before pressing");
				NextTarget();
				return;
			}
			int index = Math.Min(elapsed * m_Contexts.Count() / (MS_S105SeatPromptTest.SEARCH_SECONDS * 1000), m_Contexts.Count() - 1);
			if (m_Prompt.PressSeatPrompt(m_To, m_Player, m_Interaction, m_Contexts[index], m_To.GetSwitchSeatAction()))
			{
				m_Prompt.ResetSeatPrompt();
				Advance(MS_EnclosedPhase.ARRIVE);
			}
			else if (elapsed >= MS_S105SeatPromptTest.SEARCH_SECONDS * 1000 && !m_Prompt.IsPressing())
			{
				UserActionContext actual = m_Interaction.GetCurrentContext();
				string selected;
				if (actual) selected = actual.GetContextName();
				Record(false, "free_look", string.Format("interior prompt %1 not selected, current=%2 action=%3 enabled=%4", m_Contexts[index].GetContextName(), selected, m_Interaction.GetSelectedAction(), m_To.GetSwitchSeatAction().CanBePerformed(m_Player)));
				NextTarget();
			}
			return;
		}
		if (m_Phase == MS_EnclosedPhase.ARRIVE)
		{
			STS_Seat source = STS_VehicleComponent.FindSeat(m_From);
			if (Occupies(m_To) && !source.GetSlot().GetAttachedEntity() && !STS_VehicleComponent.Find(m_Car).IsTaken(source)
				&& !m_Access.IsGettingIn() && !m_Access.IsGettingOut())
			{
				if (!m_fSettled) m_fSettled = now;
				if (now - m_fSettled >= 350) { Record(true, "free_look"); NextTarget(); return; }
			}
			else m_fSettled = 0;
			if (elapsed > 10000) { Record(false, "free_look", "source release or target occupancy failed"); NextTarget(); }
			return;
		}
		string check = "boarding";
		if (m_bReentry) check = "reentry";
		if (!m_bInitialChecks) check = "free_look";
		if (elapsed > 16000)
		{
			Record(false, check, "source setup timed out in " + typename.EnumToString(MS_EnclosedPhase, m_Phase));
			if (m_bInitialChecks) NextSource(); else NextTarget();
			return;
		}
		if (m_Phase == MS_EnclosedPhase.ARRANGE)
		{
			if (!m_bInitialChecks && Occupies(m_From)) { StartPrompt(); return; }
			if (!m_bInitialChecks && !m_bSourceSwitch && !m_Access.IsGettingIn() && !m_Access.IsGettingOut())
			{
				BaseCompartmentSlot current = m_Access.GetCompartment();
				if (m_Controller.STS_GetSeat()) current = m_Controller.STS_GetSeat().GetCompartment();
				SCR_GetInUserAction setup = SCR_GetInUserAction.Cast(m_From.GetSwitchSeatAction());
				if (current && current.GetVehicle() == m_Car && current.GetCompartmentSection() == m_From.GetCompartmentSection() && setup && setup.CanBeShownScript(m_Player) && setup.CanBePerformedScript(m_Player))
				{
					setup.PerformAction(m_From.GetOwner(), m_Player);
					m_bSourceSwitch = true;
					Advance(MS_EnclosedPhase.RETURN_SOURCE);
					return;
				}
			}
			if (!OnFoot()) return;
			vector seat[4];
			STS_VehicleComponent.FindSeat(m_From).GetSeatTransform(seat);
			vector local = m_Car.CoordToLocal(seat[3]);
			if (local[0] < 0) local[0] = -1.9; else local[0] = 1.9;
			local[1] = 0.1;
			if (!SCR_Global.TeleportLocalPlayer(m_Car.CoordToParent(local))) return;
			Advance(MS_EnclosedPhase.BOARD);
			return;
		}
		if (m_Phase == MS_EnclosedPhase.BOARD)
		{
			if (elapsed < 500 || m_Controller.IsChangingItem()) return;
			SCR_GetInUserAction enter = SCR_GetInUserAction.Cast(m_From.GetGetInAction());
			if (!enter) return;
			enter.SetCompartmentDoorInfoIndex(m_From.PickDoorIndexForPoint(m_Player.GetOrigin()));
			if (!enter.CanBeShownScript(m_Player) || !enter.CanBePerformedScript(m_Player)) return;
			enter.PerformAction(m_From.GetOwner(), m_Player);
			m_bSawGetIn = m_Access.IsGettingIn();
			Advance(MS_EnclosedPhase.SETTLE);
			return;
		}
		if (m_Phase == MS_EnclosedPhase.RETURN_SOURCE && !Occupies(m_From) && elapsed > 5000 && !m_Access.IsGettingIn() && !m_Access.IsGettingOut())
		{
			Advance(MS_EnclosedPhase.ARRANGE);
			return;
		}
		if (m_Access.IsGettingIn()) m_bSawGetIn = true;
		if (!Occupies(m_From) || m_Access.IsGettingIn() || m_Access.IsGettingOut() || m_Controller.IsChangingItem()) { m_fSettled = 0; return; }
		if (!m_fSettled) m_fSettled = now;
		if (now - m_fSettled < 600) return;
		if (!m_bInitialChecks) { StartPrompt(); return; }
		Record(m_bSawGetIn, check, "native boarding animation did not run");
		if (m_bReentry) { m_bInitialChecks = false; NextTarget(); return; }
		m_Door = new MS_EnclosedDoorKeyTest();
		string error;
		if (!m_Door.Begin(m_Car, m_Cars[m_iCar], m_From, error)) { Record(false, "door_key", error); StartExit(); return; }
		Advance(MS_EnclosedPhase.DOOR);
	}
}
