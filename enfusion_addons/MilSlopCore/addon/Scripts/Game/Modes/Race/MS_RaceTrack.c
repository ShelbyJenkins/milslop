[EntityEditorProps(category: "GameScripted/Mil Slop/Authoring", description: "Open race course for marker placement, progress and travel-time previews. Uses a child polyline with a Hierarchy component when present, otherwise this spline. Edit the course with the Vector Tool. Place MS_RaceCheckpoint marker children beneath this entity; move them along the course and rotate their crossing angles.", color: "60 200 255 255")]
class MS_RaceTrackEntityClass : SplineShapeEntityClass {}

class MS_RaceTrackEntity : SplineShapeEntity
{
	[Attribute("500", UIWidgets.EditBox, "A recovery checkpoint becomes usable only after the finish point is this far beyond it. The racer must also cross it after completing the required course.", "0 10000 1", category: "Race/Course")]
	float m_fRecoverySetback;
	[Attribute("198", UIWidgets.EditBox, "Assumed ground speed for the editor's travel-time estimate, km/h. This is a planning value, not a speed cap or a measured top speed.", "1 1500 1", category: "Race/Preview")]
	float m_fPreviewSpeed;

	ShapeEntity GetCourseShape()
	{
		ShapeEntity shape = this;
		IEntity child = GetChildren();
		while (child)
		{
			PolylineShapeEntity course = PolylineShapeEntity.Cast(child);
			if (course)
			{
				if (shape != this) return null;
				shape = course;
			}
			child = child.GetSibling();
		}
		return shape;
	}

	void GetNavigationMarkers(notnull array<MS_RaceNavigationMarkerEntity> markers)
	{
		markers.Clear();
		for (IEntity child = GetChildren(); child; child = child.GetSibling())
		{
			MS_RaceNavigationMarkerEntity marker = MS_RaceNavigationMarkerEntity.Cast(child);
			if (marker) markers.Insert(marker);
			if (!MS_RaceNavigationGroupEntity.Cast(child)) continue;
			for (IEntity member = child.GetChildren(); member; member = member.GetSibling())
			{
				marker = MS_RaceNavigationMarkerEntity.Cast(member);
				if (marker) markers.Insert(marker);
			}
		}
	}

	bool ResolveCheckpointWallSettings(MS_ArenaEntity arena, out float roundness, out float outerBounds, out float minimum, out string failure)
	{
		failure = "";
		outerBounds = 0;
		minimum = 0;
		if (!arena)
		{
			failure = "race checkpoints require an enclosing arena";
			return false;
		}
		MS_RaceCourseMatchupEntity race = MS_RaceCourseMatchupEntity.Cast(GetParent());
		if (!race || race.GetAircraftRoute().IsEmpty())
		{
			roundness = arena.GetCornerRoundness();
			return true;
		}

		RV_ZoneConfigurationComponent configuration = arena.GetZoneConfiguration();
		if (!configuration)
		{
			failure = "air race checkpoints require arena boundary settings";
			return false;
		}
		configuration.ReadAuthoredBoundary(race, roundness, outerBounds);
		minimum = configuration.GetOuterWallMinimum();
		if (outerBounds > 0) return true;
		failure = string.Format("air race checkpoints require positive Outer Bounds (got %1 m)", outerBounds);
		return false;
	}

	bool BuildCheckpointWalls(MS_ArenaEntity arena, float roundness, float outerBounds, float minimum, RV_LineVeilEntity cut, out RV_ZoneShape walls, out string failure)
	{
		if (outerBounds == 0) return RV_ZoneAuthoringCompiler.TryBuildZoneShape(arena, walls, failure);

		RV_CompiledVeilDescriptor descriptor = new RV_CompiledVeilDescriptor();
		if (!arena.BuildGeometryDescriptor(descriptor, failure)) return false;
		descriptor.m_fCornerRoundness = roundness;
		if (cut && !cut.ApplyToDescriptor(descriptor))
		{
			failure = "air race checkpoint line veil needs two distinct open points";
			return false;
		}
		RV_ZoneShape outline;
		if (!RV_VeilShapeEvaluator.BuildStaticVeil(descriptor, outline, failure)) return false;
		return MS_RaceCheckpoint.BuildOuterBoundary(outline, outerBounds, minimum, walls, failure);
	}

#ifdef WORKBENCH
	protected ref MS_RacePreviewGeometry m_PreviewGeometry;
	protected ref array<vector> m_PreviewInputs = {};
	protected string m_sPreviewFinishName;
	protected vector m_vPreviewStart;
	protected vector m_vPreviewFinish;
	protected string m_sPreviewStart;
	protected string m_sPreviewFinish;

