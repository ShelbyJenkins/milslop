// The stock melee callback reports the attacker. Its collision result identifies the struck pane
// even when that weapon does too little damage to break it.
modded class SCR_MeleeComponent
{
	SCR_MeleeHitDataClass MS_GetWindowTestHit() { return m_MeleeHitData; }
}

class MS_SeatWindowMeleeTest
{
	protected static const ResourceName RIDER = "{A2276042DBCD71F6}Prefabs/Characters/STS_TestRifleman.et";
	// The test prefab inherits slot 0 from Character_US_Rifleman and adds another rifle in slot 1.
	protected static const ResourceName RIFLE = "{3E413771E1834D2F}Prefabs/Weapons/Rifles/M16/Rifle_M16A2.et";
	protected ref array<string> m_Seats = {"Passenger_r01", "Passenger_l02", "Passenger_r02"};
	protected ref map<HitZone, float> m_OtherPanes = new map<HitZone, float>();
	protected STS_WindowSeat m_Seat;
	protected IEntity m_Pane;
	protected DamageManagerComponent m_Damage;
	protected SCR_DamageManagerComponent m_StockDamage;
	protected ref SCR_DamageContext m_StockHit;
	protected SCR_MeleeComponent m_Melee;
	protected ChimeraCharacter m_Rider;
	protected int m_iCase, m_iCar, m_iSeat, m_iPresses, m_iHits;
	protected bool m_bSecondary = true;
	protected bool m_bHostParked, m_bStockApplied;
	protected string m_WrongContact;
	protected float m_fSeated, m_fHealthAtPress;
	protected float m_fStart, m_fNextBoard, m_fNextSwing, m_fHit, m_fInitialHealth, m_fCompareSince;
	protected vector m_vCenter, m_vNeutralHipRight;

	void MS_SeatWindowMeleeTest()
	{
		// Only this automated run replaces the random FFA kit with the manual world's rider.
		foreach (SCR_BasePlayerLoadout entry : GetGame().GetLoadoutManager().GetPlayerLoadouts())
		{
			SCR_PlayerLoadout kit = SCR_PlayerLoadout.Cast(entry);
			if (kit) kit.m_sLoadoutResource = RIDER;
		}
	}

	int GetCaseIndex() { return m_iCase; }
	int GetCarIndex() { return m_iCar; }

	void Stop()
	{
		if (m_Melee) m_Melee.GetOnMeleePerformed().Remove(OnHit);
		m_Melee = null;
		if (!Replication.IsServer())
		{
			GetGame().GetInputManager().SetActionValue("CharacterMelee", 0);
			GetGame().GetInputManager().SetActionValue("CharacterWeaponRaised", 0);
		}
	}

	protected void OnHit(IEntity attacker)
	{
		SCR_MeleeHitDataClass hit = m_Melee.MS_GetWindowTestHit();
		if (hit.m_Entity != m_Pane)
		{
			m_WrongContact = string.Format("expected %1, struck %2 collider=%3", m_Pane, hit.m_Entity, hit.m_iColliderIndex);
			return;
		}
		m_iHits++;
		m_fHit = attacker.GetWorld().GetWorldTime();
		if (!m_StockDamage || m_iHits != 1) return;
		// Preserve the hit while the animation callback owns it. Apply the independent stock
		// comparison in Tick on the main thread, as stock ProcessMeleeAttack does.
		IEntity stock = m_StockDamage.GetOwner();
		vector contact[3];
		contact[0] = stock.CoordToParent(m_Pane.CoordToLocal(hit.m_vHitPosition));
		contact[1] = stock.VectorToParent(m_Pane.VectorToLocal(hit.m_vHitDirection));
		contact[2] = stock.VectorToParent(m_Pane.VectorToLocal(hit.m_vHitNormal));
		HitZone zone = m_StockDamage.GetHitZoneByColliderID(hit.m_iColliderIndex);
		if (!zone) zone = m_StockDamage.GetDefaultHitZone();
		SCR_MeleeWeaponProperties melee = SCR_MeleeWeaponProperties.Cast(hit.m_Weapon.FindComponent(SCR_MeleeWeaponProperties));
		if (!melee)
		{
			m_WrongContact = "missing stock melee properties";
			return;
		}
		m_StockHit = new SCR_DamageContext(EDamageType.MELEE, melee.GetWeaponDamage(), contact, stock, zone, Instigator.CreateInstigator(attacker), hit.m_SurfaceProps, hit.m_iColliderIndex, hit.m_iNodeIndex);
		m_StockHit.damageSource = hit.m_Weapon;
		if (hit.m_Bayonet) m_StockHit.damageSource = hit.m_Bayonet;
		m_StockHit.damageEffect = new SCR_MeleeDamageEffect();
	}

