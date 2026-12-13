// Exercise the same first-person loadout and mapped melee input as the manual world.
class STS_WindowCheck
{
	protected IEntity m_Pane;
	protected DamageManagerComponent m_Damage;
	protected vector m_Target, m_Contact, m_Inward, m_Aim, m_Hips[4];
	protected static const ref array<vector> TURNS = {"45 0 0", "90 0 0", "90 18 0", "90 -18 0", "120 0 0"};
	protected float m_Side, m_Chest, m_Head, m_Level;
	protected static const ref array<int> CAB_TURNS = {0, -60, -90, -120, 60, 90, 120};
	protected int m_TurnStep;
	protected float m_Start, m_LastSwing, m_Health, m_ClearSince, m_CaughtAt;
	protected int m_Swings, m_Ammo;
	protected vector m_Center, m_StrikeEye, m_TurnEye;
	protected float m_SwitchAt, m_WindshieldAt;
	SCR_DebugCameraCore DebugCamera;
	protected vector m_Wrist;
	protected float m_ReturnAt, m_ADSAt, m_FiredAt, m_FirstAimAt;
	protected bool m_HeldEdge, m_SawSights, m_WideTurn;
	protected ChimeraCharacter m_Player;
	protected string m_Collider, m_BoneError;
	protected ref TraceParam m_Trace = new TraceParam();
	protected static const ref array<string> SIDES = {"Left", "Right"};

	void HoldInput(float now)
	{
		if (!m_ADSAt && (!m_FirstAimAt || now - m_FirstAimAt > 900)) return;
		InputManager keys = GetGame().GetInputManager();
		keys.SetActionValue("CharacterWeaponADSHold", 1);
		keys.SetActionValue("CharacterFire", m_FiredAt && now - m_FiredAt < 80);
	}

	protected bool IgnoreEquipment(IEntity entity)
	{
		while (entity)
		{
			if (entity == m_Player) return false;
			entity = entity.GetParent();
		}
		return true;
	}

	protected float Trace(vector start, vector end)
	{
		m_Trace.Start = start;
		m_Trace.End = end;
		return m_Player.GetWorld().TraceMove(m_Trace, IgnoreEquipment);
	}

	protected bool TracePane(vector camera[4])
	{
		float hit = Trace(camera[3], camera[3] + camera[2]);
		if (m_Trace.TraceEnt != m_Pane) return false;
		m_Contact = vector.Lerp(m_Trace.Start, m_Trace.End, hit);
		m_Inward = m_Trace.TraceNorm;
		return true;
	}

	protected bool SightsClear(CharacterControllerComponent controller, vector muzzle, float inside, float alignment)
	{
		CameraHandlerComponent camera = controller.GetCameraHandlerComponent();
		if (!controller.IsWeaponADS() || !CharacterCameraADS.Cast(camera.GetCurrentCamera()) || camera.IsCameraBlending())
			return false;
		if (inside >= 0 || alignment < 0.995) return false;
		return Trace(m_Player.EyePosition(), muzzle) >= 1;
	}

	protected void ReadBone(string name, out vector bone[4])
	{
		Animation animation = m_Player.GetAnimation();
		TNodeId id = animation.GetBoneIndex(name);
		if (id == -1 || !animation.GetBoneMatrix(id, bone)) m_BoneError = "missing bone " + name;
	}

	protected void Bone(Vehicle car, string name, out vector local[4])
	{
		vector bone[4], rider[4], vehicle[4], world[4];
		ReadBone(name, bone);
		m_Player.GetWorldTransform(rider);
		car.GetWorldTransform(vehicle);
		Math3D.MatrixMultiply4(rider, bone, world);
		Math3D.MatrixInvMultiply4(vehicle, world, local);
	}

	protected float BoneYaw(Vehicle car, string name)
	{
		vector bone[4];
		Bone(car, name, bone);
		return bone[0].VectorToAngles()[0];
	}

