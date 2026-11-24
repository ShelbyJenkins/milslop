[EntityEditorProps(category: "GameScripted/Nobody's Sea", description: "Lays a river out once, when Lay Out is ticked: nested in the water shape that carries the RiverEntity, beside a guide spline nested there too, it gives that water a point every 4 m along the guide, reaching from one shore to the other, where a rock or a wall counts as much as the terrain. Marks where the water stands in the air.", color: "80 160 255 255", dynamicBox: true)]
class NS_RiverBankFitEntityClass : GeneratorBaseEntityClass
{
#ifdef WORKBENCH
	//------------------------------------------------------------------------------------------------
	static override void _WB_OnDelete(WorldEditorAPI api, IEntitySource src)
	{
		NS_RiverBankFitEntity.Forget(api, src.GetParent());
	}

	//------------------------------------------------------------------------------------------------
	static override int _WB_GetAfterWorldUpdateSpecs(WorldEditorAPI api, IEntitySource src)
	{
		return EEntityFrameUpdateSpecs.CALL_ALWAYS;
	}

	//------------------------------------------------------------------------------------------------
	static override void _WB_AfterWorldUpdate(WorldEditorAPI api, IEntitySource src, float timeSlice)
	{
		NS_RiverBankFitEntity fit = NS_RiverBankFitEntity.Cast(api.SourceToEntity(src));
		if (fit)
			fit.EditorUpdate(api, src);

		NS_RiverBankFitEntity.DrawMarks();
	}
#endif
}

class NS_RiverBankFitEntity : GeneratorBaseEntity
{
	[Attribute("40", UIWidgets.EditBox, "How far either side of the spline to look for a bank, in metres. Also caps the fitted half-width.", params: "1 200 0.5", category: "Bank fit")]
	protected float m_fSearchDistance;

	[Attribute("0.25", UIWidgets.EditBox, "How far below the lower bank the water surface sits, in metres.", params: "0 5 0.05", category: "Bank fit")]
	protected float m_fBankMargin;

	[Attribute("0", UIWidgets.EditBox, "With Fit Heights on, carry this much water over the river bed instead of filling it to the banks, which is what keeps a navigable river inside them. Spline Offset Up does not add to it. 0 fills it to the banks.", params: "0 20 0.1", category: "Bank fit")]
	protected float m_fTargetDepth;

	[Attribute("0", UIWidgets.EditBox, "With Fit Heights on, raise the water wherever less than this width of it runs unbroken across the spline, until it does or the banks hold no more. The rise is carried upstream, so the river still runs downhill. 0 leaves the width to the depth.", params: "0 100 0.1", category: "Bank fit")]
	protected float m_fMinWidth;

	[Attribute("0", UIWidgets.CheckBox, "Put the water at the highest level its banks hold plus the river's Spline Offset Up, kept running downhill, so the offset raises it above the banks and the widths follow. Off, the water takes the guide's heights.", category: "Bank fit")]
	protected bool m_bFitHeights;

	[Attribute("1", UIWidgets.CheckBox, "Draw where this water stands in open air as red walls in the editor.", category: "Bank fit")]
	protected bool m_bShowFaults;

	[Attribute("0", UIWidgets.CheckBox, "Lay the river out with the settings above. A river is laid out only once: one already laid out is left as it is, with any edits made to it by hand. Unticks itself.", category: "Bank fit")]
	protected bool m_bLayOut;

#ifdef WORKBENCH
	protected static const float SAMPLE_SPACING = 0.5;
	protected static const float NO_BANK = -10000;
	protected static const float MIN_FIXED_WIDTH = 0.1;
	//! The editor's own field stops at 100 m, but the river builds whatever width it is given; 400 m is checked
	protected static const float MAX_FIXED_WIDTH = 400;
	protected static const string FIXED_MODE = "Fixed";
	protected static const float FACE_TOLERANCE = 0.1;
	protected static const float PROBE_SPACING = 0.5;
	protected static const float PROBE_LIFT = 0.05;
	protected static const float OBJECT_HEIGHT = 100;
	//! more air than this under an object and it is a deck the water runs beneath; a rock's lip over a
	//! falling bank stays under it
	protected static const float OVERHANG_GAP = 2.5;
	protected static const int PASS_LIMIT = 8;
	protected static const float WIDTH_CLEARANCE = 0.1;
	protected static const int MAX_MARKS = 2000;
	protected static const int MARK_CHUNK = 90;
	protected static const int SETTLE_FRAMES = 3;
	//! laid-out water has a point this often along its guide
	protected static const float STATION_SPACING = 4;
	//! its bed is the lowest terrain this far either side of the guide
	protected static const float BED_REACH = 4;
	//! a bank that runs this far rising less than FLAT_RISE is a flat, and the water stops below its lip
	protected static const float FLAT_RUN = 6;
	protected static const float FLAT_RISE = 0.1;
	//! level ground lower than this over the bed is the channel's own floor, not a flat beside it
	protected static const float FLAT_ABOVE_BED = 0.5;
	//! a river with no water to start in comes up out of the ground at its head, this far over its bed
	protected static const float SPRING_DEPTH = 0.05;
	//! an edge this many times the river's usual reach from its guide is a section run along the river
	//! at a hairpin, not across it
	protected static const float STRAY_REACH = 3;
	//! each edge is eased outward over this far either side
	protected static const float EDGE_EASE = 8;
	//! NOZBUFFER: the water's own surface is drawn over the gap it leaves, and would hide the mark for it
	protected static const ShapeFlags MARK_FLAGS = ShapeFlags.TRANSP | ShapeFlags.DOUBLESIDE | ShapeFlags.NOOUTLINE | ShapeFlags.NOZBUFFER;

	//! The editor rebuilds this entity on every change, taking anything it owns with it, so the marks
	//! are held as plain geometry outside the instance and redrawn every editor frame, a set for each
	//! fit so that judging one river leaves the others' standing. s_aWalls is the set being filled.
	protected static ref map<IEntitySource, ref array<vector>> s_mWalls = new map<IEntitySource, ref array<vector>>();
	protected static ref array<vector> s_aWalls;

	//! Our other fitted rivers this one may run into, as their outlines; Everon's own carry no fit
	protected ref array<ref array<vector>> m_aJoined = {};

