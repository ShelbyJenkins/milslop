//! Opt-in, passive force/contact recording from an existing helicopter in the demo deck world.
class CBMC_HeliLoadCheck : CBMC_Check
{
	protected static CBMC_HeliLoadCheck s_Active;
	protected Vehicle m_Vehicle;
	protected VehicleBaseSimulation m_Simulation;
	protected ref FileHandle m_Data;
	protected ref FileHandle m_TimingData;
	protected ref FileHandle m_ContactData;
	protected ref array<IEntity> m_ContactOwners = {};
	protected ref array<IEntity> m_AddedContactMasks = {};
	protected ref array<string> m_TimingPhases = {};
	protected int m_iTimingRows;
	protected int m_iContactRows;
	protected int m_iBoatContactRows;
	protected int m_iBoatHeliContactRows;
	protected bool m_bSupportSurfaceRecorded;
	protected float m_fTime;
	protected vector m_vBeforeForce;
	protected vector m_vBeforeVelocity;
	protected vector m_vNormal;
	protected float m_fContactImpulse;
	protected int m_iContacts;
	protected int m_iBoatContacts;
	protected int m_iBoatHeliContacts;
	protected int m_iBoatChildContacts;
	protected float m_fBoatContactImpulse;
	protected float m_fBoatHeliContactImpulse;
	protected int m_iSteps;

	static bool IsSelected()
	{
		string name;
		return System.GetCLIParam("cbmCheck", name) && name == "heli-load";
	}

	override protected float GetCalmSeconds()
	{
		return 0;
	}

	override protected void CalmSea()
	{
		// This recorder observes the authored world without changing its sea.
	}

	override protected void Begin()
	{
		m_Vehicle = Vehicle.Cast(m_World.FindEntityByName("CBM_Deck_Huey_03"));
		if (!m_Vehicle || !m_Vehicle.GetPhysics()) { Fail("existing_helicopter_missing"); return; }
		m_Simulation = VehicleBaseSimulation.Cast(m_Vehicle.FindComponent(VehicleBaseSimulation));
		if (!m_Simulation) { Fail("vehicle_simulation_missing"); return; }
		m_Data = FileIO.OpenFile("$profile:heli-load.csv", FileMode.WRITE);
		if (!m_Data) { Fail("measurement_file"); return; }
		m_Data.WriteLine("step,t,dt,mass,grounded,normal_x,normal_y,normal_z,pre_fx,pre_fy,pre_fz,post_fx,post_fy,post_fz,pre_vx,pre_vy,pre_vz,post_vx,post_vy,post_vz,sim_ax,sim_ay,sim_az,g_x,g_y,g_z,contact_count,contact_impulse_normal,local_x,local_y,local_z,boat_vy,boat_contact_count,boat_contact_impulse_normal,boat_heli_contact_count,boat_heli_contact_impulse_normal,boat_child_contact_count");
		m_TimingData = FileIO.OpenFile("$profile:heli-load-timing.csv", FileMode.WRITE);
		if (!m_TimingData) { Fail("timing_measurement_file"); return; }
		m_TimingData.WriteLine("seq,step,t,world_ms,phase,point,dt,normal_x,normal_y,normal_z,heli_mass,heli_grounded,heli_fx,heli_fy,heli_fz,heli_tx,heli_ty,heli_tz,heli_vx,heli_vy,heli_vz,boat_mass,boat_fx,boat_fy,boat_fz,boat_tx,boat_ty,boat_tz,boat_vx,boat_vy,boat_vz");
		m_ContactData = FileIO.OpenFile("$profile:heli-load-contacts.csv", FileMode.WRITE);
		if (!m_ContactData) { Fail("contact_measurement_file"); return; }
		m_ContactData.WriteLine("seq,step,t,world_ms,route,owner,other,owner_group,other_group,physics1,physics2,physics1_group,physics2_group,shape1,shape2,impulse,normal_x,normal_y,normal_z,normal_dot_deck,projected_impulse_magnitude,position_x,position_y,position_z,deck_x,deck_y,deck_z,relative_normal_before,relative_normal_after,heli_grounded");
		World world = GetGame().GetWorld();
		if (!world || !world.FindSystem(VehicleSimulationSystem) || !world.FindSystem(VehiclePostSimulationSystem) || !world.FindSystem(BuoyancySystem))
		{
			Fail("native_timing_system_missing");
			return;
		}
		array<typename> readers = {CBMC_HeliLoadBeforeVehicle, CBMC_HeliLoadAfterVehicle, CBMC_HeliLoadBeforeVehiclePost, CBMC_HeliLoadAfterVehiclePost, CBMC_HeliLoadBeforeBuoyancy, CBMC_HeliLoadAfterBuoyancy};
		foreach (typename reader : readers)
		{
			if (!world.FindSystem(reader)) { Fail("timing_reader_missing_" + reader.ToString()); return; }
		}
		FileHandle owners = FileIO.OpenFile("$profile:heli-load-contact-owners.csv", FileMode.WRITE);
		if (!owners) { Fail("contact_owners_file"); return; }
		owners.WriteLine("group,entity,parent,physics,dynamic,mass,mask_before,mask_after,direct_callback");
		WatchContactTree(m_Boat, owners);
		int boatOwners = m_ContactOwners.Count();
		WatchContactTree(m_Vehicle, owners);
		owners.Close();
		s_Active = this;
		Log(string.Format("event=contact_watch boat_entities=%1 heli_entities=%2 added_masks=%3", boatOwners, m_ContactOwners.Count() - boatOwners, m_AddedContactMasks.Count()));
		Log(string.Format("event=load_setup entity=%1 mass=%2 gravity=%3", m_Vehicle.GetName(), m_Vehicle.GetPhysics().GetMass(), Physics.VGravity));
	}