	protected void CollectOtherPanes(IEntity parent)
	{
		for (IEntity child = parent.GetChildren(); child; child = child.GetSibling())
		{
			EntitySlotInfo slot = EntitySlotInfo.GetSlotInfo(child);
			if (child != m_Pane && slot)
			{
				string name = slot.GetSourceName();
				name.ToLower();
				if (name.Contains("glass") || name.Contains("window") || name.Contains("windshield"))
				{
					DamageManagerComponent damage = DamageManagerComponent.Cast(child.FindComponent(DamageManagerComponent));
					if (damage && damage.GetDefaultHitZone())
						m_OtherPanes.Set(damage.GetDefaultHitZone(), damage.GetDefaultHitZone().GetHealth());
				}
			}
			CollectOtherPanes(child);
		}
	}

	protected IEntity Part(IEntity parent, string name)
	{
		if (!parent) return null;
		SlotManagerComponent slots = SlotManagerComponent.Cast(parent.FindComponent(SlotManagerComponent));
		if (!slots) return null;
		EntitySlotInfo slot = slots.GetSlotByName(name);
		if (!slot) return null;
		return slot.GetAttachedEntity();
	}

	protected bool Prepare(Vehicle car, string seatName)
	{
		STS_VehicleComponent seats = STS_VehicleComponent.Find(car);
		if (!seats) return false;
		foreach (STS_Seat candidate : seats.GetSeats())
		{
			STS_WindowSeat fit = STS_WindowSeat.Cast(candidate);
			if (!fit || !fit.GetCompartment() || fit.GetCompartment().GetCompartmentName() != seatName) continue;
			m_Seat = fit;
			m_Pane = fit.GetWindow();
			if (m_Pane && m_bSecondary)
				m_Pane = Part(car, EntitySlotInfo.GetSlotInfo(m_Pane).GetSourceName() + "2");
			break;
		}
		if (!m_Pane) return false;
		DamageManagerComponent damage = DamageManagerComponent.Cast(m_Pane.FindComponent(DamageManagerComponent));
		Physics physics = m_Pane.GetPhysics();
		if (!damage || !damage.GetDefaultHitZone() || !physics || !physics.GetNumGeoms()) return false;
		m_Damage = damage;
		vector geom[4], lo, hi;
		physics.GetGeomTransform(0, geom);
		physics.GetGeomDirectBounds(0, lo, hi);
		vector point = (lo + hi) * 0.5;
		if (m_iCar == 0 && m_iSeat == 0 && !m_bSecondary) point[1] = Math.Lerp(lo[1], hi[1], 0.63);
		m_vCenter = point.Multiply4(geom);
		// The front quarter pane is triangular; its collider bounds include part of its frame.
		if (m_iCar == 0 && m_iSeat == 0 && m_bSecondary) m_vCenter[1] = m_vCenter[1] - 0.104;
		m_fInitialHealth = m_Damage.GetDefaultHitZone().GetHealth();
		m_OtherPanes.Clear();
		CollectOtherPanes(car);
		return true;
	}

	protected bool Fail(string vehicle, string why)
	{
		PrintFormat("MS_WINDOW_MELEE FAIL vehicle=%1 seat=%2 case=%3 reason=%4 presses=%5 exactHits=%6", vehicle, m_Seats[m_iSeat], m_iCase, why, m_iPresses, m_iHits, level: LogLevel.ERROR);
		return true;
	}

	protected bool IgnoreRiderEquipment(IEntity entity)
	{
		while (entity)
		{
			if (entity == m_Rider) return false;
			entity = entity.GetParent();
		}
		return true;
	}

	protected vector HipRight(Vehicle car)
	{
		Animation animation = m_Rider.GetAnimation();
		TNodeId index = animation.GetBoneIndex("Hips");
		vector hips[4];
		if (index == -1 || !animation.GetBoneMatrix(index, hips)) return vector.Zero;
		return car.VectorToLocal(m_Rider.VectorToParent(hips[0])).Normalized();
	}

