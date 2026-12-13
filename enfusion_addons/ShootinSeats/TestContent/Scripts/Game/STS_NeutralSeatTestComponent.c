// Average several idle frames in vehicle space so parking position and suspension do not affect the comparison.
class STS_NeutralSeatSample
{
	static const ref array<string> BONES = {"Hips", "Spine3", "Head", "LeftKnee", "RightKnee", "LeftFoot", "RightFoot", "LeftHand", "RightHand"};
	protected ref array<vector> m_Positions = {}, m_Up = {}, m_Forward = {};
	protected vector m_Eye, m_View;
	int Frames;

	void STS_NeutralSeatSample()
	{
		m_Positions.Resize(BONES.Count());
		m_Up.Resize(BONES.Count());
		m_Forward.Resize(BONES.Count());
	}

	string AddFrame(ChimeraCharacter player, Vehicle car)
	{
		vector vehicle[4], body[4], relative[4], bone[4], local[4], camera[4];
		car.GetWorldTransform(vehicle);
		player.GetWorldTransform(body);
		Math3D.MatrixInvMultiply4(vehicle, body, relative);
		Animation animation = player.GetAnimation();
		foreach (int i, string name : BONES)
		{
			TNodeId index = animation.GetBoneIndex(name);
			if (index == -1 || !animation.GetBoneMatrix(index, bone)) return "unavailable bone " + name;
			Math3D.MatrixMultiply4(relative, bone, local);
			m_Positions[i] = m_Positions[i] + local[3];
			m_Up[i] = m_Up[i] + local[1];
			m_Forward[i] = m_Forward[i] + local[2];
		}
		player.GetWorld().GetCurrentCamera(camera);
		m_Eye += car.CoordToLocal(camera[3]);
		m_View += car.VectorToLocal(camera[2]);
		Frames++;
		return "";
	}

	protected float Angle(vector a, vector b)
	{
		return Math.Acos(Math.Clamp(vector.Dot(a.Normalized(), b.Normalized()), -1, 1)) * Math.RAD2DEG;
	}

	protected float TorsoPitch()
	{
		vector spine = m_Positions[BONES.Find("Spine3")] - m_Positions[BONES.Find("Hips")];
		return Math.Atan2(spine[2], spine[1]) * Math.RAD2DEG;
	}

	bool Compare(STS_NeutralSeatSample stock, string label, bool rifleInHands)
	{
		float maxDistance, maxAngle;
		string displaced, rotated;
		foreach (int i, string name : BONES)
		{
			// The hands grip the weapon until it is holstered.
			if (rifleInHands && (name == "LeftHand" || name == "RightHand")) continue;
			float distance = vector.Distance(m_Positions[i] / Frames, stock.m_Positions[i] / stock.Frames);
			float angle = Math.Max(Angle(m_Up[i], stock.m_Up[i]), Angle(m_Forward[i], stock.m_Forward[i]));
			if (distance >= maxDistance) { maxDistance = distance; displaced = name; }
			if (angle >= maxAngle) { maxAngle = angle; rotated = name; }
		}
		vector eyeDelta = m_Eye / Frames - stock.m_Eye / stock.Frames;
		float lean = TorsoPitch() - stock.TorsoPitch();
		bool pose = maxDistance <= 0.03 && maxAngle <= 5 && Math.AbsFloat(lean) <= 5;
		float viewAngle = Angle(m_View, stock.m_View);
		bool eye = eyeDelta.Length() <= 0.02 && viewAngle <= 5;
		PrintFormat("STS_NEUTRAL %1 poseMatch=%2 %3Offset_m=%4 %5Rotation_deg=%6 forwardLeanDelta_deg=%7", label, pose, displaced, maxDistance, rotated, maxAngle, lean);
		PrintFormat("STS_NEUTRAL %1 cameraMatch=%2 cameraDelta_m=%3 viewAngle_deg=%4", label, eye, eyeDelta, viewAngle);
		return pose && eye;
	}
}

[ComponentEditorProps(category: "GameScripted/Testing", description: "Compare neutral shooting seats with their native compartments.")]
class STS_NeutralSeatTestComponentClass : ScriptComponentClass {}