	MS_RacePreviewGeometry GetPreviewGeometry()
	{
		if (!m_PreviewGeometry) m_PreviewGeometry = new MS_RacePreviewGeometry();
		m_PreviewGeometry.Update(this);
		return m_PreviewGeometry;
	}

	bool IsCourseSelected()
	{
		WorldEditorAPI api = _WB_GetEditorAPI();
		ShapeEntity shape = GetCourseShape();
		return api.IsEntitySelected(api.EntityToSource(this))
			|| (shape && api.IsEntitySelected(api.EntityToSource(shape)));
	}

	protected bool IsSpawnAreaSelected()
	{
		WorldEditorAPI api = _WB_GetEditorAPI();
		for (int index = 0; index < api.GetSelectedEntitiesCount(); index++)
		{
			IEntitySource selected = api.GetSelectedEntity(index);
			if (!api.IsEntityVisible(selected)) continue;
			bool spawnArea = false;
			for (IEntity ancestor = api.SourceToEntity(selected); ancestor; ancestor = ancestor.GetParent())
			{
				if (MP_VehicleSpawnAreaEntity.Cast(ancestor)) spawnArea = true;
				if (ancestor == this && spawnArea) return true;
			}
		}
		return false;
	}

	override bool _WB_OnKeyChanged(BaseContainer src, string key, BaseContainerList ownerContainers, IEntity parent)
	{
		// Include native spline sampling properties as well as anchor edits.
		if (m_PreviewGeometry && key != "m_fPreviewSpeed" && key != "m_fRecoverySetback")
			m_PreviewGeometry.InvalidateCourse();
		return super._WB_OnKeyChanged(src, key, ownerContainers, parent);
	}

	override int _WB_GetAfterWorldUpdateSpecs(IEntitySource src) { return EEntityFrameUpdateSpecs.CALL_ALWAYS; }

