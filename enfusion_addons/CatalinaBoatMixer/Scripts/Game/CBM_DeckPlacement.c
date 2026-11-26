//! One surface resolver for authored placement, editor previews and runtime handoff.
class CBM_DeckPlacement
{
	//! How far under a cursor a deck is looked for: the height of a helicopter standing on it.
	static const float UNDER_CURSOR_METRES = 6;
	//! How far from a blocked place a clear one is looked for, and how far apart the places tried lie.
	static const float NEAR_METRES = 6;
	static const float NEAR_STEP = 0.5;

	protected static ref array<CBM_DeckColliderComponent> s_Decks = {};
	protected static ref array<CBM_DeckColliderComponent> s_Started = {};
	protected static ref array<IEntity> s_Candidates = {};

	static void Register(CBM_DeckColliderComponent deck)
	{
		s_Decks.Insert(deck);
	}

	static void Unregister(CBM_DeckColliderComponent deck)
	{
		s_Decks.RemoveItem(deck);
		s_Started.RemoveItem(deck);
	}

	static bool IsPlaceable(IEntity entity, bool allowEditorGroups = false)
	{
		if (!entity || entity.FindComponent(CBM_HelmComponent))
			return false;
		// Editor folders may own vehicles and a placement-enabled ship its loadout; other physical attachments must remain untouched.
		for (IEntity parent = entity.GetParent(); parent; parent = parent.GetParent())
		{
			if (allowEditorGroups)
			{
				CBM_DeckColliderComponent deck = CBM_DeckColliderComponent.Cast(parent.FindComponent(CBM_DeckColliderComponent));
				if (deck && deck.AllowsPlacement())
					continue;
			}
			if (!allowEditorGroups || parent.GetPhysics() || Vehicle.Cast(parent) || ChimeraCharacter.Cast(parent))
				return false;
		}
		ChimeraCharacter character = ChimeraCharacter.Cast(entity);
		if (character)
			return !character.GetCompartmentAccessComponent().IsInCompartment() && !character.GetCharacterController().IsDead();
		return Vehicle.Cast(entity) && entity.FindComponent(VehicleBaseSimulation);
	}

	//! Search near the intended feet/tyres, never down through all floors of the ship.
	static CBM_DeckColliderComponent Surface(BaseWorld world, vector near, float distance, out vector point, out vector normal)
	{
		CBM_DeckColliderComponent result;
		float best = distance;
		foreach (CBM_DeckColliderComponent deck : s_Decks)
		{
			if (!deck || !deck.GetOwner() || deck.GetOwner().GetWorld() != world || !deck.AllowsPlacement())
				continue;
			array<ref CBM_DeckColliderBox> boxes = deck.PlacementBoxes();
			if (!boxes)
				continue;
			vector ship[4];
			deck.GetOwner().GetWorldTransform(ship);
			vector candidate, up;
			float distanceToDeck = SurfaceDistance(boxes, ship, near, best, candidate, up);
			if (distanceToDeck < 0) continue;
			best = distanceToDeck;
			point = candidate;
			normal = up;
			result = deck;
		}
		return result;
	}

	//! The deck under a cursor: the surface within a metre of it, else the nearest below it, as when
	//! the cursor rests on a vehicle or a crate standing on the deck.
	static CBM_DeckColliderComponent SurfaceUnder(BaseWorld world, vector cursor, out vector point, out vector normal)
	{
		CBM_DeckColliderComponent deck = Surface(world, cursor, 1, point, normal);
		for (float below = 2; !deck && below <= UNDER_CURSOR_METRES; below += 2)
			deck = Surface(world, cursor - vector.Up * below, 1, point, normal);
		return deck;
	}

	//! Also accepts captured authoring transforms, before the runtime ship exists.
	static float SurfaceDistance(array<ref CBM_DeckColliderBox> boxes, vector ship[4], vector near, float distance, out vector point, out vector normal)
	{
		float best = distance;
		bool found;
		foreach (CBM_DeckColliderBox box : boxes)
		{
			if (!box) continue;
			vector local[4], frame[4];
			Math3D.AnglesToMatrix(box.m_vAngles, local);
			local[3] = box.m_vCenter;
			Math3D.MatrixMultiply4(ship, local, frame);
			vector test = near.InvMultiply4(frame);
			if (Math.AbsFloat(test[0]) > box.m_vSize[0] * 0.5 || Math.AbsFloat(test[2]) > box.m_vSize[2] * 0.5) continue;
			float delta = Math.AbsFloat(test[1] - box.m_vSize[1] * 0.5);
			if (delta > best || frame[1][1] < 0.6) continue;
			best = delta;
			found = true;
			test[1] = box.m_vSize[1] * 0.5;
			point = test.Multiply4(frame);
			normal = frame[1].Normalized();
		}
		if (!found) return -1;
		return best;
	}

