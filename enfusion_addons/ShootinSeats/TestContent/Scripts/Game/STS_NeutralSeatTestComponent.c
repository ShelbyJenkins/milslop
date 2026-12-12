// Average several idle frames in vehicle space so parking position and suspension do not affect the comparison.
class STS_NeutralSeatSample
{
	static const ref array<string> BONES = {"Hips", "Spine3", "Head", "LeftKnee", "RightKnee", "LeftFoot", "RightFoot", "LeftHand", "RightHand"};
	protected ref array<vector> m_Positions = {}, m_Up = {}, m_Forward = {};
	protected vector m_Eye;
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
			// The weapon animates the upper body. Its resting lean is still measured from hips to chest.
			if (rifleInHands && (name == "Spine3" || name == "Head" || name == "LeftHand" || name == "RightHand")) continue;
			float distance = vector.Distance(m_Positions[i] / Frames, stock.m_Positions[i] / stock.Frames);
			float angle = Math.Max(Angle(m_Up[i], stock.m_Up[i]), Angle(m_Forward[i], stock.m_Forward[i]));
			if (distance >= maxDistance) { maxDistance = distance; displaced = name; }
			if (angle >= maxAngle) { maxAngle = angle; rotated = name; }
		}
		vector eyeDelta = m_Eye / Frames - stock.m_Eye / stock.Frames;
		float lean = TorsoPitch() - stock.TorsoPitch();
		bool pose = maxDistance <= 0.03 && maxAngle <= 5 && Math.AbsFloat(lean) <= 5;
		bool eye = eyeDelta.Length() <= 0.02;
		PrintFormat("STS_NEUTRAL %1 poseMatch=%2 %3Offset_m=%4 %5Rotation_deg=%6 forwardLeanDelta_deg=%7", label, pose, displaced, maxDistance, rotated, maxAngle, lean);
		PrintFormat("STS_NEUTRAL %1 cameraMatch=%2 cameraDelta_m=%3 (shooting minus stock, vehicle axes)", label, eye, eyeDelta);
		return pose && eye;
	}
}

[ComponentEditorProps(category: "GameScripted/Testing", description: "Compare neutral UAZ shooting seats with their native compartments.")]
class STS_NeutralSeatTestComponentClass : ScriptComponentClass {}

class STS_NeutralSeatTestComponent : ScriptComponent
{
	protected static const ref array<string> CARS = {"Covered", "Covered", "Covered", "Open"};
	protected static const ref array<string> SEATS = {"Passenger_r01", "Passenger_l02", "Passenger_r02", "Passenger_r01"};
	protected int m_Case, m_Failures;
	protected bool m_Shooting, m_Boarded, m_Leaving, m_Holstering;
	protected float m_Started, m_Settled;
	protected Vehicle m_Car;
	protected BaseCompartmentSlot m_Slot;
	protected ref STS_NeutralSeatSample m_Sample, m_Stock;

