[ComponentEditorProps(category: "GameScripted/TrackProps", description: "Fastens the duckboards and end caps to the base with breakable joints.")]
class MS_TireBarricadeComponentClass : MS_LooseTirePileComponentClass {}

class MS_TireBarricadeComponent : MS_LooseTirePileComponent
{
	static const vector FRAME_MAXS = "0.677 1.4 1.75";

	[Attribute("0", UIWidgets.CheckBox, "Swap the painted ❰ and ❱ arrows so they point the other way.", category: "Barricade")]
	protected bool m_bFlipArrows;

	[Attribute("1100", UIWidgets.EditBox, "Impulse in N·s that breaks one joint between frame pieces.", params: "1 10000", category: "Barricade")]
	protected float m_fBreakImpulse;

	protected MS_TireBarricadeBaseComponent m_Load;
	protected bool m_bTopLoose, m_bInspect;
	protected int m_iPendingLoose;
	protected ref array<ref MS_TireFastener> m_aJoints = {};

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!SCR_Global.IsEditMode(owner) && !Replication.IsClient())
			SetEventMask(owner, EntityEvent.INIT);
	}

	// Fit the intact prefab before the children detach.
	override void EOnInit(IEntity owner)
	{
		BaseWorld world = owner.GetWorld();
		vector pose[4];
		owner.GetWorldTransform(pose);
		vector origin = pose[3];
		if (pose[1][1] < 0.7 || Math.AbsFloat(owner.GetScale() - 1) > 0.001)
			return;

		bool terrain = Math.AbsFloat(origin[1] - world.GetSurfaceY(origin[0], origin[2])) < 0.4;
		TraceOBB box = new TraceOBB();
		box.LayerMask = EPhysicsLayerPresets.Prop;
		float leastOverlap = float.MAX;
		vector fitted[4];
		for (int step; step < 59; step++)
		{
			// If contact normals alternate, search up to one base width at the golden angle.
			if (step >= 6)
			{
				float angle = step * 137.508 * Math.DEG2RAD;
				owner.GetWorldTransform(pose);
				pose[3] = origin + Vector(Math.Cos(angle), 0, Math.Sin(angle)) * (0.18 * Math.Sqrt(step - 5));
			}
			if (terrain)
				FitSlope(world, pose);
			SetFloorBox(box, pose);
			box.Flags = TraceFlags.ENTS | TraceFlags.WORLD;
			box.Start = pose[3] + vector.Up * 0.45;
			box.End = pose[3] - vector.Up * 0.45;
			float fraction = world.TraceMove(box, FixedGround);
			// A post through the frame can block the sweep before it reaches the road.
			if (terrain && (fraction <= 0 || box.TraceNorm[1] < 0.5))
			{
				box.Flags = TraceFlags.WORLD;
				fraction = world.TraceMove(box, null);
			}
			if (fraction <= 0 || fraction >= 1 || box.TraceNorm[1] < 0.5)
			{
				if (step == 0)
					return;
				step = Math.Max(step, 5);
				continue;
			}
			pose[3][1] = box.Start[1] - fraction * 0.9;
			// Remove the terrain sweep margin so the base rests on the surface.
			if (terrain)
				pose[3][1] = pose[3][1] - 0.021;

			box.Flags = TraceFlags.ENTS;
			box.Mins = "-0.677 0.01 -1.75";
			box.Maxs = FRAME_MAXS;
			box.Start = pose[3];
			float overlap = -world.TracePosition(box, BlocksFrame);
			if (overlap < leastOverlap)
			{
				leastOverlap = overlap;
				Math3D.MatrixCopy(pose, fitted);
			}
			vector push = box.TraceNorm;
			if (overlap <= 0)
				break;
			if (step >= 5)
				continue;
			push[1] = 0;
			if (push.LengthSq() < 0.25)
			{
				step = 5;
				continue;
			}
			pose[3] = pose[3] + push.Normalized() * (overlap + 0.02);
			if (vector.DistanceSq(pose[3], origin) > 1)
				step = 5;
		}

		if (leastOverlap == float.MAX)
			return;
		if (owner.SetWorldTransform(fitted))
		{
			owner.Update();
			GenericEntity.Cast(owner).OnTransformReset();
		}
	}

	protected void SetFloorBox(TraceOBB box, vector pose[4])
	{
		for (int axis; axis < 3; axis++)
			box.Mat[axis] = pose[axis];
		box.Mins = "-0.62 0 -1.73";
		box.Maxs = "0.62 0.12 1.73";
	}

	bool FloorTouchesTerrain(vector start, vector end)
	{
		vector pose[4];
		m_Base.GetWorldTransform(pose);
		TraceOBB box = new TraceOBB();
		SetFloorBox(box, pose);
		box.Flags = TraceFlags.WORLD;
		box.LayerMask = EPhysicsLayerPresets.Prop;
		box.Start = start;
		box.End = end;
		return m_Base.GetWorld().TraceMove(box, null) < 1 && box.TraceNorm[1] >= 0.5;
	}

	protected bool FixedGround(IEntity entity, vector start, vector dir)
	{
		Physics physics = entity.GetPhysics();
		return physics && !physics.IsDynamic() && !physics.IsKinematic() && !entity.FindComponent(MS_TireBarricadePartComponent);
	}

	protected bool BlocksFrame(IEntity entity, vector start, vector dir)
	{
		if (!entity.FindComponent(MS_TireBarricadePartComponent))
			return FixedGround(entity, start, dir);
		IEntity parent = entity.GetParent();
		return !parent || (parent != GetOwner() && parent.GetParent() != GetOwner());
	}

	// Balance opposite edges for pitch and roll. The box sweep sets height without changing heading.
	protected void FitSlope(BaseWorld world, inout vector pose[4])
	{
		vector angles = Math3D.MatrixToAngles(pose);
		for (int iteration; iteration < 2; iteration++)
		{
			float left = -100, right = -100, front = -100, back = -100;
			for (int x = -1; x <= 1; x++)
			{
				for (int z = -2; z <= 2; z++)
				{
					vector point = Vector(x * 0.62, 0, z * 0.865).Multiply4(pose);
					float delta = world.GetSurfaceY(point[0], point[2]) - point[1];
					if (x == -1) left = Math.Max(left, delta);
					if (x == 1) right = Math.Max(right, delta);
					if (z == -2) back = Math.Max(back, delta);
					if (z == 2) front = Math.Max(front, delta);
				}
			}
			angles[1] = angles[1] + Math.Atan2(front - back, 3.46) * Math.RAD2DEG;
			angles[2] = angles[2] + Math.Atan2(left - right, 1.24) * Math.RAD2DEG;
			Math3D.AnglesToMatrix(angles, pose);
		}
	}

	override protected void Assemble()
	{
		super.Assemble();
		if (m_Base)
			m_Load = MS_TireBarricadeBaseComponent.Cast(m_Base.FindComponent(MS_TireBarricadeBaseComponent));
		if (!m_Load)
		{
			if (!Replication.IsClient())
				Print("MS_TireBarricadeComponent: missing base", LogLevel.ERROR);
			return;
		}
		array<IEntity> boards = {}, ends = {};
		foreach (MS_TireBarricadePartComponent part : m_aParts)
		{
			IEntity child = part.GetOwner();
			MS_TireBarricadeBoardComponent board = MS_TireBarricadeBoardComponent.Cast(part);
			if (board)
			{
				boards.Insert(child);
				if (m_bFlipArrows && !Replication.IsClient())
					board.FlipArrows();
			}
			else if (MS_TireBarricadeEndComponent.Cast(part))
				ends.Insert(child);
			else if (part != m_Load)
				m_Base.AddChild(child, -1, EAddChildFlags.AUTO_TRANSFORM | EAddChildFlags.RECALC_LOCAL_TRANSFORM);
		}
		m_Load.ApplyLoad();
		if (Replication.IsClient())
			return;
		if (boards.Count() != 2 || ends.Count() != 2)
		{
			Print("MS_TireBarricadeComponent: expected two boards and two end caps", LogLevel.ERROR);
			return;
		}
		foreach (IEntity board : boards)
			Fasten(m_Base, board, m_aPlaced[1]);
		foreach (IEntity cap : ends)
		{
			Fasten(m_Base, cap, m_aPlaced[1]);
			foreach (IEntity board : boards)
				Fasten(cap, board, m_aPlaced[2]);
		}
	}

	protected void Fasten(IEntity support, IEntity panel, vector normal)
	{
		MS_TireFastener fastener = new MS_TireFastener();
		fastener.Support = support;
		fastener.Panel = panel;
		vector a[4], b[4], seam[4];
		support.GetPhysics().GetDirectWorldTransform(a);
		panel.GetPhysics().GetDirectWorldTransform(b);
		Math3D.MatrixCopy(m_aPlaced, seam);
		seam[3] = b[3] + normal * vector.Dot(a[3] - b[3], normal);
		Math3D.MatrixInvMultiply4(a, seam, fastener.LocalA);
		Math3D.MatrixInvMultiply4(b, seam, fastener.LocalB);
		m_aJoints.Insert(fastener);
		fastener.Connect(m_fBreakImpulse);
	}

	bool IsParked()
	{
		return m_bParked;
	}

	void Moved(IEntity part)
	{
		if (m_bReleased || m_bParked)
			return;
		if (part == m_Base)
		{
			float up = part.GetWorldTransformAxis(1)[1];
			if (up <= 0.707107)
				RequestRelease(up <= 0);
		}
		if (m_bInspect)
			return;
		m_bInspect = true;
		// A flexing joint can exceed its normal travel for one solver step.
		GetGame().GetCallqueue().CallLater(Inspect, 150);
	}

	protected void Inspect()
	{
		m_bInspect = false;
		if (m_Base && !m_bReleased && !Intact())
			Release(true);
	}

	// Contact, joint break and tilt can all report the same hit in one physics step.
	void RequestRelease(bool all)
	{
		if (m_bReleased || (!all && (m_bTopLoose || m_iPendingLoose)))
			return;
		if (!m_iPendingLoose)
			GetGame().GetCallqueue().CallLater(Release, 0, false, false);
		m_iPendingLoose = 3;
		if (all)
			m_iPendingLoose = 12;
	}

	void Release(bool all)
	{
		all = all || m_iPendingLoose == 12;
		m_iPendingLoose = 0;
		if (m_bReleased || (!all && m_bTopLoose) || !m_Load || !m_Base || !m_Base.GetPhysics())
			return;
		Resume();
		m_bReleased = all;
		m_bTopLoose = true;
		m_Load.SetLoose(all);
		if (all)
		{
			foreach (MS_TireBarricadePartComponent part : m_aParts)
			{
				if (part && part.GetOwner())
					part.ClearEventMask(part.GetOwner(), EntityEvent.PHYSICSACTIVE | EntityEvent.PHYSICSMOVE | EntityEvent.CONTACT | EntityEvent.JOINTBREAK);
			}
		}
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(Inspect);
			GetGame().GetCallqueue().Remove(Release);
		}
		super.OnDelete(owner);
	}

	bool Intact()
	{
		if (m_bParked)
			return true;
		foreach (MS_TireFastener joint : m_aJoints)
		{
			if (!joint.IsIntact())
				return false;
		}

		return true;
	}

	bool ReleaseJoints()
	{
		if (!Intact())
			return false;
		foreach (MS_TireFastener joint : m_aJoints)
			joint.Disconnect();
		return true;
	}

	void FastenFrame()
	{
		foreach (MS_TireFastener joint : m_aJoints)
			joint.Connect(m_fBreakImpulse);
	}