	override void _WB_AfterWorldUpdate(float timeSlice)
	{
		// BaseWorld's frame number does not advance in the World Editor.
		if (m_PreviewGeometry) m_PreviewGeometry.BeginFrame();
		WorldEditorAPI api = _WB_GetEditorAPI();
		if (!api) return;
		IEntitySource source = api.EntityToSource(this);
		MS_RaceCourseMatchupEntity race = MS_RaceCourseMatchupEntity.Cast(GetParent());
		if (!source || !api.IsEntityVisible(source) || !race)
		{
			if (m_PreviewGeometry) m_PreviewGeometry.ShowCourse(false);
			return;
		}
		// Marker bounds can be buried or off-screen while their crossing lines are visible.
		array<MS_RaceNavigationMarkerEntity> navigationMarkers = {};
		GetNavigationMarkers(navigationMarkers);
		bool navigationSelected;
		IEntity marker = GetChildren();
		while (marker)
		{
			MS_RaceCheckpointEntity gate = MS_RaceCheckpointEntity.Cast(marker);
			if (gate) gate.DrawPreview();
			marker = marker.GetSibling();
		}
		foreach (MS_RaceNavigationMarkerEntity navigation : navigationMarkers)
		{
			navigation.DrawPreview();
			IEntitySource markerSource = api.EntityToSource(navigation);
			if (markerSource && api.IsEntitySelected(markerSource) && api.IsEntityVisible(markerSource)) navigationSelected = true;
		}
		if (navigationSelected || IsSpawnAreaSelected()) GetPreviewGeometry().ShowCourse(true);
		else if (m_PreviewGeometry) m_PreviewGeometry.ShowCourse(false);
		if (!IsCourseSelected()) return;
		MS_RacePreviewGeometry geometry = GetPreviewGeometry();
		array<vector> inputs = {Vector(geometry.m_iRevision, m_fPreviewSpeed, m_fRecoverySetback), Vector(race.GetStartCheckpoint(), 0, 0)};
		IEntity child = GetChildren();
		while (child)
		{
			MS_RaceCheckpointEntity checkpoint = MS_RaceCheckpointEntity.Cast(child);
			if (checkpoint)
			{
				MS_RacePreviewGeometry.AppendTransform(checkpoint, inputs);
				inputs.Insert(Vector(checkpoint.m_iCheckpoint, checkpoint.m_eType, 0));
			}
			child = child.GetSibling();
		}
		foreach (MS_RaceNavigationMarkerEntity navigation : navigationMarkers)
		{
			MS_RacePreviewGeometry.AppendTransform(navigation, inputs);
			navigation.AppendPreviewInputs(inputs);
		}
		MS_RaceFinishPointEntity finish = MS_RaceFinishPointEntity.Cast(GetWorld().FindEntityByName(race.GetFinishPoint()));
		if (finish)
		{
			inputs.Insert(finish.GetFinishPosition());
			inputs.Insert(Vector(finish.m_fRadius, 0, 0));
			if (finish.m_bEnterPilotSeat) inputs.Insert("1 0 0");
		}
		bool changed = MS_RacePreviewGeometry.ReplaceChanged(m_PreviewInputs, inputs);
		if (changed || m_sPreviewFinishName != race.GetFinishPoint())
		{
			m_sPreviewFinishName = race.GetFinishPoint();
			RefreshPreview(race);
		}
		DrawPreviewLabel(m_sPreviewStart, m_vPreviewStart, 0xFF3CC8FF);
		if (!m_sPreviewFinish.IsEmpty()) DrawPreviewLabel(m_sPreviewFinish, m_vPreviewFinish, 0xFFFFD23C);
	}

	void DrawPreviewLabel(string label, vector position, int color)
	{
		DebugTextWorldSpace.Create(GetWorld(), label, DebugTextFlags.ONCE | DebugTextFlags.CENTER | DebugTextFlags.FACE_CAMERA,
			position[0], position[1] + 2, position[2], 14, color, 0xB0000000);
	}

	string FormatPreviewDistance(float distance)
	{
		string label = distance.ToString(-1, 0) + " m";
		if (distance >= 1000) label = (distance / 1000).ToString(-1, 2) + " km";
		if (m_fPreviewSpeed <= 0) return label;
		float seconds = distance * 3.6 / m_fPreviewSpeed;
		if (seconds < 60) return label + " | ~" + seconds.ToString(-1, 0) + " s";
		return label + " | ~" + (seconds / 60).ToString(-1, 1) + " min";
	}

	protected void RefreshPreview(MS_RaceCourseMatchupEntity race)
	{
		MS_RacePreviewGeometry geometry = GetPreviewGeometry();
		m_vPreviewStart = GetOrigin();
		if (!geometry.m_Points.IsEmpty()) m_vPreviewStart = geometry.m_Points[0];
		m_sPreviewStart = "Start";
		if (m_fPreviewSpeed > 0) m_sPreviewStart += " | " + m_fPreviewSpeed.ToString(-1, 0) + " km/h";
		m_sPreviewFinish = "";
		MS_RaceTrack track = new MS_RaceTrack();
		string reason;
		if (!track.Build(race, reason))
		{
			m_sPreviewStart += " | " + reason;
			return;
		}
		if (race.GetAircraftRoute().IsEmpty() && track.GetNavigation().Count() == 0)
			m_sPreviewStart += " | No AI navigation markers";
		if (track.GetFinishPoint())
		{
			m_vPreviewFinish = track.GetFinishPoint().GetFinishPosition();
			m_sPreviewFinish = "Finish | " + FormatPreviewDistance(track.GetLength());
		}
	}
#endif
}