	protected bool CanStrikePane(vector camera[4], float range, out float distance)
	{
		TraceParam trace = new TraceParam();
		trace.Start = camera[3];
		trace.End = trace.Start + camera[2] * range;
		trace.Flags = TraceFlags.WORLD | TraceFlags.ENTS;
		trace.LayerMask = EPhysicsLayerDefs.Projectile;
		trace.Exclude = m_Rider;
		float fraction = m_Rider.GetWorld().TraceMove(trace, IgnoreRiderEquipment);
		if (trace.TraceEnt != m_Pane) return false;
		distance = vector.Distance(m_Rider.EyePosition(), vector.Lerp(trace.Start, trace.End, fraction));
		return distance <= range;
	}

	// Client setup uses the same exterior entry and interior transfer as the normal seat actions.
	protected void Board(ChimeraCharacter player, SCR_CharacterControllerComponent controller, Vehicle car, float now)
	{
		if (now < m_fNextBoard || controller.IsChangingItem()) return;
		m_fNextBoard = now + 850;
		CompartmentAccessComponent access = player.GetCompartmentAccessComponent();
		if (access.IsGettingIn() || access.IsGettingOut() || controller.STS_IsLeaving()) return;
		BaseCompartmentSlot destination = m_Seat.GetCompartment();
		STS_Seat current = controller.STS_GetSeat();
		if (current)
		{
			if (current.GetVehicle() == car && !m_bSecondary) controller.STS_Board(destination);
			else controller.STS_GetOff();
			return;
		}
		if (access.IsInCompartment()) return;
		vector seat[4];
		m_Seat.GetSeatTransform(seat);
		vector local = car.CoordToLocal(seat[3]);
		if (local[0] < 0) local[0] = -1.9; else local[0] = 1.9;
		local[1] = 0.1;
		vector approach = car.CoordToParent(local);
		if (vector.Distance(player.GetOrigin(), approach) > 0.8)
		{
			SCR_Global.TeleportLocalPlayer(approach);
			return;
		}
		SCR_GetInUserAction action = SCR_GetInUserAction.Cast(destination.GetGetInAction());
		if (!action) return;
		action.SetCompartmentDoorInfoIndex(destination.PickDoorIndexForPoint(player.GetOrigin()));
		if (action.CanBeShownScript(player) && action.CanBePerformedScript(player))
			action.PerformAction(destination.GetOwner(), player);
	}