	protected bool Crosses(Vehicle car, vector start, vector end)
	{
		float hit = Trace(start, end);
		if (!m_Trace.TraceEnt || m_Trace.TraceEnt.GetRootParent() != car) return false;
		if (Math.Min(hit, 1 - hit) * vector.Distance(start, end) <= 0.01) return false;
		m_Collider = m_Trace.ColliderName;
		return true;
	}

	protected vector Joint(string name)
	{
		vector bone[4];
		ReadBone(name, bone);
		return m_Player.CoordToParent(bone[3]);
	}

	protected bool ItemCrosses(Vehicle car, vector muzzle[4])
	{
		vector grip = Joint("RightHand");
		vector start = muzzle[3] + muzzle[2] * vector.Dot(grip - muzzle[3], muzzle[2]);
		return Crosses(car, start, muzzle[3]);
	}

	protected string CabContact(Vehicle car, vector muzzle[4])
	{
		if (ItemCrosses(car, muzzle)) return "weapon";
		if (Crosses(car, Joint("Spine3"), Joint("Head"))) return "head";
		foreach (string side : SIDES)
		{
			vector elbow = Joint(side + "ForeArm");
			if (Crosses(car, Joint(side + "Arm"), elbow)) return side + " arm";
			if (Crosses(car, elbow, Joint(side + "Hand"))) return side + " forearm";
		}
		return m_BoneError;
	}

	// Wrist anchors in the manual loadout's normal two-handed poses.
	protected string Grip(bool pistol)
	{
		BaseWeaponComponent weapon = m_Player.GetWeaponManager().GetCurrentWeapon();
		if (!weapon || (weapon.GetWeaponType() == EWeaponType.WT_HANDGUN) != pistol) return "wrong weapon for grip";
		IEntity item = weapon.GetOwner();
		vector left = "-0.058 0.031 0.159", right = "0.032 -0.014 -0.143";
		if (pistol)
		{
			left = "-0.037 -0.063 -0.106";
			right = "0.018 -0.029 -0.126";
		}
		float gap = Math.Max(vector.Distance(left, item.CoordToLocal(Joint("LeftHand"))), vector.Distance(right, item.CoordToLocal(Joint("RightHand"))));
		vector shoulder = Joint("RightArm"), elbow = Joint("RightForeArm"), hand = Joint("RightHand");
		float reach = vector.Distance(shoulder, hand);
		if (gap > 0.035 || vector.Distance(shoulder, elbow) > 0.30 || vector.Distance(elbow, hand) > 0.29 || reach > 0.44 || (!pistol && reach > 0.36))
			return string.Format("pistol=%1 grip gap=%2 reach=%3 shoulder=%4", pistol, gap, reach, item.CoordToLocal(shoulder));
		return m_BoneError;
	}

	// The test loadout's rear anchor must meet the shoulder and miss the head and the camera.
	protected string Shoulder(vector eye)
	{
		BaseWeaponComponent weapon = m_Player.GetWeaponManager().GetCurrentWeapon();
		if (!weapon) return "missing rifle";
		IEntity item = weapon.GetOwner();
		vector rear = "0 0.041 -0.3423";
		vector arm = item.CoordToLocal(Joint("RightArm"));
		vector clavicle = item.CoordToLocal(Joint("RightShoulder"));
		vector contact = rear;
		contact[1] = Math.Clamp(arm[1], -0.04, rear[1]);
		float shoulder = Math3D.PointLineSegmentDistance(contact, arm, vector.Lerp(arm, clavicle, 0.5));
		float head = Math3D.PointLineSegmentDistance(item.CoordToLocal(Joint("Head")), rear, vector.Zero);
		float view = Math3D.PointLineSegmentDistance(item.CoordToLocal(eye), rear, vector.Zero);
		if (shoulder > 0.10 || head < 0.10 || view < 0.10)
			return string.Format("shoulder=%1 head=%2 eye=%3", shoulder, head, view);
		return m_BoneError;
	}