// Race progress is distance along the track, not straight-line distance to the
// finish, so a curved course measures what a driver actually covers.
class MS_RaceTrack
{
	// Horizontal points from start to finish, and the track distance to each.
	protected ref array<vector> m_aPoints = {};
	protected ref array<float> m_aDistances = {};
	// Each radius encloses a run of straight segments about its middle vertex.
	protected static const int PROJECTION_BLOCK = 16;
	protected ref array<float> m_aProjectionRadii = {};
	// Authored height of each point, for flight lines.
	protected ref array<float> m_aHeights = {};
	protected ref MP_AircraftLine m_FlightLine;
	protected float m_fFlightLineEnd;
	protected vector m_vFlightLineEnd;
	protected ref MS_RaceNavigationRoute m_Navigation = new MS_RaceNavigationRoute();
	// Required checkpoints, finish, then optional recovery checkpoints.
	// Anchors and distances come from intersections with the authored track.
	protected ref array<vector> m_aLinePoints = {};
	protected ref array<vector> m_aLineDirections = {};
	protected ref array<float> m_aLineDistances = {};
	protected ref array<ref MS_RaceCheckpoint> m_aLines = {};
	protected MS_RaceFinishPointEntity m_FinishPoint;
	protected bool m_bHasFinishPoint;
	protected bool m_bProximityStandings;
	protected int m_iRequiredCheckpoints;
	protected float m_fRecoverySetback;

	bool Build(MS_RaceCourseMatchupEntity race, out string failureReason)
	{
		failureReason = "";
		m_FinishPoint = null;
		m_bProximityStandings = false;
		m_bHasFinishPoint = !race.GetFinishPoint().IsEmpty();
		if (m_bHasFinishPoint)
		{
			m_FinishPoint = MS_RaceFinishPointEntity.Cast(race.GetWorld().FindEntityByName(race.GetFinishPoint()));
			if (!m_FinishPoint)
			{
				failureReason = "race finish point must name an MS_RaceFinishPoint entity";
				return false;
			}
			if (!m_FinishPoint.Validate(failureReason)) return false;
			m_bProximityStandings = m_FinishPoint.UsesProximityStandings();
		}
		MS_RaceTrackEntity spline;
		IEntity child = race.GetChildren();
		while (child)
		{
			MS_RaceTrackEntity candidate = MS_RaceTrackEntity.Cast(child);
			if (candidate && spline)
			{
				failureReason = "race has more than one track";
				return false;
			}
			if (candidate)
				spline = candidate;
			child = child.GetSibling();
		}
		if (!spline || !spline.GetCourseShape() || spline.GetCourseShape().IsClosed())
		{
			failureReason = "race requires one MS_RaceTrack with one open course beneath its matchup";
			return false;
		}

		MS_RacePathGeometry.Read(spline, m_aPoints, m_aDistances);
		if (!m_Navigation.Build(spline, m_aPoints, m_aDistances, failureReason)) return false;
		m_aHeights.Clear();
		for (int pointIndex = 0; pointIndex < m_aPoints.Count(); pointIndex++)
		{
			vector horizontal = m_aPoints[pointIndex];
			m_aHeights.Insert(horizontal[1]);
			horizontal[1] = 0;
			m_aPoints[pointIndex] = horizontal;
		}
		if (m_aPoints.Count() < 2)
		{
			failureReason = "race track has no horizontal length";
			return false;
		}
		m_fRecoverySetback = spline.m_fRecoverySetback;
		if (m_fRecoverySetback < 0)
		{
			failureReason = "recovery setback must not be negative";
			return false;
		}
		if (!ReadCheckpoints(race, spline, failureReason)) return false;
		if (race.GetStartCheckpoint() < 0 || race.GetStartCheckpoint() > GetCheckpointCount())
		{
			failureReason = "race Start Checkpoint must be between 0 and " + GetCheckpointCount().ToString();
			return false;
		}
		if (!RefreshFinish(race))
		{
			failureReason = "race finish point must remain at least a metre from its final checkpoint";
			return false;
		}
		BuildProjectionBounds();
		return true;
	}

	protected void BuildProjectionBounds()
	{
		m_aProjectionRadii.Clear();
		// The final segment can move with a ship. Always project it directly.
		for (int start = 0; start + PROJECTION_BLOCK < m_aPoints.Count() - 1; start += PROJECTION_BLOCK)
		{
			vector center = m_aPoints[start + PROJECTION_BLOCK / 2];
			float radiusSq = 0;
			for (int i = start; i <= start + PROJECTION_BLOCK; i++)
				radiusSq = Math.Max(radiusSq, vector.DistanceSq(center, m_aPoints[i]));
			m_aProjectionRadii.Insert(Math.Sqrt(radiusSq));
		}
	}

