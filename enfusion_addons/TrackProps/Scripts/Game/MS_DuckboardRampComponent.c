[ComponentEditorProps(category: "GameScripted/TrackProps", description: "Fits hidden wheel ramps over the duckboard's edges.")]
class MS_DuckboardRampComponentClass : ScriptComponentClass
{
}

class MS_DuckboardRampPiece
{
	vector m_aTransform[4];
	vector m_vSize;

	void MS_DuckboardRampPiece(vector transform[4], vector size)
	{
		Math3D.MatrixCopy(transform, m_aTransform);
		m_vSize = size;
	}
}

//! Raycast wheels stop at a lip of about 10 cm, so a board leaned on a curb still catches them at its ends.
class MS_DuckboardRampComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Preview this board's hidden collision pieces and their slopes in the Workbench World Editor.", category: "Debug")]
	protected bool m_bShowRamps;

	static const string MATERIAL = "{EA270CE454C419FD}Common/Materials/Game/wood.gamemat";
	static const float LIFT = 0.01;
	static const float THICKNESS = 0.05;
	static const float MAXIMUM_LENGTH = 2;
	static const float MAXIMUM_SLOPE = 20;
	static const float SAMPLE_STEP = 0.05;
	static const float EDGE_INSET = 0.1;
	static const float OVERRUN = 0.1;

	protected ref array<IEntity> m_aPieces = {};

	override void OnPostInit(IEntity owner)
	{
		if (SCR_Global.IsEditMode())
			return;

		SetEventMask(owner, EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
		array<ref MS_DuckboardRampPiece> pieces = {};
		FitRamp(owner, pieces);
		foreach (MS_DuckboardRampPiece piece : pieces)
			SpawnPiece(owner, piece);
	}

	protected void FitRamp(IEntity owner, array<ref MS_DuckboardRampPiece> pieces)
	{
		vector mins, maxs, frame[4], axes[4];
		owner.GetBounds(mins, maxs);
		owner.GetWorldTransform(frame);
		for (int axis = 0; axis < 3; axis++)
		{
			vector row = frame[axis];
			axes[axis] = row.Normalized();
		}
		int along = 2;
		if (Math.AbsFloat(axes[0][1]) > Math.AbsFloat(axes[2][1]))
			along = 0;
		int across = 2 - along;

		vector centre = (mins + maxs) * 0.5;
		centre[1] = maxs[1];
		vector high = centre;
		vector low = centre;
		high[along] = maxs[along];
		low[along] = mins[along];
		high = high.Multiply4(frame) + axes[1] * LIFT;
		low = low.Multiply4(frame) + axes[1] * LIFT;
		if (low[1] > high[1])
		{
			vector lower = high;
			high = low;
			low = lower;
		}
		vector downhill = Vector(low[0] - high[0], 0, low[2] - high[2]);
		float span = downhill.Length();
		downhill.Normalize();
		vector side = axes[across];
		vector width = frame[across];
		float halfWidth = (maxs[across] - mins[across]) * width.Length() * 0.5;

		// The crest at the high edge is what grounds a low car, so the ramp up to it runs over the board when that
		// is gentler than the board itself.
		AddWedge(owner, pieces, high, downhill * -1.0, side, halfWidth, 0, 0, 0);
		if (AddWedge(owner, pieces, high, downhill, side, halfWidth, 0, span, high[1] - low[1]))
			return;

		vector size = Vector((maxs[0] - mins[0]) * frame[0].Length(), THICKNESS, (maxs[2] - mins[2]) * frame[2].Length());
		axes[3] = centre.Multiply4(frame) + axes[1] * (LIFT - THICKNESS * 0.5);
		pieces.Insert(new MS_DuckboardRampPiece(axes, size));
		AddWedge(owner, pieces, low, downhill, side, halfWidth, (high[1] - low[1]) / span, 0, 0);
	}

	//! A wedge hinged on a line through hinge across the board, at the gentlest slope that clears the ground and
	//! lands within MAXIMUM_LENGTH, or at fall where that is steeper. From a start past the hinge (the board's low
	//! edge, drop below it), it returns false without a wedge when no slope gentler than the board's lands beyond start.
	protected bool AddWedge(IEntity owner, array<ref MS_DuckboardRampPiece> pieces, vector hinge, vector outward, vector side, float halfWidth, float fall, float start, float drop)
	{
		array<float> distances = {};
		array<float> drops = {};
		if (start > 0)
		{
			distances.Insert(start);
			drops.Insert(drop);
		}
		for (float distance = start + SAMPLE_STEP; distance <= start + MAXIMUM_LENGTH + 0.001; distance += SAMPLE_STEP)
		{
			float surface;
			if (!SampleSurface(owner, hinge + outward * distance, side * (halfWidth - EDGE_INSET), surface))
				continue;
			// A wedge cannot climb. Ground above the hinge is a wall it stops short of; right past the end it means
			// the board ends below the ground there, which no wedge from its edge can ramp.
			if (surface > hinge[1])
			{
				if (distances.IsEmpty())
					return false;
				break;
			}
			distances.Insert(distance);
			drops.Insert(hinge[1] - surface);
		}

		int landing = -1;
		float tangent;
		if (!distances.IsEmpty())
		{
			tangent = drops[0] / distances[0];
			foreach (int sample, float below : drops)
				tangent = Math.Min(tangent, below / distances[sample]);
			tangent = Math.Min(Math.Max(fall, tangent), Math.Tan(MAXIMUM_SLOPE * Math.DEG2RAD));
			foreach (int index, float under : drops)
			{
				if (under - distances[index] * tangent <= 0.001)
				{
					landing = index;
					break;
				}
			}
		}
		if (start > 0 && landing <= 0)
			return false;
		if (landing < 0)
		{
			if (!owner.GetWorld().IsEditMode())
			{
				string problem = "found no surface";
				if (!distances.IsEmpty())
					problem = string.Format("needs more than %1 degrees", MAXIMUM_SLOPE);
				PrintFormat("MS_DuckboardRampComponent: the board at %1 %2 within %3 m of %4; that end keeps its edge", owner.GetOrigin(), problem, MAXIMUM_LENGTH, hinge, level: LogLevel.WARNING);
			}
			return false;
		}

		vector transform[4];
		vector forward = outward - vector.Up * tangent;
		forward = (forward - side * vector.Dot(forward, side)).Normalized();
		vector up = SCR_Math3D.Cross(forward, side).Normalized();
		if (up[1] < 0)
			up = up * -1;
		float length = distances[landing] / vector.Dot(forward, outward) + OVERRUN;
		transform[0] = SCR_Math3D.Cross(up, forward);
		transform[1] = up;
		transform[2] = forward;
		transform[3] = hinge + forward * (length * 0.5) - up * (THICKNESS * 0.5);
		pieces.Insert(new MS_DuckboardRampPiece(transform, Vector(halfWidth * 2, THICKNESS, length)));
		return true;
	}

	//! The highest static ground below a point across the board's width, levelled to the board's cross-slope so it
	//! compares with heights on the board's centre line.
	protected bool SampleSurface(IEntity owner, vector point, vector offset, out float surface)
	{
		bool found;
		TraceParam param = new TraceParam();
		param.Flags = TraceFlags.ENTS | TraceFlags.WORLD;
		param.LayerMask = EPhysicsLayerPresets.VehicleCast;
		param.Exclude = owner;
		for (float lane = -1; lane <= 1; lane++)
		{
			param.Start = point + offset * lane + vector.Up;
			param.End = point + offset * lane - vector.Up * 2.0;
			float fraction = owner.GetWorld().TraceMove(param, IsGround);
			if (fraction >= 1)
				continue;

			float hit = param.Start[1] + (param.End[1] - param.Start[1]) * fraction - offset[1] * lane;
			if (!found || hit > surface)
				surface = hit;
			found = true;
		}
		return found;
	}

	//! Cars, characters and loose props that happen to be past an end when the board fits are not ground.
	protected bool IsGround(notnull IEntity entity, vector start = "0 0 0", vector dir = "0 0 0")
	{
		Physics physics = entity.GetPhysics();
		return !physics || (!physics.IsDynamic() && !physics.IsKinematic());
	}

	protected void SpawnPiece(IEntity owner, MS_DuckboardRampPiece geometry)
	{
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.MatrixCopy(geometry.m_aTransform, params.Transform);
		IEntity piece = GetGame().SpawnEntity(GenericEntity, owner.GetWorld(), params);
		autoptr PhysicsGeomDef geoms[] = {PhysicsGeomDef("", PhysicsGeom.CreateBox(geometry.m_vSize), MATERIAL, EPhysicsLayerPresets.Terrain)};
		Physics.CreateStaticEx(piece, geoms);
		m_aPieces.Insert(piece);
	}

#ifdef WORKBENCH
	protected ref array<ref MS_DuckboardRampPiece> m_aPreviewPieces;
	protected int m_iLastPreviewTime;

	override int _WB_GetAfterWorldUpdateSpecs(IEntity owner, IEntitySource src)
	{
		return EEntityFrameUpdateSpecs.CALL_WHEN_ENTITY_VISIBLE | EEntityFrameUpdateSpecs.CALL_WHEN_ENTITY_SELECTED;
	}

	override void _WB_AfterWorldUpdate(IEntity owner, float timeSlice)
	{
		BaseWorld world = owner.GetWorld();
		if (!world.IsEditMode())
			return;

		bool showRamps = m_bShowRamps;
		BaseContainer source = GetComponentSource(owner);
		if (source)
			source.Get("m_bShowRamps", showRamps);
		if (!showRamps)
		{
			m_aPreviewPieces = null;
			return;
		}

		if (!m_aPreviewPieces || System.GetTickCount(m_iLastPreviewTime) >= 250)
		{
			m_aPreviewPieces = {};
			FitRamp(owner, m_aPreviewPieces);
			m_iLastPreviewTime = System.GetTickCount();
		}

		foreach (MS_DuckboardRampPiece piece : m_aPreviewPieces)
		{
			vector high = piece.m_vSize * 0.5;
			vector low = high * -1;
			Shape fill = Shape.Create(ShapeType.BBOX, ARGB(90, 60, 255, 60), ShapeFlags.TRANSP | ShapeFlags.DOUBLESIDE | ShapeFlags.NOOUTLINE | ShapeFlags.ONCE, low, high);
			fill.SetMatrix(piece.m_aTransform);
			Shape outline = Shape.Create(ShapeType.BBOX, ARGB(255, 60, 255, 60), ShapeFlags.WIREFRAME | ShapeFlags.NOZBUFFER | ShapeFlags.ONCE, low, high);
			outline.SetMatrix(piece.m_aTransform);

			vector up = piece.m_aTransform[1];
			vector centre = piece.m_aTransform[3];
			string text = string.Format("%1 deg", Math.Round(Math.Acos(Math.Clamp(up[1], -1, 1)) * Math.RAD2DEG * 10) * 0.1);
			DebugTextWorldSpace.Create(world, text, DebugTextFlags.FACE_CAMERA | DebugTextFlags.CENTER | DebugTextFlags.ONCE, centre[0], centre[1] + 0.4, centre[2], 12, ARGB(255, 60, 255, 60), ARGB(160, 0, 0, 0));
		}
	}
#endif

	override void OnDelete(IEntity owner)
	{
		foreach (IEntity piece : m_aPieces)
		{
			if (piece && !piece.IsDeleted())
				delete piece;
		}
		super.OnDelete(owner);
	}
}