	protected float m_fSeenOffsetUp;
	protected float m_fSeenWidth;
	protected float m_fSeenDepth;

	// the editor rebuilds this entity as the world is edited, so what has to outlive that is static,
	// and kept for each fit, since every fit counts down on every frame
	protected static ref map<IEntitySource, int> s_mSettleIn = new map<IEntitySource, int>();
	//! the guides hidden since the world was opened, by source; a guide shown again by hand stays shown
	protected static ref array<IEntitySource> s_aHidGuides = {};
	protected int m_iFixedWidthMode = -1;

	//------------------------------------------------------------------------------------------------
	override bool _WB_OnKeyChanged(BaseContainer src, string key, BaseContainerList ownerContainers, IEntity parent)
	{
		BaseContainerTools.WriteToInstance(this, src);

		WorldEditorAPI api = _WB_GetEditorAPI();
		if (!api)
			return false;

		// the settings wait for Lay Out, which unticks itself
		IEntitySource fitSrc = api.EntityToSource(this);
		if (key == "m_bLayOut" && m_bLayOut)
		{
			LayOut(api, fitSrc);
			array<ref ContainerIdPathEntry> top = {};
			api.SetVariableValue(fitSrc, top, "m_bLayOut", "0");
			return true;
		}

		// the walls go, or come back, with the next judging, which moves nothing
		if (key == "m_bShowFaults" && fitSrc && fitSrc.GetParent())
			s_mSettleIn.Set(fitSrc.GetParent(), 1);

		return true;
	}

	//! A fit deleted takes its walls with it and shows its guide again
	//------------------------------------------------------------------------------------------------
	static void Forget(notnull WorldEditorAPI api, IEntitySource shapeSrc)
	{
		s_mWalls.Remove(shapeSrc);
		IEntitySource guideSrc;
		if (shapeSrc && FindRiver(shapeSrc, guideSrc) && s_aHidGuides.RemoveItem(guideSrc))
			api.SetEntityVisible(guideSrc, true, false);
	}

	//! Starts this fit's marks afresh; MarkFace adds to them until it is judged again. With Show
	//! Faults off they are filled all the same and never drawn.
	//------------------------------------------------------------------------------------------------
	protected void ResetMarks(IEntitySource shapeSrc)
	{
		s_aWalls = {};
		if (m_bShowFaults)
			s_mWalls.Set(shapeSrc, s_aWalls);
		else
			s_mWalls.Remove(shapeSrc);
	}

	//! Redrawn every editor frame: a shape kept between frames dies with the instance that made it.
	//------------------------------------------------------------------------------------------------
	static void DrawMarks()
	{
		vector face[MARK_CHUNK];
		foreach (IEntitySource shapeSrc, array<vector> marks : s_mWalls)
		{
			int filled = 0;
			int walls = marks.Count();
			for (int i = 0; i < walls; i++)
			{
				face[filled] = marks[i];
				filled++;
				if (filled < MARK_CHUNK && i + 1 < walls)
					continue;

				Shape.CreateTris(ARGBF(0.45, 1, 0.15, 0.15), MARK_FLAGS | ShapeFlags.ONCE, face, filled / 3);
				filled = 0;
			}
		}
	}

	//! Hides a laid-out river's guide, and judges its water once the generator has had a few frames to
	//! rebuild it. The river's own settings move the water without the fit hearing of it, and opening a
	//! world judges nothing at all, so a river saved broken would sit there unmarked; the settings that
	//! move the surface are watched instead. This only looks, it never writes.
	//------------------------------------------------------------------------------------------------
	void EditorUpdate(notnull WorldEditorAPI api, IEntitySource src)
	{
		IEntitySource shapeSrc = ParentShape(src);
		if (!shapeSrc)
			return;

		IEntitySource guideSrc;
		IEntitySource riverSrc = FindRiver(shapeSrc, guideSrc);
		if (!riverSrc)
			return;

		if (guideSrc)
			HideGuide(api, guideSrc, LaidOut(shapeSrc));

		float offsetUp;
		float width;
		float depth;
		riverSrc.Get("SplineOffsetUp", offsetUp);
		riverSrc.Get("Width", width);
		riverSrc.Get("MinDepth", depth);
		if (offsetUp != m_fSeenOffsetUp || width != m_fSeenWidth || depth != m_fSeenDepth)
		{
			// Width is never zero on a real river, so this also covers the first frame of a world
			m_fSeenOffsetUp = offsetUp;
			m_fSeenWidth = width;
			m_fSeenDepth = depth;
			s_mSettleIn.Set(shapeSrc, SETTLE_FRAMES);
			return;
		}

		if (Settled(shapeSrc))
			AuditWater(api, shapeSrc, riverSrc);
	}

	//! Once its water is laid out a guide is only in the way of editing that water by hand, so it is
	//! hidden, once each time the world is opened. A layout undone brings the guide back.
	//------------------------------------------------------------------------------------------------
	protected void HideGuide(notnull WorldEditorAPI api, IEntitySource guideSrc, bool laidOut)
	{
		if (laidOut == s_aHidGuides.Contains(guideSrc))
			return;

		if (laidOut)
			s_aHidGuides.Insert(guideSrc);
		else
			s_aHidGuides.RemoveItem(guideSrc);

		api.SetEntityVisible(guideSrc, !laidOut, false);
	}

	//! Counts a fit's few frames down, true on the frame they run out.
	//------------------------------------------------------------------------------------------------
	protected bool Settled(IEntitySource shapeSrc)
	{
		int settleIn;
		if (!s_mSettleIn.Find(shapeSrc, settleIn) || settleIn < 0)
			return false;

		settleIn--;
		s_mSettleIn.Set(shapeSrc, settleIn);
		if (settleIn > 0)
			return false;

		s_mSettleIn.Set(shapeSrc, -1);
		return true;
	}

	//! The shape this fit is nested in, or null where it is nested in none
	//------------------------------------------------------------------------------------------------
	protected IEntitySource ParentShape(IEntitySource src)
	{
		if (!src)
			return null;

		IEntitySource shapeSrc = src.GetParent();
		if (!shapeSrc)
			return null;

		typename shapeType = shapeSrc.GetClassName().ToType();
		if (!shapeType || !shapeType.IsInherited(ShapeEntity))
			return null;

		return shapeSrc;
	}