	float GetLength() { return m_aDistances[m_aDistances.Count() - 1]; }
	vector GetStart() { return m_aPoints[0]; }
	int GetLineCount() { return m_iRequiredCheckpoints + 1; }
	int GetCheckpointCount() { return m_aLinePoints.Count() - 1; }
	// Respawn groups number checkpoints from one, skipping the finish.
	int GetCheckpointLine(int checkpoint)
	{
		if (checkpoint <= m_iRequiredCheckpoints) return checkpoint - 1;
		return checkpoint;
	}
	// Null where no checkpoint marker supplies the line.
	MS_RaceCheckpoint GetLine(int line) { return m_aLines[line]; }
	vector GetLinePoint(int line) { return m_aLinePoints[line]; }
	vector GetLineDirection(int line) { return m_aLineDirections[line]; }
	float GetLineDistance(int line) { return m_aLineDistances[line]; }
	MS_RaceFinishPointEntity GetFinishPoint() { return m_FinishPoint; }

	bool HasFinishPoint() { return m_bHasFinishPoint; }
	bool UsesProximityStandings() { return m_bProximityStandings; }

	MS_RaceNavigationRoute GetNavigation() { return m_Navigation; }

	// The course from its start to a track distance at its authored heights, shared
	// by every aircraft until that end point moves.
	MP_AircraftLine GetFlightLine(float to)
	{
		vector end = CoursePoint(to);
		if (m_FlightLine && to == m_fFlightLineEnd && end == m_vFlightLineEnd) return m_FlightLine;
		array<vector> points = {};
		m_FlightLine = BuildFlightLine(points, 0, to);
		m_fFlightLineEnd = to;
		m_vFlightLineEnd = end;
		return m_FlightLine;
	}

	// Start at the aircraft so the off-course check measures its return flight.
	MP_AircraftLine GetRejoinFlightLine(vector position, float from, float to)
	{
		array<vector> points = {position};
		return BuildFlightLine(points, from, to);
	}

	protected MP_AircraftLine BuildFlightLine(array<vector> points, float from, float to)
	{
		points.Insert(CoursePoint(from));
		int first = MS_RacePathGeometry.SegmentAt(m_aDistances, from) + 1;
		for (int i = first; i < m_aPoints.Count() && m_aDistances[i] < to; i++)
		{
			vector point = m_aPoints[i];
			point[1] = m_aHeights[i];
			points.Insert(point);
		}
		points.Insert(CoursePoint(to));
		MP_AircraftLine line = new MP_AircraftLine();
		line.Build(points);
		return line;
	}

	protected vector CoursePoint(float distance)
	{
		distance = Math.Clamp(distance, 0, GetLength());
		int i = MS_RacePathGeometry.SegmentAt(m_aDistances, distance);
		float fraction = (distance - m_aDistances[i]) / (m_aDistances[i + 1] - m_aDistances[i]);
		vector point = vector.Lerp(m_aPoints[i], m_aPoints[i + 1], fraction);
		point[1] = Math.Lerp(m_aHeights[i], m_aHeights[i + 1], fraction);
		return point;
	}

	int AdvanceRecovery(int previous, vector from, vector to)
	{
		if (!m_FinishPoint) return previous;
		for (int checkpoint = Math.Max(previous, m_iRequiredCheckpoints) + 1; checkpoint <= GetCheckpointCount(); checkpoint++)
		{
			int line = GetCheckpointLine(checkpoint);
			float fraction;
			if (Reached(line, from, to, fraction)
				&& vector.Dot(m_FinishPoint.GetFinishPosition() - m_aLinePoints[line], m_aLineDirections[line]) >= m_fRecoverySetback)
				previous = checkpoint;
		}
		return previous;
	}