#ifdef WORKBENCH
	protected bool m_bArrowsPending = true;

	override int _WB_GetAfterWorldUpdateSpecs(IEntity owner, IEntitySource src)
	{
		return EEntityFrameUpdateSpecs.CALL_ALWAYS;
	}

	override bool _WB_OnKeyChanged(IEntity owner, BaseContainer src, string key, BaseContainerList ownerContainers, IEntity parent)
	{
		m_bArrowsPending = true;
		return false;
	}

	// Paints after creation or an edit, once the child labels exist.
	override void _WB_AfterWorldUpdate(IEntity owner, float timeSlice)
	{
		if (!m_bArrowsPending || !SCR_Global.IsEditMode())
			return;
		m_bArrowsPending = false;
		BaseContainer source = GetComponentSource(owner);
		if (source)
			source.Get("m_bFlipArrows", m_bFlipArrows);
		MS_TireBarricadeBoardComponent.PaintArrows(owner, m_bFlipArrows);
	}
#endif
}

// Keep the original seam in both local frames. The duckboards have different axes and scale.
class MS_TireFastener
{
	IEntity Support, Panel;
	vector LocalA[4], LocalB[4];
	protected Physics6DOFJoint m_Joint;

	void Connect(float breakImpulse)
	{
		if (!Support || !Panel || !Support.GetPhysics() || !Panel.GetPhysics())
			return;
		if (Panel.FindComponent(MS_TireBarricadeBoardComponent))
		{
			// All three attachments share the frame's X axis, perpendicular to the board.
			Physics6DOFSpringJoint spring = PhysicsJoint.Create6DOFSpring(Support, Panel, LocalA, LocalB, true, breakImpulse);
			if (spring)
			{
				spring.SetLimit(0, -0.015, 0.015);
				spring.SetAngularLimits(vector.Zero, vector.Zero);
				spring.SetSpring(0, 60000, 0.25);
			}
			m_Joint = spring;
		}
		else
		{
			m_Joint = PhysicsJoint.Create6DOF(Support, Panel, LocalA, LocalB, true, breakImpulse);
			if (m_Joint)
			{
				m_Joint.SetLinearLimits(vector.Zero, vector.Zero);
				m_Joint.SetAngularLimits(vector.Zero, vector.Zero);
			}
		}

		if (!m_Joint)
			Print("MS_TireBarricadeComponent: could not fasten frame", LogLevel.ERROR);
	}