	//------------------------------------------------------------------------------------------------
	protected void LayOut(notnull WorldEditorAPI api, IEntitySource src)
	{
		if (api.UndoOrRedoIsRestoring() || !api.IsModifyingData() || !api.AreGeneratorEventsEnabled())
			return;

		IEntitySource shapeSrc = ParentShape(src);
		if (!shapeSrc)
			return;

		IEntitySource guideSrc;
		IEntitySource riverSrc = FindRiver(shapeSrc, guideSrc);
		ShapeEntity guideEntity;
		if (guideSrc)
			guideEntity = ShapeEntity.Cast(api.SourceToEntity(guideSrc));

		if (!riverSrc || !guideEntity)
			return;

		if (LaidOut(shapeSrc))
			return;

		Lay(api, guideEntity, riverSrc, shapeSrc);
		s_mSettleIn.Set(shapeSrc, SETTLE_FRAMES);	// read the surface back once the generator has rebuilt it
	}

	//! The river on the water shape this fit sits in, and the guide nested beside the fit that the water is
	//! laid out along, where it has one
	//------------------------------------------------------------------------------------------------
	protected static IEntitySource FindRiver(notnull IEntitySource shapeSrc, out IEntitySource guideSrc)
	{
		IEntitySource riverSrc = FindChildOfClass(shapeSrc, "RiverEntity");
		if (!riverSrc)
			return null;

		int children = shapeSrc.GetNumChildren();
		for (int i = 0; i < children; i++)
		{
			IEntitySource child = shapeSrc.GetChild(i);
			typename childType = child.GetClassName().ToType();
			if (!childType || !childType.IsInherited(ShapeEntity))
				continue;

			guideSrc = child;
			break;
		}

		return riverSrc;
	}

	//! Lays the water out along the guide, which it never writes: a point every STATION_SPACING, each
	//! midway between the two shores its water meets and as wide as from one to the other, so a low bank
	//! on one side and a high one on the other are both met and the edge follows the shore between them.
	//------------------------------------------------------------------------------------------------
	protected void Lay(notnull WorldEditorAPI api, notnull ShapeEntity guideEntity, IEntitySource riverSrc, IEntitySource waterSrc)
	{
		ShapeEntity waterEntity = ShapeEntity.Cast(api.SourceToEntity(waterSrc));
		if (!waterEntity)
			return;

		array<vector> guide = {};
		guideEntity.GetPointsPositions(guide);
		if (guide.Count() < 2)
			return;

		vector guideTransform[4];
		guideEntity.GetWorldTransform(guideTransform);
		for (int g = 0; g < guide.Count(); g++)
			guide[g] = guide[g].Multiply4(guideTransform);

		array<vector> centres = {};
		Stations(guide, centres);
		int count = centres.Count();
		int steps = Math.Round(m_fSearchDistance / SAMPLE_SPACING);
		if (count < 2 || steps < 1)
			return;

		Joined(api, riverSrc);
		float offsetUp;
		riverSrc.Get("SplineOffsetUp", offsetUp);

		array<vector> sides = {};
		array<float> middles = {};
		array<float> lefts = {};
		array<float> rights = {};
		SampleBanks(api, centres, steps, sides, middles, lefts, rights);

		array<float> beds = {};
		beds.Copy(middles);
		array<float> thalwegs = {};
		Beds(api, centres, sides, beds, thalwegs);

		array<float> caps = {};
		for (int c = 0; c < count; c++)
			caps.Insert(Math.Min(Spill(c, steps, beds[c], lefts), Spill(c, steps, beds[c], rights)) - m_fBankMargin);

		array<float> holds = {};
		holds.Resize(count);
		array<float> heights = {};
		heights.Resize(count);
		ChooseHeights(centres, beds, lefts, rights, caps, steps, offsetUp, holds, heights);

		// each edge as a distance across the section from the guide, negative to the left
		array<float> toLefts = {};
		array<float> toRights = {};
		array<bool> still = {};
		BaseWorld world = GetWorld();
		for (int s = 0; s < count; s++)
		{
			float shift;
			float span = MIN_FIXED_WIDTH;
			Shores(s, steps, holds[s], middles[s], thalwegs[s], lefts, rights, shift, span);

			toLefts.Insert(shift - span * 0.5);
			toRights.Insert(shift + span * 0.5);
			still.Insert(StillWater(world, centres[s], beds[s]) > NO_BANK);
		}

		Inherit(toLefts, still);
		Inherit(toRights, still);
		Strays(toLefts, -1);
		Strays(toRights, 1);
		Ease(toLefts, -1);
		Ease(toRights, 1);

		array<vector> points = {};
		array<float> widths = {};
		for (int p = 0; p < count; p++)
		{
			vector point = centres[p] + sides[p] * ((toLefts[p] + toRights[p]) * 0.5);
			point[1] = heights[p] - offsetUp;
			points.Insert(point);
			widths.Insert(Math.Clamp(toRights[p] - toLefts[p], MIN_FIXED_WIDTH, MAX_FIXED_WIDTH));
		}

		WriteWater(api, waterSrc, waterEntity, points, widths);
	}

	//! Points every STATION_SPACING along the guide, both ends included, heights taken along it
	//------------------------------------------------------------------------------------------------
	protected void Stations(notnull array<vector> guide, notnull array<vector> stations)
	{
		stations.Insert(guide[0]);
		float carried = 0;
		for (int g = 0; g + 1 < guide.Count(); g++)
		{
			vector start = guide[g];
			vector stop = guide[g + 1];
			float length = vector.DistanceXZ(start, stop);
			float along = STATION_SPACING - carried;
			while (along < length)
			{
				stations.Insert(vector.Lerp(start, stop, along / length));
				along += STATION_SPACING;
			}

			carried = length - (along - STATION_SPACING);
		}

		vector last = guide[guide.Count() - 1];
		int end = stations.Count() - 1;
		if (vector.DistanceXZ(stations[end], last) > STATION_SPACING * 0.25)
			stations.Insert(last);
		else
			stations[end] = last;
	}