	override protected void Update(float t, float timeSlice)
	{
		m_fTime = t;
		if (!m_Vehicle || !m_Vehicle.GetPhysics()) { Fail("helicopter_missing"); return; }
		if (!m_bSupportSurfaceRecorded && t >= 5)
		{
			RecordSupportSurface(t);
			m_bSupportSurfaceRecorded = true;
		}
		// Include the authored fleet's later impacts to verify callback delivery as well as parked support.
		if (t >= 102)
		{
			Case("physics_samples_collected", m_iSteps > 0, string.Format("steps=%1", m_iSteps));
			Case("timing_hooks_collected", m_TimingPhases.Count() == 6, string.Format("hooks=%1 rows=%2", m_TimingPhases.Count(), m_iTimingRows));
			Log(string.Format("event=contact_recording rows=%1 boat_rows=%2 boat_heli_rows=%3", m_iContactRows, m_iBoatContactRows, m_iBoatHeliContactRows));
			Finish();
		}
	}

	static void BeforePhysics(IEntity owner, float dt)
	{
		if (s_Active && !s_Active.m_bFinished && owner == s_Active.m_Boat) s_Active.WriteTiming("BoatEntitySimulate", -1, dt);
		if (!s_Active || s_Active.m_bFinished || owner != s_Active.m_Vehicle || !s_Active.m_Data) return;
		Physics body = owner.GetPhysics();
		vector deck[4];
		s_Active.m_Boat.GetPhysics().GetDirectWorldTransform(deck);
		s_Active.m_vNormal = deck[1];
		s_Active.m_vBeforeForce = body.GetTotalForce();
		s_Active.m_vBeforeVelocity = body.GetVelocity();
		s_Active.WriteTiming("EntitySimulate", -1, dt);
	}

	static void ContactSample(IEntity owner, IEntity other, Contact contact)
	{
		if (!s_Active || s_Active.m_bFinished || !s_Active.m_ContactData) return;
		s_Active.RecordContact(owner, other, contact);
	}