	bool IsIntact()
	{
		// A broken joint can keep its handle without sending JOINTBREAK.
		if (!m_Joint || !Support || !Panel || !Support.GetPhysics() || !Panel.GetPhysics())
			return false;
		vector a[4], b[4];
		Support.GetPhysics().GetDirectWorldTransform(a);
		Panel.GetPhysics().GetDirectWorldTransform(b);
		return vector.Distance(LocalA[3].Multiply4(a), LocalB[3].Multiply4(b)) < 0.05;
	}

	void Disconnect()
	{
		m_Joint.Destroy();
		m_Joint = null;
	}
}

enum MS_ETireProxyState
{
	HELD,
	AWAKE,
	ASLEEP
}

[ComponentEditorProps(category: "GameScripted/TrackProps", description: "Handles impacts and sleep for tire stacks and barricades.")]
class MS_TireBarricadePartComponentClass : ScriptComponentClass {}

class MS_TireBarricadePartComponent : ScriptComponent
{
	protected static const float MIN_IMPULSE = 50; // N·s

	protected MS_LooseTirePileComponent m_Assembly;
	protected vector m_vOffset;
	protected vector m_vPoint, m_vImpulse;
	protected IEntity m_FrameBase;
	protected float m_fPanelLimit;

	[RplProp(onRplName: "ApplyProxyState")]
	protected MS_ETireProxyState m_eProxyState;