	static float AuthoredSupport(CBM_DeckColliderComponent deck, vector ship[4], vector authored[4], vector mins, vector maxs, bool character)
	{
		array<ref CBM_DeckColliderBox> boxes = deck.PlacementBoxes();
		if (!boxes) return -1;
		vector pose[4], point, normal;
		Math3D.MatrixCopy(authored, pose);
		float distance = SurfaceDistance(boxes, ship, pose[3] + pose[1] * mins[1], deck.SnapDistance(), point, normal);
		if (distance < 0) return -1;
		Align(pose, normal, character);
		pose[3] = point - pose[1] * mins[1] + normal * 0.025;
		for (int corner; corner < 4; corner++)
		{
			float x = mins[0], z = mins[2];
			if (corner & 1) x = maxs[0];
			if (corner & 2) z = maxs[2];
			vector foot = pose[3] + pose[0] * x + pose[1] * mins[1] + pose[2] * z;
			vector support, up;
			if (SurfaceDistance(boxes, ship, foot, 0.2, support, up) < 0 || vector.Dot(up, normal) < 0.98) return -1;
		}
		return distance;
	}

	static vector Cross(vector a, vector b)
	{
		return Vector(a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]);
	}

	static void Bounds(IEntity entity, out vector mins, out vector maxs)
	{
		entity.GetBounds(mins, maxs);
		// The root visual model can exclude animated wheels. Its lower bound is not a tyre.
		mins[1] = Math.Min(mins[1], 0);
		VehicleWheeledSimulation wheels = VehicleWheeledSimulation.Cast(entity.FindComponent(VehicleWheeledSimulation));
		if (wheels && entity.GetPhysics())
		{
			vector centre = entity.GetPhysics().GetCenterOfMass();
			for (int wheel = 0; wheel < wheels.WheelCount(); wheel++)
				mins[1] = Math.Min(mins[1], centre[1] + wheels.WheelGetPosition(wheel)[1] - wheels.WheelGetRadius(wheel));
		}
	}

	//! Align a vehicle with the surface while preserving heading. Characters remain upright.
	static void Align(vector pose[4], vector normal, bool character)
	{
		float scale = pose[0].Length();
		if (character)
			normal = vector.Up;
		vector forward = pose[2] - normal * vector.Dot(pose[2], normal);
		if (forward.LengthSq() < 0.001)
			return;
		pose[2] = forward.Normalized() * scale;
		pose[0] = Cross(normal, pose[2]).Normalized() * scale;
		pose[1] = normal * scale;
	}

	//! Bounds belong to the placed entity, not the ship. Preview and commit use the same solver.
	static CBM_DeckColliderComponent Resolve(BaseWorld world, vector pose[4], vector mins, vector maxs, bool character, float distance, IEntity exclude = null, array<IEntity> excludes = null)
	{
		vector point, normal;
		vector feet = pose[3] + pose[1] * mins[1];
		CBM_DeckColliderComponent deck = Surface(world, feet, distance, point, normal);
		if (!deck)
			return null;
		Align(pose, normal, character);
		pose[3] = point - pose[1] * mins[1] + normal * 0.025;

		// All four footprint corners need the same deck plane; reject wells and edges.
		for (int corner = 0; corner < 4; corner++)
		{
			float x = mins[0];
			float z = mins[2];
			if (corner & 1) x = maxs[0];
			if (corner & 2) z = maxs[2];
			vector foot = pose[3] + pose[0] * x + pose[1] * mins[1] + pose[2] * z;
			vector support, up;
			if (Surface(world, foot, 0.2, support, up) != deck || vector.Dot(up, normal) < 0.98)
				return null;
		}

		TraceOBB trace = new TraceOBB();
		trace.Start = pose[3];
		trace.End = pose[3] + normal * 0.01;
		trace.Mins = mins + Vector(0.03, 0.12, 0.03);
		trace.Maxs = maxs - Vector(0.03, 0.03, 0.03);
		for (int axis = 0; axis < 3; axis++)
			trace.Mat[axis] = pose[axis];
		trace.Flags = TraceFlags.ENTS | TraceFlags.WORLD;
		trace.TargetLayers = EPhysicsLayerDefs.Static | EPhysicsLayerDefs.VehicleSimple | EPhysicsLayerDefs.VehicleComplex;
		if (excludes) trace.ExcludeArray = excludes;
		else trace.Exclude = exclude;
		if (world.TraceMove(trace) < 1)
			return null;
		return deck;
	}

	//! The clear place on the same deck nearest a blocked one, as beside a vehicle the cursor rested on.
	static CBM_DeckColliderComponent ResolveNear(BaseWorld world, vector pose[4], vector mins, vector maxs, bool character, IEntity exclude)
	{
		vector point, normal, candidate[4], best[4];
		CBM_DeckColliderComponent deck = Surface(world, pose[3] + pose[1] * mins[1], 1, point, normal);
		if (!deck)
			return null;
		vector across = deck.GetOwner().GetTransformAxis(0);
		vector along = deck.GetOwner().GetTransformAxis(2);
		int rings = Math.Round(NEAR_METRES / NEAR_STEP);
		for (int ring = 1; ring <= rings; ring++)
		{
			float nearest = -1;
			for (int x = -ring; x <= ring; x++)
			{
				for (int z = -ring; z <= ring; z++)
				{
					// The ring is the outline of the square, and only a nearer place betters the one found.
					float distance = x * x + z * z;
					if ((Math.AbsInt(x) != ring && Math.AbsInt(z) != ring) || (nearest >= 0 && distance >= nearest))
						continue;
					Math3D.MatrixCopy(pose, candidate);
					candidate[3] = pose[3] + across * (x * NEAR_STEP) + along * (z * NEAR_STEP);
					if (Resolve(world, candidate, mins, maxs, character, 1, exclude) != deck)
						continue;
					nearest = distance;
					Math3D.MatrixCopy(candidate, best);
				}
			}
			if (nearest >= 0)
			{
				Math3D.MatrixCopy(best, pose);
				return deck;
			}
		}
		return null;
	}

	static CBM_DeckColliderComponent Snap(IEntity body, float distance, CBM_DeckColliderComponent expectedDeck = null)
	{
		if (!IsPlaceable(body))
			return null;
		RplComponent node = RplComponent.Cast(body.FindComponent(RplComponent));
		if (node && node.IsProxy() && !node.IsOwnerProxy())
			return null;
		vector pose[4], mins, maxs;
		body.GetWorldTransform(pose);
		Bounds(body, mins, maxs);
		CBM_DeckColliderComponent deck = Resolve(body.GetWorld(), pose, mins, maxs, ChimeraCharacter.Cast(body) != null, distance, body);
		if (!deck || (expectedDeck && deck != expectedDeck))
			return null;
		BaseGameEntity gameEntity = BaseGameEntity.Cast(body);
		if (gameEntity) gameEntity.Teleport(pose);
		else body.SetWorldTransform(pose);
		Handoff(body, deck, pose[3]);
		return deck;
	}

	static void Handoff(IEntity body, CBM_DeckColliderComponent surface, vector position)
	{
		if (!body || !surface || !body.GetPhysics() || !surface.GetOwner().GetPhysics())
			return;
		IEntity ship = surface.GetOwner();
		Physics physics = body.GetPhysics();
		if (Vehicle.Cast(body))
		{
			CBM_FlightDeckComponent deck = CBM_FlightDeckComponent.Cast(ship.FindComponent(CBM_FlightDeckComponent));
			if (deck) deck.BeginPlacement(body);
			physics.SetAngularVelocity(ship.GetPhysics().GetAngularVelocity());
		}
		// Releasing an old carry restores its velocity shift; replace motion afterwards.
		physics.SetVelocity(ship.GetPhysics().GetVelocityAt(body.CoordToParent(physics.GetCenterOfMass())));
		SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(body.FindComponent(SCR_CompartmentAccessComponent));
		if (access) access.CBM_BeginDeckPlacement(ship, ship.CoordToLocal(position));
	}

	protected static bool Collect(IEntity entity)
	{
		if (IsPlaceable(entity))
			s_Candidates.Insert(entity);
		return true;
	}

	//! Once per ship, before its first scripted motion step. Later GM placements are explicit.
	static void StartWorld(World world)
	{
		if (Replication.IsClient())
			return;
		foreach (CBM_DeckColliderComponent deck : s_Decks)
		{
			if (!deck || !deck.GetOwner() || deck.GetOwner().GetWorld() != world || s_Started.Contains(deck))
				continue;
			s_Started.Insert(deck);
			if (!deck.SnapsOnStart())
				continue;
			vector mins, maxs;
			deck.GetOwner().GetWorldBounds(mins, maxs);
			s_Candidates.Clear();
			vector margin = vector.One * deck.SnapDistance();
			world.QueryEntitiesByAABB(mins - margin, maxs + margin, Collect, null, EQueryEntitiesFlags.ALL);
			foreach (IEntity body : s_Candidates)
			{
				CBM_DeckColliderComponent placed = Snap(body, deck.SnapDistance(), deck);
				if (placed)
					Print(string.Format("CBM_DECK event=start_placed ship=%1 body=%2 local=%3", placed.GetOwner().GetName(), body.GetName(), placed.GetOwner().CoordToLocal(body.GetOrigin())), LogLevel.DEBUG);
			}
		}
		s_Candidates.Clear();
	}
}