	bool Tick(Vehicle car, string vehicle, int authorityPassed, Vehicle stock)
	{
		float now = GetGame().GetWorld().GetWorldTime();
		string seatName = m_Seats[m_iSeat];
		bool armored = vehicle == "MS_M1025_Hardtop";
		if (!m_fStart) m_fStart = now;
		if (now - m_fStart > 90000) return Fail(vehicle, "timed out waiting for the seat or glass");
		if (Replication.IsServer() && !m_bHostParked)
		{
			if (!SCR_PlayerController.GetLocalControlledEntity()) return false;
			IEntity spawn = GetGame().GetWorld().FindEntityByName("MS_VanillaSeatsSpawn");
			if (!spawn) return Fail(vehicle, "missing lineup spawn");
			m_bHostParked = SCR_Global.TeleportLocalPlayer(spawn.GetOrigin() + "0 0 85");
			return false;
		}
		if (!car || (!m_Damage && !Prepare(car, seatName))) return false;
		if (m_fInitialHealth <= 0 || m_OtherPanes.Count() < 2) return Fail(vehicle, "missing intact target or neighboring panes");
		if (armored && !m_StockDamage)
		{
			IEntity match = Part(Part(stock, "Roof"), EntitySlotInfo.GetSlotInfo(m_Pane).GetSourceName());
			if (!match) return false;
			m_StockDamage = SCR_DamageManagerComponent.GetDamageManager(match);
			if (!m_StockDamage || m_StockDamage.GetDefaultHitZone().GetHealth() != m_fInitialHealth)
				return Fail(vehicle, "missing matching pristine stock pane");
		}
		foreach (HitZone other, float initial : m_OtherPanes)
			if (!other || other.GetHealth() != initial) return Fail(vehicle, "a different pane changed health");

		bool shattered = m_Damage.GetState() == EDamageState.DESTROYED;
		float health = m_Damage.GetDefaultHitZone().GetHealth();
		if (Replication.IsServer())
		{
			if (!m_WrongContact.IsEmpty()) return Fail(vehicle, m_WrongContact);
			ChimeraCharacter striker = ChimeraCharacter.Cast(m_Seat.GetSlot().GetAttachedEntity());
			if (!striker) return false;
			if (!m_Melee)
			{
				m_Melee = SCR_MeleeComponent.Cast(striker.FindComponent(SCR_MeleeComponent));
				if (!m_Melee) return Fail(vehicle, "rider lacks native melee component");
				m_Melee.GetOnMeleePerformed().Insert(OnHit);
			}
			if (m_StockHit)
			{
				m_StockDamage.HandleDamage(m_StockHit);
				m_StockHit = null;
				m_bStockApplied = true;
			}
			if (armored && !m_bStockApplied) return false;
			if (armored && m_iHits != 1) return Fail(vehicle, "expected one native armored-pane contact");
			if (!m_iHits || (!armored && !shattered) || now - m_fHit < 500) return false;
		}
		else
		{
			if (!m_Rider)
			{
				m_Rider = ChimeraCharacter.Cast(SCR_PlayerController.GetLocalControlledEntity());
				if (!m_Rider) return false;
				ResourceName prefab = m_Rider.GetPrefabData().GetPrefabName();
				if (prefab != RIDER) return Fail(vehicle, "unexpected rider " + prefab);
			}
			SCR_CharacterControllerComponent controller = SCR_CharacterControllerComponent.Cast(m_Rider.GetCharacterController());
			CameraHandlerComponent handler = controller.GetCameraHandlerComponent();
			if (handler.IsInThirdPerson()) handler.SetThirdPerson(false);
			vector point = m_Pane.CoordToParent(m_vCenter);
			if (controller.STS_GetSeat() != m_Seat || m_Seat.GetSlot().GetAttachedEntity() != m_Rider)
			{
				Board(m_Rider, controller, car, now);
				return false;
			}
			if (controller.IsChangingItem() || handler.IsCameraBlending() || !CharacterCamera1stPerson.Cast(handler.GetCurrentCamera())) return false;
			BaseWeaponComponent held = m_Rider.GetWeaponManager().GetCurrentWeapon();
			if (!held) return false;
			ResourceName item = held.GetOwner().GetPrefabData().GetPrefabName();
			if (item != RIFLE) return Fail(vehicle, "unexpected item " + item);
			SCR_MeleeWeaponProperties melee = SCR_MeleeWeaponProperties.Cast(held.GetOwner().FindComponent(SCR_MeleeWeaponProperties));
			if (!melee || melee.GetWeaponDamage() <= 0 || melee.GetWeaponRange() <= 0) return Fail(vehicle, "missing melee properties");
			vector parent[4];
			m_Rider.GetAnimationComponent().PhysicsGetParentTransform(parent);
			CharacterInputContext input = controller.GetInputContext();
			InputManager bindings = GetGame().GetInputManager();
			bool raised = vehicle != "S105_LightBlue" || m_bSecondary;
			bindings.SetActionValue("CharacterWeaponRaised", raised);
			// Releasing the raise key leaves the weapon up after the quarter-pane strike.
			if (!raised) input.SetRaiseWeapon(false);
			vector seatWorld[4];
			m_Seat.GetSeatTransform(seatWorld);
			float heading = seatWorld[2].InvMultiply3(parent).VectorToAngles()[0];
			if (!m_fSeated) m_fSeated = now;
			if (m_bSecondary && m_vNeutralHipRight == vector.Zero)
			{
				input.SetAimingAngles(Vector(Math.MapAngle(heading), 0, 0) * Math.DEG2RAD);
				if (now - m_fSeated < 1500 || !controller.IsWeaponRaised()) return false;
				m_vNeutralHipRight = HipRight(car);
				if (m_vNeutralHipRight == vector.Zero) return Fail(vehicle, "missing neutral Hips bone");
				m_fSeated = now;
			}
			if (m_bSecondary && now - m_fSeated < 1500)
			{
				float side = 90;
				if (seatName == "Passenger_l02") side = -90;
				input.SetAimingAngles(Vector(heading + side, 0, 0) * Math.DEG2RAD);
				return false;
			}
			vector camera[4];
			car.GetWorld().GetCurrentCamera(camera);
			vector aim = vector.Direction(camera[3], point).InvMultiply3(parent).VectorToAngles();
			float yaw = Math.MapAngle(aim[0] - heading);
			aim[0] = heading + Math.Clamp(yaw, -m_Seat.m_fAimYawLimit, m_Seat.m_fAimYawLimit);
			input.SetAimingAngles(Vector(Math.MapAngle(aim[0]), Math.MapAngle(aim[1]), 0) * Math.DEG2RAD);
			if (!m_fNextSwing) m_fNextSwing = now + 1100;
			bool confirmed = m_iPresses > 0 && authorityPassed > m_iCase && (armored || shattered);
			if (!confirmed)
			{
				if (now < m_fNextSwing)
				{
					bindings.SetActionValue("CharacterMelee", m_iPresses > 0 && m_fNextSwing - now > 1150);
					return false;
				}
				if (!m_iPresses && health != m_fInitialHealth) return Fail(vehicle, "target changed before the first press");
				// A normal pane can take several hits. Never send another press to cover a miss.
				if (m_iPresses && (armored || shattered || health >= m_fHealthAtPress))
				{
					if (now - m_fNextSwing > 2000) return Fail(vehicle, string.Format("unconfirmed swing health=%1 before=%2 authority=%3", health, m_fHealthAtPress, authorityPassed));
					return false;
				}
				float viewYaw = Math.MapAngle(camera[2].InvMultiply3(parent).VectorToAngles()[0] - heading);
				float distance;
				if (controller.IsWeaponRaised() != raised || !CanStrikePane(camera, melee.GetWeaponRange(), distance))
				{
					if (now - m_fNextSwing > 3000)
						return Fail(vehicle, string.Format("could not sight pane %1 targetYaw=%2 viewYaw=%3 raised=%4", EntitySlotInfo.GetSlotInfo(m_Pane).GetSourceName(), yaw, viewYaw, controller.IsWeaponRaised()));
					return false;
				}
				if (m_bSecondary && !m_iPresses)
				{
					vector hipRight = HipRight(car);
					if (hipRight == vector.Zero) return Fail(vehicle, "missing aimed Hips bone");
					float drift = Math.Acos(Math.Clamp(vector.Dot(m_vNeutralHipRight, hipRight), -1, 1)) * Math.RAD2DEG;
					if (drift > 5) return Fail(vehicle, string.Format("hips rotated %1 degrees at viewYaw=%2", drift, viewYaw));
				}
				m_iPresses++;
				if (m_iPresses == 1)
					PrintFormat("MS_WINDOW_MELEE SWING seat=%1 pane=%2 range=%3 viewYaw=%4 raised=%5 item=%6 damage=%7", seatName, EntitySlotInfo.GetSlotInfo(m_Pane).GetSourceName(), distance, viewYaw, raised, item, melee.GetWeaponDamage());
				m_fHealthAtPress = health;
				m_fNextSwing = now + 1300;
				bindings.SetActionValue("CharacterMelee", 1);
				return false;
			}
		}
		if (armored)
		{
			float stockHealth = m_StockDamage.GetDefaultHitZone().GetHealth();
			if (shattered || m_StockDamage.GetState() == EDamageState.DESTROYED) return Fail(vehicle, "one swing destroyed armored glass");
			if (Math.AbsFloat(health - stockHealth) > 0.01)
			{
				if (!m_fCompareSince) m_fCompareSince = now;
				if (now - m_fCompareSince < 1800) return false;
				return Fail(vehicle, string.Format("armored glass health %1 versus stock %2", health, stockHealth));
			}
		}
		else
		{
			int expected = 3;
			if (vehicle == "MS_M998_Covered" || vehicle == "MS_M998_CoveredLong") expected = 2;
			if ((Replication.IsServer() && m_iHits != expected) || (!Replication.IsServer() && m_iPresses != expected))
				return Fail(vehicle, "expected strikes=" + expected);
		}
		PrintFormat("MS_WINDOW_MELEE PASS vehicle=%1 seat=%2 pane=%3 health=%4/%5 bystanders=%6 exactHits=%7 presses=%8", vehicle, seatName, EntitySlotInfo.GetSlotInfo(m_Pane).GetSourceName(), health, m_fInitialHealth, m_OtherPanes.Count(), m_iHits, m_iPresses);
		Stop();
		m_Seat = null;
		m_Damage = null;
		m_StockDamage = null;
		m_bStockApplied = false;
		m_fCompareSince = 0;
		m_Pane = null;
		m_fStart = 0;
		m_fNextSwing = 0;
		m_fSeated = 0;
		m_vNeutralHipRight = vector.Zero;
		m_iHits = 0;
		m_iPresses = 0;
		m_iCase++;
		if (vehicle == "S105_LightBlue")
		{
			if (m_bSecondary) { m_bSecondary = false; return false; }
			m_bSecondary = true;
		}
		m_iSeat++;
		if (m_iSeat < m_Seats.Count()) return false;
		m_iSeat = 0;
		m_iCar++;
		m_bSecondary = false;
		if (!armored) return false;
		PrintFormat("MS_WINDOW_MELEE COMPLETE server=%1 cases=%2", Replication.IsServer(), m_iCase);
		return true;
	}
}