	void Watch(MS_LooseTirePileComponent assembly, IEntity base)
	{
		m_Assembly = assembly;
		if (MS_TireBarricadeBoardComponent.Cast(this) || MS_TireBarricadeEndComponent.Cast(this))
			m_FrameBase = base;

		m_vOffset = base.CoordToLocal(GetOwner().GetOrigin());
		SetEventMask(GetOwner(), EntityEvent.PHYSICSACTIVE | EntityEvent.JOINTBREAK);
		if (m_FrameBase || MS_TireBarricadeBaseComponent.Cast(this))
			SetEventMask(GetOwner(), EntityEvent.CONTACT | EntityEvent.PHYSICSMOVE);
		SyncProxyState(GetOwner().GetPhysics().IsActive());
	}

	override void EOnPhysicsMove(IEntity owner)
	{
		MS_TireBarricadeComponent frame = MS_TireBarricadeComponent.Cast(m_Assembly);
		if (frame)
			frame.Moved(owner);
	}

	bool HasEscaped(IEntity base)
	{
		return vector.DistanceSq(base.CoordToLocal(GetOwner().GetOrigin()), m_vOffset) > 0.55 * 0.55;
	}

	void Park()
	{
		GetOwner().GetPhysics().ChangeSimulationState(SimulationState.COLLISION);
		SyncProxyState(false);
		SetEventMask(GetOwner(), EntityEvent.CONTACT);
	}