class STS_NeutralSeatTestComponent : ScriptComponent
{
	protected ref array<string> m_Cars = {}, m_Seats = {};
	protected ref array<string> m_Panes = {};
	protected int m_Case, m_Failures;
	protected ref STS_WindowCheck m_Window;
	protected bool m_Shooting, m_Boarded, m_Leaving, m_Holstering;
	protected float m_Started, m_Settled;
	protected Vehicle m_Car;
	protected BaseCompartmentSlot m_Slot;
	protected ref STS_NeutralSeatSample m_Sample, m_Stock;

	override void OnPostInit(IEntity owner)
	{
		if (!GetGame().InPlayMode()) return;
		SetEventMask(owner, EntityEvent.FRAME);
		array<string> passengers = {"Passenger_l02", "Passenger_r02", "Passenger_r01"};
		AddCar("T601_Blue", passengers, {"T601_window_rear_left", "T601_window_rear_right", "T601_window_front_right"});
		AddCar("S105_LightBlue", passengers, {"window_lr", "window_rr", "window_rf"});
		AddCar("V2101_Red", passengers, {"Window_LR1", "Window_RR1", "Window_RF2"});
		AddCar("MS_UAZ469_Covered", passengers, {"Door_L02/DoorTop/Glass02", "Door_R02/DoorTop/Glass01", "Door_R01/DoorTop/Glass02"});
		AddCar("MS_UAZ469_Covered", {"Passenger_m02"});
		AddCar("UAZ469_Uncovered", passengers);
		AddCar("UAZ469_Uncovered", {"Passenger_m02"});
		AddCar("S1203_Transport",
			{"Passenger_r01", "Passenger_l02", "Passenger_r02", "passenger_l03", "passenger_r03", "passenger_m02", "passenger_m03"},
			{"Window_rf2", "Window_lm1", "Window_rm1", "Window_lr1", "Window_rr1", "", ""});
		AddCar("UAZ452_Transport",
			{"Passenger_r01", "Passenger_l02", "Passenger_l03", "Passenger_l04", "Passenger_l05", "Passenger_r02", "Passenger_r03"},
			{"window_fr1", "window_rl", "window_rl1", "window_rl2", "", "window_rr1", "window_rr2"});
		AddCar("MS_M998_Covered", passengers, {"Canvas/Window_LR", "Canvas/Window_RR", "Canvas/Window_RF"});
		AddCar("MS_M998_CoveredLong", passengers, {"Canvas/M998_window_canvas_long_lr", "Canvas/M998_window_canvas_long_rr", "Canvas/M998_window_canvas_long_rf"});
		AddCar("MS_M1025_Hardtop", passengers, {"Roof/Window_LR", "Roof/Window_RR", "Roof/Window_RF"});
		AddCar("MS_M998_uncovered", passengers);
		AddCar("MS_M151A2_Transport", passengers);
		AddCar("MS_M151A2", {"Passenger_r01"});
		AddCar("MS_UH1H", {"Passenger_l01", "Passenger_l02", "Passenger_l03", "Passenger_r01", "Passenger_r02", "Passenger_r03", "Gunner_l", "Gunner_r"},
			{"Glass_PostWindow_Left", "Glass_CargoDoor_FrontLeft", "Glass_CargoDoor_FrontLeft", "Glass_PostWindow_Right", "Glass_CargoDoor_FrontRight", "Glass_CargoDoor_FrontRight", "Glass_CargoDoor_RearLeft", "Glass_CargoDoor_RearRight"});
		array<string> truck = {"Passenger_r01"};
		for (int row = 2; row <= 7; row++)
		{
			truck.Insert("Passenger_l0" + row);
			truck.Insert("Passenger_r0" + row);
		}
		AddCar("Ural4320_Open_Transport", truck);
		AddCar("MS_M923A1_transport", truck);
		m_Started = owner.GetWorld().GetWorldTime();
		GetGame().GetCallqueue().CallLater(Tick, 50, true);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (m_Window) m_Window.HoldInput(owner.GetWorld().GetWorldTime());
		if (!m_Shooting || !m_Boarded || !STS_VehicleComponent.GetSeatOf(owner)) return;
		vector camera[4], seat[4];
		owner.GetWorld().GetCurrentCamera(camera);
		m_Slot.GetPassengerPointInfo().GetWorldTransform(seat);
		if (vector.DistanceSq(owner.GetOrigin(), seat[3]) > 9 || vector.DistanceSq(camera[3], seat[3]) > 9)
			Stop(string.Format("seat transfer jumped seat=%1 rider=%2 camera=%3", seat[3], owner.GetOrigin(), camera[3]));
	}