	//! Each station's bed: the lowest terrain within BED_REACH across it, so a stone or a pillar in the
	//! channel stands in the water rather than lifting it, and how far across that lowest point lies
	//------------------------------------------------------------------------------------------------
	protected void Beds(notnull WorldEditorAPI api, notnull array<vector> centres, notnull array<vector> sides, notnull array<float> beds, notnull array<float> thalwegs)
	{
		int reach = Math.Round(BED_REACH / SAMPLE_SPACING);
		foreach (int i, vector centre : centres)
		{
			float lowest = -NO_BANK;
			float lowestAt = 0;
			for (int k = -reach; k <= reach; k++)
			{
				float across = k * SAMPLE_SPACING;
				vector probe = centre + sides[i] * across;
				float terrain;
				if (!api.TryGetTerrainSurfaceY(probe[0], probe[2], terrain) || terrain >= lowest)
					continue;

				lowest = terrain;
				lowestAt = across;
			}

			if (lowest < -NO_BANK)
				beds[i] = lowest;

			thalwegs.Insert(lowestAt);
		}
	}

	//! The highest the water can stand on one side before it runs out over a flat: walking out from the
	//! bed, the first bank top the ground then stays within FLAT_RISE of for FLAT_RUN, or the highest
	//! ground within reach where it never levels off
	//------------------------------------------------------------------------------------------------
	protected float Spill(int i, int steps, float bed, notnull array<float> side)
	{
		int run = Math.Round(FLAT_RUN / SAMPLE_SPACING);
		array<float> crest = {};
		float highest = bed;
		for (int step = 0; step < steps; step++)
		{
			float ground = side[i * steps + step];
			if (ground <= NO_BANK)
				break;

			highest = Math.Max(highest, ground);
			crest.Insert(highest);
		}

		int read = crest.Count();
		for (int k = 0; k + run < read; k++)
		{
			if (crest[k] >= bed + FLAT_ABOVE_BED && crest[k + run] - crest[k] < FLAT_RISE)
				return crest[k];
		}

		if (read == 0)
			return bed;

		return crest[read - 1];
	}

	//! Where a station's water meets the ground on each side: from the lowest bed near the guide out to
	//! the first ground at or over the water, given as the shift from the guide to the middle of that
	//! span and its width. False where no ground near the guide lies under the water at all.
	//------------------------------------------------------------------------------------------------
	protected bool Shores(int i, int steps, float level, float middle, float thalweg, notnull array<float> lefts, notnull array<float> rights, out float shift, out float span)
	{
		shift = 0;
		span = MIN_FIXED_WIDTH;
		int origin = Math.Round(thalweg / SAMPLE_SPACING);
		int reach = Math.Round(BED_REACH / SAMPLE_SPACING);
		int start;
		bool found = false;
		for (int d = 0; d <= reach && !found; d++)
		{
			if (Across(i, steps, origin + d, middle, lefts, rights) < level)
			{
				start = origin + d;
				found = true;
			}
			else if (Across(i, steps, origin - d, middle, lefts, rights) < level)
			{
				start = origin - d;
				found = true;
			}
		}

		if (!found)
			return false;

		int toLeft = start;
		while (toLeft > -steps && Across(i, steps, toLeft - 1, middle, lefts, rights) < level)
			toLeft--;

		int toRight = start;
		while (toRight < steps && Across(i, steps, toRight + 1, middle, lefts, rights) < level)
			toRight++;

		// the shores are the first ground at or over the water on either side, so the edges land on it
		shift = (toLeft + toRight) * 0.5 * SAMPLE_SPACING;
		span = (toRight - toLeft + 2) * SAMPLE_SPACING;
		return true;
	}

	//! The sea draws its own water, so the river need only meet it as wide as it leaves it: a point
	//! standing in it takes the edge of the nearest point that does not, rather than reaching out
	//! across it and dragging its neighbours' edges out with it
	//------------------------------------------------------------------------------------------------
	protected void Inherit(notnull array<float> edges, notnull array<bool> still)
	{
		array<float> was = {};
		foreach (float edge : edges)
			was.Insert(edge);

		int count = edges.Count();
		for (int i = 0; i < count; i++)
		{
			if (!still[i])
				continue;

			for (int d = 1; d < count; d++)
			{
				if (i - d >= 0 && !still[i - d])
				{
					edges[i] = was[i - d];
					break;
				}

				if (i + d < count && !still[i + d])
				{
					edges[i] = was[i + d];
					break;
				}
			}
		}
	}

	//! An edge reaching more than STRAY_REACH times the river's usual reach on its side, Min Width
	//! and 10 m at least, comes from a section run along the river at a hairpin: it takes the value
	//! between the nearest edges on either side that did not
	//------------------------------------------------------------------------------------------------
	protected void Strays(notnull array<float> edges, float sign)
	{
		int count = edges.Count();
		array<float> reaches = {};
		foreach (float reach : edges)
			reaches.Insert(reach * sign);

		reaches.Sort();
		float usual = reaches[count / 2];
		float limit = Math.Max(Math.Max(STRAY_REACH * usual, m_fMinWidth), 10);
		array<bool> good = {};
		foreach (float edge : edges)
			good.Insert(edge * sign <= limit);

		int previous = -1;
		for (int k = 0; k < count; k++)
		{
			if (good[k])
			{
				previous = k;
				continue;
			}

			int next = k + 1;
			while (next < count && !good[next])
				next++;

			if (previous < 0 && next >= count)
				return;

			if (previous < 0)
				edges[k] = edges[next];
			else if (next >= count)
				edges[k] = edges[previous];
			else
				edges[k] = Math.Lerp(edges[previous], edges[next], (k - previous) / (float)(next - previous));
		}
	}

	//! Moves each edge out to the furthest of its own and its neighbours' within EDGE_EASE either side,
	//! never in: the engine draws a straight edge from one point to the next, and where that edge steps
	//! in between two points it leaves ground lower than the water outside it, the edge hanging in the air
	//------------------------------------------------------------------------------------------------
	protected void Ease(notnull array<float> edges, float sign)
	{
		array<float> was = {};
		foreach (float edge : edges)
			was.Insert(edge);

		int count = edges.Count();
		int reach = Math.Round(EDGE_EASE / STATION_SPACING);
		for (int i = 0; i < count; i++)
		{
			for (int k = Math.Max(0, i - reach); k <= Math.Min(count - 1, i + reach); k++)
			{
				if (was[k] * sign > edges[i] * sign)
					edges[i] = was[k];
			}
		}
	}