	protected void WatchContactTree(IEntity entity, FileHandle owners)
	{
		if (!entity || m_ContactOwners.Contains(entity)) return;
		m_ContactOwners.Insert(entity);
		int before = entity.GetEventMask();
		// Native GenericEntity cannot be modded. Descendants are resolved as contact counterparts;
		// the supported direct callback is on Vehicle (including the ship).
		bool directCallback = Vehicle.Cast(entity) != null;
		if (directCallback)
		{
			if (!(before & EntityEvent.CONTACT)) m_AddedContactMasks.Insert(entity);
			entity.SetEventMask(EntityEvent.CONTACT);
		}
		Physics body = entity.GetPhysics();
		bool dynamic;
		float mass;
		string bodyName = "none";
		if (body) { bodyName = body.ToString(); dynamic = body.IsDynamic(); mass = body.GetMass(); }
		string row = EntityGroup(entity) + "," + EntityCsv(entity) + "," + EntityCsv(entity.GetParent()) + "," + CsvText(bodyName);
		row += string.Format(",%1,%2,%3,%4,%5", dynamic, mass, before, entity.GetEventMask(), directCallback);
		owners.WriteLine(row);
		IEntity child = entity.GetChildren();
		while (child) { WatchContactTree(child, owners); child = child.GetSibling(); }
	}

	//! Identify the collider below the settled helicopter without changing either body.
	protected void RecordSupportSurface(float t)
	{
		vector deck[4];
		m_Boat.GetPhysics().GetDirectWorldTransform(deck);
		TraceParam trace = new TraceParam();
		trace.Start = m_Vehicle.GetOrigin() + deck[1];
		trace.End = m_Vehicle.GetOrigin() - deck[1] * 5;
		trace.Flags = TraceFlags.ENTS;
		float fraction = m_World.TraceMove(trace, ExcludeHelicopter);
		Log(string.Format("event=deck_contact_surface t=%1 fraction=%2 grounded=%3 hit_group=%4 hit_is_ship=%5 entity=%6", t, fraction, m_Simulation.HasAnyGroundContact(), EntityGroup(trace.TraceEnt), trace.TraceEnt == m_Boat, EntityCsv(trace.TraceEnt)));
	}

	protected bool ExcludeHelicopter(notnull IEntity entity)
	{
		return EntityGroup(entity) != "heli";
	}

	//! Resolve descendants at the time of the contact, so detached parts are not treated as deck.
	protected string EntityGroup(IEntity entity)
	{
		while (entity)
		{
			if (entity == m_Boat) return "boat";
			if (entity == m_Vehicle) return "heli";
			entity = entity.GetParent();
		}
		return "other";
	}

	protected string PhysicsGroup(Physics body)
	{
		if (!body) return "none";
		if (body == m_Boat.GetPhysics()) return "boat";
		if (body == m_Vehicle.GetPhysics()) return "heli";
		foreach (IEntity entity : m_ContactOwners)
		{
			if (entity && entity.GetPhysics() == body) return EntityGroup(entity);
		}
		return "other";
	}

	protected static string CsvText(string value)
	{
		value.Replace("\"", "\"\"");
		return "\"" + value + "\"";
	}

	protected static string EntityCsv(IEntity entity)
	{
		if (!entity) return CsvText("none");
		return CsvText(entity.ToString());
	}

