[EntityEditorProps(category: "GameScripted/Rope Ladder", description: "A rope ladder hung along this polyline. The first point is the top and local +Z faces the climber.")]
class RL_RopeLadderEntityClass : PolylineShapeEntityClass
{
#ifdef WORKBENCH
	// Storing writes keys too, which calls the hook again.
	protected static bool s_bStoring;

	// The engine reads its ladders and their prompts from the entity's data, so the editor
	// stores them in the same edit as each change to the ladder.
	static override bool _WB_OnKeyChanged(WorldEditorAPI api, IEntitySource src, string key, BaseContainerList ownerContainers, IEntitySource parent)
	{
		if (s_bStoring || api.UndoOrRedoIsRestoring())
			return false;

		s_bStoring = true;
		RL_RopeLadderEntity.StoreClimb(api, src);
		s_bStoring = false;
		return false;
	}
#endif
}

class RL_RopeLadderEntity : PolylineShapeEntity
{
	// The engine climbs a ladder 0.32 m at a time, so the steps are spaced to match.
	protected static const float STEP = 0.32;
	// The climber's line, in front of the ropes.
	protected static const vector FRONT = "0 0 0.06";
	// An engine ladder is straight, so each straight stretch of the polyline has its own,
	// running on this far past the bends at its ends. A climber can pass a bend by a metre
	// before changing stretch. The engine takes one that joins a ladder within 2.5 m of its
	// top for one stepping on from above, starts the climb over the top 1.92 m below it, and
	// dismounts a climber at the bottom.
	protected static const float ABOVE_BEND = 4.48;
	protected static const float BELOW_BEND = 1.92;
	// So a bend this close to the top is not climbed: the top stretch runs past it.
	protected static const float TOP_STRETCH = 3.84;
	// Nor is a bend this close to the bottom: a climber setting off from the bottom has not
	// climbed long enough by then to change stretch (see RL_RopeLadderClimber.c).
	protected static const float BOTTOM_STRETCH = 0.96;
	// A climber changes stretch once it is this far past a bend.
	protected static const float PAST_BEND = 0.16;
	// The engine did not mount a stretch leaning 31 degrees from upright; 25 worked.
	protected static const float MAX_LEAN = 25;
	// Sections of 16, 4 and 1 steps. Each hangs from its origin down its local -Y.
	protected static const ResourceName SECTION_16 = "{A3C35EBF6FA43EBE}Assets/RopeLadder/RL_RopeLadder_16.xob";
	protected static const ResourceName SECTION_4 = "{E8B390717E410599}Assets/RopeLadder/RL_RopeLadder_4.xob";
	protected static const ResourceName SECTION_1 = "{27E2F0FF474E6F70}Assets/RopeLadder/RL_RopeLadder_1.xob";
	protected static const string MODERN = "$remap 'RL_Rope' '{B6ED485BFB4B413A}Assets/RopeLadder/RL_Rope_Modern.emat';$remap 'RL_Step' '{F61633B461FAF0EE}Assets/RopeLadder/RL_Step_Modern.emat';";

	protected static ref array<RL_RopeLadderEntity> s_aBent = {};

	[Attribute(desc: "Black synthetic ropes and grey steps instead of manila and wood")]
	protected bool m_bModern;

	protected ref array<IEntity> m_aSections = {};
	protected ref array<ref Resource> m_aModels = {};
	protected ref array<vector> m_aPoints = {};
	// Distance along the polyline to each point after the first.
	protected ref array<float> m_aEnds = {};
	// The points a climb's stretches run between, top first.
	protected ref array<int> m_aBends = {};
	// The engine ladder of each stretch, top first.
	protected ref array<Managed> m_aLadders = {};
	protected int m_iSteps;

	void RL_RopeLadderEntity(IEntitySource src, IEntity parent)
	{
		SetEventMask(EntityEvent.INIT);
	}

	void ~RL_RopeLadderEntity()
	{
		s_aBent.RemoveItem(this);
		DeleteSections();
	}

	override void EOnInit(IEntity owner)
	{
		if (System.IsConsoleApp())
			Measure();
		else
			Build();
		FindComponents(LadderComponent, m_aLadders);
		// The player's interaction handler only finds entities in the scene, which a shape entity is not.
		if (GetGame().InPlayMode())
			ClearFlags(EntityFlags.NO_LINK, false);
		int stretches = m_aBends.Count() - 1;
		// The editor leaves an instance the spare ladders its prefab gave it, after the ones it uses.
		if (stretches > 0 && m_aLadders.Count() > stretches)
			m_aLadders.Resize(stretches);
		if (m_aLadders.Count() == stretches && stretches > 1)
			s_aBent.Insert(this);
		else if (m_aLadders.Count() != stretches && GetGame().InPlayMode())
			Print("RL_RopeLadderEntity: " + GetName() + " has " + stretches + " stretches but " + m_aLadders.Count() + " ladders stored; edit it in the World Editor to store its climb, then save", LogLevel.ERROR);
	}