	float ProjectFinalLeg(vector position)
	{
		int last = m_aPoints.Count() - 1;
		if (m_bProximityStandings)
		{
			vector finish = m_aPoints[last];
			finish[1] = m_aHeights[last];
			return GetLength() - vector.Distance(position, finish);
		}
		float start = m_aDistances[last - 1];
		float length = GetLength() - start;
		return start + Math.Clamp(length - vector.DistanceXZ(position, m_aPoints[last]), 0, length);
	}

	bool RefreshFinish(MS_RaceCourseMatchupEntity race = null)
	{
		if (!m_bHasFinishPoint)
			return true;
		if (race && (!m_FinishPoint || m_FinishPoint.IsDeleted()))
			m_FinishPoint = MS_RaceFinishPointEntity.Cast(race.GetWorld().FindEntityByName(race.GetFinishPoint()));
		if (!m_FinishPoint || m_FinishPoint.IsDeleted()) return false;
		return UpdateFinishPosition(m_FinishPoint.GetFinishPosition());
	}

	protected bool UpdateFinishPosition(vector finish)
	{
		int last = m_aPoints.Count() - 1;
		float height = finish[1];
		finish[1] = 0;
		vector direction = finish - m_aPoints[last - 1];
		float length = direction.Length();
		if (length < 1)
			return false;
		m_aHeights[last] = height;
		m_aPoints[last] = finish;
		m_aDistances[last] = m_aDistances[last - 1] + length;
		int line = GetLineCount() - 1;
		m_aLinePoints[line] = finish;
		m_aLineDirections[line] = direction / length;
		m_aLineDistances[line] = m_aDistances[last];
		return true;
	}

	bool Reached(int line, vector from, vector to, out float fraction, float previousFraction = 0)
	{
		MS_RaceCheckpoint gate = m_aLines[line];
		if (!gate) return false;
		if (gate.Crosses(from, to, fraction) && fraction >= previousFraction) return true;
		// After a gap we only know the racer was past this line at the new sample.
		fraction = 1;
		return gate.IsBeyond(to);
	}

	int AdvanceProgress(int line, int finishLine, vector from, vector to)
	{
		float fraction, previousFraction;
		while (line < finishLine && Reached(line, from, to, fraction, previousFraction))
		{
			previousFraction = fraction;
			line++;
		}
		return line;
	}

