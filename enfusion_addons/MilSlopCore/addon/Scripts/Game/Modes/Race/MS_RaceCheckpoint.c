enum MS_ERaceCheckpoint
{
	REQUIRED,
	RECOVERY,
	FINISH
}

[EntityEditorProps(category: "GameScripted/Mil Slop/Authoring", description: "Place beneath the race track. Move to slide along the course; rotate to aim the straight checkpoint crossing between the arena walls.", color: "255 210 60 255", style: "diamond")]
class MS_RaceCheckpointEntityClass : MS_RaceTrackMarkerEntityClass {}

class MS_RaceCheckpointEntity : MS_RaceTrackMarkerEntity
{
	[Attribute("1", UIWidgets.EditBox, "Checkpoint number, starting at 1 with no gaps. Required checkpoints come first, then recovery checkpoints. Child respawn pads inherit this number. Ignored for a finish.", category: "Race/Checkpoint")]
	int m_iCheckpoint;
	[Attribute("0", UIWidgets.ComboBox, "Required gates the finish. Recovery unlocks optional respawn pads after the required course and needs a finish point. Finish ends an ordinary race; place exactly one unless the matchup names a finish point.", "", ParamEnumArray.FromEnum(MS_ERaceCheckpoint), category: "Race/Checkpoint")]
	MS_ERaceCheckpoint m_eType;

	string GetCheckpointLabel()
	{
		if (m_eType == MS_ERaceCheckpoint.FINISH) return "finish line (" + GetName() + ")";
		return string.Format("checkpoint %1 (%2)", m_iCheckpoint, GetName());
	}

	vector GetCheckpointAnchor()
	{
#ifdef WORKBENCH
		if (SCR_Global.IsEditMode())
		{
			IEntitySource source = _WB_GetEditorAPI().EntityToSource(this);
			vector local;
			if (source && source.Get("coords", local)) return GetParent().CoordToParent(local);
		}
#endif
		return GetOrigin();
	}

#ifdef WORKBENCH
	protected ref array<vector> m_PreviewInputs = {};
	protected MS_RaceTrackEntity m_PreviewTrack;
	protected ref MS_RaceCheckpoint m_Preview;
	protected ref MS_RaceCheckpoint m_PreviewLine;
	protected string m_sPreviewFailure;

	override protected void InvalidatePreview() { m_PreviewInputs.Clear(); }

	MS_RaceCheckpoint GetPreview(out string failure)
	{
		MS_RaceTrackEntity track = MS_RaceTrackEntity.Cast(GetParent());
		if (!track) { failure = "Checkpoint needs a race track"; return null; }
		if (track != m_PreviewTrack)
		{
			m_PreviewTrack = track;
			m_PreviewInputs.Clear();
		}
		MS_RacePreviewGeometry geometry = track.GetPreviewGeometry();
		vector anchor = GetCheckpointAnchor();
		vector direction = GetWorldTransformAxis(0);
		array<vector> inputs = {anchor, direction, Vector(geometry.m_iRevision, m_iCheckpoint, m_eType)};
		if (MS_RacePreviewGeometry.ReplaceChanged(m_PreviewInputs, inputs))
		{
			m_Preview = null;
			m_PreviewLine = null;
			// Derive the constrained pose from the saved anchor, so reshaping and
			// undo never accumulate projections or add editor history entries.
			vector snapped;
			float distance;
			if (MS_RacePathGeometry.Project(geometry.m_Points, geometry.m_Distances, anchor, distance, snapped)
				&& vector.Distance(GetOrigin(), snapped) > 0.001)
			{
				SetOrigin(snapped);
				Update();
			}
			m_sPreviewFailure = geometry.m_sWallFailure;
			if (geometry.m_Walls)
			{
				MS_RaceCheckpoint preview = new MS_RaceCheckpoint();
				if (preview.Build(anchor, direction, geometry.m_Points, geometry.m_Distances, geometry.m_Walls, m_sPreviewFailure)) m_Preview = preview;
				if (vector.DistanceSq(preview.GetStart(), preview.GetEnd()) > 0.001) m_PreviewLine = preview;
			}
		}
		failure = m_sPreviewFailure;
		return m_Preview;
	}