	void Resume()
	{
		if (!m_FrameBase && !MS_TireBarricadeBaseComponent.Cast(this))
			ClearEventMask(GetOwner(), EntityEvent.CONTACT);
		GetOwner().GetPhysics().ChangeSimulationState(SimulationState.SIMULATION);
		SyncProxyState(GetOwner().GetPhysics().IsActive());
	}

	override void EOnPhysicsActive(IEntity owner, bool activeState)
	{
		SyncProxyState(activeState);
		if (!activeState && m_Assembly)
			m_Assembly.OnSleep();
	}

	protected void SyncProxyState(bool active)
	{
		// Only the server simulates barricade joints and decides when to release the load.
		if (!m_Assembly || MS_TireBarricadeComponent.Cast(m_Assembly))
			return;

		MS_ETireProxyState state = MS_ETireProxyState.ASLEEP;
		if (GetOwner().GetPhysics().GetSimulationState() != SimulationState.SIMULATION)
			state = MS_ETireProxyState.HELD;
		else if (active)
			state = MS_ETireProxyState.AWAKE;
		if (state == m_eProxyState)
			return;
		m_eProxyState = state;
		Replication.BumpMe();
	}

	override void EOnContact(IEntity owner, IEntity other, Contact contact)
	{
		if (!m_Assembly || contact.Impulse < MIN_IMPULSE || !other)
			return;
		MS_TireBarricadePartComponent part = MS_TireBarricadePartComponent.Cast(other.FindComponent(MS_TireBarricadePartComponent));
		if (part && part.m_Assembly == m_Assembly)
			return;
		Physics body = other.GetPhysics();
		if (!body || !body.IsDynamic())
			return;

		vector relative = contact.VelocityBefore2 - contact.VelocityBefore1;
		if (body == contact.Physics1)
			relative = -relative;
		vector incoming = contact.Normal * vector.Dot(relative, contact.Normal);
		float speed = incoming.Length();
		if (speed < 0.5)
			return;

		MS_TireBarricadeComponent frame = MS_TireBarricadeComponent.Cast(m_Assembly);
		if (frame)
		{
			if (!part && speed >= 8 && contact.Impulse >= 140)
				frame.RequestRelease(false);
			if (!frame.IsParked())
				return;
		}

		// Only a direct hit can push through the panel into its base.
		float mass = owner.GetPhysics().GetMass();
		float limit = mass;
		if (m_FrameBase && m_FrameBase.GetPhysics() && !part)
			limit += m_FrameBase.GetPhysics().GetMass();

		float impulse = Math.Min(contact.Impulse, Math.Min(limit, body.GetMass()) * speed);
		if (impulse < MIN_IMPULSE || impulse <= m_vImpulse.Length())
			return;

		if (m_vImpulse == vector.Zero)
			GetGame().GetCallqueue().CallLater(Strike);
		m_fPanelLimit = mass * speed;
		m_vPoint = owner.CoordToLocal(contact.Position);
		m_vImpulse = incoming * (impulse / speed);
	}