	//! The ground across station i at sample j: left of the guide for j < 0, right for j > 0
	//------------------------------------------------------------------------------------------------
	protected float Across(int i, int steps, int j, float middle, notnull array<float> lefts, notnull array<float> rights)
	{
		if (j == 0)
			return middle;

		if (j < -steps || j > steps)
			return -NO_BANK;

		if (j < 0)
			return lefts[i * steps - j - 1];

		return rights[i * steps + j - 1];
	}

	//! Gives the water shape exactly these points, each with its fixed width
	//------------------------------------------------------------------------------------------------
	protected void WriteWater(notnull WorldEditorAPI api, IEntitySource waterSrc, notnull ShapeEntity waterEntity, notnull array<vector> points, notnull array<float> widths)
	{
		vector waterTransform[4];
		waterEntity.GetWorldTransform(waterTransform);
		int want = points.Count();
		int have = 0;
		BaseContainerList existing = waterSrc.GetObjectArray("Points");
		if (existing)
			have = existing.Count();

		array<ref ContainerIdPathEntry> top = {};
		for (int r = have - 1; r >= want; r--)
			api.RemoveObjectArrayVariableMember(waterSrc, top, "Points", r);

		for (int c = have; c < want; c++)
			api.CreateObjectArrayVariableMember(waterSrc, top, "Points", "ShapePoint", c);

		for (int i = 0; i < want; i++)
		{
			array<ref ContainerIdPathEntry> path = {new ContainerIdPathEntry("Points", i)};
			if (api.SetVariableValue(waterSrc, path, "Position", points[i].InvMultiply4(waterTransform).ToString(false)))
				WriteWidth(api, waterSrc, i, widths[i]);
		}
	}

	//! Whether this river has been laid out already, which leaves a fixed width on every one of its points
	//------------------------------------------------------------------------------------------------
	protected bool LaidOut(notnull IEntitySource pointsSrc)
	{
		BaseContainerList points = pointsSrc.GetObjectArray("Points");
		int count = 0;
		if (points)
			count = points.Count();

		for (int i = 0; i < count; i++)
		{
			BaseContainer point = points.Get(i);
			int dataIndex = RiverDataIndex(point);
			if (dataIndex < 0)
				continue;

			BaseContainer data = point.GetObjectArray("Data").Get(dataIndex);
			int mode;
			data.Get("WidthOverride", mode);
			if (ResolveFixedWidthMode(data) && mode == m_iFixedWidthMode)
				return true;
		}

		return false;
	}

	//------------------------------------------------------------------------------------------------
	protected static IEntitySource FindChildOfClass(notnull IEntitySource shapeSrc, string className)
	{
		int children = shapeSrc.GetNumChildren();
		for (int i = 0; i < children; i++)
		{
			IEntitySource child = shapeSrc.GetChild(i);
			if (child && child.GetClassName() == className)
				return child;
		}

		return null;
	}

	//! The ground at each station and out to either side of it, objects included, and the way across
	//------------------------------------------------------------------------------------------------
	protected void SampleBanks(notnull WorldEditorAPI api, notnull array<vector> centres, int steps, notnull array<vector> sides, notnull array<float> middles, notnull array<float> lefts, notnull array<float> rights)
	{
		int count = centres.Count();
		vector side = Vector(1, 0, 0);
		for (int i = 0; i < count; i++)
		{
			float middle;
			if (!TryGetGround(api, centres[i][0], centres[i][2], middle))
				middle = centres[i][1];

			middles.Insert(middle);

			vector along;
			if (i == 0)
				along = centres[1] - centres[0];
			else if (i == count - 1)
				along = centres[count - 1] - centres[count - 2];
			else
				along = centres[i + 1] - centres[i - 1];

			along[1] = 0;
			if (along.LengthSq() > 0.0001)
			{
				along.Normalize();
				side = Vector(-along[2], 0, along[0]);
			}

			sides.Insert(side);

			vector centre = centres[i];
			for (int step = 1; step <= steps; step++)
			{
				float distance = step * SAMPLE_SPACING;
				float left;
				float right;
				if (!TryGetGround(api, centre[0] - side[0] * distance, centre[2] - side[2] * distance, left)
					|| !TryGetGround(api, centre[0] + side[0] * distance, centre[2] + side[2] * distance, right))
				{
					left = NO_BANK;
					right = NO_BANK;
				}

				lefts.Insert(left);
				rights.Insert(right);
			}
		}
	}