	protected void AddCar(string name, array<string> passengers, array<string> panes = null)
	{
		foreach (int i, string seat : passengers)
		{
			m_Cars.Insert(name);
			m_Seats.Insert(seat);
			if (panes) m_Panes.Insert(panes[i]); else m_Panes.Insert("");
		}
	}

	override void OnDelete(IEntity owner)
	{
		GetGame().GetCallqueue().Remove(Tick);
	}

	protected bool CheckLayout(string name, array<string> compartments, array<typename> types)
	{
		IEntity car = GetOwner().GetWorld().FindEntityByName(name);
		STS_VehicleComponent vehicle = STS_VehicleComponent.Find(car);
		if (!vehicle || vehicle.GetSeats().Count() != compartments.Count())
		{
			Stop("unexpected seat count on " + name);
			return false;
		}
		foreach (int i, STS_Seat seat : vehicle.GetSeats())
		{
			if (seat.GetVehicle() != car || seat.GetIndex() != i || seat.Type() != types[i] ||
				(types[i] == STS_WindowSeat && !seat.m_bNativeWeaponObstruction) ||
				!seat.GetCompartment() || seat.GetCompartment().GetCompartmentName() != compartments[i])
			{
				Stop(string.Format("wrong binding on %1 seat %2: %3 %4", name, i, seat, seat.GetCompartment()));
				return false;
			}
		}
		return true;
	}

	protected ResourceName SourcePrefab(IEntity car)
	{
		BaseContainer prefab = car.GetPrefabData().GetPrefab();
		while (prefab && !prefab.GetResourceName().IsExternal()) prefab = prefab.GetAncestor();
		if (!prefab) return "";
		return prefab.GetResourceName();
	}

	protected BaseCompartmentSlot Slot(IEntity car, string name)
	{
		BaseCompartmentManagerComponent manager = BaseCompartmentManagerComponent.Cast(car.FindComponent(BaseCompartmentManagerComponent));
		if (!manager) return null;
		return manager.FindCompartmentByName(name);
	}

	// Walk the actual attachment back to the car, independently of the configured slot path.
	protected string PanePath(STS_WindowSeat seat, IEntity car)
	{
		if (!seat) return "";
		IEntity part = seat.GetWindow();
		if (!part) return "";
		string path;
		while (part && part != car)
		{
			EntitySlotInfo slot = EntitySlotInfo.GetSlotInfo(part);
			if (!slot) return "missing slot";
			if (!path.IsEmpty()) path = "/" + path;
			path = slot.GetSourceName() + path;
			part = slot.GetOwner();
		}
		if (part != car) return "missing pane";
		return path;
	}

	protected bool CheckProfiles()
	{
		array<string> passengers = {"Passenger_r01", "Passenger_l02", "Passenger_r02"};
		array<string> uaz = {"Passenger_r01", "Passenger_l02", "Passenger_r02", "Passenger_m02"};
		if (!CheckLayout("MS_UAZ469_Covered", uaz, {STS_WindowSeat, STS_WindowSeat, STS_WindowSeat, STS_WindowSeat}) ||
			!CheckLayout("Covered_Local", uaz, {STS_Seat, STS_WindowSeat, STS_WindowSeat, STS_WindowSeat}) ||
			!CheckLayout("Unlisted", {}, {}) ||
			!CheckLayout("Unlisted_Local", {"Passenger_r01"}, {STS_Seat}) ||
			!CheckLayout("Inherited", passengers, {STS_NamedSeat, STS_NamedSeat, STS_NamedSeat}) ||
			!CheckLayout("Specific", {"Passenger_l02"}, {STS_NamedSeat}))
			return false;

		int i;
		while (i < m_Cars.Count())
		{
			string name = m_Cars[i];
			IEntity car = GetOwner().GetWorld().FindEntityByName(name);
			IEntity stock = GetOwner().GetWorld().FindEntityByName(name + "_Stock");
			STS_VehicleComponent vehicle = STS_VehicleComponent.Find(car);
			if (!vehicle || !stock || STS_VehicleComponent.Find(stock) || SourcePrefab(car) != SourcePrefab(stock))
			{
				Stop("invalid stock comparison for " + name);
				return false;
			}
			int first = i;
			while (i < m_Cars.Count() && m_Cars[i] == name)
			{
				string seatName = m_Seats[i];
				STS_Seat seat = STS_VehicleComponent.FindSeat(Slot(car, seatName));
				if (!seat || !Slot(stock, seatName) || seat.GetVehicle() != car)
				{
					Stop("missing seat " + name + "/" + seatName);
					return false;
				}
				STS_WindowSeat window = STS_WindowSeat.Cast(seat);
				if ((!window && (name == "S1203_Transport" || name == "UAZ452_Transport" || name == "UAZ469_Uncovered")) || m_Panes[i] != PanePath(window, car) || (window && !seat.m_bNativeWeaponObstruction))
				{
					Stop(name + "/" + seatName + " expected pane " + m_Panes[i] + " got " + PanePath(window, car));
					return false;
				}
				i++;
			}
			if (vehicle.GetSeats().Count() != i - first)
			{
				Stop("unexpected seat count on " + name);
				return false;
			}
		}
		PrintFormat("STS_PROFILES PASS seats=%1", m_Cars.Count());
		return true;
	}