	//! The bent ladder this engine ladder belongs to, and which stretch of it.
	static RL_RopeLadderEntity FindBent(LadderComponent ladder, out int stretch)
	{
		foreach (RL_RopeLadderEntity bent : s_aBent)
		{
			stretch = bent.m_aLadders.Find(ladder);
			if (stretch != -1)
				return bent;
		}
		return null;
	}

	//! The engine ladder for a climber at this position, moving on from the stretch it is on.
	LadderComponent LadderAt(vector position, inout int stretch)
	{
		vector local = CoordToLocal(position);
		while (stretch > 0 && vector.Dot(local - Bend(stretch), Down(stretch)) < -PAST_BEND)
			stretch--;
		while (stretch < m_aLadders.Count() - 1 && vector.Dot(local - Bend(stretch + 1), Down(stretch)) > PAST_BEND)
			stretch++;
		return LadderComponent.Cast(m_aLadders[stretch]);
	}

	//! How far along its stretch a climber is from the nearer bend, negative once past it.
	float FromBend(vector position, int stretch)
	{
		vector local = CoordToLocal(position);
		float nearer = float.MAX;
		if (stretch > 0)
			nearer = vector.Dot(local - Bend(stretch), Down(stretch));
		if (stretch < m_aLadders.Count() - 1)
			nearer = Math.Min(nearer, vector.Dot(Bend(stretch + 1) - local, Down(stretch)));
		return nearer;
	}

	protected vector Bend(int bend)
	{
		return m_aPoints[m_aBends[bend]];
	}

	protected vector Down(int stretch)
	{
		return (Bend(stretch + 1) - Bend(stretch)).Normalized();
	}

	// The engine leaves the sections behind when it deletes the ladder.
	protected void DeleteSections()
	{
		foreach (IEntity section : m_aSections)
		{
			if (section)
				delete section;
		}
		m_aSections.Clear();
		m_aModels.Clear();
	}

	protected void Measure()
	{
		m_aPoints.Clear();
		GetPointsPositions(m_aPoints);
		m_iSteps = MeasureClimb(m_aPoints, m_aEnds, m_aBends);
	}

	// Fills the distance along the polyline to each point after the first and the points the
	// climb's stretches run between, and returns the number of steps.
	protected static int MeasureClimb(array<vector> points, array<float> ends, array<int> bends)
	{
		ends.Clear();
		bends.Clear();
		float length;
		for (int point = 1; point < points.Count(); point++)
		{
			length += vector.Distance(points[point - 1], points[point]);
			ends.Insert(length);
		}
		int steps = (length + 0.001) / STEP;
		foreach (int bend, vector position : points)
		{
			if (bend == 0 || bend == points.Count() - 1 || (ends[bend - 1] >= TOP_STRETCH && steps * STEP - ends[bend - 1] >= BOTTOM_STRETCH))
				bends.Insert(bend);
		}
		return steps;
	}

	protected void Build()
	{
		DeleteSections();
		Measure();
		if (m_iSteps < 1)
		{
			Print("RL_RopeLadderEntity: " + GetName() + " needs a polyline at least one step (" + STEP + " m) long", LogLevel.ERROR);
			return;
		}

		int step;
		while (step < m_iSteps)
		{
			int segment;
			vector top = PointAt(m_aPoints, m_aEnds, step * STEP, segment);
			int straight = (m_aEnds[segment] - step * STEP + 0.001) / STEP;
			int size = 1;
			if (straight >= 16 && m_iSteps - step >= 16)
				size = 16;
			else if (straight >= 4 && m_iSteps - step >= 4)
				size = 4;

			vector transform[4];
			transform[1] = (top - PointAt(m_aPoints, m_aEnds, (step + size) * STEP, segment)).Normalized();
			transform[0] = vector.Right - transform[1] * vector.Dot(vector.Right, transform[1]);
			if (transform[0].LengthSq() < 0.0001)
			{
				Print("RL_RopeLadderEntity: " + GetName() + " runs along its own width (local X); turn the ladder", LogLevel.ERROR);
				return;
			}
			transform[0] = transform[0].Normalized();
			transform[2] = SCR_Math3D.Cross(transform[0], transform[1]);
			transform[3] = top;
			AddSection(size, transform);
			step += size;
		}
	}

