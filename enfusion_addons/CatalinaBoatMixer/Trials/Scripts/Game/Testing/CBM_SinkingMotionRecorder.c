//! Buffered phase/contact samples for the existing sinking fixture.
modded class Vehicle
{
	override void EOnContact(IEntity owner, IEntity other, Contact contact)
	{
		super.EOnContact(owner, other, contact);
		CBM_SinkingTrialComponent.RecordContact(owner, other, contact);
	}
}

modded class CBMC_HeliLoadTimingSystem
{
	override protected void OnUpdatePoint(WorldUpdatePointArgs args)
	{
		FuelConsumptionSystem motion = FuelConsumptionSystem.Cast(GetWorld().FindSystem(FuelConsumptionSystem));
		CBM_SinkingTrialComponent.RecordPhase(GetWorld(), Type().ToString(), args.GetPoint(), args.GetTimeSliceSeconds(), motion.CBM_PhysicsStep());
		super.OnUpdatePoint(args);
	}
}

modded class CBM_SinkingTrialComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Record hull physics, contacts and presentation to buffered CSV files in the game profile.")]
	protected bool m_bRecordMotion;
	protected static ref array<CBM_SinkingTrialComponent> s_MotionTrials = {};
	protected ref array<string> m_MotionRows = {};
	protected string m_sMotionPath;
	protected int m_iMotionSequence;
	protected int m_iMotionDropped;
	protected float m_fMotionFlushed;
	protected ref array<IEntity> m_MotionCargo = {};
	protected float m_fCargoSearch;

	protected bool FindMotionCargo(IEntity entity)
	{
		if (entity == m_Boat || entity.GetParent() || m_MotionCargo.Contains(entity)) return true;
		Physics body = entity.GetPhysics();
		if (!body || (!Vehicle.Cast(entity) && (!body.IsDynamic() || body.GetMass() < 50))) return true;
		vector local = m_Boat.CoordToLocal(entity.GetOrigin());
		if (Math.AbsFloat(local[0]) < 25 && local[1] > 10 && local[1] < 25 && Math.AbsFloat(local[2]) < 120) m_MotionCargo.Insert(entity);
		return true;
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (m_bRecordMotion && !SCR_Global.IsEditMode()) s_MotionTrials.Insert(this);
	}

	static void RecordPhase(World world, string phase, int point, float dt, int step)
	{
		if (point != WorldSystemPoint.SimulatePhysics && ((phase != "CBMC_HeliLoadAfterBuoyancy" && phase != "CBM_Sinking") || (point != WorldSystemPoint.PostSimulatePhysics && point != WorldSystemPoint.AfterPhysics && point != WorldSystemPoint.PostFrame))) return;
		foreach (CBM_SinkingTrialComponent trial : s_MotionTrials)
		{
			if (trial.GetOwner().GetWorld() == world) trial.SampleMotion(phase, point, dt, step);
		}
	}

	static void RecordHull(IEntity owner, string phase, float dt)
	{
		foreach (CBM_SinkingTrialComponent trial : s_MotionTrials)
		{
			if (owner != trial.m_Boat) continue;
			World world = owner.GetWorld();
			FuelConsumptionSystem timing = FuelConsumptionSystem.Cast(world.FindSystem(FuelConsumptionSystem));
			int step;
			if (timing) step = timing.CBM_PhysicsStep();
			trial.SampleMotion(phase, -1, dt, step);
		}
	}

	protected void QueueMotion(string row)
	{
		if (m_MotionRows.Count() < 4096) m_MotionRows.Insert(row);
		else m_iMotionDropped++;
	}

	protected static string V(vector value)
	{
		return value[0].ToString(-1, 6) + "," + value[1].ToString(-1, 6) + "," + value[2].ToString(-1, 6);
	}

	protected void SampleMotion(string phase, int point, float dt, int step)
	{
		if (!m_bRecordMotion || m_bFinished || !m_Boat || !m_Flood || !m_Flood.IsReady()) return;
		Physics body = m_Boat.GetPhysics();
		if (!body) return;
		if (m_sMotionPath.IsEmpty())
		{
			m_sMotionPath = "$profile:CBM_SinkMotion_" + m_sCase + ".csv";
			FileHandle file = FileIO.OpenFile(m_sMotionPath, FileMode.WRITE);
			if (!file) { m_bRecordMotion = false; return; }
			file.WriteLine("S,sequence,step,point,phase,world_ms,server_ms,dt,com_xyz,right_xyz,up_xyz,forward_xyz,entity_xyz,entity_right_xyz,entity_up_xyz,entity_forward_xyz,velocity_xyz,angular_xyz,force_xyz,torque_xyz,active,state,kinematic,flood,buoyancy_remaining,support_age,settled,asleep,throttle,steering,trim_xyz,body,client,motion_enabled,damping_xyz,motion_step,placement,response");
			file.WriteLine("C,sequence,step,world_ms,other,physics1,physics2,shape1,shape2,impulse,distance,normal_xyz,position_xyz,before1_xyz,before2_xyz,after1_xyz,after2_xyz");
			if (m_bDeckLoad) file.WriteLine("D,world_ms,prefab,local_xyz,position_xyz,velocity_xyz,carried,locked,holding,release,response");
			file.Close();
			m_Boat.SetEventMask(EntityEvent.SIMULATE | EntityEvent.POSTSIMULATE | EntityEvent.CONTACT);
			Resource prefab = Resource.Load(m_Boat.GetPrefabData().GetPrefabName());
			IEntityComponentSource source = SCR_BaseContainerTools.FindComponentSource(prefab, "RigidBody");
			float linear, angular;
			bool read = source && source.Get("LinearDamping", linear) && source.Get("AngularDamping", angular);
			QueueMotion(string.Format("B,%1,%2,%3,%4", read, linear, angular, V(body.GetCenterOfMass())));
			for (int index = 0; index < body.GetNumGeoms(); index++)
				QueueMotion(string.Format("G,%1,%2,%3", index, body.GetGeomName(index), body.GetGeomInteractionLayer(index)));
		}
		vector physical[4], entity[4];
		body.GetDirectWorldTransform(physical);
		m_Boat.GetWorldTransform(entity);
		ChimeraWorld world = ChimeraWorld.CastFrom(m_Boat.GetWorld());
		VehicleWheeledSimulation simulation = VehicleWheeledSimulation.Cast(m_Boat.FindComponent(VehicleWheeledSimulation));
		CBM_FlightDeckComponent deck = CBM_FlightDeckComponent.Cast(m_Boat.FindComponent(CBM_FlightDeckComponent));
		vector trim;
		if (deck) trim = deck.MotionTrialTrim();
		string row = string.Format("S,%1,%2,%3,%4,%5,%6,%7", m_iMotionSequence++, step, point, phase, world.GetWorldTime().ToString(-1, 3), world.GetServerTimestamp().DiffMilliseconds(null).ToString(-1, 3), dt.ToString(-1, 6));
		row += "," + V(physical[3]) + "," + V(physical[0]) + "," + V(physical[1]) + "," + V(physical[2]);
		row += "," + V(entity[3]) + "," + V(entity[0]) + "," + V(entity[1]) + "," + V(entity[2]);
		row += "," + V(body.GetVelocity()) + "," + V(body.GetAngularVelocity()) + "," + V(body.GetTotalForce()) + "," + V(body.GetTotalTorque());
		row += string.Format(",%1,%2,%3,%4", body.IsActive(), body.GetSimulationState(), body.IsKinematic(), m_Flood.MotionTrialState());
		row += string.Format(",%1,%2,%3", simulation.GetThrottle(), simulation.GetSteering(), V(trim));
		CBM_ShipMotionComponent motion = CBM_ShipMotionComponent.Cast(m_Boat.FindComponent(CBM_ShipMotionComponent));
		CBM_ShipPlaybackComponent playback = CBM_ShipPlaybackComponent.Cast(m_Boat.FindComponent(CBM_ShipPlaybackComponent));
		row += string.Format(",%1,%2,%3,%4,%5,%6,%7", body, Replication.IsClient(), motion.IsEnabled(), V(motion.GetAppliedDamping()), motion.MotionTrialStep(), playback.MotionTrialPlacement(), body.GetResponseIndex());
		QueueMotion(row);
		if (!m_bDeckLoad || !deck || point != WorldSystemPoint.PostFrame) return;
		if (m_MotionCargo.Count() < 3 && world.GetWorldTime() >= m_fCargoSearch)
		{
			m_fCargoSearch = world.GetWorldTime() + 1000;
			world.QueryEntitiesBySphere(m_Boat.GetOrigin(), 150, FindMotionCargo);
		}
		foreach (IEntity cargo : m_MotionCargo)
		{
			if (!cargo) continue;
			Physics cargoBody = cargo.GetPhysics();
			if (!cargoBody) continue;
			string prefab = FilePath.StripExtension(FilePath.StripPath(cargo.GetPrefabData().GetPrefabName()));
			QueueMotion(string.Format("D,%1,%2,%3,%4,%5,%6,%7,%8,%9", world.GetWorldTime(), prefab, V(m_Boat.CoordToLocal(cargo.GetOrigin())), V(cargo.GetOrigin()), V(cargoBody.GetVelocity()), deck.IsCarrying(cargo), deck.IsLocked(cargo), deck.IsHoldingCargo(cargo), deck.GetLastRelease(cargo)) + "," + cargoBody.GetResponseIndex());
		}
	}

	static void RecordContact(IEntity owner, IEntity other, Contact contact)
	{
		foreach (CBM_SinkingTrialComponent trial : s_MotionTrials)
		{
			if (trial.m_bFinished || owner != trial.m_Boat || trial.m_sMotionPath.IsEmpty()) continue;
			World world = owner.GetWorld();
			FuelConsumptionSystem timing = FuelConsumptionSystem.Cast(world.FindSystem(FuelConsumptionSystem));
			int step;
			if (timing) step = timing.CBM_PhysicsStep();
			string otherName = "terrain";
			if (other) otherName = other.Type().ToString();
			string row = string.Format("C,%1,%2,%3,%4,%5,%6,%7,%8,%9", trial.m_iMotionSequence++, step, owner.GetWorld().GetWorldTime().ToString(-1, 3), otherName, contact.Physics1, contact.Physics2, contact.ShapeIndex1, contact.ShapeIndex2, contact.Impulse);
			row += "," + contact.Distance.ToString(-1, 6) + "," + V(contact.Normal) + "," + V(contact.Position);
			row += "," + V(contact.VelocityBefore1) + "," + V(contact.VelocityBefore2) + "," + V(contact.VelocityAfter1) + "," + V(contact.VelocityAfter2);
			trial.QueueMotion(row);
		}
	}

	protected void FlushMotion()
	{
		if (m_MotionRows.IsEmpty() || m_sMotionPath.IsEmpty()) return;
		FileHandle file = FileIO.OpenFile(m_sMotionPath, FileMode.APPEND);
		if (!file) return;
		foreach (string row : m_MotionRows) file.WriteLine(row);
		file.Close();
		m_MotionRows.Clear();
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		super.EOnFrame(owner, timeSlice);
		if (m_fTime - m_fMotionFlushed < 1) return;
		m_fMotionFlushed = m_fTime;
		FlushMotion();
	}

	override void OnDelete(IEntity owner)
	{
		FlushMotion();
		if (m_iMotionDropped) PrintFormat("CBM_SINK case=%1 motion_dropped=%2", m_sCase, m_iMotionDropped);
		s_MotionTrials.RemoveItem(this);
		super.OnDelete(owner);
	}
}