	//! Two levels come out of this. `holds` is the level the banks can actually contain, which is what
	//! the widths are fitted to; `heights` is where the water really ends up. A river filled to its banks
	//! is lifted above them by its own offset, so raising the offset raises the water without the widths
	//! collapsing: no bank can ever reach a level chosen to be above them all. `caps` are the most each
	//! point may stand at before it spills over a flat.
	//------------------------------------------------------------------------------------------------
	protected void ChooseHeights(notnull array<vector> centres, notnull array<float> beds, notnull array<float> lefts, notnull array<float> rights, notnull array<float> caps, int steps, float offsetUp, notnull array<float> holds, notnull array<float> heights)
	{
		int count = centres.Count();
		if (!m_bFitHeights)
		{
			for (int i = 0; i < count; i++)
			{
				heights[i] = centres[i][1] + offsetUp;
				holds[i] = heights[i];
			}

			return;
		}

		// water in the sea stands at its own level, whatever the banks or bed would ask of it;
		// another of our rivers this one runs into only sets the least it may stand at
		BaseWorld world = GetWorld();
		array<float> seas = {};
		array<float> floors = {};
		for (int i = 0; i < count; i++)
		{
			seas.Insert(StillWater(world, centres[i], beds[i]));
			floors.Insert(Math.Max(seas[i], JoinedSurface(centres[i], beds[i])));
		}

		bool fallsForward = centres[count - 1][1] <= centres[0][1];

		// a boat needs a depth, not the deepest water the valley can hold. Asking for only what it
		// needs keeps the surface low, and a low surface is what keeps the river inside its banks.
		for (int i = 0; i < count; i++)
		{
			if (seas[i] > NO_BANK)
				holds[i] = seas[i];
			else if (m_fTargetDepth > 0)
				holds[i] = Math.Min(beds[i] + m_fTargetDepth, caps[i]);
			else
				holds[i] = caps[i];
		}

		// the water it meets backs up the river until the river's own level rises above it
		for (int order = count - 1; order > 0; order--)
		{
			int downhill = order;
			int uphill = order - 1;
			if (!fallsForward)
			{
				downhill = count - 1 - order;
				uphill = count - order;
			}

			if (seas[uphill] <= NO_BANK && holds[uphill] < floors[downhill])
				floors[uphill] = Math.Max(floors[uphill], floors[downhill]);
		}

		for (int i = 0; i < count; i++)
		{
			if (seas[i] <= NO_BANK)
				holds[i] = Math.Max(holds[i], floors[i]);
		}

		if (m_fMinWidth > 0)
			Widen(beds, lefts, rights, steps, seas, fallsForward, holds);

		// a head standing its full depth over the ground would end the river in a wall of water; the pass
		// below keeps the water downstream from rising over the head, so it deepens as the bed falls away
		int head = count - 1;
		if (fallsForward)
			head = 0;

		bool spring = m_fTargetDepth > 0 && seas[head] <= NO_BANK && floors[head] <= NO_BANK;
		if (spring)
			holds[head] = Math.Min(holds[head], beds[head] + SPRING_DEPTH);

		// keep the fitted surface running downhill the way the authored spline falls
		for (int order = 1; order < count; order++)
		{
			int point = order;
			int upstream = order - 1;
			if (!fallsForward)
			{
				point = count - 1 - order;
				upstream = count - order;
			}

			if (seas[point] > NO_BANK)
				continue;

			holds[point] = Math.Min(holds[point], holds[upstream]);
		}

		// a depth that was asked for is the depth it gets, and still water's level is its own; only a
		// river filled to its banks is lifted past them by the offset, which is the knob for pushing one
		// deeper than they hold. Banks that hold no water leave it drained.
		for (int i = 0; i < count; i++)
		{
			heights[i] = holds[i];
			if (holds[i] > beds[i] && m_fTargetDepth <= 0 && seas[i] <= NO_BANK)
				heights[i] = holds[i] + offsetUp;
		}
	}

	//! Raises each point's water until Min Width of it runs unbroken across the spline, as far as the
	//! point's banks hold. Water may not climb, so whatever a point needs every point above it needs too,
	//! as far as their own banks allow.
	//------------------------------------------------------------------------------------------------
	protected void Widen(notnull array<float> beds, notnull array<float> lefts, notnull array<float> rights, int steps, notnull array<float> seas, bool fallsForward, notnull array<float> holds)
	{
		int count = beds.Count();
		array<float> needs = {};
		array<float> helds = {};
		for (int i = 0; i < count; i++)
		{
			// the most the banks hold: the highest both sides reach at the same distance out
			float held = NO_BANK;
			for (int step = 0; step < steps; step++)
				held = Math.Max(held, Math.Min(lefts[i * steps + step], rights[i * steps + step]));

			held -= m_fBankMargin;
			helds.Insert(held);
			float wanted = WidthLevel(i, steps, beds[i], lefts, rights) + WIDTH_CLEARANCE;
			if (seas[i] > NO_BANK)
				wanted = NO_BANK;

			if (wanted > held)
				wanted = held;

			needs.Insert(wanted);
		}

		for (int order = count - 1; order > 0; order--)
		{
			int point = order;
			int upstream = order - 1;
			if (!fallsForward)
			{
				point = count - 1 - order;
				upstream = count - order;
			}

			if (seas[upstream] <= NO_BANK)
				needs[upstream] = Math.Max(needs[upstream], Math.Min(needs[point], helds[upstream]));
		}

		for (int i = 0; i < count; i++)
		{
			if (needs[i] <= holds[i])
				continue;

			holds[i] = needs[i];
		}
	}

	//! The lowest water that leaves Min Width of it unbroken across the spline at this point: the
	//! highest ground inside a window that wide round the spline, the window slid to where that is least
	//------------------------------------------------------------------------------------------------
	protected float WidthLevel(int i, int steps, float bed, notnull array<float> lefts, notnull array<float> rights)
	{
		array<float> outLeft = {bed};
		array<float> outRight = {bed};
		for (int step = 0; step < steps; step++)
		{
			outLeft.Insert(Math.Max(outLeft[step], lefts[i * steps + step]));
			outRight.Insert(Math.Max(outRight[step], rights[i * steps + step]));
		}

		int across = Math.Ceil(m_fMinWidth / SAMPLE_SPACING);
		float lowest = -NO_BANK;
		for (int toLeft = 0; toLeft <= across; toLeft++)
		{
			int toRight = across - toLeft;
			if (toLeft <= steps && toRight <= steps)
				lowest = Math.Min(lowest, Math.Max(outLeft[toLeft], outRight[toRight]));
		}

		return lowest;
	}

	//! The level of the sea standing over this ground, or NO_BANK where there is none. The engine
	//! answers for the sea even in the editor.
	//------------------------------------------------------------------------------------------------
	protected float StillWater(notnull BaseWorld world, vector at, float ground)
	{
		float level = NO_BANK;
		vector hit;
		EWaterSurfaceType type;
		vector volume[4];
		vector extents;
		if (ChimeraWorldUtils.TryGetWaterSurface(world, Vector(at[0], ground + PROBE_LIFT, at[2]), hit, type, volume, extents) && type != EWaterSurfaceType.WST_RIVER && hit[1] > ground)
			level = Math.Max(level, hit[1]);

		return level;
	}

	//! The highest river surface over this spot, or NO_BANK where no river's water reaches it.
	//------------------------------------------------------------------------------------------------
	protected float RiverSurface(notnull array<ref array<vector>> rivers, vector at)
	{
		float highest = NO_BANK;
		foreach (array<vector> outline : rivers)
		{
			int stations = outline.Count() / 2;
			for (int s = 0; s + 1 < stations; s++)
			{
				vector left = outline[s * 2];
				vector right = outline[s * 2 + 1];
				vector nextLeft = outline[s * 2 + 2];
				vector nextRight = outline[s * 2 + 3];
				float surface;
				if (OnTriangle(left, right, nextRight, at, surface) || OnTriangle(left, nextRight, nextLeft, at, surface))
					highest = Math.Max(highest, surface);
			}
		}

		return highest;
	}