	protected void RecordContact(IEntity owner, IEntity other, Contact contact)
	{
		string ownerGroup = EntityGroup(owner);
		string otherGroup = EntityGroup(other);
		string body1Group = PhysicsGroup(contact.Physics1);
		string body2Group = PhysicsGroup(contact.Physics2);
		bool hasBoat = ownerGroup == "boat" || otherGroup == "boat" || body1Group == "boat" || body2Group == "boat";
		bool hasHeli = ownerGroup == "heli" || otherGroup == "heli" || body1Group == "heli" || body2Group == "heli";
		if (!hasBoat && !hasHeli) return;
		vector deck[4];
		m_Boat.GetPhysics().GetDirectWorldTransform(deck);
		float projection = vector.Dot(contact.Normal, deck[1]);
		float projectedImpulse = contact.Impulse * Math.AbsFloat(projection);
		// Keep the two recipients separate: summing both would count each physical contact twice.
		if (ownerGroup == "heli" && hasBoat)
		{
			m_iContacts++;
			m_fContactImpulse += projectedImpulse;
		}
		if (ownerGroup == "boat")
		{
			m_iBoatContacts++;
			m_iBoatContactRows++;
			m_fBoatContactImpulse += projectedImpulse;
			if (owner != m_Boat) m_iBoatChildContacts++;
			if (hasHeli)
			{
				m_iBoatHeliContacts++;
				m_iBoatHeliContactRows++;
				m_fBoatHeliContactImpulse += projectedImpulse;
			}
		}
		m_iContactRows++;
		string body1 = "none";
		string body2 = "none";
		if (contact.Physics1) body1 = contact.Physics1.ToString();
		if (contact.Physics2) body2 = contact.Physics2.ToString();
		string row = string.Format("%1,%2,%3,%4,entity,", m_iContactRows, m_iSteps, (m_World.GetWorldTime() / 1000 - m_fBegin).ToString(-1, 6), m_World.GetWorldTime().ToString(-1, 6));
		row += EntityCsv(owner) + "," + EntityCsv(other) + "," + ownerGroup + "," + otherGroup + "," + CsvText(body1) + "," + CsvText(body2) + "," + body1Group + "," + body2Group;
		row += string.Format(",%1,%2,%3,", contact.ShapeIndex1, contact.ShapeIndex2, contact.Impulse.ToString(-1, 6));
		row += CsvVector(contact.Normal) + "," + projection.ToString(-1, 6) + "," + projectedImpulse.ToString(-1, 6) + "," + CsvVector(contact.Position) + "," + CsvVector(m_Boat.CoordToLocal(contact.Position));
		row += "," + contact.GetRelativeNormalVelocityBefore().ToString(-1, 6) + "," + contact.GetRelativeNormalVelocityAfter().ToString(-1, 6) + "," + m_Simulation.HasAnyGroundContact();
		m_ContactData.WriteLine(row);
	}

	static void AfterPhysics(IEntity owner, float dt)
	{
		if (s_Active && !s_Active.m_bFinished && owner == s_Active.m_Boat) s_Active.WriteTiming("BoatEntityPostSimulate", -1, dt);
		if (!s_Active || s_Active.m_bFinished || owner != s_Active.m_Vehicle || !s_Active.m_Data || dt <= 0) return;
		s_Active.After(dt);
		s_Active.WriteTiming("EntityPostSimulate", -1, dt);
	}

	//! Ordered world-system observations use the same two bodies as the existing recorder.
	static void TimingSample(World world, string phase, WorldSystemPoint point, float dt)
	{
		if (!s_Active || s_Active.m_bFinished || world != s_Active.m_World || !s_Active.m_TimingData) return;
		if (!s_Active.m_TimingPhases.Contains(phase)) s_Active.m_TimingPhases.Insert(phase);
		s_Active.WriteTiming(phase, point, dt);
	}

	protected void WriteTiming(string phase, int point, float dt)
	{
		if (!m_TimingData || !m_Vehicle || !m_Boat) return;
		Physics heli = m_Vehicle.GetPhysics();
		Physics boat = m_Boat.GetPhysics();
		if (!heli || !boat) return;
		vector deck[4];
		boat.GetDirectWorldTransform(deck);
		m_iTimingRows++;
		string row = string.Format("%1,%2,%3,%4,%5,%6,%7,", m_iTimingRows, m_iSteps, (m_World.GetWorldTime() / 1000 - m_fBegin).ToString(-1, 6), m_World.GetWorldTime().ToString(-1, 6), phase, point, dt.ToString(-1, 6));
		row += CsvVector(deck[1]) + "," + heli.GetMass().ToString(-1, 6) + "," + m_Simulation.HasAnyGroundContact() + ",";
		row += CsvVector(heli.GetTotalForce()) + "," + CsvVector(heli.GetTotalTorque()) + "," + CsvVector(heli.GetVelocity()) + ",";
		row += boat.GetMass().ToString(-1, 6) + "," + CsvVector(boat.GetTotalForce()) + "," + CsvVector(boat.GetTotalTorque()) + "," + CsvVector(boat.GetVelocity());
		m_TimingData.WriteLine(row);
	}