	protected static vector PointAt(array<vector> points, array<float> ends, float distance, out int segment)
	{
		segment = 0;
		while (segment < ends.Count() - 1 && distance > ends[segment] - 0.001)
			segment++;
		float start;
		if (segment > 0)
			start = ends[segment - 1];
		float along = (distance - start) / (ends[segment] - start);
		return vector.Lerp(points[segment], points[segment + 1], Math.Min(along, 1));
	}

	protected void AddSection(int size, vector transform[4])
	{
		ResourceName model = SECTION_1;
		if (size == 16)
			model = SECTION_16;
		else if (size == 4)
			model = SECTION_4;
		Resource resource = Resource.Load(model);
		if (!resource.IsValid())
		{
			Print("RL_RopeLadderEntity: cannot load " + model, LogLevel.ERROR);
			return;
		}
		string materials;
		if (m_bModern)
			materials = MODERN;
		IEntity section = GetGame().SpawnEntity(GenericEntity, GetWorld());
		section.SetObject(resource.GetResource().ToVObject(), materials);
		AddChild(section, -1, EAddChildFlags.AUTO_TRANSFORM);
		section.SetLocalTransform(transform);
		m_aSections.Insert(section);
		m_aModels.Insert(resource);
	}

#ifdef WORKBENCH
	// Redraws the ladder while a point is dragged; the climb is stored once the edit is made.
	override int _WB_GetAfterWorldUpdateSpecs(IEntitySource src)
	{
		return EEntityFrameUpdateSpecs.CALL_WHEN_ENTITY_SELECTED;
	}

	override void _WB_AfterWorldUpdate(float timeSlice)
	{
		array<vector> points = {};
		GetPointsPositions(points);
		bool changed = points.Count() != m_aPoints.Count();
		for (int point; !changed && point < points.Count(); point++)
			changed = vector.DistanceSq(points[point], m_aPoints[point]) > 0.000001;
		if (changed)
			Build();
	}

	//! Stores the stretches and prompts that the ladder's saved polyline gives.
	static void StoreClimb(WorldEditorAPI api, IEntitySource src)
	{
		BaseContainer prefab = src.GetAncestor();
		BaseContainerList prefabPoints;
		if (prefab)
			prefabPoints = prefab.GetObjectArray("Points");
		array<vector> points = {};
		BaseContainerList saved = src.GetObjectArray("Points");
		int inherited;
		bool reordered;
		for (int index; saved && index < saved.Count(); index++)
		{
			BaseContainer point = saved.Get(index);
			vector position;
			point.Get("Position", position);
			points.Insert(position);
			// An inherited point the instance leaves alone is the prefab's own container; one it moves has an ancestor.
			bool own = !point.GetAncestor();
			for (int other; own && prefabPoints && other < prefabPoints.Count(); other++)
				own = prefabPoints.Get(other) != point;
			if (!own)
			{
				reordered = reordered || inherited < index;
				inherited++;
			}
		}
		if (reordered || (prefabPoints && inherited < prefabPoints.Count()))
			Print("RL_RopeLadderEntity: " + src.GetName() + " will not load as drawn: loading puts the points it inherits from its prefab first and restores deleted ones; move those points instead, and add new points after them", LogLevel.WARNING);
		array<float> ends = {};
		array<int> bends = {};
		int steps = MeasureClimb(points, ends, bends);
		if (steps < 1)
			return;
		if (bends.Count() < points.Count())
			Print("RL_RopeLadderEntity: " + src.GetName() + " bends within " + TOP_STRETCH + " m of its top or " + BOTTOM_STRETCH + " m of its bottom; the climb runs straight past that bend", LogLevel.WARNING);

		vector angles;
		src.Get("angles", angles);
		vector turn[3];
		Math3D.AnglesToMatrix(Vector(angles[1], angles[0], angles[2]), turn);
		int lowest = bends.Count() - 2;
		int segment;
		array<vector> tops = {};
		array<vector> bottoms = {};
		for (int stretch; stretch <= lowest; stretch++)
		{
			vector top = points[bends[stretch]];
			vector down = (points[bends[stretch + 1]] - top).Normalized();
			vector upright = down.Multiply3(turn);
			float lean = Math.Acos(-upright[1]) * Math.RAD2DEG;
			if (lean > MAX_LEAN)
				Print("RL_RopeLadderEntity: " + src.GetName() + " leans " + Math.Round(lean) + " degrees from upright; the engine does not climb a ladder leaning more than about " + MAX_LEAN, LogLevel.WARNING);
			if (stretch > 0)
				top -= down * ABOVE_BEND;
			// Each stretch ends on a step: the last on the lowest, the others on one past their bend.
			vector bottom = PointAt(points, ends, steps * STEP, segment);
			if (stretch < lowest)
			{
				float bend = ends[bends[stretch + 1] - 1];
				bottom = points[bends[stretch + 1]] + down * (Math.Ceil((bend + BELOW_BEND) / STEP) * STEP - bend);
			}
			tops.Insert(top + FRONT);
			bottoms.Insert(bottom + FRONT);
		}
		vector topPrompt = points[0] + "0 0.3 0.06";
		vector bottomPrompt = PointAt(points, ends, Math.Max(steps * STEP - 2, 0), segment) + "0 0 0.3";
		Store(api, src, tops, bottoms, topPrompt, bottomPrompt);
	}