	protected bool SelectSlot(int index)
	{
		array<WeaponSlotComponent> slots = {};
		m_Player.GetWeaponManager().GetWeaponsSlots(slots);
		foreach (WeaponSlotComponent item : slots)
		{
			if (item.GetWeaponSlotIndex() == index) return m_Player.GetCharacterController().SelectWeapon(item);
		}
		return false;
	}

	protected string CheckCamera(Vehicle car, BaseCompartmentSlot slot, float elapsed)
	{
		SCR_ManualCamera camera = SCR_ManualCamera.Cast(DebugCamera.GetCamera());
		if (!camera || GetGame().GetCameraManager().CurrentCamera() != camera) return "debug camera inactive";
		vector view[4];
		camera.GetWorldTransform(view);
		if (elapsed < 450) view[3] = car.CoordToParent("-2 2 -1");
		else view[3] = car.CoordToParent("0 1 0");
		camera.SetWorldTransform(view);
		camera.SetDirty(true);
		GetGame().GetInputManager().SetActionValue("VehicleDoorToggle", elapsed >= 400 && elapsed < 600);
		if (elapsed < 1250) return "";
		array<int> doors = {};
		if (!slot.GetAvailableDoorIndices(doors) || slot.GetManager().IsDoorOpen(doors[0])) return "debug camera door";
		if (vector.Distance(m_Wrist, car.CoordToLocal(Joint("RightHand"))) > 0.04 || !Grip(true).IsEmpty()) return "debug camera changed grip";
		return "PASS swings=" + m_Swings;
	}