	override void DrawPreview()
	{
		MS_RaceTrackEntity track = MS_RaceTrackEntity.Cast(GetParent());
		if (!track) return;
		WorldEditorAPI api = _WB_GetEditorAPI();
		IEntitySource pathSource = api.EntityToSource(track);
		IEntitySource source = api.EntityToSource(this);
		if (!source || !api.IsEntityVisible(source)) return;
		if (!pathSource || !api.IsEntityVisible(pathSource)) return;
		string failure;
		GetPreview(failure);
		int color = 0xFFFFD23C;
		int flags = ShapeFlags.VISIBLE | ShapeFlags.NOZBUFFER | ShapeFlags.ONCE;
		vector anchor = GetOrigin();
		string label = m_sPreviewFailure;
		if (!m_Preview) label = GetName() + ": " + label;
		if (!m_Preview) color = 0xFFFF6060;
		if (m_PreviewLine)
		{
			vector start = m_PreviewLine.GetStart();
			vector end = m_PreviewLine.GetEnd();
			start[1] = anchor[1];
			end[1] = anchor[1];
			Shape.CreateLine(color, flags, start, end, 2);
		}
		if (m_Preview)
		{
			label = "CP " + m_iCheckpoint.ToString();
			if (m_eType == MS_ERaceCheckpoint.RECOVERY) label = "R " + m_iCheckpoint.ToString();
			else if (m_eType == MS_ERaceCheckpoint.FINISH) label = "Finish";
			label += " | " + track.FormatPreviewDistance(m_Preview.m_fDistance);
		}
		Shape.CreateSphere(color, flags | ShapeFlags.WIREFRAME, anchor, 1);
		if (!track.IsCourseSelected() && !api.IsEntitySelected(source)) return;
		track.DrawPreviewLabel(label, anchor, color);
	}
#endif
}

class MS_RaceCheckpoint
{
	protected vector m_vStart;
	protected vector m_vSpan;
	protected ref array<vector> m_aBeyond;
	protected vector m_vMin, m_vMax;
	float m_fDistance;

	vector GetStart() { return m_vStart; }
	vector GetEnd() { return m_vStart + m_vSpan; }

	static bool BuildOuterBoundary(RV_ZoneShape outline, float outerBounds, float minimum, out RV_ZoneShape boundary, out string failure)
	{
		boundary = null;
		failure = "air race checkpoints require a closed outer boundary";
		if (!outline || !outline.HasOrderedBoundaryLoop() || outline.HasOpenBoundary()) return false;
		array<vector> edges = {};
		array<vector> loop = {};
		outline.GetStraightBoundarySegments(edges);
		int fallbackCorners;
		vector problem;
		if (outerBounds <= 0 || !RV_BoundaryCurtainGeometry.BuildSignedOffsetLoop(outline, edges, outerBounds, loop, fallbackCorners, problem, null, minimum))
		{
			failure = string.Format("cannot build the air race checkpoint boundary at Outer Bounds %1 m near %2", outerBounds, problem);
			return false;
		}
		RV_ZonePolygon outer = new RV_ZonePolygon();
		outer.Configure(loop);
		if (!outer.IsValid()) return false;
		boundary = outer;
		failure = "";
		return true;
	}

	bool CoversBoundary(RV_ZoneShape walls)
	{
		// Probe the scoring test just inside both wall intersections.
		if (Math.AbsFloat(walls.SignedDistance(GetStart())) > 0.05 || Math.AbsFloat(walls.SignedDistance(GetEnd())) > 0.05)
			return false;
		vector along = m_vSpan.Normalized();
		vector normal = Vector(along[2], 0, -along[0]);
		vector inset = along * Math.Min(0.25, m_vSpan.Length() * 0.25);
		vector first = GetStart() + inset;
		vector last = GetEnd() - inset;
		float fraction;
		return Crosses(first - normal, first + normal, fraction) && Crosses(last - normal, last + normal, fraction);
	}