	protected void Strike()
	{
		if (m_Assembly && GetOwner() && !GetOwner().IsDeleted() && GetOwner().GetPhysics())
		{
			m_Assembly.Resume();
			vector point = GetOwner().CoordToParent(m_vPoint);
			// Apply the local hit to the panel and transfer the excess to the loaded base.
			if (m_FrameBase && m_FrameBase.GetPhysics() && m_vImpulse.Length() > m_fPanelLimit)
			{
				vector panel = m_vImpulse.Normalized() * m_fPanelLimit;
				m_FrameBase.GetPhysics().ApplyImpulse(m_vImpulse - panel);
				m_vImpulse = panel;
			}
			GetOwner().GetPhysics().ApplyImpulseAt(point, m_vImpulse);
		}
		m_vImpulse = vector.Zero;
	}

	override void OnDelete(IEntity owner)
	{
		if (!GetGame())
			return;
		if (m_eProxyState == MS_ETireProxyState.ASLEEP && !m_Assembly)
			GetGame().GetCallqueue().Remove(FinishSleep);
		if (owner.GetWorld().IsDestroying())
			return;
		if (m_vImpulse != vector.Zero)
			GetGame().GetCallqueue().Remove(Strike);
		// A parked frame has no live joints to signal the loss of a panel.
		if (m_FrameBase && m_Assembly)
			MS_TireBarricadeComponent.Cast(m_Assembly).RequestRelease(true);
	}

	override void EOnJointBreak(IEntity owner, IEntity other)
	{
		MS_TireBarricadeComponent frame = MS_TireBarricadeComponent.Cast(m_Assembly);
		if (frame && !frame.IsParked())
			frame.RequestRelease(true);
	}

	override void OnPostInit(IEntity owner)
	{
		if (!SCR_Global.IsEditMode(owner) && Replication.IsClient())
			SetEventMask(owner, EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
		// A proxy can arrive detached, without its assembly.
		RplComponent rpl = RplComponent.Cast(owner.FindComponent(RplComponent));
		if (rpl && rpl.IsProxy())
			ApplyProxyState();
	}

	protected void ApplyProxyState()
	{
		GetGame().GetCallqueue().Remove(FinishSleep);
		Physics body = GetOwner().GetPhysics();
		if (!body)
			return;
		if (m_eProxyState == MS_ETireProxyState.HELD)
			body.ChangeSimulationState(SimulationState.COLLISION);
		else if (m_eProxyState == MS_ETireProxyState.AWAKE)
			body.ChangeSimulationState(SimulationState.SIMULATION);
		else if (body.GetSimulationState() == SimulationState.SIMULATION)
			FinishSleep(4);
		else
			FinishSleep(0); // Deferring initial simulation can leave streamed tires alive on disconnect.
	}

	protected void FinishSleep(int retries)
	{
		IEntity owner = GetOwner();
		if (!owner || owner.IsDeleted() || owner.GetParent() || !owner.GetPhysics())
			return;
		Physics body = owner.GetPhysics();

		// Let the car settle on the last replicated pose. An idling vehicle can stay active indefinitely.
		if (retries > 0)
		{
			NwkMovementComponent movement = NwkMovementComponent.Cast(owner.FindComponent(NwkMovementComponent));
			vector mins, maxs;
			owner.GetWorldBounds(mins, maxs);
			if ((movement && movement.IsInterpolating()) || !owner.GetWorld().QueryEntitiesByAABB(mins, maxs, NoActiveVehicle, null, EQueryEntitiesFlags.DYNAMIC))
			{
				body.ChangeSimulationState(SimulationState.COLLISION);
				GetGame().GetCallqueue().CallLater(FinishSleep, 250, false, retries - 1);
				return;
			}
		}

		body.ChangeSimulationState(SimulationState.SIMULATION);
		body.SetActive(ActiveState.INACTIVE);
	}

	protected bool NoActiveVehicle(IEntity entity)
	{
		return !Vehicle.Cast(entity) || !entity.GetPhysics() || !entity.GetPhysics().IsActive();
	}
}

// Child names are not unique across spawned barricades.
class MS_TireBarricadeBaseComponentClass : MS_TireBarricadePartComponentClass {}
class MS_TireBarricadeBaseComponent : MS_TireBarricadePartComponent
{
	[RplProp(onRplName: "ApplyLoad")]
	protected int m_iLoose;