	protected void Stop(string error)
	{
		m_Boarded = false;
		if (m_Window) ReleaseWindowInput();
		if (!error.IsEmpty())
			PrintFormat("STS_NEUTRAL ERROR %1/%2 shooting=%3 %4", m_Cars[m_Case], m_Seats[m_Case], m_Shooting, error, level: LogLevel.ERROR);
		GetGame().GetCallqueue().Remove(Tick);
		if (!error.IsEmpty() || m_Failures)
			PrintFormat("STS_NEUTRAL FAIL compared=%1 failedChecks=%2", m_Case, m_Failures, level: LogLevel.ERROR);
		else
			PrintFormat("STS_NEUTRAL PASS compared=%1", m_Case);
	}

	protected void ReleaseWindowInput()
	{
		GetGame().GetInputManager().SetActionValue("CharacterMelee", 0);
		GetGame().GetInputManager().SetActionValue("CharacterWeaponRaised", 0);
		GetGame().GetInputManager().SetActionValue("CharacterWeaponADSHold", 0);
		GetGame().GetInputManager().SetActionValue("CharacterFire", 0);
		if (m_Window.DebugCamera)
		{
			GetGame().GetInputManager().SetActionValue("VehicleDoorToggle", 0);
			m_Window.DebugCamera.DeleteCamera();
		}
		m_Window = null;
	}

	protected void Holster(CharacterControllerComponent controller)
	{
		if (!controller.SelectWeapon(null)) { Stop("could not holster weapon"); return; }
		m_Holstering = true;
		m_Sample = new STS_NeutralSeatSample();
		m_Settled = 0;
	}

