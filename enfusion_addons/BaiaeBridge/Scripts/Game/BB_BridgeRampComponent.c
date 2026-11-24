[BaseContainerProps()]
class BB_BridgeRampEnd
{
	[Attribute("0 0 0", UIWidgets.EditBox, "Where the ramp leaves the deck: the deck's surface where this end's slope begins, on the centreline in model space.")]
	vector m_vTop;

	[Attribute("0 0 0", UIWidgets.EditBox, "Where the ramp leaves the bridge: 0.1 m above this end's edge, on the centreline in model space. The ramp runs straight from Top to here over the end's own slope and lip. The sign of z picks the end's bolts.")]
	vector m_vEdge;
}

[ComponentEditorProps(category: "GameScripted/Baiae Bridge", description: "Once an end's bolts hold, gives it a hidden ramp from the deck over its own slope down to the dock or ground it rests on, for wheels and feet, and over the ground for the navmesh. The ramp never touches the terrain, rocks or the dock under it.")]
class BB_BridgeRampComponentClass : ScriptComponentClass
{
}

//! Wheels ride whichever is higher, a ramp or its end, so they float above the foot of each end, which
//! boarding needs. Wheels ignore shapes merged in from child entities and shapes added to a body after it
//! first simulates, so every box that moves with the bridge is added, switched off, as it initialises: the
//! part over each end, and beyond the edge a choice of slopes for a dock. While an end's bolts hold, its
//! part over the end is on, and for a dock the slope the fit chose. The boxes have only the Terrain bit,
//! which neither terrain nor a dock's deck meets, and the pins keep a dock's other shapes from colliding
//! with them. Over fixed ground the fitted part is static plates, which cannot press against terrain or
//! rocks while the bolts fix the bridge. Support boxes centred past an end's Top are the reverse: off until
//! its bolts let go or meet nothing to fasten to, since seating, which places the bridge before they fasten,
//! would hold the end up on them. Without its bolts, those boxes are what rests the end on the dock or ground.
class BB_BridgeRampComponent : ScriptComponent
{
	[Attribute(desc: "The bridge's two ends.", category: "Ramp")]
	protected ref array<ref BB_BridgeRampEnd> m_aEnds;

	[Attribute("", UIWidgets.ResourcePickerThumbnail, "Plate tiled along each lane of a ramp over fixed ground. Its collider must be in the Terrain preset.", "xob", category: "Ramp")]
	protected ResourceName m_sPlateMesh;

	[Attribute("0", UIWidgets.CheckBox, "Draw this bridge's ramp in Play, each part labelled with its slope: the parts over the ends cyan, a dock end's box orange and plates over terrain green. Also logs every 30 s how far the bolts of each end on terrain moved, against the 2 mm the BB regression allows. Dedicated servers do not run it.", category: "Debug")]
	protected bool m_bShowRamps;

	//! The size of BB_RampPlate.xob, which the boxes on the bridge share; two lanes of plates cover the deck.
	static const float PLATE_LENGTH = 0.5;
	static const float PLATE_WIDTH = 4.5;
	static const float PLATE_THICKNESS = 0.05;
	static const string BOX_MATERIAL = "{CE9253778DD8FBDE}Common/Materials/Game/metal.gamemat";
	//! Degrees between the slopes an end offers over a dock, from the slope over the end to the steepest.
	static const float SLOPE_STEP = 2;
	static const float MAXIMUM_LENGTH = 4;
	static const float MAXIMUM_SLOPE = 15;
	static const float SAMPLE_STEP = 0.25;
	static const float EDGE_INSET = 0.1;
	static const float TRACE_ABOVE = 1;
	static const float TRACE_BELOW = 3;
	//! The last plate runs past where the ramp meets the surface, so no lip is left there.
	static const float OVERRUN = 0.1;
	//! The debug view's movement window, and the travel the BB regression allows the bolts of an end on fixed ground.
	static const float MEASURE_SECONDS = 30;
	static const float MAXIMUM_TRAVEL = 0.002;