	protected static string CsvVector(vector v)
	{
		return v[0].ToString(-1, 6) + "," + v[1].ToString(-1, 6) + "," + v[2].ToString(-1, 6);
	}

	protected void After(float dt)
	{
		Physics body = m_Vehicle.GetPhysics();
		m_iSteps++;
		string row = string.Format("%1,%2,%3,%4,%5,", m_iSteps, m_fTime.ToString(-1, 6), dt.ToString(-1, 6), body.GetMass().ToString(-1, 6), m_Simulation.HasAnyGroundContact());
		row += CsvVector(m_vNormal) + "," + CsvVector(m_vBeforeForce) + "," + CsvVector(body.GetTotalForce()) + ",";
		row += CsvVector(m_vBeforeVelocity) + "," + CsvVector(body.GetVelocity()) + "," + CsvVector(m_Simulation.GetAcceleration()) + "," + CsvVector(m_Simulation.GetGForce()) + ",";
		row += string.Format("%1,%2", m_iContacts, m_fContactImpulse.ToString(-1, 6));
		row += "," + CsvVector(m_Boat.CoordToLocal(m_Vehicle.GetOrigin())) + "," + m_Boat.GetPhysics().GetVelocity()[1].ToString(-1, 6);
		row += string.Format(",%1,%2,%3,%4,%5", m_iBoatContacts, m_fBoatContactImpulse.ToString(-1, 6), m_iBoatHeliContacts, m_fBoatHeliContactImpulse.ToString(-1, 6), m_iBoatChildContacts);
		m_Data.WriteLine(row);
		m_iContacts = 0;
		m_fContactImpulse = 0;
		m_iBoatContacts = 0;
		m_iBoatHeliContacts = 0;
		m_iBoatChildContacts = 0;
		m_fBoatContactImpulse = 0;
		m_fBoatHeliContactImpulse = 0;
	}

	override protected void End()
	{
		if (m_Data) { m_Data.Close(); m_Data = null; }
		if (m_TimingData) { m_TimingData.Close(); m_TimingData = null; }
		if (m_ContactData) { m_ContactData.Close(); m_ContactData = null; }
		s_Active = null;
		foreach (IEntity entity : m_AddedContactMasks)
		{
			if (entity) entity.ClearEventMask(EntityEvent.CONTACT);
		}
		m_bFinished = true;
	}
}

//! Trials-only observation hooks, enabled solely for the explicitly requested measurement.
modded class Vehicle
{
	override void EOnInit(IEntity owner)
	{
		super.EOnInit(owner);
		if (!SCR_Global.IsEditMode() && (CBMC_HeliLoadCheck.IsSelected() || CBMC_DeckLockCheck.IsSelected())) SetEventMask(EntityEvent.SIMULATE | EntityEvent.POSTSIMULATE | EntityEvent.CONTACT);
	}
	override void EOnSimulate(IEntity owner, float timeSlice)
	{
		super.EOnSimulate(owner, timeSlice);
		CBMC_HeliLoadCheck.BeforePhysics(owner, timeSlice);
		CBMC_WheelFrameCheck.VehicleSimulate(owner, timeSlice);
		CBMC_DeckFrameCheck.VehicleSimulate(owner, timeSlice);
		CBMC_DeckLockCheck.VehicleSimulate(owner, timeSlice);
		CBMC_DeckBenchCheck.ShipSimulate(owner, timeSlice);
	}
	override void EOnPostSimulate(IEntity owner, float timeSlice)
	{
		super.EOnPostSimulate(owner, timeSlice);
		CBMC_HeliLoadCheck.AfterPhysics(owner, timeSlice);
		CBMC_WheelFrameCheck.VehiclePostSimulate(owner, timeSlice);
		CBMC_DeckFrameCheck.VehiclePostSimulate(owner, timeSlice);
	}
	override void EOnContact(IEntity owner, IEntity other, Contact contact)
	{
		super.EOnContact(owner, other, contact);
		CBMC_HeliLoadCheck.ContactSample(owner, other, contact);
	}
}