	string Tick(ChimeraCharacter player, STS_NamedSeat seat, float now)
	{
		Vehicle car = Vehicle.Cast(seat.GetVehicle());
		CharacterControllerComponent controller = player.GetCharacterController();
		CharacterInputContext input = controller.GetInputContext();
		if (!m_Player)
		{
			// A rear passenger can leave the shared front door open when jumping out.
			BaseCompartmentSlot slot = seat.GetCompartment();
			array<int> doors = {};
			if (slot.GetAvailableDoorIndices(doors) && !slot.GetManager().IsDoorFake(doors[0]) && slot.GetManager().IsDoorOpen(doors[0]))
			{
				if (!m_Start)
				{
					m_Start = now;
					player.GetCompartmentAccessComponent().CloseDoor(slot.GetOwner(), ECharacterDoorAnimType.NO_CHARACTER_ANIM, doors[0]);
				}
				if (now - m_Start > 2500) return "door still open";
				return "";
			}
			if (m_Start && now - m_Start < 1200) return "";
			m_Player = player;
			m_Trace.Flags = TraceFlags.ENTS | TraceFlags.WORLD;
			m_Trace.LayerMask = EPhysicsLayerDefs.Projectile;
			m_Trace.Exclude = player;
			m_Start = now;
			if (car.GetName() == "UAZ469_Uncovered" || car.GetName() == "S1203_Transport" || car.GetName() == "UAZ452_Transport" || seat.m_sCompartment == "Passenger_m02") return "";
			m_Pane = STS_WindowSeat.Cast(seat).GetWindow();
			if (!m_Pane) return "missing pane";
			m_Damage = DamageManagerComponent.Cast(m_Pane.FindComponent(DamageManagerComponent));
			Physics physics = m_Pane.GetPhysics();
			if (!m_Damage || !m_Damage.GetDefaultHitZone() || !physics || !physics.GetNumGeoms()) return "no breakable glass";
			vector geom[4], lo, hi;
			physics.GetGeomTransform(0, geom);
			physics.GetGeomDirectBounds(0, lo, hi);
			m_Target = ((lo + hi) * 0.5).Multiply4(geom);
			vector local[4];
			seat.GetSlot().GetLocalTransform(local);
			if (car.CoordToLocal(m_Pane.CoordToParent(m_Target))[0] * local[3][0] <= 0) return "pane on wrong side";
			if (m_Damage.GetState() == EDamageState.DESTROYED) return "pane already broken";
			Bone(car, "Hips", m_Hips);
			m_Chest = BoneYaw(car, "Spine5");
			m_Head = BoneYaw(car, "Head");
			m_Side = 1;
			if (local[3][0] < 0) m_Side = -1;
		}

		vector camera[4], parent[4];
		player.GetWorld().GetCurrentCamera(camera);
		player.GetAnimationComponent().PhysicsGetParentTransform(parent);
		vector transform[4];
		seat.GetSeatTransform(transform);
		float heading = transform[2].InvMultiply3(parent).VectorToAngles()[0];
		// Several outward-facing seats share the same sliding panes. Keep them intact for the next rider.
		if (car.GetName() == "MS_UH1H")
		{
			input.SetAimingAngles(Vector(heading, 0, 0) * Math.DEG2RAD);
			if (!controller.IsWeaponRaised()) controller.SetWeaponRaised(true);
			if (now - m_Start < 1000 || (m_TurnStep && now - m_Start < 2400)) return "";
			vector heldItem[4];
			if (!controller.IsWeaponRaised() || !player.GetWeaponManager().GetCurrentMuzzleTransform(heldItem)) return "missing raised pose";
			string contactPart = CabContact(car, heldItem);
			if (!contactPart.IsEmpty()) return contactPart + " crosses " + m_Collider;
			bool open = m_TurnStep == 1;
			if (TracePane(camera) == open || (vector.Dot(camera[2], heldItem[2]) > 0.98) != open)
				return "wrong clearance at door step " + m_TurnStep;
			if (m_TurnStep == 2 || (seat.m_sCompartment != "Passenger_l02" && seat.m_sCompartment != "Passenger_r02")) return "PASS cabin";
			seat.ToggleDoor();
			m_Start = now;
			m_TurnStep++;
			return "";
		}
		if (m_WindshieldAt)
		{
			float elapsed = now - m_WindshieldAt;
			if (elapsed < 400 || controller.IsChangingItem()) return "";
			if (!controller.IsWeaponRaised()) controller.SetWeaponRaised(true);
			// Turn from the open S105 side window with ADS held. In the vans start facing forward.
			if (m_Pane && elapsed < 1350)
			{
				input.SetAimingAngles(m_Aim);
				if (!m_ADSAt) m_ADSAt = now;
				return "";
			}
			input.SetAimingAngles(Vector(heading, 0, 0) * Math.DEG2RAD);
			if (elapsed < 2700) return "";
			WeaponSlotComponent active = player.GetWeaponManager().GetCurrentSlot();
			if (!active || active.GetWeaponSlotIndex() != 2) return "pistol slot inactive";
			if (Math.AbsFloat(Math.MapAngle(camera[2].InvMultiply3(parent).VectorToAngles()[0] - heading)) > 3) return "missed windshield turn";
			if (elapsed < 3650 && !m_ADSAt) m_ADSAt = now;
			if (elapsed >= 3650 && m_ADSAt)
			{
				m_ADSAt = 0;
				GetGame().GetInputManager().SetActionValue("CharacterWeaponADSHold", 0);
			}
			vector pistol[4];
			if (!controller.IsWeaponRaised() || !player.GetWeaponManager().GetCurrentMuzzleTransform(pistol)
				|| controller.IsWeaponADS() || player.GetAnimationComponent().IsWeaponADSTag()
				|| CharacterCameraADS.Cast(controller.GetCameraHandlerComponent().GetCurrentCamera())
				|| vector.Dot(camera[2], pistol[2]) > 0.95 || ItemCrosses(car, pistol)) return "pistol at intact windshield";
			if (elapsed < 4250) return "";
			return "PASS windshield swings=" + m_Swings;
		}
		bool across = car.GetName() == "V2101_Red" && seat.m_sCompartment == "Passenger_r01";
		if (!m_Pane)
		{
			int yaw = CAB_TURNS[m_TurnStep];
			input.SetAimingAngles(Vector(heading + yaw, 0, 0) * Math.DEG2RAD);
			if (!controller.IsWeaponRaised()) controller.SetWeaponRaised(true);
			if (now - m_Start < 850) return "";
			vector tip[4];
			if (!controller.IsWeaponRaised() || !player.GetWeaponManager().GetCurrentMuzzleTransform(tip)) return "missing raised pose";
			float dotView = vector.Dot(camera[2], tip[2]);
			float yawDelta = Math.MapAngle(camera[2].InvMultiply3(parent).VectorToAngles()[0] - heading - yaw);
			if (Math.AbsFloat(yawDelta) > 3) return string.Format("missed turn=%1 by %2", yaw, yawDelta);
			if (ItemCrosses(car, tip)) return string.Format("turn=%1 crosses %2 alignment=%3", yaw, m_Collider, dotView);
			if (!yaw && seat.m_sCompartment != "Passenger_r01" && dotView < 0.98) return "blocked in cabin";
			if (dotView > 0.995)
			{
				string hold = Grip(false);
				if (hold.IsEmpty()) hold = Shoulder(camera[3]);
				if (!hold.IsEmpty()) return string.Format("turn=%1 %2", yaw, hold);
			}
			m_Start = now;
			if (++m_TurnStep == CAB_TURNS.Count())
			{
				if (seat.m_sCompartment != "Passenger_r01" || car.GetName() == "UAZ469_Uncovered") return "PASS cabin";
				if (!SelectSlot(2)) return "could not select pistol";
				m_WindshieldAt = now;
			}
			return "";
		}
		int crossStep = m_TurnStep - TURNS.Count();
		if (crossStep < 0 || (across && crossStep <= 2))
		{
			GetGame().GetInputManager().SetActionValue("CharacterWeaponRaised", !m_TurnStep && now - m_Start < 150);
			float target = -75, pitch;
			if (crossStep < 0)
			{
				target = TURNS[m_TurnStep][0] * m_Side;
				pitch = TURNS[m_TurnStep][1];
			}
			input.SetAimingAngles(Vector(heading + target, pitch, 0) * Math.DEG2RAD);
			if (crossStep > 0)
			{
				if (now - m_Start < 400 || controller.IsChangingItem()) return "";
				if (!controller.IsWeaponRaised()) controller.SetWeaponRaised(true);
				if (now - m_Start < 2600) return "";
			}
			if (now - m_Start < 850) return "";
			vector view = camera[2].InvMultiply3(parent).VectorToAngles();
			float turned = Math.MapAngle(view[0] - heading);
			vector hips[4];
			Bone(car, "Hips", hips);
			float dot = Math.Min(vector.Dot(m_Hips[1], hips[1]), vector.Dot(m_Hips[2], hips[2]));
			float drift = Math.Acos(Math.Clamp(dot, -1, 1)) * Math.RAD2DEG;
			float shift = vector.Distance(m_Hips[3], hips[3]);
			if (!controller.IsWeaponRaised() || Math.AbsFloat(turned - target) > 3 || drift > 5 || shift > 0.03)
				return string.Format("turn=%1 expected=%2 hipDrift=%3 shift=%4 raised=%5", turned, target, drift, shift, controller.IsWeaponRaised());
			float chest = Math.MapAngle(BoneYaw(car, "Spine5") - m_Chest);
			vector skull[4];
			Bone(car, "Head", skull);
			float head = Math.MapAngle(skull[0].VectorToAngles()[0] - m_Head);
			float tilt = Math.Asin(Math.Clamp(-skull[2][1], -1, 1)) * Math.RAD2DEG;
			if (!pitch) m_Level = tilt;
			else if (Math.AbsFloat(Math.MapAngle(view[1] - pitch)) > 3 || (tilt - m_Level) / pitch < 0.35 || (tilt - m_Level) / pitch > 1.1)
				return string.Format("turn=%1 pitch=%2 camera=%3 headTilt=%4", target, pitch, Math.MapAngle(view[1]), tilt - m_Level);
			vector held[4];
			if (!player.GetWeaponManager().GetCurrentMuzzleTransform(held)) return "missing muzzle";
			if (crossStep >= 0 && vector.Dot(camera[2], held[2]) < 0.995) return "blocked across cabin step=" + crossStep;
			string clip = CabContact(car, held);
			if (clip.IsEmpty()) clip = Grip(crossStep == 1);
			bool torso = chest / target >= 0.25 && chest / target <= 0.85;
			if (crossStep == 1) torso = Math.AbsFloat(chest - target - 10) <= 5;
			if (!clip.IsEmpty() || !torso || Math.AbsFloat(head - target) > 20)
				return string.Format("turn=%1 chest=%2 head=%3 clip=%4 %5", target, chest, head, clip, m_Collider);
			// Both poses must clear the wheel while all front glass is intact.
			if (crossStep == 0 && !SelectSlot(2)) return "could not select pistol";
			if (crossStep == 1 && !SelectSlot(0)) return "could not reselect rifle";
			m_TurnStep++;
			m_Start = now;
			return "";
		}
		// The same angle looks at a different point after the shoulders turn.
		bool centering = !m_ClearSince || (!m_FirstAimAt && now - m_ClearSince < 350) || (m_WideTurn && now - m_ClearSince < 600);
		if (!m_Swings || (m_SwitchAt && !DebugCamera) || (now - m_LastSwing >= 1100 && !m_CaughtAt && centering))
		{
			vector aim = vector.Direction(camera[3], m_Pane.CoordToParent(m_Target)).InvMultiply3(parent).VectorToAngles();
			m_Aim = Vector(Math.MapAngle(aim[0]), Math.MapAngle(aim[1]), 0) * Math.DEG2RAD;
		}
		vector actual = input.GetAimingAngles();
		input.SetAimingAngles(m_Aim);
		InputManager keys = GetGame().GetInputManager();
		keys.SetActionValue("CharacterMelee", m_Swings > 0 && now - m_LastSwing < 150);
		if (m_Swings && now - m_LastSwing < 1100 && vector.DistanceSq(m_StrikeEye, car.CoordToLocal(camera[3])) > 0.18 * 0.18)
			return string.Format("camera moved during swing from=%1 to=%2", m_StrikeEye, car.CoordToLocal(camera[3]));
		if (now - m_Start < 1200 || now - m_LastSwing < 1300) return "";
		float health = m_Damage.GetDefaultHitZone().GetHealth();
		if (m_Swings && health >= m_Health) return string.Format("no damage swing=%1 health=%2", m_Swings, health);
		if (m_Damage.GetState() != EDamageState.DESTROYED)
		{
			if (!controller.IsWeaponRaised() || !TracePane(camera))
			{
				if (now - Math.Max(m_Start, m_LastSwing) > 3500) return string.Format("cannot sight pane raised=%1 view=%2 target=%3", controller.IsWeaponRaised(), camera[3], m_Pane.CoordToParent(m_Target));
				return "";
			}
			vector before[4];
			if (!player.GetWeaponManager().GetCurrentMuzzleTransform(before)) return "missing muzzle";
			float clearance = vector.Dot(before[3] - m_Contact, m_Inward);
			string part = CabContact(car, before);
			if (!part.IsEmpty()) return string.Format("before swing=%1 %2 crosses %3", m_Swings + 1, part, m_Collider);
			if (clearance < 0) return "clipped through intact pane by " + -clearance;
			if (m_Swings >= 3) return "glass intact after three hits";
			m_Health = health;
			m_Swings++;
			m_StrikeEye = car.CoordToLocal(camera[3]);
			m_LastSwing = now;
			keys.SetActionValue("CharacterMelee", 1);
			return "";
		}

		if (m_SwitchAt)
		{
			if (DebugCamera) return CheckCamera(car, seat.GetCompartment(), now - m_SwitchAt);
			if (now - m_SwitchAt < 400) return "";
			if (!controller.IsChangingItem() && !controller.IsWeaponRaised()) controller.SetWeaponRaised(true);
			if (now - m_SwitchAt < 2600) return "";
			vector pistol[4];
			if (!controller.IsWeaponRaised() || controller.IsWeaponADS() || !player.GetWeaponManager().GetCurrentMuzzleTransform(pistol) || vector.Dot(camera[2], pistol[2]) < 0.98)
				return string.Format("pistol raised=%1 ads=%2 alignment=%3 aim=%4", controller.IsWeaponRaised(), controller.IsWeaponADS(), vector.Dot(camera[2], pistol[2]), m_Aim * Math.RAD2DEG);
			string error = Grip(true);
			if (error.IsEmpty()) error = CabContact(car, pistol);
			if (!error.IsEmpty()) return string.Format("pistol %1 %2 aim=%3", error, m_Collider, m_Aim * Math.RAD2DEG);
			if (car.GetName() == "V2101_Red" && m_Side < 0)
			{
				SCR_DebugCameraCore core = SCR_DebugCameraCore.Cast(SCR_DebugCameraCore.GetInstance(SCR_DebugCameraCore));
				if (!core || core.GetCamera()) return "debug camera unavailable";
				DebugCamera = core;
				m_Wrist = car.CoordToLocal(Joint("RightHand"));
				m_SwitchAt = now;
				DebugCamera.CreateCamera();
				return "";
			}
			if (car.GetName() == "S105_LightBlue" && seat.m_sCompartment == "Passenger_r01")
			{
				m_WindshieldAt = now;
				return "";
			}
			return "PASS swings=" + m_Swings;
		}
		if (m_Swings < 2) return "pane broke without repeated strikes";
		vector muzzle[4];
		if (!player.GetWeaponManager().GetCurrentMuzzleTransform(muzzle)) return "missing muzzle";
		float inside = vector.Dot(muzzle[3] - m_Contact, m_Inward);
		float alignment = vector.Dot(camera[2], muzzle[2]);
		if (m_ReturnAt)
		{
			if (now - m_ReturnAt < 950) return "";
			if (!m_ADSAt)
			{
				if (!controller.IsWeaponRaised() || inside >= 0 || alignment < 0.98)
					return string.Format("slow return inside=%1 alignment=%2 obstruction=%3", inside, alignment, controller.GetObstructionAlpha());
				m_ADSAt = now;
			}
			if (now - m_ADSAt < 850) return "";
			BaseWeaponComponent weapon = player.GetWeaponManager().GetCurrentWeapon();
			if (!weapon) return "lost weapon";
			BaseMuzzleComponent barrel = weapon.GetCurrentMuzzle();
			if (!barrel) return "lost weapon";
			if (!m_FiredAt)
			{
				if (!SightsClear(controller, muzzle[3], inside, alignment) || !controller.CanFire())
					return string.Format("blocked sights ads=%1 inside=%2 alignment=%3 canFire=%4 aim=%5 collider=%6 ammo=%7", controller.IsWeaponADS(), inside, alignment, controller.CanFire(), m_Aim * Math.RAD2DEG, m_Trace.ColliderName, barrel.GetAmmoCount());
				m_Ammo = barrel.GetAmmoCount();
				m_FiredAt = now;
				return "";
			}
			if (now - m_FiredAt < 650) return "";
			if (barrel.GetAmmoCount() >= m_Ammo) return "no shot through opening";
			if (!SightsClear(controller, muzzle[3], inside, alignment)) return "lost sights after recoil";
			m_ADSAt = 0;
			keys.SetActionValue("CharacterWeaponADSHold", 0);
			if (!SelectSlot(2)) return "could not select pistol";
			m_SwitchAt = now;
			return "";
		}
		if (m_CaughtAt)
		{
			if (now - m_CaughtAt < 400) return "";
			float yawError = Math.MapAngle((actual[0] - m_Aim[0]) * Math.RAD2DEG);
			if (inside < 0 || Math.AbsFloat(yawError) > 3 || Math.AbsFloat(actual[1] - m_Aim[1]) > Math.DEG2RAD)
				return string.Format("stuck at sill wide=%1 actual=%2 requested=%3 inside=%4", m_WideTurn, actual * Math.RAD2DEG, m_Aim * Math.RAD2DEG, inside);
			if (m_WideTurn) m_ReturnAt = now;
			m_WideTurn = true;
			m_HeldEdge = false;
			m_CaughtAt = 0;
			m_ClearSince = now;
			m_Aim = m_Center;
			input.SetAimingAngles(m_Aim);
			return "";
		}
		if (m_FirstAimAt && now - m_FirstAimAt < 1450)
		{
			float held = now - m_FirstAimAt;
			if (held >= 650 && held < 900)
			{
				if (!SightsClear(controller, muzzle[3], inside, alignment))
					return string.Format("cannot sight after shatter ads=%1 inside=%2 alignment=%3", controller.IsWeaponADS(), inside, alignment);
				string sightGrip = Grip(false);
				if (!sightGrip.IsEmpty()) return "sights " + sightGrip;
				m_SawSights = true;
			}
			return "";
		}
		if (m_FirstAimAt && !m_SawSights) return "missed first sight check";
		if (m_WideTurn && now - m_ClearSince < 950) return "";
		if (!controller.IsWeaponRaised() || inside >= 0 || alignment < 0.98)
		{
			if (m_ClearSince && now - m_ClearSince >= 500)
				return string.Format("lost clearance at edge inside_m=%1 alignment=%2 requested=%3 actual=%4 held=%5 wide=%6", inside, alignment, m_Aim * Math.RAD2DEG, actual * Math.RAD2DEG, m_HeldEdge, m_WideTurn);
			if (now - m_LastSwing > 4000) return string.Format("blocked after break inside_m=%1 alignment=%2 obstruction=%3", inside, alignment, controller.GetWeaponObstructedState());
			m_ClearSince = 0;
			return "";
		}
		if (!m_ClearSince) m_ClearSince = now;
		if (now - m_ClearSince < 500) return "";
		string contact = CabContact(car, muzzle);
		if (!contact.IsEmpty()) return string.Format("at opening %1 crosses %2 aim=%3", contact, m_Collider, m_Aim * Math.RAD2DEG);
		string grip = Grip(false);
		if (!grip.IsEmpty()) return "at opening " + grip;
		if (!m_FirstAimAt)
		{
			string stock = Shoulder(camera[3]);
			if (!stock.IsEmpty()) return string.Format("%1 aim=%2", stock, m_Aim * Math.RAD2DEG);
			m_Center = m_Aim;
			m_FirstAimAt = now;
			return "";
		}
		// Two successive inputs must catch at the sill while the muzzle stays outside.
		if (actual[1] - m_Aim[1] > Math.DEG2RAD)
		{
			if (!m_HeldEdge)
			{
				vector requested[3];
				Math3D.AnglesToMatrix(m_Aim * Math.RAD2DEG, requested);
				// The catch moves the camera. Check the sill at both ends of the input sample.
				vector delta = requested[2].Multiply3(parent) * 1.5;
				vector start = m_TurnEye - parent[1] * 0.10;
				vector settled = camera[3] - parent[1] * 0.10;
				if (!Crosses(car, start, start + delta) && !Crosses(car, settled, settled + delta))
					return string.Format("aim stopped before reaching the frame requested=%1 actual=%2", m_Aim * Math.RAD2DEG, actual * Math.RAD2DEG);
				m_HeldEdge = true;
				// Keep turning into the sill as the camera settles off the first grazing angle.
				m_Aim[1] = actual[1] - 5 * Math.DEG2RAD;
				input.SetAimingAngles(m_Aim);
				return "";
			}
			m_CaughtAt = now;
			if (m_WideTurn)
			{
				vector seatWorld[4];
				seat.GetSeatTransform(seatWorld);
				m_Aim = Vector(seatWorld[2].InvMultiply3(parent).VectorToAngles()[0], 0, 0) * Math.DEG2RAD;
			}
		}
		else
		{
			if (m_HeldEdge) return "released at first contact";
			if (m_Aim[1] < -65 * Math.DEG2RAD) return "never caught at frame";
			m_TurnEye = camera[3];
			m_Aim[1] = m_Aim[1] - 2 * Math.DEG2RAD;
		}
		input.SetAimingAngles(m_Aim);
		return "";
	}
}