	//! Whether a spot lies on a triangle seen from above, and the triangle's height there.
	//------------------------------------------------------------------------------------------------
	protected bool OnTriangle(vector a, vector b, vector c, vector at, out float height)
	{
		float area = (b[0] - a[0]) * (c[2] - a[2]) - (c[0] - a[0]) * (b[2] - a[2]);
		if (Math.AbsFloat(area) < 0.000001)
			return false;

		float u = ((b[0] - at[0]) * (c[2] - at[2]) - (c[0] - at[0]) * (b[2] - at[2])) / area;
		float v = ((c[0] - at[0]) * (a[2] - at[2]) - (a[0] - at[0]) * (c[2] - at[2])) / area;
		float w = 1 - u - v;
		if (u < 0 || v < 0 || w < 0)
			return false;

		height = a[1] * u + b[1] * v + c[1] * w;
		return true;
	}

	//! Measures the water the generator actually built, the real world-space edges GetOutlinePoints
	//! hands back, against the ground beneath, rather than working out a second time what it ought to
	//! have built. ChimeraWorldUtils.TryGetWaterSurface would answer that outright, but a RiverEntity
	//! registers no water volume outside Play: in the editor the ocean answers that query and a river
	//! reads dry.
	//------------------------------------------------------------------------------------------------
	protected void AuditWater(notnull WorldEditorAPI api, IEntitySource shapeSrc, IEntitySource riverSrc)
	{
		RiverEntity river = RiverEntity.Cast(api.SourceToEntity(riverSrc));
		BaseWorld world = api.GetWorld();
		if (!river || !world)
			return;

		Joined(api, riverSrc);

		array<vector> outline = {};
		river.GetOutlinePoints(outline);
		int stations = outline.Count() / 2;
		if (stations < 2)
			return;

		ResetMarks(shapeSrc);

		int faces = 0;
		int openEnds = 0;
		for (int s = 0; s < stations; s++)
		{
			vector left = outline[s * 2];
			vector right = outline[s * 2 + 1];
			vector run = Flow(outline, s, stations) * (StationStep(outline, s, stations) * 0.5);

			// the two edges are the only places the surface can end while still standing in the air:
			// everywhere between them it ends by meeting ground that rises through it
			for (int hand = 0; hand < 2; hand++)
			{
				vector edge = left;
				if (hand == 1)
					edge = right;

				float edgeGround;
				if (!TryGetGround(api, edge[0], edge[2], edgeGround))
					continue;

				float above = edge[1] - Floor(world, edge, edgeGround);
				if (above <= FACE_TOLERANCE)
					continue;

				faces++;
				if (faces <= MAX_MARKS)
					MarkFace(edge, above, run);
			}

			// at the first and last station the strip between the edges is also the end the river stops
			// at, and the whole of it faces open air
			if (s > 0 && s < stations - 1)
				continue;

			float span = vector.Distance(left, right);
			int steps = Math.Round(span / PROBE_SPACING);
			if (steps < 1)
				steps = 1;

			vector sideways = right - left;
			sideways[1] = 0;
			if (sideways.LengthSq() > 0.0001)
				sideways.Normalize();

			vector endRun = sideways * (span / steps * 0.5);
			bool standing = false;

			// the corners are the side edges, already counted above
			for (int k = 1; k < steps; k++)
			{
				float across = k;
				across = across / steps;
				vector on = left + (right - left) * across;
				float onGround;
				if (!TryGetGround(api, on[0], on[2], onGround))
					continue;

				float over = on[1] - Floor(world, on, onGround);
				if (over <= FACE_TOLERANCE)
					continue;

				standing = true;
				if (faces + openEnds <= MAX_MARKS)
					MarkFace(on, over, endRun);
			}

			if (standing)
				openEnds++;
		}
	}

	//! The ground the water meets here: the terrain, or the top of anything solid standing on it, so a
	//! rock or a wall banks the water as a hill does. Trees and bushes are no bank, nor is a bridge deck
	//! the water runs beneath, and the water's own surface is on a layer of its own that the trace never
	//! meets.
	//------------------------------------------------------------------------------------------------
	protected bool TryGetGround(notnull WorldEditorAPI api, float x, float z, out float ground)
	{
		if (!api.TryGetTerrainSurfaceY(x, z, ground))
			return false;

		TraceParam trace = new TraceParam();
		trace.Start = Vector(x, ground + OBJECT_HEIGHT, z);
		trace.End = Vector(x, ground, z);
		trace.Flags = TraceFlags.ENTS;
		trace.TargetLayers = EPhysicsLayerDefs.FireGeometry;

		// what is no bank is stepped past rather than filtered out: a filter callback fails with a null
		// pointer when the fit runs from inside a property change
		BaseWorld world = api.GetWorld();
		array<IEntity> passed = {};
		trace.ExcludeArray = passed;
		for (int tries = 0; tries < PASS_LIMIT; tries++)
		{
			float travelled = world.TraceMove(trace, null);
			if (travelled >= 1)
				return true;

			float top = ground + OBJECT_HEIGHT * (1 - travelled);
			if (!Tree.Cast(trace.TraceEnt) && !Overhangs(world, trace.TraceEnt, x, z, ground, top))
			{
				ground = top;
				return true;
			}

			passed.Insert(trace.TraceEnt);
		}

		return true;
	}

	//! Whether this object stands over more than OVERHANG_GAP of open air here, read from the ground up
	//------------------------------------------------------------------------------------------------
	protected bool Overhangs(notnull BaseWorld world, IEntity met, float x, float z, float ground, float top)
	{
		if (top - ground <= OVERHANG_GAP)
			return false;

		TraceParam up = new TraceParam();
		up.Start = Vector(x, ground + 0.05, z);
		up.End = Vector(x, top - 0.05, z);
		up.Flags = TraceFlags.ENTS;
		up.TargetLayers = EPhysicsLayerDefs.FireGeometry;
		up.Include = met;
		float travelled = world.TraceMove(up, null);
		return travelled < 1 && 0.05 + (up.End[1] - up.Start[1]) * travelled > OVERHANG_GAP;
	}