	protected bool ReadCheckpoints(MS_RaceCourseMatchupEntity race, MS_RaceTrackEntity track, out string failureReason)
	{
		if (race.IsLastSurvivor())
		{
			for (IEntity marker = track.GetChildren(); marker; marker = marker.GetSibling())
			{
				if (!MS_RaceCheckpointEntity.Cast(marker)) continue;
				failureReason = "last-survivor has no checkpoint or finish markers";
				return false;
			}
			vector end, forward;
			Sample(GetLength(), end, forward);
			m_aLines.Insert(null);
			m_aLinePoints.Insert(end);
			m_aLineDirections.Insert(forward);
			m_aLineDistances.Insert(GetLength());
			return true;
		}
		MS_ArenaEntity arena = MS_ArenaEntity.FindOwningArena(race);
		float roundness, outerBounds, minimum;
		RV_ZoneShape walls;
		if (!track.ResolveCheckpointWallSettings(arena, roundness, outerBounds, minimum, failureReason)) return false;
		RV_LineVeilEntity cut;
		if (outerBounds > 0) cut = RV_VeilModifierLinkComponent.FindActiveLine(arena);
		if (!track.BuildCheckpointWalls(arena, roundness, outerBounds, minimum, cut, walls, failureReason)) return false;
		if (!walls || !walls.HasOrderedBoundaryLoop())
		{
			if (failureReason.IsEmpty()) failureReason = "race checkpoints require enclosing arena walls";
			return false;
		}
		map<int, MS_RaceCheckpointEntity> checkpoints = new map<int, MS_RaceCheckpointEntity>();
		MS_RaceCheckpointEntity finish;
		IEntity child = track.GetChildren();
		while (child)
		{
			MS_RaceCheckpointEntity checkpoint = MS_RaceCheckpointEntity.Cast(child);
			child = child.GetSibling();
			if (!checkpoint) continue;
			if (checkpoint.m_eType == MS_ERaceCheckpoint.FINISH)
			{
				if (finish || m_FinishPoint)
				{
					failureReason = "race needs exactly one finish checkpoint or a named finish point";
					return false;
				}
				finish = checkpoint;
				continue;
			}
			if ((checkpoint.m_eType != MS_ERaceCheckpoint.REQUIRED && checkpoint.m_eType != MS_ERaceCheckpoint.RECOVERY)
				|| checkpoint.m_iCheckpoint < 1 || checkpoints.Contains(checkpoint.m_iCheckpoint))
			{
				failureReason = "race checkpoints need a valid type and unique positive numbers";
				return false;
			}
			if (checkpoint.m_eType == MS_ERaceCheckpoint.REQUIRED) m_iRequiredCheckpoints++;
			else if (!m_FinishPoint)
			{
				failureReason = "recovery checkpoint markers require a named finish point";
				return false;
			}
			checkpoints.Insert(checkpoint.m_iCheckpoint, checkpoint);
		}
		if (!finish && !m_FinishPoint)
		{
			failureReason = "race requires a placed finish checkpoint or a named finish point";
			return false;
		}

		float previousDistance;
		for (int line = 0; line <= checkpoints.Count(); line++)
		{
			MS_RaceCheckpointEntity source;
			if (line == m_iRequiredCheckpoints)
				source = finish;
			else
			{
				int number = line;
				if (line < m_iRequiredCheckpoints) number++;
				source = checkpoints.Get(number);
				if (!source || (line < m_iRequiredCheckpoints) != (source.m_eType == MS_ERaceCheckpoint.REQUIRED))
				{
					failureReason = "race checkpoint numbers must have no gaps, with required checkpoints before recovery checkpoints";
					return false;
				}
			}
			MS_RaceCheckpoint geometry = null;
			float distance = GetLength();
			if (source)
			{
				geometry = new MS_RaceCheckpoint();
				if (!geometry.Build(source.GetCheckpointAnchor(), source.GetWorldTransformAxis(0), m_aPoints, m_aDistances, walls, failureReason))
				{
					failureReason = source.GetCheckpointLabel() + ": " + failureReason;
					return false;
				}
				if (outerBounds > 0 && !geometry.CoversBoundary(walls))
				{
					failureReason = "air race " + source.GetCheckpointLabel() + " does not register crossings across the full outer boundary";
					return false;
				}
				distance = geometry.m_fDistance;
				if (distance <= previousDistance + 0.01)
				{
					failureReason = "race checkpoint markers must cross the track in numbered order after its start";
					return false;
				}
				previousDistance = distance;
			}
			vector point, direction;
			Sample(distance, point, direction);
			m_aLines.Insert(geometry);
			m_aLinePoints.Insert(point);
			m_aLineDirections.Insert(direction);
			m_aLineDistances.Insert(distance);
		}
		float anchorDistance = m_aLineDistances[m_iRequiredCheckpoints];
		if (m_FinishPoint)
		{
			anchorDistance = 0;
			if (m_iRequiredCheckpoints > 0)
				anchorDistance = m_aLineDistances[m_iRequiredCheckpoints - 1];
		}
		vector anchor, unused;
		Sample(anchorDistance, anchor, unused);
		float anchorHeight = CoursePoint(anchorDistance)[1];
		while (m_aDistances.Count() > 0 && m_aDistances[m_aDistances.Count() - 1] >= anchorDistance)
		{
			m_aPoints.Remove(m_aPoints.Count() - 1);
			m_aDistances.Remove(m_aDistances.Count() - 1);
			m_aHeights.Remove(m_aHeights.Count() - 1);
		}
		m_aPoints.Insert(anchor);
		m_aDistances.Insert(anchorDistance);
		m_aHeights.Insert(anchorHeight);
		if (m_FinishPoint)
		{
			vector finishPosition = m_FinishPoint.GetFinishPosition();
			m_aHeights.Insert(finishPosition[1]);
			finishPosition[1] = 0;
			m_aPoints.Insert(finishPosition);
			m_aDistances.Insert(anchorDistance + vector.DistanceXZ(anchor, finishPosition));
		}
		return true;
	}