	bool Build(vector position, vector direction, array<vector> course, array<float> distances, RV_ZoneShape walls, out string reason)
	{
		reason = "";
		vector anchor;
		if (!MS_RacePathGeometry.Project(course, distances, position, m_fDistance, anchor))
		{
			reason = "race checkpoint requires a track with horizontal length";
			return false;
		}
		anchor[1] = 0;
		direction[1] = 0;
		if (direction.LengthSq() < 0.000001 || walls.DistanceToEdge(anchor) <= 0.05)
		{
			reason = "race checkpoint must be inside the arena with a horizontal crossing angle";
			return false;
		}
		direction.Normalize();
		array<vector> edges = {};
		walls.GetStraightBoundarySegments(edges);
		float left = -float.MAX;
		float right = float.MAX;
		int leftEdge, rightEdge;
		float winding;
		for (int edge = 0; edge + 1 < edges.Count(); edge += 2)
		{
			vector span = edges[edge + 1] - edges[edge];
			vector offset = edges[edge] - anchor;
			winding += CrossXZ(offset, span);
			float determinant = CrossXZ(direction, span);
			if (Math.AbsFloat(determinant) <= 0.000001) continue;
			float across = CrossXZ(offset, direction) / determinant;
			if (across < -0.000001 || across > 1.000001) continue;
			float along = CrossXZ(offset, span) / determinant;
			if (along < 0 && along > left)
			{
				left = along;
				leftEdge = edge;
			}
			if (along >= 0 && along < right)
			{
				right = along;
				rightEdge = edge;
			}
		}
		if (left == -float.MAX || right == float.MAX)
		{
			reason = "race checkpoint angle must intersect both arena walls";
			return false;
		}
		m_vStart = anchor + direction * left;
		m_vSpan = direction * (right - left);
		float gateLength = right - left;
		float gateLengthSq = m_vSpan.LengthSq();
		float crossingDirection;
		for (int i = 1; i < course.Count(); i++)
		{
			vector segment = course[i] - course[i - 1];
			float orientation = CrossXZ(segment, m_vSpan);
			if (Math.AbsFloat(orientation) <= 0.000001 * segment.Length() * gateLength
				&& Math.AbsFloat(CrossXZ(course[i - 1] - m_vStart, m_vSpan)) <= 0.01 * gateLength)
			{
				float from = vector.Dot(course[i - 1] - m_vStart, m_vSpan) / gateLengthSq;
				float to = vector.Dot(course[i] - m_vStart, m_vSpan) / gateLengthSq;
				if (Math.Max(from, to) >= 0 && Math.Min(from, to) <= 1)
				{
					reason = "race checkpoint angle must cross the track instead of following it";
					return false;
				}
			}
			float alongCourse, acrossGate;
			if (!Intersect(course[i - 1], course[i], alongCourse, acrossGate)) continue;
			float tolerance = 0.01 / (distances[i] - distances[i - 1]);
			if (alongCourse < -tolerance || alongCourse > 1 + tolerance || acrossGate < 0 || acrossGate > 1) continue;
			float crossing = Math.Lerp(distances[i - 1], distances[i], Math.Clamp(alongCourse, 0, 1));
			if (Math.AbsFloat(crossing - m_fDistance) > 0.02 || crossingDirection * orientation < 0)
			{
				reason = "race checkpoint angle must cross the track exactly once";
				return false;
			}
			crossingDirection = orientation;
		}
		if (crossingDirection == 0)
		{
			reason = "race checkpoint angle must cross the track";
			return false;
		}
		// Follow the wall on the far side of the gate, even when the course doubles back.
		if (winding * crossingDirection > 0) BuildBeyond(edges, leftEdge, rightEdge, GetStart(), GetEnd());
		else BuildBeyond(edges, rightEdge, leftEdge, GetEnd(), GetStart());
		return true;
	}

	protected void BuildBeyond(array<vector> edges, int first, int last, vector start, vector end)
	{
		m_aBeyond = {start};
		for (int edge = first; edge != last; edge = (edge + 2) % edges.Count())
			m_aBeyond.Insert(edges[edge + 1]);
		m_aBeyond.Insert(end);
		m_vMin = start;
		m_vMax = start;
		foreach (vector corner : m_aBeyond)
		{
			m_vMin[0] = Math.Min(m_vMin[0], corner[0]);
			m_vMax[0] = Math.Max(m_vMax[0], corner[0]);
			m_vMin[2] = Math.Min(m_vMin[2], corner[2]);
			m_vMax[2] = Math.Max(m_vMax[2], corner[2]);
		}
	}

	bool IsBeyond(vector position)
	{
		return position[0] >= m_vMin[0] && position[0] <= m_vMax[0]
			&& position[2] >= m_vMin[2] && position[2] <= m_vMax[2]
			&& Math2D.IsPointInPolygonXZ(m_aBeyond, position);
	}

	bool Crosses(vector from, vector to, out float fraction)
	{
		float across;
		return Intersect(from, to, fraction, across) && fraction >= 0 && fraction <= 1 && across >= 0 && across <= 1;
	}

	protected bool Intersect(vector from, vector to, out float fraction, out float across)
	{
		vector move = to - from;
		float determinant = CrossXZ(move, m_vSpan);
		if (Math.AbsFloat(determinant) <= 0.000001) return false;
		vector offset = m_vStart - from;
		fraction = CrossXZ(offset, m_vSpan) / determinant;
		across = CrossXZ(offset, move) / determinant;
		return true;
	}

	protected static float CrossXZ(vector a, vector b) { return a[0] * b[2] - a[2] * b[0]; }
}
