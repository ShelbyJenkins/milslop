// Each force point retains only its previous acceleration for inward lift.
class RV_WallLiftPoint
{
	vector LocalPosition;
	vector LocalBottom;
	float Weight = 1;
	float Acceleration;
}

class RV_WallLift
{
	// Signed offsets deflect even zero axes; preserve the force's magnitude.
	static vector RandomizeDirection(vector force)
	{
		float magnitude = force.Length();
		if (magnitude == 0) return force;
		vector offset = Vector(Math.RandomFloatInclusive(-0.1, 0.1), Math.RandomFloatInclusive(-0.1, 0.1), Math.RandomFloatInclusive(-0.1, 0.1));
		return (force + offset * magnitude).Normalized() * magnitude;
	}

	static float Extent(IEntity subject, vector axis, out vector centre)
	{
		vector minimum, maximum;
		subject.GetBounds(minimum, maximum);
		return Project(subject, minimum, maximum, axis, centre);
	}

	// Bodies other than characters rest on contactBottom from ContactBottom.
	static vector Bottom(IEntity subject, float contactBottom)
	{
		vector minimum, maximum, centre;
		subject.GetBounds(minimum, maximum);
		minimum[1] = contactBottom;
		float extent = Project(subject, minimum, maximum, vector.Up, centre);
		centre[1] = centre[1] - extent;
		return centre;
	}