	//! Per end: state, moving, two lanes of (slope tangent, plate count), then the bridge pose a static
	//! ramp was fitted in, as four vectors.
	static const int BLOCK = 18;
	static const int STATE_NONE = 0;
	static const int STATE_ON = 1;
	static const int STATE_OFF = 2;
	//! The end's bolts met nothing to fasten to; the mooring keeps looking.
	static const int STATE_LOOSE = 3;

	[RplProp(onRplName: "OnRampsChanged")]
	protected ref array<float> m_aRamps = {};

	protected ref array<float> m_aApplied = {};
	protected ref array<IEntity> m_aPlates = {};
	protected ref array<int> m_aPlateEnds = {};
	protected ref array<bool> m_aPlateStartsLane = {};
	protected ref array<IEntity> m_aFitAnchors = {};
	protected IEntity m_TraceAnchor;
	protected bool m_bWarnedSetup;

	protected ref array<string> m_aBoxNames = {};
	protected ref array<vector> m_aBoxSizes = {};
	protected ref array<string> m_aSupportNames = {};
	protected ref array<int> m_aSupportEnds = {};
	protected ref array<int> m_aSupportLayers = {};
	protected ref array<IEntity> m_aMeasuredBolts = {};
	protected ref array<float> m_aMeasuredLow = {};
	protected ref array<float> m_aMeasuredHigh = {};
	protected float m_fMeasureStart = -1;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode())
			return;

		if (m_bShowRamps && !System.IsConsoleApp())
			GetGame().GetCallqueue().CallLater(DrawDebug, 0, true);
		SetEventMask(owner, EntityEvent.INIT);
		// The server checks every frame: a released end falls with its support boxes off until the next check.
		if (Replication.IsClient())
			SetEventMask(owner, EntityEvent.FRAME);
		else
			GetGame().GetCallqueue().CallLater(Check, 0, true);
	}

	override void EOnInit(IEntity owner)
	{
		if (!m_aEnds || m_aEnds.Count() != 2)
			return;

		Physics physics = owner.GetPhysics();
		if (!physics || !physics.IsDynamic())
		{
			Print("BB_BridgeRampComponent: " + owner.GetName() + " has no dynamic physics body, so it builds no ramps", LogLevel.ERROR);
			return;
		}

		foreach (int end, BB_BridgeRampEnd config : m_aEnds)
		{
			AddBox(physics, "BB_RampTop" + end, Vector(0, config.m_vTop[1], config.m_vTop[2]), EndTangent(config), Outward(config), vector.Distance(config.m_vTop, config.m_vEdge), PLATE_WIDTH * 2);
			array<float> slopes = {};
			DockSlopes(config, slopes);
			foreach (int slope, float degrees : slopes)
			{
				for (int lane = 0; lane < 2; lane++)
					AddBox(physics, DockBoxName(end, lane, slope), Vector(LaneCentre(lane), config.m_vEdge[1], config.m_vEdge[2]), Math.Tan(degrees * Math.DEG2RAD), Outward(config), MAXIMUM_LENGTH / Math.Cos(degrees * Math.DEG2RAD), PLATE_WIDTH);
			}
		}
		foreach (string name : m_aBoxNames)
			physics.SetGeomInteractionLayer(physics.GetGeom(name), 0);
	}

	//! A box on the bridge's body whose top face falls from start toward the end.
	protected void AddBox(Physics physics, string name, vector start, float tangent, float outward, float length, float width)
	{
		vector forward;
		vector up;
		SlopeAxes(tangent, outward, forward, up);
		vector frame[4];
		frame[0] = SCR_Math3D.Cross(up, forward);
		frame[1] = up;
		frame[2] = forward;
		// AddGeom places a geometry relative to the centre of mass, not the model origin.
		frame[3] = start + forward * (length * 0.5) - up * (PLATE_THICKNESS * 0.5) - physics.GetCenterOfMass();
		vector size = Vector(width, PLATE_THICKNESS, length);
		physics.AddGeom(name, PhysicsGeom.CreateBox(size), frame, BOX_MATERIAL, EPhysicsLayerDefs.Terrain);
		m_aBoxNames.Insert(name);
		m_aBoxSizes.Insert(size);
	}

	//! BB_SupportBoxesComponent, as it adds each box: one centred past an end's Top starts off.
	void AddEndSupport(Physics physics, string name, vector centre)
	{
		int geom = physics.GetGeom(name);
		if (!m_aEnds || m_aEnds.Count() != 2 || geom < 0)
			return;

		foreach (int end, BB_BridgeRampEnd config : m_aEnds)
		{
			if (centre[2] * Outward(config) <= config.m_vTop[2] * Outward(config))
				continue;

			m_aSupportNames.Insert(name);
			m_aSupportEnds.Insert(end);
			m_aSupportLayers.Insert(physics.GetGeomInteractionLayer(geom));
			physics.SetGeomInteractionLayer(geom, 0);
			return;
		}
	}

	//! Server: the plates over fixed ground, which are not part of the bridge's own navmesh areas.
	void GetStaticPlates(notnull array<IEntity> plates)
	{
		foreach (IEntity plate : m_aPlates)
		{
			if (plate)
				plates.Insert(plate);
		}
	}

	protected void Check()
	{
		IEntity owner = GetOwner();
		PM_MooringComponent mooring = PM_MooringComponent.Cast(owner.FindComponent(PM_MooringComponent));
		if (!mooring || !m_aEnds || m_aEnds.Count() != 2 || m_sPlateMesh.IsEmpty())
		{
			if (!m_bWarnedSetup)
				Print("BB_BridgeRampComponent: " + owner.GetName() + " needs a mooring, two ends and a plate mesh, so it builds no ramps", LogLevel.ERROR);
			m_bWarnedSetup = true;
			return;
		}

		if (m_aRamps.IsEmpty())
		{
			m_aRamps.Resize(BLOCK * 2);
			m_aFitAnchors.Resize(2);
		}

		bool changed;
		bool switchedOn;
		foreach (int end, BB_BridgeRampEnd config : m_aEnds)
		{
			bool held;
			bool loose;
			IEntity anchor;
			IEntity child = owner.GetChildren();
			while (child)
			{
				vector local = owner.CoordToLocal(child.GetOrigin());
				if (child.FindComponent(BB_BridgeBoltComponent) && local[2] * config.m_vEdge[2] > 0)
				{
					if (mooring.IsPointAttached(child))
					{
						held = true;
						if (mooring.GetPointAnchorBody(child))
							anchor = mooring.GetPointAnchorBody(child);
					}
					PM_MooringPointComponent point = PM_MooringPointComponent.Cast(child.FindComponent(PM_MooringPointComponent));
					if (point && point.IsUnfastened())
						loose = true;
				}
				child = child.GetSibling();
			}

			int state = m_aRamps[end * BLOCK];
			bool fittedMoving = m_aRamps[end * BLOCK + 1] != 0;
			if (held && (state == STATE_NONE || state == STATE_LOOSE || anchor != m_aFitAnchors[end] || fittedMoving != (anchor != null)))
			{
				Fit(owner, end, config, anchor);
				changed = true;
				switchedOn = true;
			}
			else if (held && state == STATE_OFF)
			{
				m_aRamps[end * BLOCK] = STATE_ON;
				changed = true;
				switchedOn = true;
			}
			else if (!held && state == STATE_ON)
			{
				m_aRamps[end * BLOCK] = STATE_OFF;
				changed = true;
			}
			else if (!held && loose && state == STATE_NONE)
			{
				m_aRamps[end * BLOCK] = STATE_LOOSE;
				changed = true;
			}
		}
		if (!changed)
			return;

		Replication.BumpMe();
		Apply();
		BB_NavmeshBakeComponent bake = BB_NavmeshBakeComponent.Cast(owner.FindComponent(BB_NavmeshBakeComponent));
		if (switchedOn && bake)
			bake.Rebake();
	}

	protected void Fit(IEntity owner, int end, BB_BridgeRampEnd config, IEntity anchor)
	{
		m_aFitAnchors[end] = anchor;
		m_TraceAnchor = anchor;
		int at = end * BLOCK;
		m_aRamps[at] = STATE_ON;
		m_aRamps[at + 1] = 0;
		string surface = "fixed ground";
		if (anchor)
		{
			m_aRamps[at + 1] = 1;
			surface = anchor.GetName();
		}
		string summary;
		for (int lane = 0; lane < 2; lane++)
		{
			float tangent;
			float landing;
			string problem = FitLane(owner, config, LaneCentre(lane), tangent, landing);
			m_aRamps[at + 2 + lane * 2] = tangent;
			m_aRamps[at + 3 + lane * 2] = Math.Ceil((landing * Math.Sqrt(1 + tangent * tangent) + OVERRUN) / PLATE_LENGTH);
			summary += string.Format(" lands %1 m out at %2 degrees;", landing, Math.Atan2(tangent, 1) * Math.RAD2DEG);
			if (!problem.IsEmpty())
				Print(string.Format("BB_BridgeRampComponent: %1 end %2 lane %3 on %4 %5", owner.GetName(), EndName(config), lane, surface, problem), LogLevel.WARNING);
		}

		vector frame[4];
		owner.GetWorldTransform(frame);
		for (int axis = 0; axis < 4; axis++)
		{
			vector row = frame[axis];
			for (int component = 0; component < 3; component++)
				m_aRamps[at + 6 + axis * 3 + component] = row[component];
		}
		Print(string.Format("BB_BridgeRampComponent: %1 fitted its %2 end on %3:%4", owner.GetName(), EndName(config), surface, summary), LogLevel.NORMAL);
	}

	//! A straight run from the end's edge down to the first surface beyond it. It continues the slope from
	//! the deck when that lands within reach, steepens to land, and climbs to a surface above the edge.
	//! Returns why a lane has no complete ramp, or an empty string.
	protected string FitLane(IEntity owner, BB_BridgeRampEnd config, float centre, out float tangent, out float landing)
	{
		float height = config.m_vEdge[1];
		array<float> distances = {};
		array<float> surfaces = {};
		for (float sampled = SAMPLE_STEP; sampled <= MAXIMUM_LENGTH + 0.001; sampled += SAMPLE_STEP)
		{
			float surface;
			if (SampleSurface(owner, centre, height, config.m_vEdge[2] + Outward(config) * sampled, surface))
			{
				distances.Insert(sampled);
				surfaces.Insert(surface);
			}
		}
		if (distances.IsEmpty())
			return string.Format("found no surface within %1 m below or %2 m beyond the end", TRACE_BELOW, MAXIMUM_LENGTH);

		float gentlest = (height - surfaces[0]) / distances[0];
		foreach (int index, float distance : distances)
			gentlest = Math.Min(gentlest, (height - surfaces[index]) / distance);
		tangent = Math.Max(EndTangent(config), gentlest);
		if (surfaces[0] > height)
			tangent = gentlest;
		float steepest = Math.Tan(MAXIMUM_SLOPE * Math.DEG2RAD);
		tangent = Math.Clamp(tangent, -steepest, steepest);

		foreach (int at, float run : distances)
		{
			if (height - run * tangent <= surfaces[at] + 0.001)
			{
				landing = run;
				return string.Empty;
			}
		}

		landing = distances[distances.Count() - 1];
		return string.Format("would need more than %1 degrees, so its ramp ends %2 m above the surface", MAXIMUM_SLOPE, height - landing * tangent - surfaces[surfaces.Count() - 1]);
	}

	//! The slope from Top to Edge, as a tangent falling toward the end.
	protected float EndTangent(BB_BridgeRampEnd config)
	{
		return (config.m_vTop[1] - config.m_vEdge[1]) / Math.AbsFloat(config.m_vEdge[2] - config.m_vTop[2]);
	}

	//! The slopes in degrees of the boxes an end offers beyond its edge for a dock: the slope over the end,
	//! then steeper ones up to the steepest.
	protected void DockSlopes(BB_BridgeRampEnd config, notnull array<float> slopes)
	{
		for (float degrees = Math.Atan2(EndTangent(config), 1) * Math.RAD2DEG; degrees < MAXIMUM_SLOPE; degrees += SLOPE_STEP)
			slopes.Insert(degrees);
		slopes.Insert(MAXIMUM_SLOPE);
	}

	protected string DockBoxName(int end, int lane, int slope)
	{
		return string.Format("BB_RampDock%1_%2_%3", end, lane, slope);
	}

	protected float Outward(BB_BridgeRampEnd config)
	{
		if (config.m_vEdge[2] < 0)
			return -1;
		return 1;
	}

	protected float LaneCentre(int lane)
	{
		return (lane * 2 - 1) * PLATE_WIDTH * 0.5;
	}

	//! The axes of a surface that falls toward the end at the given tangent, in model space.
	protected void SlopeAxes(float tangent, float outward, out vector forward, out vector up)
	{
		float cosine = 1 / Math.Sqrt(1 + tangent * tangent);
		forward = Vector(0, -tangent * cosine, outward * cosine);
		up = Vector(0, cosine, outward * tangent * cosine);
	}

	//! The highest surface across a lane at one distance, as model-space height. Static ends meet terrain and
	//! static objects such as rocks; a dock end meets only the dock.
	protected bool SampleSurface(IEntity owner, float centre, float height, float z, out float surface)
	{
		bool found;
		BaseWorld world = owner.GetWorld();
		for (int side = -1; side <= 1; side++)
		{
			vector point = owner.CoordToParent(Vector(centre + side * (PLATE_WIDTH * 0.5 - EDGE_INSET), height, z));
			TraceParam param = new TraceParam();
			param.Start = point + Vector(0, TRACE_ABOVE, 0);
			param.End = point - Vector(0, TRACE_BELOW, 0);
			param.Flags = TraceFlags.ENTS;
			if (!m_TraceAnchor)
				param.Flags = TraceFlags.ENTS | TraceFlags.WORLD;
			param.LayerMask = EPhysicsLayerPresets.VehicleCast;
			float fraction = world.TraceMove(param, FilterSurface);
			if (fraction >= 1)
				continue;

			vector hit = owner.CoordToLocal(param.Start + (param.End - param.Start) * fraction);
			if (!found || hit[1] > surface)
				surface = hit[1];
			found = true;
		}
		return found;
	}

	protected bool FilterSurface(notnull IEntity entity)
	{
		if (m_TraceAnchor)
			return entity == m_TraceAnchor;

		IEntity ancestor = entity;
		while (ancestor)
		{
			Physics physics = ancestor.GetPhysics();
			if (ancestor == GetOwner() || m_aPlates.Contains(ancestor) || (physics && physics.IsDynamic()))
				return false;
			ancestor = ancestor.GetParent();
		}
		return true;
	}

	protected void OnRampsChanged()
	{
		SetEventMask(GetOwner(), EntityEvent.FRAME);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		// A client's copy of the bridge has its body by its first frame.
		if (!owner.GetPhysics())
			return;

		Apply();
		ClearEventMask(owner, EntityEvent.FRAME);
	}

	protected void Apply()
	{
		IEntity owner = GetOwner();
		if (!owner || owner.IsDeleted() || !owner.GetPhysics() || !m_aEnds || m_aEnds.Count() != 2 || m_aRamps.Count() != BLOCK * 2)
			return;

		for (int end = 0; end < 2; end++)
		{
			int at = end * BLOCK;
			bool rebuild = m_aApplied.Count() != BLOCK * 2;
			for (int index = at + 1; index < at + BLOCK && !rebuild; index++)
				rebuild = m_aApplied[index] != m_aRamps[index];
			if (rebuild)
			{
				RemovePlates(end);
				if ((m_aRamps[at] == STATE_ON || m_aRamps[at] == STATE_OFF) && m_aRamps[at + 1] == 0)
					BuildPlates(owner, end);
			}
			if (rebuild || m_aApplied[at] != m_aRamps[at])
			{
				SetPlatesOn(end, m_aRamps[at] == STATE_ON);
				SetBoxes(owner.GetPhysics(), end);
			}
		}
		m_aApplied.Copy(m_aRamps);
	}

	//! While an end is held, switches on its box over the end, and on a dock for each lane the gentlest box
	//! at least as steep as its fit. Its support boxes are on once its bolts let go or meet nothing.
	protected void SetBoxes(Physics physics, int end)
	{
		int at = end * BLOCK;
		foreach (int index, string name : m_aSupportNames)
		{
			int support = physics.GetGeom(name);
			if (m_aSupportEnds[index] != end || support < 0)
				continue;

			int layer;
			if (m_aRamps[at] == STATE_OFF || m_aRamps[at] == STATE_LOOSE)
				layer = m_aSupportLayers[index];
			physics.SetGeomInteractionLayer(support, layer);
		}

		int top = physics.GetGeom("BB_RampTop" + end);
		if (top >= 0 && m_aRamps[at] == STATE_ON)
			physics.SetGeomInteractionLayer(top, EPhysicsLayerDefs.Terrain);
		else if (top >= 0)
			physics.SetGeomInteractionLayer(top, 0);

		array<float> slopes = {};
		DockSlopes(m_aEnds[end], slopes);
		for (int lane = 0; lane < 2; lane++)
		{
			float fitted = Math.Atan2(m_aRamps[at + 2 + lane * 2], 1) * Math.RAD2DEG;
			bool chosen = m_aRamps[at] != STATE_ON || m_aRamps[at + 1] == 0;
			foreach (int slope, float degrees : slopes)
			{
				int layer = 0;
				if (!chosen && degrees >= fitted - 0.01)
				{
					layer = EPhysicsLayerDefs.Terrain;
					chosen = true;
				}
				int geom = physics.GetGeom(DockBoxName(end, lane, slope));
				if (geom >= 0)
					physics.SetGeomInteractionLayer(geom, layer);
			}
		}
	}

	protected void BuildPlates(IEntity owner, int end)
	{
		Resource mesh = Resource.Load(m_sPlateMesh);
		if (!mesh || !mesh.IsValid())
		{
			Print("BB_BridgeRampComponent: " + owner.GetName() + " cannot load its plate mesh, so it builds no ramps", LogLevel.ERROR);
			return;
		}

		int at = end * BLOCK;
		vector frame[4];
		for (int axis = 0; axis < 4; axis++)
			frame[axis] = Vector(m_aRamps[at + 6 + axis * 3], m_aRamps[at + 7 + axis * 3], m_aRamps[at + 8 + axis * 3]);

		BB_BridgeRampEnd config = m_aEnds[end];
		for (int lane = 0; lane < 2; lane++)
		{
			vector forward;
			vector up;
			SlopeAxes(m_aRamps[at + 2 + lane * 2], Outward(config), forward, up);
			vector right = SCR_Math3D.Cross(up, forward);
			vector start = Vector(LaneCentre(lane), config.m_vEdge[1], config.m_vEdge[2]);
			int plates = m_aRamps[at + 3 + lane * 2];
			for (int plate = 0; plate < plates; plate++)
			{
				vector origin = start + forward * (plate * PLATE_LENGTH);
				vector transform[4];
				transform[0] = right.Multiply3(frame);
				transform[1] = up.Multiply3(frame);
				transform[2] = forward.Multiply3(frame);
				transform[3] = origin.Multiply4(frame);
				IEntity piece = SpawnPlate(owner, mesh, transform);
				if (!piece)
					return;

				m_aPlates.Insert(piece);
				m_aPlateEnds.Insert(end);
				m_aPlateStartsLane.Insert(plate == 0);
			}
		}
	}

	protected IEntity SpawnPlate(IEntity owner, Resource mesh, vector transform[4])
	{
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.MatrixCopy(transform, params.Transform);
		IEntity plate = GetGame().SpawnEntity(GenericEntity, owner.GetWorld(), params);
		if (!plate)
			return null;

		plate.SetObject(mesh.GetResource().ToVObject(), "");
		plate.ClearFlags(EntityFlags.VISIBLE);
		if (Physics.CreateStatic(plate, EPhysicsLayerPresets.Terrain))
			return plate;

		Print("BB_BridgeRampComponent: the plate mesh of " + owner.GetName() + " has no colliders, so it builds no ramps", LogLevel.ERROR);
		delete plate;
		return null;
	}

	protected void RemovePlates(int end)
	{
		for (int index = m_aPlates.Count() - 1; index >= 0; index--)
		{
			if (m_aPlateEnds[index] != end)
				continue;

			IEntity plate = m_aPlates[index];
			if (plate && !plate.IsDeleted())
				delete plate;
			m_aPlates.Remove(index);
			m_aPlateEnds.Remove(index);
			m_aPlateStartsLane.Remove(index);
		}
	}

	protected void SetPlatesOn(int end, bool on)
	{
		int layer;
		if (on)
			layer = EPhysicsLayerPresets.Terrain;
		foreach (int index, IEntity plate : m_aPlates)
		{
			if (m_aPlateEnds[index] != end || !plate || plate.IsDeleted() || !plate.GetPhysics())
				continue;

			Physics physics = plate.GetPhysics();
			for (int geom = physics.GetNumGeoms() - 1; geom >= 0; geom--)
				physics.SetGeomInteractionLayer(geom, layer);
		}
	}

	protected string EndName(BB_BridgeRampEnd config)
	{
		if (Outward(config) < 0)
			return "-Z";
		return "+Z";
	}

	//! Show Ramps: draws each part of the ramp labelled with its slope from the horizontal. Outlines show
	//! through other geometry.
	protected void DrawDebug()
	{
		IEntity owner = GetOwner();
		if (!owner || owner.IsDeleted() || !owner.GetPhysics())
			return;

		Physics physics = owner.GetPhysics();
		foreach (int index, string name : m_aBoxNames)
		{
			int geom = physics.GetGeom(name);
			if (geom < 0 || physics.GetGeomInteractionLayer(geom) == 0)
				continue;

			vector transform[4];
			physics.GetGeomWorldTransform(geom, transform);
			vector half = m_aBoxSizes[index] * 0.5;
			if (name.Contains("Top"))
				DrawPart(owner.GetWorld(), transform, half * -1, half, 0, 220, 255, "over end");
			else
				DrawPart(owner.GetWorld(), transform, half * -1, half, 255, 140, 0, "dock");
		}
		foreach (int plateIndex, IEntity plate : m_aPlates)
		{
			if (!plate)
				continue;

			vector plateTransform[4];
			plate.GetWorldTransform(plateTransform);
			string label;
			if (m_aPlateStartsLane[plateIndex])
				label = "ground";
			DrawPart(owner.GetWorld(), plateTransform, Vector(-PLATE_WIDTH * 0.5, -PLATE_THICKNESS, 0), Vector(PLATE_WIDTH * 0.5, 0, PLATE_LENGTH), 60, 255, 60, label);
		}
		MeasureTerrainEnds(owner);
	}

	protected void DrawPart(BaseWorld world, vector transform[4], vector low, vector high, int red, int green, int blue, string label)
	{
		Shape fill = Shape.Create(ShapeType.BBOX, ARGB(90, red, green, blue), ShapeFlags.TRANSP | ShapeFlags.DOUBLESIDE | ShapeFlags.NOOUTLINE | ShapeFlags.ONCE, low, high);
		fill.SetMatrix(transform);
		Shape outline = Shape.Create(ShapeType.BBOX, ARGB(255, red, green, blue), ShapeFlags.WIREFRAME | ShapeFlags.NOZBUFFER | ShapeFlags.ONCE, low, high);
		outline.SetMatrix(transform);
		if (label.IsEmpty())
			return;

		vector forward = transform[2];
		vector middle = (low + high) * 0.5;
		vector centre = middle.Multiply4(transform);
		string text = string.Format("%1 %2 deg", label, Math.Round(Math.Asin(Math.AbsFloat(forward[1])) * Math.RAD2DEG * 10) * 0.1);
		DebugTextWorldSpace.Create(world, text, DebugTextFlags.FACE_CAMERA | DebugTextFlags.CENTER | DebugTextFlags.ONCE, centre[0], centre[1] + 0.4, centre[2], 12, ARGB(255, red, green, blue), ARGB(160, 0, 0, 0));
	}

	//! Logs every MEASURE_SECONDS how far the bolts of each end on fixed ground moved up and down, judged as the
	//! BB regression judges the demo's shore bolts.
	protected void MeasureTerrainEnds(IEntity owner)
	{
		float now = owner.GetWorld().GetWorldTime() * 0.001;
		if (m_fMeasureStart < 0)
		{
			m_aMeasuredBolts.Clear();
			m_aMeasuredLow.Clear();
			m_aMeasuredHigh.Clear();
			m_fMeasureStart = now;
		}

		IEntity child = owner.GetChildren();
		while (child)
		{
			vector origin = child.GetOrigin();
			int index = m_aMeasuredBolts.Find(child);
			if (index >= 0)
			{
				m_aMeasuredLow[index] = Math.Min(m_aMeasuredLow[index], origin[1]);
				m_aMeasuredHigh[index] = Math.Max(m_aMeasuredHigh[index], origin[1]);
			}
			else if (TerrainEndOf(owner, child) >= 0)
			{
				m_aMeasuredBolts.Insert(child);
				m_aMeasuredLow.Insert(origin[1]);
				m_aMeasuredHigh.Insert(origin[1]);
			}
			child = child.GetSibling();
		}
		if (now - m_fMeasureStart < MEASURE_SECONDS)
			return;

		for (int end = 0; end < 2; end++)
		{
			float travel = -1;
			foreach (int bolt, IEntity measured : m_aMeasuredBolts)
			{
				if (measured && TerrainEndOf(owner, measured) == end)
					travel = Math.Max(travel, m_aMeasuredHigh[bolt] - m_aMeasuredLow[bolt]);
			}
			if (travel < 0)
				continue;

			LogLevel level = LogLevel.NORMAL;
			string verdict = "within";
			if (travel > MAXIMUM_TRAVEL)
			{
				level = LogLevel.WARNING;
				verdict = "beyond";
			}
			Print(string.Format("BB_BridgeRampComponent: %1 at %2: the bolts of its %3 end on fixed ground moved %4 mm up and down in %5 s, %6 the %7 mm allowed", owner.GetName(), owner.GetOrigin(), EndName(m_aEnds[end]), travel * 1000, MEASURE_SECONDS, verdict, MAXIMUM_TRAVEL * 1000), level);
		}
		m_fMeasureStart = -1;
	}

	//! The end whose bolt this child is, while that end is held on fixed ground, or -1.
	protected int TerrainEndOf(IEntity owner, IEntity child)
	{
		if (!child.FindComponent(BB_BridgeBoltComponent) || m_aRamps.Count() != BLOCK * 2)
			return -1;

		vector local = owner.CoordToLocal(child.GetOrigin());
		foreach (int end, BB_BridgeRampEnd config : m_aEnds)
		{
			if (local[2] * config.m_vEdge[2] > 0 && m_aRamps[end * BLOCK] == STATE_ON && m_aRamps[end * BLOCK + 1] == 0)
				return end;
		}
		return -1;
	}

	override void OnDelete(IEntity owner)
	{
		GetGame().GetCallqueue().Remove(Check);
		GetGame().GetCallqueue().Remove(DrawDebug);
		foreach (IEntity plate : m_aPlates)
		{
			if (plate && !plate.IsDeleted())
				delete plate;
		}
		super.OnDelete(owner);
	}
}