	protected float m_fEmptyMass;

	override void EOnInit(IEntity owner)
	{
		super.EOnInit(owner);
		// Streamed bases arrive with the packed tires already parented, separate from the frame root.
		GetGame().GetCallqueue().CallLater(ApplyLoad);
	}

	void SetLoose(bool all)
	{
		m_iLoose = 3;
		if (all)
			m_iLoose = 12;
		Replication.BumpMe();
		ApplyLoad();
	}

	void ApplyLoad()
	{
		IEntity base = GetOwner();
		if (!base || base.IsDeleted())
			return;
		Physics floor = base.GetPhysics();
		if (!floor)
			return;
		if (!m_fEmptyMass)
			m_fEmptyMass = floor.GetMass();
		float mass = m_fEmptyMass;

		// Remove the packed collision before putting each released tire back in simulation.
		if (m_iLoose > 0)
			floor.SetGeomInteractionLayer(6, 0);
		if (m_iLoose == 12)
			floor.SetGeomInteractionLayer(5, 0);
		IEntity next;
		for (IEntity tire = base.GetChildren(); tire; tire = next)
		{
			next = tire.GetSibling();
			Physics body = tire.GetPhysics();
			if (!body || !tire.FindComponent(MS_TireBarricadePartComponent))
				continue;
			if (m_iLoose == 0 || (m_iLoose == 3 && base.CoordToLocal(tire.GetOrigin())[1] < 1))
			{
				mass += body.GetMass();
				body.ChangeSimulationState(SimulationState.NONE);
				continue;
			}
			base.RemoveChild(tire, true);
			if (Replication.IsClient())
			{
				body.ChangeSimulationState(SimulationState.COLLISION);
				continue;
			}
			body.ChangeSimulationState(SimulationState.SIMULATION);
			if (m_iLoose == 12)
				body.SetDamping(0.99, 0.999);
			else
				body.SetDamping(0.9995, 0.9999);
			body.SetVelocity(floor.GetVelocityAt(tire.CoordToParent(body.GetCenterOfMass())));
			body.SetAngularVelocity(floor.GetAngularVelocity());
			body.SetActive(ActiveState.ACTIVE);
		}
		floor.SetMass(mass);
		if (m_iLoose < 12)
			floor.SetGeomInteractionLayer(5, EPhysicsLayerPresets.PropFireView);
		if (m_iLoose == 0)
			floor.SetGeomInteractionLayer(6, EPhysicsLayerPresets.PropFireView);
	}
}

class MS_TireBarricadeEndComponentClass : MS_TireBarricadePartComponentClass {}
class MS_TireBarricadeEndComponent : MS_TireBarricadePartComponent {}

// Boards can stream in after they have left the hierarchy.
class MS_TireBarricadeBoardComponentClass : MS_TireBarricadePartComponentClass {}
class MS_TireBarricadeBoardComponent : MS_TireBarricadePartComponent
{
	[RplProp(onRplName: "ApplyFlip")]
	protected bool m_bFlipped;

	void FlipArrows()
	{
		m_bFlipped = true;
		Replication.BumpMe();
		if (!System.IsConsoleApp())
			ApplyFlip();
	}

	protected void ApplyFlip()
	{
		PaintArrows(GetOwner(), m_bFlipped);
	}

	static void PaintArrows(IEntity entity, bool flip)
	{
		for (IEntity child = entity.GetChildren(); child; child = child.GetSibling())
		{
			ST_SurfaceTextComponent label = ST_SurfaceTextComponent.Cast(child.FindComponent(ST_SurfaceTextComponent));
			if (label)
			{
				string flipped;
				if (flip)
				{
					flipped = label.GetText();
					flipped.Replace("❰", "\t");
					flipped.Replace("❱", "❰");
					flipped.Replace("\t", "❱");
				}
				label.SetTextOverride(flipped);
			}
			PaintArrows(child, flip);
		}
	}
}