	//! What this water is really standing on. A river running into the sea or another of our rivers
	//! meets it well above the ground, so the air under the river's edge ends at their surface rather
	//! than at the bed far below them.
	//------------------------------------------------------------------------------------------------
	protected float Floor(notnull BaseWorld world, vector at, float ground)
	{
		return Math.Max(ground, Math.Max(StillWater(world, at, ground), JoinedSurface(at, ground)));
	}

	//! Collects the outlines of our other fitted rivers, the ones this river may run into
	//------------------------------------------------------------------------------------------------
	protected void Joined(notnull WorldEditorAPI api, IEntitySource riverSrc)
	{
		m_aJoined.Clear();
		array<RiverEntity> rivers = {};
		RiverEntity.GetExistingInstances(rivers);
		foreach (RiverEntity river : rivers)
		{
			IEntitySource src = api.EntityToSource(river);
			if (!src || src == riverSrc)
				continue;

			IEntitySource shapeSrc = src.GetParent();
			if (!shapeSrc || !FindChildOfClass(shapeSrc, "NS_RiverBankFitEntity"))
				continue;

			array<vector> outline = {};
			river.GetOutlinePoints(outline);
			m_aJoined.Insert(outline);
		}
	}

	//! The surface of another of our rivers over this ground, or NO_BANK where none reaches over it
	//------------------------------------------------------------------------------------------------
	protected float JoinedSurface(vector at, float ground)
	{
		float surface = RiverSurface(m_aJoined, at);
		if (surface > ground)
			return surface;

		return NO_BANK;
	}

	//! Fills the air the water is standing in with a panel along the bank, so the fault reads as a red
	//! wall from anywhere the river can be seen.
	//------------------------------------------------------------------------------------------------
	protected void MarkFace(vector top, float above, vector run)
	{
		vector foot = top;
		foot[1] = top[1] - above;
		s_aWalls.Insert(foot - run);
		s_aWalls.Insert(top - run);
		s_aWalls.Insert(top + run);
		s_aWalls.Insert(foot - run);
		s_aWalls.Insert(top + run);
		s_aWalls.Insert(foot + run);
	}

	//------------------------------------------------------------------------------------------------
	protected vector Centre(notnull array<vector> outline, int s)
	{
		return (outline[s * 2] + outline[s * 2 + 1]) * 0.5;
	}

	//! How much of the river's length this station stands for: half the way back and half the way on.
	//------------------------------------------------------------------------------------------------
	protected float StationStep(notnull array<vector> outline, int s, int stations)
	{
		vector here = Centre(outline, s);
		float back = 0;
		float on = 0;
		if (s > 0)
			back = vector.Distance(here, Centre(outline, s - 1)) * 0.5;

		if (s + 1 < stations)
			on = vector.Distance(here, Centre(outline, s + 1)) * 0.5;

		return back + on;
	}

	//------------------------------------------------------------------------------------------------
	protected vector Flow(notnull array<vector> outline, int s, int stations)
	{
		int from = s;
		int to = s + 1;
		if (to >= stations)
		{
			from = s - 1;
			to = s;
		}

		vector flow = Centre(outline, to) - Centre(outline, from);
		flow[1] = 0;
		if (flow.LengthSq() < 0.0001)
			return Vector(1, 0, 0);

		flow.Normalize();
		return flow;
	}

	//! Gives point `index` of the water shape its fixed width
	//------------------------------------------------------------------------------------------------
	protected bool WriteWidth(notnull WorldEditorAPI api, IEntitySource waterSrc, int index, float width)
	{
		BaseContainer point = PointContainer(waterSrc, index);
		if (!point)
			return false;

		int dataIndex = RiverDataIndex(point);
		if (dataIndex < 0)
		{
			array<ref ContainerIdPathEntry> pointPath = {new ContainerIdPathEntry("Points", index)};
			if (!api.CreateObjectArrayVariableMember(waterSrc, pointPath, "Data", "RiverPointData", 0))
				return false;

			point = PointContainer(waterSrc, index);
			if (!point)
				return false;

			dataIndex = RiverDataIndex(point);
			if (dataIndex < 0)
				return false;
		}

		BaseContainer data = point.GetObjectArray("Data").Get(dataIndex);
		if (!ResolveFixedWidthMode(data))
			return false;

		int mode;
		data.Get("WidthOverride", mode);
		float authored;
		data.Get("FixedWidth", authored);
		if (mode == m_iFixedWidthMode && Math.AbsFloat(authored - width) < 0.01)
			return true;

		array<ref ContainerIdPathEntry> dataPath = {new ContainerIdPathEntry("Points", index), new ContainerIdPathEntry("Data", dataIndex)};
		if (!api.SetVariableValue(waterSrc, dataPath, "WidthOverride", FIXED_MODE))
			return false;

		return api.SetVariableValue(waterSrc, dataPath, "FixedWidth", width.ToString(-1, 2));
	}

	//! The value behind the Fixed width mode, which the engine names but publishes no enum for
	//------------------------------------------------------------------------------------------------
	protected bool ResolveFixedWidthMode(notnull BaseContainer data)
	{
		if (m_iFixedWidthMode >= 0)
			return true;

		int varIndex = data.GetVarIndex("WidthOverride");
		if (varIndex < 0)
			return false;

		array<string> names = {};
		array<int> values = {};
		data.GetEnumValues(varIndex, names, values);
		int found = names.Find(FIXED_MODE);
		if (found >= 0)
		{
			m_iFixedWidthMode = values[found];
			return true;
		}

		return false;
	}

	//------------------------------------------------------------------------------------------------
	protected BaseContainer PointContainer(notnull IEntitySource shapeSrc, int index)
	{
		BaseContainerList points = shapeSrc.GetObjectArray("Points");
		if (!points || index >= points.Count())
			return null;

		return points.Get(index);
	}

	//------------------------------------------------------------------------------------------------
	protected int RiverDataIndex(notnull BaseContainer point)
	{
		BaseContainerList data = point.GetObjectArray("Data");
		if (!data)
			return -1;

		int count = data.Count();
		for (int i = 0; i < count; i++)
		{
			if (data.Get(i).GetClassName() == "RiverPointData")
				return i;
		}

		return -1;
	}
#endif
}
