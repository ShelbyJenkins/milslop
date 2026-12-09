// Fast presentation updates are legal only inside a motion publication.
// Settings changes, selection, reset and recovery still take the normal build
// path. Compare the geometry too, so an invalid descriptor cannot shear a wall.
class RV_StraightWallTranslation
{
	// Match the compiler's centimetre translation tolerance. At large world
	// coordinates float quantization can exceed a millimetre.
	protected static const float TOLERANCE = 0.01;

	static bool Resolve(RV_PlayZoneComponent provider, RV_ZoneShape before, RV_ZoneShape after, out vector delta)
	{
		delta = vector.Zero;
		return RV_VeilMotionComponent.IsMotionPublication(provider) && ResolveDelta(before, after, delta);
	}

	// The geometry alone: true when one straight wall is the other moved without turning or resizing.
	static bool ResolveDelta(RV_ZoneShape before, RV_ZoneShape after, out vector delta)
	{
		vector endDelta;
		return ResolveEndpointDeltas(before, after, delta, endDelta) && vector.Distance(delta, endDelta) <= TOLERANCE;
	}

	// True when two straight walls' endpoints differ, whichever publication moved them.
	static bool HasMoved(RV_ZoneShape before, RV_ZoneShape after)
	{
		vector startDelta;
		vector endDelta;
		return ResolveEndpointDeltas(before, after, startDelta, endDelta)
			&& (startDelta.Length() > TOLERANCE || endDelta.Length() > TOLERANCE);
	}

	// Horizontal moves of both endpoints; false unless both shapes are straight walls.
	protected static bool ResolveEndpointDeltas(RV_ZoneShape before, RV_ZoneShape after, out vector startDelta,
		out vector endDelta)
	{
		startDelta = vector.Zero;
		endDelta = vector.Zero;
		if (!before || !after)
			return false;
		array<vector> first = {};
		array<vector> second = {};
		before.GetStraightBoundarySegments(first);
		after.GetStraightBoundarySegments(second);
		if (first.Count() != 2 || second.Count() != 2)
			return false;
		startDelta = second[0] - first[0];
		startDelta[1] = 0;
		endDelta = second[1] - first[1];
		endDelta[1] = 0;
		return true;
	}

	static void MoveEntity(IEntity entity, vector delta)
	{
		if (!entity || entity.IsDeleted())
			return;
		vector transform[4];
		entity.GetWorldTransform(transform);
		transform[3] = transform[3] + delta;
		entity.SetWorldTransform(transform);
		entity.Update();
	}
}