//! The native systems do not expose their update points, so observe every recurring point.
//! Readers bracket each target; the physics point explicitly orders vehicle then buoyancy.
class CBMC_HeliLoadTimingSystem : GameSystem
{
	override static void InitInfo(WorldSystemInfo outInfo)
	{
		outInfo.SetAbstract(true).SetUnique(false);
	}

	protected static void Configure(WorldSystemInfo info, typename target, bool before)
	{
		info.SetAbstract(false);
		info.AddExecuteAfter(FuelConsumptionSystem, WorldSystemPoint.SimulatePhysics);
		for (int point = WorldSystemPoint.FrameStartBegin; point <= WorldSystemPoint.AfterPostSimulation; point++)
		{
			info.AddPoint(point);
			if (before) info.AddExecuteBefore(target, point);
			else info.AddExecuteAfter(target, point);
		}
	}

	override protected void OnUpdatePoint(WorldUpdatePointArgs args)
	{
		CBMC_HeliLoadCheck.TimingSample(GetWorld(), Type().ToString(), args.GetPoint(), args.GetTimeSliceSeconds());
	}
}

class CBMC_HeliLoadBeforeVehicle : CBMC_HeliLoadTimingSystem
{
	override static void InitInfo(WorldSystemInfo outInfo)
	{
		super.InitInfo(outInfo);
		Configure(outInfo, VehicleSimulationSystem, true);
	}
}

class CBMC_HeliLoadAfterVehicle : CBMC_HeliLoadTimingSystem
{
	override static void InitInfo(WorldSystemInfo outInfo)
	{
		super.InitInfo(outInfo);
		Configure(outInfo, VehicleSimulationSystem, false);
		// Keep this reader between the vehicle and buoyancy stages in ChimeraSystemsConfig.
		outInfo.AddExecuteBefore(BuoyancySystem, WorldSystemPoint.SimulatePhysics);
	}
}

class CBMC_HeliLoadBeforeVehiclePost : CBMC_HeliLoadTimingSystem
{
	override static void InitInfo(WorldSystemInfo outInfo)
	{
		super.InitInfo(outInfo);
		Configure(outInfo, VehiclePostSimulationSystem, true);
	}
}

class CBMC_HeliLoadAfterVehiclePost : CBMC_HeliLoadTimingSystem
{
	override static void InitInfo(WorldSystemInfo outInfo)
	{
		super.InitInfo(outInfo);
		Configure(outInfo, VehiclePostSimulationSystem, false);
	}
}

class CBMC_HeliLoadBeforeBuoyancy : CBMC_HeliLoadTimingSystem
{
	override static void InitInfo(WorldSystemInfo outInfo)
	{
		super.InitInfo(outInfo);
		Configure(outInfo, BuoyancySystem, true);
		outInfo.AddExecuteAfter(VehicleSimulationSystem, WorldSystemPoint.SimulatePhysics);
	}
}

class CBMC_HeliLoadAfterBuoyancy : CBMC_HeliLoadTimingSystem
{
	override static void InitInfo(WorldSystemInfo outInfo)
	{
		super.InitInfo(outInfo);
		Configure(outInfo, BuoyancySystem, false);
	}
}