	protected void Tick()
	{
		ChimeraCharacter player = ChimeraCharacter.Cast(GetOwner());
		float now = player.GetWorld().GetWorldTime();
		PlayerController pc = GetGame().GetPlayerController();
		CharacterControllerComponent controller = player.GetCharacterController();
		CameraHandlerComponent camera = controller.GetCameraHandlerComponent();
		CharacterInputContext input = controller.GetInputContext();
		if (now - m_Started > 45000)
		{
			Stop(string.Format("timeout controlled=%1 boarded=%2 compartment=%3 riding=%4 camera=%5 freelook=%6 raised=%7 leaving=%8", pc && pc.GetControlledEntity() == player, m_Boarded, player.GetCompartmentAccessComponent().GetCompartment(), STS_VehicleComponent.GetSeatOf(player), camera.GetCurrentCamera(), input.CameraIsFreeLook(), controller.IsWeaponRaised(), m_Leaving));
			return;
		}
		if (!pc) return;
		if (pc.GetControlledEntity() != player) { pc.SetControlledEntity(player); return; }
		if (!pc.GetPlayerCamera()) return;
		if ((!m_Window || !m_Window.DebugCamera) && GetGame().GetCameraManager().CurrentCamera() != pc.GetPlayerCamera())
		{
			GetGame().GetCameraManager().SetCamera(pc.GetPlayerCamera());
			pc.SetCharacterCameraRenderActive(true);
			return;
		}
		CompartmentAccessComponent access = player.GetCompartmentAccessComponent();
		if (access.IsGettingIn() || access.IsGettingOut()) { m_Settled = 0; return; }
		STS_Seat riding = STS_VehicleComponent.GetSeatOf(player);
		if (m_Leaving)
		{
			if (riding || access.IsInCompartment() || SCR_CharacterControllerComponent.Cast(controller).STS_IsLeaving()) { m_Settled = 0; return; }
			if (!m_Settled) m_Settled = now;
			if (now - m_Settled < 350) return;
			if (m_Shooting) m_Case++;
			if (m_Case == m_Cars.Count()) { Stop(""); return; }
			m_Shooting = !m_Shooting;
			m_Leaving = false;
			m_Boarded = false;
			m_Holstering = false;
			m_Settled = 0;
			m_Started = now;
		}
		if (!m_Boarded)
		{
			if (!m_Case && !m_Shooting && !CheckProfiles()) return;
			string carName = m_Cars[m_Case];
			if (!m_Shooting) carName += "_Stock";
			m_Car = Vehicle.Cast(player.GetWorld().FindEntityByName(carName));
			if (!m_Car) { Stop("missing " + carName); return; }
			m_Slot = Slot(m_Car, m_Seats[m_Case]);
			if (!m_Slot) { Stop("lost compartment " + carName); return; }
			m_Sample = new STS_NeutralSeatSample();
			m_Boarded = access.GetInVehicle(m_Slot.GetOwner(), m_Slot, true, -1, ECloseDoorAfterActions.INVALID, false);
			return;
		}
		bool occupied = !riding && access.GetCompartment() == m_Slot && m_Slot.GetOccupant() == player;
		if (m_Shooting) occupied = riding && riding.GetCompartment() == m_Slot && riding.GetSlot().GetAttachedEntity() == player;
		if (camera.IsInThirdPerson()) camera.SetThirdPerson(false);
		if (m_Window)
		{
			if (!occupied || camera.IsInThirdPerson()) { Stop("lost first-person rider"); return; }
			string result = m_Window.Tick(player, STS_NamedSeat.Cast(riding), now);
			if (result.IsEmpty()) return;
			PrintFormat("STS_WINDOW %1/%2 %3", m_Cars[m_Case], m_Seats[m_Case], result);
			if (!result.StartsWith("PASS")) m_Failures++;
			ReleaseWindowInput();
			controller.SetWeaponRaised(false);
			Holster(controller);
			return;
		}
		float neutral = input.GetHeadingAngle();
		if (riding)
		{
			vector seatWorld[4], parent[4];
			riding.GetSeatTransform(seatWorld);
			player.GetAnimationComponent().PhysicsGetParentTransform(parent);
			neutral = seatWorld[2].InvMultiply3(parent).VectorToAngles()[0] * Math.DEG2RAD;
		}
		input.SetAimingAngles(Vector(neutral, 0, 0));
		input.SetLookAtAngles(vector.Zero);
		bool rifleInHands = controller.GetWeaponManagerComponent().GetCurrentWeapon() != null;
		bool expectRifle = m_Shooting && !m_Holstering;
		if (!occupied || camera.IsInThirdPerson() || camera.IsCameraBlending() || !CharacterCamera1stPerson.Cast(camera.GetCurrentCamera()) || controller.IsChangingItem() || rifleInHands != expectRifle || controller.IsWeaponADS())
		{
			m_Settled = 0;
			if (m_Sample.Frames) m_Sample = new STS_NeutralSeatSample();
			return;
		}
		if (!m_Settled) m_Settled = now;
		if (now - m_Settled < 900) return;
		string error = m_Sample.AddFrame(player, m_Car);
		if (!error.IsEmpty()) { Stop(error); return; }
		if (m_Sample.Frames < 10) return;
		if (m_Shooting)
		{
			string label = m_Cars[m_Case] + "/" + m_Seats[m_Case];
			if (rifleInHands) label += " rifle"; else label += " holstered";
			if (!m_Sample.Compare(m_Stock, label, rifleInHands)) m_Failures++;
			if (rifleInHands)
			{
				if (STS_WindowSeat.Cast(riding) && m_Cars[m_Case] != "MS_M1025_Hardtop")
					m_Window = new STS_WindowCheck();
				else
					Holster(controller);
				return;
			}
			m_Leaving = SCR_CharacterControllerComponent.Cast(controller).STS_GetOff();
		}
		else
		{
			m_Stock = m_Sample;
			m_Leaving = access.GetOutVehicle(EGetOutType.TELEPORT, -1, ECloseDoorAfterActions.RETURN_TO_PREVIOUS_STATE, false);
		}
		m_Settled = 0;
		if (!m_Leaving) Stop("could not release passenger after measurement");
	}
}