	override void OnPostInit(IEntity owner)
	{
		if (!GetGame().InPlayMode()) return;
		m_Started = owner.GetWorld().GetWorldTime();
		GetGame().GetCallqueue().CallLater(Tick, 100, true);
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

	protected bool CheckProfiles()
	{
		array<string> passengers = {"Passenger_r01", "Passenger_l02", "Passenger_r02"};
		if (!CheckLayout("Covered", passengers, {STS_WindowSeat, STS_WindowSeat, STS_WindowSeat}) ||
			!CheckLayout("Covered_Local", passengers, {STS_Seat, STS_WindowSeat, STS_WindowSeat}) ||
			!CheckLayout("Unlisted", {}, {}) ||
			!CheckLayout("Unlisted_Local", {"Passenger_r01"}, {STS_Seat}) ||
			!CheckLayout("Inherited", passengers, {STS_NamedSeat, STS_NamedSeat, STS_NamedSeat}) ||
			!CheckLayout("Specific", {"Passenger_l02"}, {STS_NamedSeat}))
			return false;

		Print("STS_PROFILES PASS");
		return true;
	}

	protected void Stop(string error)
	{
		if (!error.IsEmpty())
			PrintFormat("STS_NEUTRAL ERROR %1/%2 shooting=%3 %4", CARS[m_Case], SEATS[m_Case], m_Shooting, error, level: LogLevel.ERROR);
		GetGame().GetCallqueue().Remove(Tick);
		if (!error.IsEmpty() || m_Failures)
			PrintFormat("STS_NEUTRAL FAIL compared=%1 mismatched=%2", m_Case, m_Failures, level: LogLevel.ERROR);
		else
			PrintFormat("STS_NEUTRAL PASS compared=%1", m_Case);
	}

	protected void Tick()
	{
		ChimeraCharacter player = ChimeraCharacter.Cast(GetOwner());
		float now = player.GetWorld().GetWorldTime();
		PlayerController pc = GetGame().GetPlayerController();
		CharacterControllerComponent controller = player.GetCharacterController();
		CameraHandlerComponent camera = controller.GetCameraHandlerComponent();
		CharacterInputContext input = controller.GetInputContext();
		if (now - m_Started > 20000)
		{
			Stop(string.Format("timeout controlled=%1 boarded=%2 compartment=%3 riding=%4 camera=%5 freelook=%6 raised=%7 leaving=%8", pc && pc.GetControlledEntity() == player, m_Boarded, player.GetCompartmentAccessComponent().GetCompartment(), STS_VehicleComponent.GetSeatOf(player), camera.GetCurrentCamera(), input.CameraIsFreeLook(), controller.IsWeaponRaised(), m_Leaving));
			return;
		}
		if (!pc) return;
		if (pc.GetControlledEntity() != player) { pc.SetControlledEntity(player); return; }
		if (!pc.GetPlayerCamera()) return;
		if (GetGame().GetCameraManager().CurrentCamera() != pc.GetPlayerCamera())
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
			if (now - m_Settled < 750) return;
			if (m_Shooting) m_Case++;
			if (m_Case == CARS.Count()) { Stop(""); return; }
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
			string carName = CARS[m_Case];
			if (!m_Shooting) carName += "_Stock";
			m_Car = Vehicle.Cast(player.GetWorld().FindEntityByName(carName));
			if (!m_Car) { Stop("missing " + carName); return; }
			BaseCompartmentManagerComponent manager = BaseCompartmentManagerComponent.Cast(m_Car.FindComponent(BaseCompartmentManagerComponent));
			m_Slot = manager.FindCompartmentByName(SEATS[m_Case]);
			if (!m_Slot || (STS_VehicleComponent.FindSeat(m_Slot) != null) != m_Shooting) { Stop("missing or incorrectly configured compartment"); return; }
			m_Sample = new STS_NeutralSeatSample();
			m_Boarded = access.GetInVehicle(m_Slot.GetOwner(), m_Slot, true, -1, ECloseDoorAfterActions.INVALID, false);
			return;
		}
		bool occupied = !riding && access.GetCompartment() == m_Slot && m_Slot.GetOccupant() == player;
		if (m_Shooting) occupied = riding && riding.GetCompartment() == m_Slot && riding.GetSlot().GetAttachedEntity() == player;
		if (camera.IsInThirdPerson()) camera.SetThirdPerson(false);
		input.SetAimingAngles(Vector(input.GetHeadingAngle(), 0, 0));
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
		if (now - m_Settled < 1500) return;
		string error = m_Sample.AddFrame(player, m_Car);
		if (!error.IsEmpty()) { Stop(error); return; }
		if (m_Sample.Frames < 10) return;
		if (m_Shooting)
		{
			string label = CARS[m_Case] + "/" + SEATS[m_Case];
			if (rifleInHands) label += " rifle"; else label += " holstered";
			if (!m_Sample.Compare(m_Stock, label, rifleInHands)) m_Failures++;
			if (rifleInHands)
			{
				if (!controller.SelectWeapon(null)) { Stop("could not holster rifle"); return; }
				m_Holstering = true;
				m_Sample = new STS_NeutralSeatSample();
				m_Settled = 0;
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