modded class FuelConsumptionSystem
{
	override static void InitInfo(WorldSystemInfo outInfo)
	{
		super.InitInfo(outInfo);
		outInfo.AddPoint(WorldSystemPoint.PostFrame);
		outInfo.AddExecuteAfter(FireDamageSystem, WorldSystemPoint.PostFrame);
	}

	override protected void OnUpdatePoint(WorldUpdatePointArgs args)
	{
		if (args.GetPoint() != WorldSystemPoint.PostFrame) super.OnUpdatePoint(args);
		CBM_SinkingTrialComponent.RecordPhase(GetWorld(), "CBM_Sinking", args.GetPoint(), args.GetTimeSliceSeconds(), CBM_PhysicsStep());
	}
}

modded class CBM_ShipMotionComponent
{
	int MotionTrialStep() { return m_iLastStep; }
}

modded class CBM_ShipPlaybackComponent
{
	protected int m_iMotionTrialPlacement;
	int MotionTrialPlacement() { return m_iMotionTrialPlacement; }
	override protected void WritePose(IEntity owner)
	{
		super.WritePose(owner);
		m_iMotionTrialPlacement++;
	}
}

modded class CBM_FlightDeckComponent
{
	vector MotionTrialTrim() { return m_vRoundingTrim; }
	override protected void TrackRounding(IEntity owner, Physics ship, float timeSlice)
	{
		super.TrackRounding(owner, ship, timeSlice);
		CBM_SinkingTrialComponent.RecordHull(owner, "trim_removed", timeSlice);
	}
}

modded class CBM_FloodingComponent
{
	string MotionTrialState()
	{
		return string.Format("%1,%2,%3,%4,%5", GetTotalFlooding(), m_fWreckBuoyancyRemaining, m_Motion.SinkingTrialGroundAge(), m_bWreckSettled, m_Motion.IsAsleep());
	}
}
