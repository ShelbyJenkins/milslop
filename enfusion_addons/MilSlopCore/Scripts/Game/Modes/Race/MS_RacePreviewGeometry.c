#ifdef WORKBENCH
// Compare authoring inputs once per frame, including undo and ancestor edits
// which need not deliver a key-change callback to the track or checkpoint.
class MS_RacePreviewGeometry
{
	ref array<vector> m_Points = {};
	ref array<float> m_Distances = {};
	ref RV_ZoneShape m_Walls;
	string m_sWallFailure;
	int m_iRevision;
	protected bool m_bInputsChecked;
	protected MS_ArenaEntity m_Arena;
	protected ref array<vector> m_CourseInputs = {};
	protected ref array<vector> m_WallInputs = {};
	protected ref array<ref Shape> m_CourseLines = {};

	void BeginFrame() { m_bInputsChecked = false; }

	void InvalidateCourse()
	{
		m_bInputsChecked = false;
		m_CourseInputs.Clear();
	}

	void ShowCourse(bool visible)
	{
		if (!visible)
		{
			m_CourseLines.Clear();
			return;
		}
		if (!m_CourseLines.IsEmpty()) return;
		// Native line strips take fixed arrays; adjacent batches share their endpoint.
		vector points[256];
		for (int start = 0; start < m_Points.Count() - 1; start += 255)
		{
			int count = Math.Min(256, m_Points.Count() - start);
			for (int i = 0; i < count; i++) points[i] = m_Points[start + i];
			m_CourseLines.Insert(Shape.CreateLines(0xFF3CC8FF, ShapeFlags.VISIBLE | ShapeFlags.NOZBUFFER, points, count, 2));
		}
	}

	void Update(MS_RaceTrackEntity track)
	{
		if (m_bInputsChecked) return;
		m_bInputsChecked = true;
		ShapeEntity shape = track.GetCourseShape();
		array<vector> course = {};
		if (shape) shape.GetPointsPositions(course);
		SplineShapeEntity spline = SplineShapeEntity.Cast(shape);
		for (int i = 0; spline && i < spline.GetPointCount(); i++)
		{
			vector incoming, outgoing;
			spline.GetTangents(i, incoming, outgoing);
			course.Insert(incoming);
			course.Insert(outgoing);
		}
		if (shape)
		{
			AppendTransform(shape, course);
			if (shape.IsClosed()) course.Insert("1 0 0");
		}
		if (ReplaceChanged(m_CourseInputs, course))
		{
			MS_RacePathGeometry.Read(track, m_Points, m_Distances);
			m_CourseLines.Clear();
			m_iRevision++;
		}

		MS_ArenaEntity arena = MS_ArenaEntity.FindOwningArena(track);
		float roundness, outerBounds, minimum;
		string settingsFailure;
		bool settingsValid = track.ResolveCheckpointWallSettings(arena, roundness, outerBounds, minimum, settingsFailure);
		RV_LineVeilEntity cut;
		if (settingsValid && outerBounds > 0) cut = RV_VeilModifierLinkComponent.FindActiveLine(arena);
		array<vector> walls = {};
		if (arena)
		{
			arena.GetPointsPositions(walls);
			AppendTransform(arena, walls);
			if (settingsValid) walls.Insert(Vector(roundness, outerBounds, minimum));
			arena.AppendPathInputs(walls);
			if (arena.IsClosed()) walls.Insert("1 0 0");
		}
		if (cut)
		{
			array<vector> line = {};
			cut.GetPointsPositions(line);
			foreach (vector point : line) walls.Insert(point);
			AppendTransform(cut, walls);
			walls.Insert(Vector(cut.IsClosed(), cut.InsideIsLeft(), 0));
		}
		bool changed = ReplaceChanged(m_WallInputs, walls);
		if (changed || arena != m_Arena || (!settingsValid && settingsFailure != m_sWallFailure))
		{
			m_Arena = arena;
			m_Walls = null;
			m_sWallFailure = settingsFailure;
			if (settingsValid && !track.BuildCheckpointWalls(arena, roundness, outerBounds, minimum, cut, m_Walls, m_sWallFailure))
				m_Walls = null;
			m_iRevision++;
		}
	}

	static void AppendTransform(IEntity entity, notnull array<vector> inputs)
	{
		vector transform[4];
		entity.GetWorldTransform(transform);
		for (int i = 0; i < 4; i++) inputs.Insert(transform[i]);
	}

	static bool ReplaceChanged(notnull array<vector> previous, notnull array<vector> current)
	{
		bool changed = previous.Count() != current.Count();
		if (!changed)
		{
			for (int i = 0; i < current.Count(); i++)
			{
				if (previous[i] != current[i]) { changed = true; break; }
			}
		}
		if (!changed) return false;
		previous.Copy(current);
		return true;
	}
}
#endif