	protected void Sample(float distance, out vector point, out vector direction)
	{
		for (int i = 1; i < m_aPoints.Count(); i++)
		{
			if (distance > m_aDistances[i] && i < m_aPoints.Count() - 1) continue;
			direction = (m_aPoints[i] - m_aPoints[i - 1]).Normalized();
			point = m_aPoints[i - 1] + direction * (distance - m_aDistances[i - 1]);
			// At an authored turn, bisect incoming and outgoing headings.
			if (Math.AbsFloat(distance - m_aDistances[i]) < 0.01 && i < m_aPoints.Count() - 1)
				direction = (m_aPoints[i + 1] - m_aPoints[i - 1]).Normalized();
			return;
		}
	}

	void SampleCourse(float distance, out vector point, out vector direction)
	{
		point = CoursePoint(distance);
		direction = CoursePoint(distance + 2) - CoursePoint(distance - 2);
		direction[1] = 0;
		direction.Normalize();
	}

	float ProjectNear(vector position, float previous, float radius)
	{
		float distance;
		vector nearest;
		MS_RacePathGeometry.Project(m_aPoints, m_aDistances, position, distance, nearest,
			Math.Max(0, previous - radius), Math.Min(GetLength(), previous + radius));
		return distance;
	}

	// Search the whole current checkpoint leg so native detours and wide spawn
	// areas cannot strand progress on a nearby earlier section. Negative leg
	// searches the entire course for authored positions.
	float Project(vector position, int leg = -1, float previousDistance = -1)
	{
		position[1] = 0;
		float minimum;
		float trackLength = GetLength();
		float maximum = trackLength;
		if (leg > 0) minimum = GetLineDistance(Math.Min(leg, m_iRequiredCheckpoints) - 1);
		if (leg >= 0 && leg < m_iRequiredCheckpoints) maximum = GetLineDistance(leg);
		float best = minimum;
		float bestDistanceSq = float.MAX;
		int last = m_aPoints.Count() - 1;
		int first = MS_RacePathGeometry.SegmentAt(m_aDistances, minimum);
		float searchRadius = float.MAX;
		// A point on the current leg bounds the search, even after a detour or respawn.
		if (previousDistance >= minimum && previousDistance <= maximum)
			searchRadius = vector.Distance(position, MS_RacePathGeometry.PointAt(m_aPoints, m_aDistances, previousDistance));
		else
		{
			for (int block = first / PROJECTION_BLOCK; block < m_aProjectionRadii.Count(); block++)
			{
				int blockStart = block * PROJECTION_BLOCK;
				if (m_aDistances[blockStart] > maximum) break;
				vector middle = m_aPoints[blockStart + PROJECTION_BLOCK / 2];
				searchRadius = Math.Min(searchRadius, vector.Distance(position, middle) + m_aProjectionRadii[block]);
			}
		}
		for (int i = first; i < last; i++)
		{
			float startDistance = m_aDistances[i];
			if (startDistance > maximum) break;
			if (i % PROJECTION_BLOCK == 0 && i / PROJECTION_BLOCK < m_aProjectionRadii.Count())
			{
				vector center = m_aPoints[i + PROJECTION_BLOCK / 2];
				if (vector.Distance(position, center) - m_aProjectionRadii[i / PROJECTION_BLOCK] > searchRadius + 0.01)
				{
					i += PROJECTION_BLOCK - 1;
					continue;
				}
			}
			float endDistance = m_aDistances[i + 1];
			vector start = m_aPoints[i];
			vector segment = m_aPoints[i + 1] - start;
			float length = endDistance - startDistance;
			float along = vector.Dot(position - start, segment) / length;
			if (i > 0 || minimum > 0) along = Math.Max(along, Math.Max(0, minimum - startDistance));
			if (i < last - 1 || maximum < trackLength) along = Math.Min(along, Math.Min(length, maximum - startDistance));
			float nearest = Math.Clamp(along, 0, length) / length;
			float distanceSq = vector.DistanceSq(position, start + segment * nearest);
			if (distanceSq >= bestDistanceSq)
				continue;
			bestDistanceSq = distanceSq;
			best = startDistance + along;
		}
		return best;
	}
}