	protected static void Store(WorldEditorAPI api, IEntitySource src, array<vector> tops, array<vector> bottoms, vector topPrompt, vector bottomPrompt)
	{
		bool manage = !api.IsDoingEditAction();
		if (manage)
			api.BeginEntityAction();
		array<IEntityComponentSource> ladders = {};
		for (int index; index < src.GetComponentCount(); index++)
		{
			if (src.GetComponent(index).GetClassName() == "LadderComponent")
				ladders.Insert(src.GetComponent(index));
		}
		for (int extra = ladders.Count() - 1; extra >= 0 && ladders.Count() > tops.Count(); extra--)
		{
			// An instance keeps the ladders its prefab gave it; the game leaves the spares unused.
			if (ladders[extra].GetAncestor())
				continue;
			api.DeleteComponent(src, ladders[extra]);
			ladders.RemoveOrdered(extra);
		}
		for (int added = ladders.Count(); added < tops.Count(); added++)
			api.CreateComponent(src, "LadderComponent");

		int stretch;
		for (int component; component < src.GetComponentCount(); component++)
		{
			BaseContainer data = src.GetComponent(component);
			if (data.GetClassName() == "LadderComponent" && stretch < tops.Count())
			{
				StoreOffset(api, src, data, {new ContainerIdPathEntry("components", component)}, "TopFrontPositionInfo", tops[stretch]);
				StoreOffset(api, src, data, {new ContainerIdPathEntry("components", component)}, "BottomFrontPositionInfo", bottoms[stretch]);
				stretch++;
			}
			else if (data.GetClassName() == "ActionsManagerComponent")
			{
				BaseContainerList contexts = data.GetObjectArray("ActionContexts");
				StoreOffset(api, src, contexts.Get(0), {new ContainerIdPathEntry("components", component), new ContainerIdPathEntry("ActionContexts", 0)}, "Position", topPrompt);
				StoreOffset(api, src, contexts.Get(1), {new ContainerIdPathEntry("components", component), new ContainerIdPathEntry("ActionContexts", 1)}, "Position", bottomPrompt);
				// The bottom prompt mounts the lowest stretch.
				int mounted;
				data.GetObjectArray("additionalActions").Get(1).Get("m_iLadderComponentIndex", mounted);
				int lowest = tops.Count() - 1;
				if (mounted != lowest)
					api.SetVariableValue(src, {new ContainerIdPathEntry("components", component), new ContainerIdPathEntry("additionalActions", 1)}, "m_iLadderComponentIndex", lowest.ToString());
			}
		}
		if (manage)
			api.EndEntityAction();
	}

	// Stores a point's offset if it differs, creating the point on a new ladder.
	protected static void StoreOffset(WorldEditorAPI api, IEntitySource src, BaseContainer owner, array<ref ContainerIdPathEntry> path, string name, vector offset)
	{
		BaseContainer point = owner.GetObject(name);
		vector stored;
		if (point)
			point.Get("Offset", stored);
		if (point && vector.DistanceSq(stored, offset) < 0.000001)
			return;
		if (!point)
			api.CreateObjectVariableMember(src, path, name, "PointInfo");
		path.Insert(new ContainerIdPathEntry(name));
		if (!point)
			api.SetVariableValue(src, path, "Angles", "0 180 0");
		api.SetVariableValue(src, path, "Offset", offset.ToString(false));
	}
#endif
}