	// Project oriented bounds onto an axis; characters use their current stance.
	protected static float Project(IEntity subject, vector minimum, vector maximum, vector axis, out vector centre)
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(subject);
		if (character && character.GetAnimationComponent())
			character.GetAnimationComponent().GetCollisionMinMax(character.GetCharacterController().GetStance(), minimum, maximum);
		vector transform[4];
		Physics physics = subject.GetPhysics();
		// Character stance bounds use the entity frame rather than the rigid body.
		if (physics && !character)
			physics.GetWorldTransform(transform);
		else
			subject.GetWorldTransform(transform);
		vector half = (maximum - minimum) * 0.5;
		centre = ((minimum + maximum) * 0.5).Multiply4(transform);
		float extent;
		for (int i = 0; i < 3; i++)
			extent += Math.AbsFloat(vector.Dot(transform[i], axis)) * half[i];
		return extent;
	}

	// Visual bounds can include parts that never meet the ground, such as a
	// floating dock's anchor chains. Rays traced as terrain hit only the
	// colliders that terrain collides with; the lowest hit is the local bottom.
	static float ContactBottom(IEntity subject)
	{
		vector minimum, maximum, transform[4];
		subject.GetBounds(minimum, maximum);
		Physics physics = subject.GetPhysics();
		if (physics)
			physics.GetWorldTransform(transform);
		else
			subject.GetWorldTransform(transform);
		TraceParam trace = new TraceParam();
		trace.Flags = TraceFlags.ENTS;
		trace.Include = subject;
		trace.LayerMask = EPhysicsLayerDefs.Terrain;
		float bottom = float.MAX;
		for (float x = 0; x <= 1; x += 0.125)
		{
			for (float z = 0; z <= 1; z += 0.125)
			{
				vector local = Vector(Math.Lerp(minimum[0], maximum[0], x), minimum[1] - 3, Math.Lerp(minimum[2], maximum[2], z));
				trace.Start = local.Multiply4(transform);
				local[1] = maximum[1] + 1;
				trace.End = local.Multiply4(transform);
				float fraction = subject.GetWorld().TraceMove(trace, null);
				if (fraction < 1)
					bottom = Math.Min(bottom, vector.Lerp(trace.Start, trace.End, fraction).InvMultiply4(transform)[1]);
			}
		}
		if (bottom < float.MAX) return bottom;
		// Buoyant wrecks still enter the field after losing traceable colliders.
		DamageManagerComponent damage = DamageManagerComponent.Cast(subject.FindComponent(DamageManagerComponent));
		if (!damage || !damage.IsDestroyed())
			PrintFormat("RV_CURTAIN event=contact_bottom_fallback reason=no_terrain_collider subject=%1", subject, level: LogLevel.WARNING);
		return minimum[1];
	}

	static array<ref RV_WallLiftPoint> CreatePoints(IEntity subject, Physics physics, ChimeraCharacter character, float contactBottom)
	{
		array<ref RV_WallLiftPoint> points = {};
		vector minimum, maximum;
		subject.GetBounds(minimum, maximum);
		vector centre = physics.GetCenterOfMass();
		BuoyancyComponent buoyancy = BuoyancyComponent.Cast(subject.FindComponent(BuoyancyComponent));
		if (buoyancy && !character)
		{
			BaseContainer source = buoyancy.GetComponentSource(subject);
			bool box;
			vector scale, offset;
			if (source && source.Get("UseBoundingBox", box) && box
				&& source.Get("BoundingBoxScale", scale) && source.Get("BoundingBoxOffset", offset))
			{
				// The native bounding-box buoyancy uses two points on each axis.
				// Balance each pair around the COM so uniform lift adds no torque.
				for (int axis = 0; axis < 3; axis++)
				{
					float low = minimum[axis] * scale[axis] + offset[axis];
					float high = maximum[axis] * scale[axis] + offset[axis];
					if (low >= centre[axis] || high <= centre[axis]) { points.Clear(); break; }
					for (int side = 0; side < 2; side++)
					{
						RV_WallLiftPoint point = new RV_WallLiftPoint();
						point.LocalPosition = centre;
						point.LocalPosition[axis] = low;
						point.Weight = (high - centre[axis]) / (high - low) / 3;
						if (side == 1)
						{
							point.LocalPosition[axis] = high;
							point.Weight = (centre[axis] - low) / (high - low) / 3;
						}
						point.LocalBottom = point.LocalPosition;
						point.LocalBottom[1] = contactBottom;
						points.Insert(point);
					}
				}
			}
		}
		if (points.IsEmpty())
		{
			RV_WallLiftPoint point = new RV_WallLiftPoint();
			point.LocalPosition = centre;
			points.Insert(point);
		}
		return points;
	}

	// Called by the contact owner's guarded main-thread callback after physics
	// releases its entity locks.
	static void ReleaseCharacter(ChimeraCharacter character, vector velocity)
	{
		if (character.GetAnimationComponent().PhysicsIsFalling()) return;
		// Grounded movement discards velocity until contact releases.
		if (character.GetCharacterController().IsSwimming() || ReleaseGroundContact(character))
		{
			CharacterCommandHandlerComponent handler = CharacterCommandHandlerComponent.Cast(character.FindComponent(CharacterCommandHandlerComponent));
			if (handler && !character.GetCharacterController().IsUnconscious()) handler.StartCommand_Fall(0);
			character.GetPhysics().SetVelocity(velocity);
		}
	}

	protected static bool ReleaseGroundContact(ChimeraCharacter character)
	{
		vector pose[4];
		character.GetWorldTransform(pose);
		TraceOBB trace = new TraceOBB();
		trace.Start = character.GetOrigin();
		trace.End = trace.Start + vector.Up * 0.1;
		vector minimum, maximum;
		character.GetAnimationComponent().GetCollisionMinMax(character.GetCharacterController().GetStance(), minimum, maximum);
		trace.Mins = minimum + Vector(0.03, 0.1, 0.03);
		trace.Maxs = maximum - Vector(0.03, 0.1, 0.03);
		for (int axis = 0; axis < 3; axis++) trace.Mat[axis] = pose[axis];
		trace.Flags = TraceFlags.ENTS | TraceFlags.WORLD;
		trace.TargetLayers = EPhysicsLayerDefs.Default | EPhysicsLayerDefs.Static | EPhysicsLayerDefs.Terrain
			| EPhysicsLayerDefs.Dynamic | EPhysicsLayerDefs.Vehicle | EPhysicsLayerDefs.VehicleComplex
			| EPhysicsLayerDefs.CharCollide | EPhysicsLayerDefs.Character | EPhysicsLayerDefs.CharacterAI;
		trace.Exclude = character;
		float fraction = character.GetWorld().TraceMove(trace);
		if (fraction <= 0) return false;
		pose[3] = trace.Start + vector.Up * 0.1 * fraction;
		vector parent[4];
		character.GetAnimationComponent().PhysicsGetParentTransform(parent);
		character.SetOrigin(pose[3].InvMultiply4(parent));
		character.SetWorldTransform(pose);
		character.Update();
		return fraction >= 0.99;
	}

	// Fixed ground and water define the field. A moving body must not raise
	// the reference surface and stack another lift field on top of itself.
	static float SurfaceHeight(IEntity subject, vector bottom)
	{
		BaseWorld world = subject.GetWorld();
		float height = world.GetSurfaceY(bottom[0], bottom[2]);
		float water;
		if (WaterSurface(world, bottom, water)) height = Math.Max(height, water);
		// Render bounds can extend below the supporting surface. Start the
		// downward trace at least at the body's origin so it can find that deck.
		vector origin = subject.GetOrigin();
		float probeY = Math.Max(bottom[1], origin[1]) + 0.1;
		if (probeY > height)
		{
			TraceParam trace = new TraceParam();
			trace.Start = Vector(bottom[0], probeY, bottom[2]);
			trace.End = Vector(bottom[0], height, bottom[2]);
			trace.Flags = TraceFlags.ENTS | TraceFlags.WORLD;
			trace.TargetLayers = EPhysicsLayerDefs.Static | EPhysicsLayerDefs.Terrain;
			trace.Exclude = subject;
			float fraction = world.TraceMove(trace, IsFixedSurface);
			if (fraction < 1)
			{
				vector hit = vector.Lerp(trace.Start, trace.End, fraction);
				height = hit[1];
			}
		}
		return height;
	}

	protected static bool IsFixedSurface(notnull IEntity entity)
	{
		while (entity)
		{
			Physics physics = entity.GetPhysics();
			if (physics && (physics.IsDynamic() || physics.IsKinematic())) return false;
			entity = entity.GetParent();
		}
		return true;
	}

	static bool WaterSurface(BaseWorld world, vector position, out float height)
	{
		float probeY = Math.Max(world.GetSurfaceY(position[0], position[2]) + 0.05,
			Math.Min(world.GetOceanBaseHeight(), position[1]) - 100);
		vector surface, extents, matrix[4];
		EWaterSurfaceType type;
		bool found = ChimeraWorldUtils.TryGetWaterSurface(world, Vector(position[0], probeY, position[2]), surface, type, matrix, extents);
		float nearY = Math.Max(position[1] - 0.5, probeY);
		if (nearY > probeY && (!found || nearY > surface[1]))
		{
			vector nearby;
			if (ChimeraWorldUtils.TryGetWaterSurface(world, Vector(position[0], nearY, position[2]), nearby, type, matrix, extents))
			{
				surface = nearby;
				found = true;
			}
		}
		if (found) height = surface[1];
		return found;
	}
}
