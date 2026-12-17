// The server simulates float, air drag, rolling, bounce and character contact.
// Native buoyancy supplies water drag with lift disabled; current supplies drift.
// Empty-handed hits come from NS_BeachBallPlayerController; proxies follow movement.
[ComponentEditorProps(category: "GameScripted/Nobody's Sea", description: "Float, air, rolling, bounce, character-push and hit physics for an inflatable beach ball")]
class NS_BeachBallComponentClass : ScriptComponentClass {}

// Origin-based velocity accounts for 30 Hz remote updates and network gaps.
class NS_BeachBallToucher
{
	IEntity Character;
	vector LastPosition;
	float SinceMove;
	vector Velocity;
	bool Seen;
}

class NS_BeachBallComponent : ScriptComponent
{
	protected static const float AIR_DENSITY = 1.225;
	protected static const float WATER_DENSITY = 1000;
	// Heave added mass of a ball riding high, 1.62 x density x waterline
	// radius cubed, from a floating-disk radiation solution at its bob frequency.
	protected static const float HEAVE_ADDED_MASS_FACTOR = 1.62;
	// Fastest rise or fall of the water surface the ball follows; a larger
	// jump is a change of water body.
	protected static const float SURFACE_SPEED_LIMIT = 3;
	protected static const float WATER_VELOCITY_SECONDS = 1;
	protected static const int TURN_STEPS = 4;
	protected static const int GROUND_TRACE_STEPS = 4;
	protected static const float GROUND_REACH = 0.1;
	protected static const float GROUND_TOLERANCE = 0.03;
	protected static const float BOUNCE_MINIMUM_SPEED = 0.5;
	protected static const int CHARACTER_SCAN_STEPS = 12;
	protected static const float CHARACTER_SCAN_RADIUS = 6;
	protected static const int SLEEP_CHECK_MS = 200;
	protected static const float CHARACTER_VELOCITY_SECONDS = 0.08;
	protected static const float CHARACTER_STILL_SECONDS = 0.1;
	protected static const float CHARACTER_TELEPORT_SPEED = 12;
	protected static const float CHARACTER_TOP_SPEED = 8;
	// Controller skin plus replicated-position rounding.
	protected static const float CHARACTER_CONTACT_MARGIN = 0.08;
	protected static const float CHARACTER_CLOSING_MINIMUM = 0.05;
	// Native reference restitution: soft surfaces; grass/soil; hard surfaces.
	protected static const float SOFT_SURFACE_RESTITUTION = 0.05;
	protected static const float GRASS_SURFACE_RESTITUTION = 0.125;
	protected static const float HARD_SURFACE_RESTITUTION = 0.175;
	// A hit reaches balls up to 60 degrees either side of the view, or any
	// ball nearly overhead or underfoot.
	protected static const float HIT_FRONT_COSINE = 0.5;
	protected static const float HIT_OVERHEAD_RADIUS = 0.3;
	protected static const float HIT_LIFT_CLEARANCE = 0.05;

	protected static ref map<string, float> s_mSurfaceRestitution = new map<string, float>();
	protected static ref array<NS_BeachBallComponent> s_aBalls = new array<NS_BeachBallComponent>();
	protected static int s_iNextPhase;
	protected static bool s_bWakingSleepers;

	[Attribute("0.45", UIWidgets.EditBox, "Mass of the vinyl shell in kilograms. The body also carries the enclosed air and the air it drags along, 1.5 x air density x volume. Air lift cancels the enclosed air's weight, so only the shell weighs on ground or water.", category: "Beach ball")]
	protected float m_fShellMass;

	[Attribute("0.47", UIWidgets.EditBox, "Air drag coefficient on the ball's cross-section, against still air. Applies only out of water.", category: "Beach ball")]
	protected float m_fAirDragCoefficient;

	[Attribute("0.23", UIWidgets.EditBox, "Heave damping ratio from the waves the bobbing ball radiates.", category: "Water")]
	protected float m_fHeaveDampingRatio;

	[Attribute("0.004", UIWidgets.EditBox, "Skin-friction coefficient of the wetted cap against the local water. It turns a ball sliding over water and spins down one turning in place.", category: "Water")]
	protected float m_fWaterSkinFriction;

	[Attribute("0.006", UIWidgets.EditBox, "Skin-friction coefficient of the exposed top against still air. Against the water's hold on the wetted cap, it turns a drifting ball slowly, top against the drift.", category: "Water")]
	protected float m_fAirSkinFriction;

	[Attribute("0.45", UIWidgets.EditBox, "Bounce (restitution) on soft ground such as sand or snow.", category: "Ground")]
	protected float m_fSoftGroundBounce;

	[Attribute("0.6", UIWidgets.EditBox, "Bounce (restitution) on grass, soil and other medium ground.", category: "Ground")]
	protected float m_fGrassBounce;

	[Attribute("0.75", UIWidgets.EditBox, "Bounce (restitution) on hard surfaces such as roads, wood, gravel, stone and metal.", category: "Ground")]
	protected float m_fHardGroundBounce;

	[Attribute("0.25", UIWidgets.EditBox, "Rolling resistance coefficient on soft ground such as sand or snow.", category: "Ground")]
	protected float m_fSoftGroundRolling;

	[Attribute("0.09", UIWidgets.EditBox, "Rolling resistance coefficient on grass, soil and other medium ground.", category: "Ground")]
	protected float m_fGrassRolling;

	[Attribute("0.02", UIWidgets.EditBox, "Rolling resistance coefficient on hard surfaces such as roads, wood, gravel, stone and metal.", category: "Ground")]
	protected float m_fHardGroundRolling;

	[Attribute("0.55", UIWidgets.EditBox, "Bounce (restitution) against characters, who push as if infinitely heavy.", category: "Characters")]
	protected float m_fCharacterBounce;

	[Attribute("36", UIWidgets.EditBox, "Speed in m/s a player's hit gives the ball. A ball already moving faster that way keeps its speed.", category: "Characters")]
	protected float m_fHitSpeed;

	[Attribute("0.6", UIWidgets.EditBox, "Largest gap in metres between a standing or crouched player's body and the ball for the fire button to hit it. The player's hands must be empty.", category: "Characters")]
	protected float m_fHitReach;

	[Attribute("-15", UIWidgets.EditBox, "View pitch in degrees, negative below level, at or under which a hit sends the ball level. Above it, the hit lifts the ball.", category: "Characters")]
	protected float m_fHitLevelPitch;

	[Attribute("2", UIWidgets.EditBox, "Multiplies the rise of a hit's lift, so the ball climbs about this many times as steeply as the view is raised above Hit Level Pitch.", category: "Characters")]
	protected float m_fHitRiseGain;

	[Attribute("60", UIWidgets.EditBox, "View pitch in degrees above level from which a hit sends the ball straight up.", category: "Characters")]
	protected float m_fHitStraightUpPitch;

	protected RplComponent m_Rpl;
	protected static ref TraceSphere s_Bumper = new TraceSphere();
	protected IEntity m_HitVisual;
	protected vector m_vHitOrigin;
	protected vector m_vHitVelocity;
	protected float m_fHitAge;
	protected vector m_vBoundsCentre;
	protected float m_fRadius;
	// Farthest buoyancy point from the centre in any orientation.
	protected float m_fBuoyancyReach;
	protected float m_fBodyMass;
	protected float m_fInertia;
	protected bool m_bSetupValid;
	protected bool m_bReady;
	protected bool m_bBodyConfigured;
	protected int m_iStep;
	protected bool m_bWasWet;
	protected bool m_bEnteringWater;
	protected float m_fLastSurfaceY;
	protected float m_fHeaveAddedMass;
	protected vector m_vWaterVelocity;
	protected float m_fWaterVelocityAge = WATER_VELOCITY_SECONDS;
	protected bool m_bGroundKnown;
	protected bool m_bGrounded;
	protected vector m_vGroundNormal;
	protected float m_fGroundRolling;
	protected ref TraceParam m_Trace = new TraceParam();
	protected ref array<ref NS_BeachBallToucher> m_aTouchers = {};
	protected bool m_bBounceArmed;
	protected vector m_vPreStepVelocity;
	protected vector m_vPreStepGravity;
	protected bool m_bHitPending;
	protected vector m_vHitDirection;

	static string SettingsProblem(BaseContainer source)
	{
		if (!source) return "component settings unavailable";
		float shellMass, airDragCoefficient, heaveDampingRatio, waterSkinFriction, airSkinFriction;
		float softGroundBounce, grassBounce, hardGroundBounce, characterBounce, softGroundRolling;
		float grassRolling, hardGroundRolling, hitSpeed, hitReach, hitRiseGain;
		float hitStraightUpPitch, hitLevelPitch;
		source.Get("m_fShellMass", shellMass);
		source.Get("m_fAirDragCoefficient", airDragCoefficient);
		source.Get("m_fHeaveDampingRatio", heaveDampingRatio);
		source.Get("m_fWaterSkinFriction", waterSkinFriction);
		source.Get("m_fAirSkinFriction", airSkinFriction);
		source.Get("m_fSoftGroundBounce", softGroundBounce);
		source.Get("m_fGrassBounce", grassBounce);
		source.Get("m_fHardGroundBounce", hardGroundBounce);
		source.Get("m_fCharacterBounce", characterBounce);
		source.Get("m_fSoftGroundRolling", softGroundRolling);
		source.Get("m_fGrassRolling", grassRolling);
		source.Get("m_fHardGroundRolling", hardGroundRolling);
		source.Get("m_fHitSpeed", hitSpeed);
		source.Get("m_fHitReach", hitReach);
		source.Get("m_fHitRiseGain", hitRiseGain);
		source.Get("m_fHitStraightUpPitch", hitStraightUpPitch);
		source.Get("m_fHitLevelPitch", hitLevelPitch);
		if (shellMass <= 0)
			return string.Format("Shell Mass is %1 kg", shellMass);
		if (airDragCoefficient < 0 || heaveDampingRatio < 0 || waterSkinFriction < 0 || airSkinFriction < 0)
			return "Air Drag Coefficient, Heave Damping Ratio, Water Skin Friction and Air Skin Friction must not be negative";
		if (!IsUnitRange(softGroundBounce) || !IsUnitRange(grassBounce) || !IsUnitRange(hardGroundBounce) || !IsUnitRange(characterBounce))
			return "Soft Ground Bounce, Grass Bounce, Hard Ground Bounce and Character Bounce must be 0-1";
		if (softGroundRolling < 0 || grassRolling < 0 || hardGroundRolling < 0)
			return "Soft Ground Rolling, Grass Rolling and Hard Ground Rolling must not be negative";
		if (hitSpeed < 0 || hitReach < 0 || hitRiseGain < 0 || hitStraightUpPitch < 0 || hitStraightUpPitch > 90)
			return "Hit Speed, Hit Reach and Hit Rise Gain must not be negative, and Hit Straight Up Pitch must be 0-90";
		if (hitLevelPitch > hitStraightUpPitch || hitStraightUpPitch - hitLevelPitch > 90)
			return "Hit Level Pitch must be at or below Hit Straight Up Pitch, by at most 90 degrees";
		return string.Empty;
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode())
			return;
		// NS_HeavyFloatSphere inherits this block and switches it off.
		bool enabled = true;
		BaseContainer source = GetComponentSource(owner);
		if (source)
			source.Get("Enabled", enabled);
		if (!enabled)
			return;

		vector mins, maxs;
		owner.GetBounds(mins, maxs);
		m_vBoundsCentre = (mins + maxs) * 0.5;
		m_fRadius = 0.5 * Math.Min(maxs[0] - mins[0], Math.Min(maxs[1] - mins[1], maxs[2] - mins[2]));
		string problem;
		if (m_fRadius < 0.05)
			problem = string.Format("model bounds give a %1 m radius", m_fRadius);
		else
			problem = SettingsProblem(source);
		if (problem.IsEmpty())
			problem = BuoyancyProblem(owner, mins, maxs);
		if (!problem.IsEmpty())
		{
			Print(string.Format("NS_BEACH_BALL invalid on '%1': %2", owner.GetName(), problem), LogLevel.ERROR);
			return;
		}

		float volume = 4.0 / 3.0 * Math.PI * m_fRadius * m_fRadius * m_fRadius;
		m_fBodyMass = m_fShellMass + 1.5 * AIR_DENSITY * volume;
		// Thin-shell inertia: enclosed air does not spin up during a throw or roll.
		m_fInertia = 2.0 / 3.0 * m_fShellMass * m_fRadius * m_fRadius;
		// Stagger balls so their periodic traces and scans fall on different steps.
		m_iStep = s_iNextPhase;
		s_iNextPhase = (s_iNextPhase + 7) % 720720;
		m_bSetupValid = true;
	}

	override void OnDelete(IEntity owner)
	{
		delete m_HitVisual;
		s_aBalls.RemoveItem(this);
		if (s_aBalls.IsEmpty() && s_bWakingSleepers)
		{
			if (GetGame())
				GetGame().GetCallqueue().Remove(WakeSleepers);
			s_bWakingSleepers = false;
		}
		super.OnDelete(owner);
	}

	void InitializeSimulation(bool authority)
	{
		if (!m_bSetupValid || m_bReady)
			return;
		Physics body = GetOwner().GetPhysics();
		if (!body || (authority && !body.IsDynamic()))
		{
			Print(string.Format("NS_BEACH_BALL disabled on '%1': needs a dynamic RigidBody with ModelGeometry", GetOwner().GetName()), LogLevel.ERROR);
			m_bSetupValid = false;
			return;
		}
		m_Rpl = RplComponent.Cast(GetOwner().FindComponent(RplComponent));
		CatchOnFoliage(body);
		m_bReady = true;
		s_aBalls.Insert(this);
		if (!authority)
			return;
		SetEventMask(GetOwner(), EntityEvent.SIMULATE | EntityEvent.POSTSIMULATE);
		if (!s_bWakingSleepers)
			GetGame().GetCallqueue().CallLater(WakeSleepers, SLEEP_CHECK_MS, true);
		s_bWakingSleepers = true;
	}

	// Move only a local mesh while the server's collision travels back to the driver.
	static void DrawVehicleHits(float timeSlice)
	{
		if (s_aBalls.IsEmpty() || !Replication.IsClient())
			return;
		IEntity driver = SCR_PlayerController.GetLocalControlledEntity();
		Vehicle car;
		vector velocity;
		if (driver)
			car = Vehicle.Cast(driver.GetParent());
		if (car && car.GetPilot() == driver && car.GetPhysics())
			velocity = car.GetPhysics().GetVelocity();
		bool moving = velocity.LengthSq() >= 1;
		vector position;
		if (moving)
		{
			position = car.GetOrigin();
			s_Bumper.Include = car;
			s_Bumper.Flags = TraceFlags.ENTS;
		}
		foreach (NS_BeachBallComponent ball : s_aBalls)
		{
			if (ball.m_HitVisual || (moving && vector.DistanceSq(position, ball.GetOwner().GetOrigin()) < 100))
				ball.DrawHit(ball.GetOwner(), velocity, timeSlice);
		}
	}

	protected void DrawHit(IEntity owner, vector velocity, float timeSlice)
	{
		if (m_HitVisual)
		{
			m_fHitAge += timeSlice;
			if (m_fHitAge >= 0.3)
			{
				owner.SetFlags(EntityFlags.VISIBLE, false);
				delete m_HitVisual;
				return;
			}
			vector predicted = m_vHitOrigin + m_vHitVelocity * m_fHitAge;
			float blend = Math.Clamp((m_fHitAge - 0.12) / 0.18, 0, 1);
			m_HitVisual.SetOrigin(vector.Lerp(predicted, owner.GetOrigin(), blend));
			return;
		}

		if (!(owner.GetFlags() & EntityFlags.VISIBLE))
			return;

		// Cover uneven physics steps. Starting inside the car is not another impact.
		TraceSphere trace = s_Bumper;
		trace.Radius = m_fRadius;
		trace.End = owner.CoordToParent(m_vBoundsCentre);
		trace.Start = trace.End + velocity * Math.Max(timeSlice, 0.05);
		float fraction = owner.GetWorld().TraceMove(trace, null);
		if (fraction <= 0 || fraction >= 1 || vector.Dot(velocity, trace.TraceNorm) <= 0)
			return;

		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		owner.GetWorldTransform(params.Transform);
		m_HitVisual = GetGame().SpawnEntity(GenericEntity, owner.GetWorld(), params);
		if (!m_HitVisual)
			return;
		m_HitVisual.SetObject(owner.GetVObject(), "");
		m_HitVisual.SetFlags(EntityFlags.VISIBLE | EntityFlags.UPDATE_LINK);
		owner.ClearFlags(EntityFlags.VISIBLE, false);
		m_vHitOrigin = owner.GetOrigin();
		m_vHitVelocity = velocity + trace.TraceNorm * velocity.Length() * 0.4 + "0 2 0";
		m_fHitAge = 0;
	}

	// A sleeping ball runs no steps, so it would miss scripted character
	// pushes and rising water.
	protected static void WakeSleepers()
	{
		array<SCR_ChimeraCharacter> characters = SCR_CharacterRegistrationComponent.GetChimeraCharacters();
		float radiusSq = CHARACTER_SCAN_RADIUS * CHARACTER_SCAN_RADIUS;
		foreach (NS_BeachBallComponent ball : s_aBalls)
		{
			if (!ball || !ball.IsAuthority())
				continue;
			IEntity owner = ball.GetOwner();
			Physics body = owner.GetPhysics();
			if (!body || body.IsActive())
				continue;
			ball.m_aTouchers.Clear();
			vector centre = owner.CoordToParent(body.GetCenterOfMass());
			float surfaceY;
			bool wake = ball.SubmergedDepth(owner, centre, surfaceY) > 0;
			if (!wake && characters)
			{
				foreach (SCR_ChimeraCharacter character : characters)
				{
					if (character && vector.DistanceSq(character.GetOrigin(), centre) <= radiusSq)
					{
						wake = true;
						break;
					}
				}
			}
			if (wake)
				body.SetActive(ActiveState.ACTIVE);
		}
	}

	override void EOnSimulate(IEntity owner, float timeSlice)
	{
		m_bBounceArmed = false;
		Physics body = owner.GetPhysics();
		if (timeSlice <= 0 || !body || !body.IsDynamic() || !IsAuthority())
			return;
		if (!m_bBodyConfigured)
		{
			body.SetMass(m_fBodyMass);
			body.SetInertiaTensorV(Vector(m_fInertia, m_fInertia, m_fInertia));
			m_bBodyConfigured = true;
		}
		m_iStep++;
		if (m_iStep >= 720720)
			m_iStep = 0;

		vector gravity = PhysicsWorld.GetGravity(owner);
		float g = -gravity[1];
		vector centre = owner.CoordToParent(body.GetCenterOfMass());
		vector velocity = body.GetVelocity();
		vector moved = velocity;
		float r = m_fRadius;
		bool hit = m_bHitPending;
		if (m_bHitPending)
		{
			m_bHitPending = false;
			centre = LiftForHit(owner, centre);
			float along = vector.Dot(moved, m_vHitDirection);
			if (along < m_fHitSpeed)
				moved = moved + m_vHitDirection * (m_fHitSpeed - along);
		}

		// Native water drag and current provide horizontal motion.
		float surfaceY;
		float h = SubmergedDepth(owner, centre, surfaceY);
		if (h > 0)
		{
			moved[1] = FloatVelocity(h, surfaceY, moved[1], g, timeSlice);
			m_bGroundKnown = false;
			m_bGrounded = false;
			m_aTouchers.Clear();
			// The step still adds native gravity, so cancel it here.
			body.ApplyImpulse((moved - velocity - gravity * timeSlice) * m_fBodyMass);
			int turnPhase = m_iStep % TURN_STEPS;
			if (turnPhase == 0)
				ApplyWaterTurn(body, centre, h, timeSlice * TURN_STEPS);
			return;
		}
		m_bWasWet = false;
		m_bEnteringWater = false;
		m_fHeaveAddedMass = 0;
		m_fWaterVelocityAge = WATER_VELOCITY_SECONDS;

		// Air lift cancels enclosed-air weight; only the shell weighs.
		moved[1] = moved[1] - m_fShellMass * g / m_fBodyMass * timeSlice;
		float airDrag = 0.5 * AIR_DENSITY * m_fAirDragCoefficient * Math.PI * r * r * moved.Length() * timeSlice;
		moved = moved * (1 / (1 + airDrag / m_fBodyMass));

		moved = ApplyRollingResistance(owner, centre, velocity, moved, g, timeSlice);
		if (m_bGrounded)
			moved = ApplyCharacterPushes(centre, moved, timeSlice);
		else
			m_aTouchers.Clear();

		// An impulse wakes the body, so a ball at rest gets none and can sleep.
		if (!m_bGrounded || hit || !m_aTouchers.IsEmpty() || velocity.LengthSq() > 0.000001)
			body.ApplyImpulse((moved - velocity - gravity * timeSlice) * m_fBodyMass);

		m_vPreStepVelocity = body.GetVelocity();
		m_vPreStepGravity = gravity * timeSlice;
		m_bBounceArmed = true;
	}

	// Native restitution is the materials' product. Raise static-ground rebounds
	// to the authored ball value; leave other contacts native.
	override void EOnPostSimulate(IEntity owner, float timeSlice)
	{
		if (!m_bBounceArmed || !IsAuthority())
			return;
		m_bBounceArmed = false;
		Physics body = owner.GetPhysics();
		if (!body)
			return;
		vector after = body.GetVelocity();
		// The contact solver sees the velocity after the step's gravity.
		vector before = m_vPreStepVelocity + m_vPreStepGravity;
		vector contact = after - before;
		float change = contact.Length();
		if (change < BOUNCE_MINIMUM_SPEED)
			return;
		// Friction tilts the velocity change; trace the actual surface normal.
		vector centre = owner.CoordToParent(body.GetCenterOfMass());
		float reach = m_fRadius + GROUND_REACH;
		if (TraceSurface(owner, centre, contact * (-1 / change), reach) >= 1 && TraceSurface(owner, centre, Vector(0, -1, 0), reach) >= 1)
			return;
		if (IsMovingBody(m_Trace.TraceEnt))
			return;
		vector normal = m_Trace.TraceNorm;
		float incoming = -vector.Dot(before, normal);
		if (incoming < BOUNCE_MINIMUM_SPEED)
			return;
		float outgoing = vector.Dot(after, normal);
		float target = incoming * SurfaceValue(SurfaceRestitution(), m_fSoftGroundBounce, m_fGrassBounce, m_fHardGroundBounce);
		if (target > outgoing)
			body.SetVelocity(after + normal * (target - outgoing));
	}

	// PropFireView excludes foliage; add it on every machine so the ball catches.
	protected static void CatchOnFoliage(Physics body)
	{
		body.SetInteractionLayer(body.GetInteractionLayer() | EPhysicsLayerDefs.Foliage);
		for (int index = body.GetNumGeoms() - 1; index >= 0; index--)
		{
			body.SetGeomInteractionLayer(index, body.GetGeomInteractionLayer(index) | EPhysicsLayerDefs.Foliage);
		}
	}

	// Local input chooses the nearest ball within reach and the view cone.
	static NS_BeachBallComponent FindHitTarget(SCR_ChimeraCharacter character, vector look)
	{
		if (!CanHit(character))
			return null;
		vector facing = HitFacing(character, look);
		vector origin = character.GetOrigin();
		NS_BeachBallComponent nearest = null;
		float nearestGap = 0;
		foreach (NS_BeachBallComponent ball : s_aBalls)
		{
			if (!ball)
				continue;
			float gap = ball.HitGap(character);
			if (gap > ball.m_fHitReach || (nearest && gap >= nearestGap))
				continue;
			vector toBall = ball.GetOwner().CoordToParent(ball.m_vBoundsCentre) - origin;
			toBall[1] = 0;
			float across = toBall.Length();
			if (across > HIT_OVERHEAD_RADIUS && vector.Dot(toBall, facing) < HIT_FRONT_COSINE * across)
				continue;
			nearest = ball;
			nearestGap = gap;
		}
		return nearest;
	}

	// Slack covers the hitter's view running ahead of the server.
	void Hit(SCR_ChimeraCharacter character, vector look, float slack)
	{
		if (Replication.IsClient() || !m_bReady || !CanHit(character))
			return;
		float length = look.Length();
		if (length < 0.5 || length > 1.5 || HitGap(character) > m_fHitReach + slack)
			return;
		m_vHitDirection = KickDirection(character, look * (1 / length));
		m_bHitPending = true;
		GetOwner().GetPhysics().SetActive(ActiveState.ACTIVE);
	}

	// Native water drag at a wet buoyancy point stops a hit within centimetres,
	// so a hit first lifts the ball until every point clears the water.
	protected vector LiftForHit(IEntity owner, vector centre)
	{
		float lift = HIT_LIFT_CLEARANCE;
		vector surface;
		EWaterSurfaceType surfaceType;
		if (NS_CurrentComponent.QueryWaterSurface(owner.GetWorld(), centre, surface, surfaceType))
			lift = Math.Max(lift, surface[1] + m_fBuoyancyReach + HIT_LIFT_CLEARANCE - centre[1]);
		owner.SetOrigin(owner.GetOrigin() + Vector(0, lift, 0));
		m_bGroundKnown = false;
		m_bGrounded = false;
		return centre + Vector(0, lift, 0);
	}

	// View pitch maps to a level, lifted or straight-up hit.
	protected vector KickDirection(SCR_ChimeraCharacter character, vector view)
	{
		float pitch = Math.Asin(Math.Clamp(view[1], -1, 1)) * Math.RAD2DEG;
		if (pitch >= m_fHitStraightUpPitch)
			return vector.Up;
		vector facing = HitFacing(character, view);
		float lift = (pitch - m_fHitLevelPitch) * Math.DEG2RAD;
		if (lift <= 0)
			return facing;
		vector kick = facing * Math.Cos(lift) + vector.Up * (m_fHitRiseGain * Math.Sin(lift));
		return kick.Normalized();
	}

	// Fall back to character heading when the view is nearly vertical.
	protected static vector HitFacing(SCR_ChimeraCharacter character, vector look)
	{
		vector facing = look;
		facing[1] = 0;
		if (facing.LengthSq() < 0.01)
		{
			facing = character.GetTransformAxis(2);
			facing[1] = 0;
		}
		facing.Normalize();
		return facing;
	}

	// Empty hands follows the base game's unarmed-focus checks, including gadgets.
	protected static bool CanHit(SCR_ChimeraCharacter character)
	{
		if (!character || character.IsInVehicle())
			return false;
		CharacterControllerComponent controller = character.GetCharacterController();
		if (!controller || controller.GetCurrentItemInHands() || controller.IsGadgetInHands())
			return false;
		return !controller.IsDead() && !controller.IsUnconscious() && !controller.IsSwimming() && controller.GetStance() != ECharacterStance.PRONE;
	}

	// Gap between the character's collider and the ball's surface.
	protected float HitGap(SCR_ChimeraCharacter character)
	{
		vector normal;
		return StanceGap(character, character.GetOrigin(), vector.Zero, GetOwner().CoordToParent(m_vBoundsCentre), normal) - m_fRadius;
	}

	protected bool IsAuthority()
	{
		if (!m_Rpl)
			return !Replication.IsClient();
		return !m_Rpl.IsProxy();
	}

	protected static bool IsUnitRange(float value)
	{
		return value >= 0 && value <= 1;
	}

	// Disable native lift; its six buoyancy points must enclose the spinning ball
	// to keep native drag and current wet while this component floats it.
	static string ReadBuoyancy(BaseContainer source, out vector scale, out vector offset)
	{
		float lift;
		bool useBox;
		if (!source || !source.Get("Buoyancy", lift) || !source.Get("UseBoundingBox", useBox) || !source.Get("BoundingBoxScale", scale) || !source.Get("BoundingBoxOffset", offset))
			return "its BuoyancyComponent settings cannot be read";
		if (lift != -1) return "its BuoyancyComponent lift must be -1, since the beach ball floats itself";
		if (!useBox) return "its BuoyancyComponent must use its bounding box";
		return string.Empty;
	}

	protected string BuoyancyProblem(IEntity owner, vector mins, vector maxs)
	{
		if (!owner.FindComponent(NS_FloatingSphereComponent))
			return "it has no NS_FloatingSphereComponent for replicated physics";
		BuoyancyComponent buoyancy = BuoyancyComponent.Cast(owner.FindComponent(BuoyancyComponent));
		if (!buoyancy)
			return "it has no BuoyancyComponent for water drag and current";
		BaseContainer source = buoyancy.GetComponentSource(owner);
		vector scale, offset;
		string problem = ReadBuoyancy(source, scale, offset);
		if (!problem.IsEmpty()) return problem;
		// The lowest of the six axis points in the worst orientation is
		// 1 / sqrt(sum of 1 / reach^2) below the centre.
		float inverse = 0;
		for (int axis = 0; axis < 3; axis++)
		{
			float low = -(scale[axis] * mins[axis] + offset[axis]);
			float high = scale[axis] * maxs[axis] + offset[axis];
			m_fBuoyancyReach = Math.Max(m_fBuoyancyReach, Math.Max(low, high));
			float reach = Math.Min(low, high);
			if (reach <= 0)
			{
				inverse = 0;
				break;
			}
			inverse += 1 / (reach * reach);
		}
		if (inverse <= 0 || 1 / Math.Sqrt(inverse) < m_fRadius)
			return "its BuoyancyComponent points do not enclose the ball, so it can read dry while afloat";
		return string.Empty;
	}

	protected float SubmergedDepth(IEntity owner, vector centre, out float surfaceY)
	{
		surfaceY = centre[1];
		vector surface;
		EWaterSurfaceType surfaceType;
		if (!NS_CurrentComponent.QueryWaterSurface(owner.GetWorld(), centre, surface, surfaceType))
			return 0;
		surfaceY = surface[1];
		return Math.Clamp(m_fRadius + surfaceY - centre[1], 0, 2 * m_fRadius);
	}

	// Spherical-cap buoyancy includes added water mass and radiation damping.
	protected float FloatVelocity(float h, float surfaceY, float vertical, float g, float timeSlice)
	{
		float r = m_fRadius;
		float submergedVolume = Math.PI * h * h * (3 * r - h) / 3;
		float waterline2 = Math.Max(0, 2 * r * h - h * h);
		float waterline = Math.Sqrt(waterline2);
		float heaveAdded = Math.Max(HEAVE_ADDED_MASS_FACTOR * WATER_DENSITY * waterline2 * waterline, 0.5 * WATER_DENSITY * submergedVolume);
		float heaveMass = m_fBodyMass + heaveAdded;

		// Heave uses motion relative to the surface so the ball rides waves.
		float surfaceRise = 0;
		if (m_bWasWet)
		{
			surfaceRise = (surfaceY - m_fLastSurfaceY) / timeSlice;
			if (Math.AbsFloat(surfaceRise) > SURFACE_SPEED_LIMIT)
				surfaceRise = 0;
		}
		else
		{
			m_bEnteringWater = true;
		}
		float heave = vertical - surfaceRise;
		if (heave >= 0)
			m_bEnteringWater = false;
		// Entry transfers momentum to displaced water (slamming); later bobs
		// use radiation damping.
		if (m_bEnteringWater && heaveAdded > m_fHeaveAddedMass)
			vertical = surfaceRise + heave * (m_fBodyMass + m_fHeaveAddedMass) / heaveMass;
		m_fHeaveAddedMass = heaveAdded;
		m_bWasWet = true;
		m_fLastSurfaceY = surfaceY;

		vertical = vertical + (-m_fShellMass * g + (WATER_DENSITY - AIR_DENSITY) * g * submergedVolume) / heaveMass * timeSlice;
		float radiation = 2 * m_fHeaveDampingRatio * Math.Sqrt(WATER_DENSITY * g * Math.PI * waterline2 * heaveMass) / heaveMass;
		return surfaceRise + (vertical - surfaceRise) / (1 + radiation * timeSlice);
	}

	// Water grips the cap and still air grips the top. Cancel net linear impulse
	// so this turns the ball without competing with native drag or current.
	protected void ApplyWaterTurn(Physics body, vector centre, float h, float timeSlice)
	{
		float capArm = m_fRadius - 0.5 * h;
		vector cap = centre - Vector(0, capArm, 0);
		vector top = centre + Vector(0, m_fRadius, 0);
		vector water = LocalWaterVelocity(centre, timeSlice);
		float capGrip = WATER_DENSITY * m_fWaterSkinFriction * 2 * Math.PI * m_fRadius * h;
		float topGrip = AIR_DENSITY * m_fAirSkinFriction * 2 * Math.PI * m_fRadius * m_fRadius;
		vector capImpulse = TurnFriction(body, cap, capArm, water, capGrip, timeSlice);
		vector topImpulse = TurnFriction(body, top, m_fRadius, vector.Zero, topGrip, timeSlice);
		body.ApplyImpulseAt(cap, capImpulse);
		body.ApplyImpulseAt(top, topImpulse);
		body.ApplyImpulse(-(capImpulse + topImpulse));
	}

	// Implicit slip friction cannot overshoot; only rotation moves the point.
	protected vector TurnFriction(Physics body, vector point, float arm, vector fluid, float grip, float timeSlice)
	{
		vector slip = body.GetVelocityAt(point) - fluid;
		slip[1] = 0;
		float speed = slip.Length();
		if (speed < 0.001)
			return vector.Zero;
		float drag = 0.5 * grip * speed * timeSlice;
		// This form also handles a fully submerged cap acting at the centre.
		return slip * (-drag / (1 + drag * arm * arm / m_fInertia));
	}

	// The local current changes slowly, so sample it once a second.
	protected vector LocalWaterVelocity(vector centre, float timeSlice)
	{
		m_fWaterVelocityAge += timeSlice;
		if (m_fWaterVelocityAge >= WATER_VELOCITY_SECONDS)
		{
			m_fWaterVelocityAge = 0;
			m_vWaterVelocity = NS_CurrentComponent.SampleWaterVelocity(centre);
			m_vWaterVelocity[1] = 0;
		}
		return m_vWaterVelocity;
	}

	// Contact friction passes centre-applied rolling resistance on to the spin.
	protected vector ApplyRollingResistance(IEntity owner, vector centre, vector velocity, vector moved, float g, float timeSlice)
	{
		// A ball at rest keeps its last ground state; any motion re-traces.
		int phase = m_iStep % GROUND_TRACE_STEPS;
		if (phase == 0 && (!m_bGroundKnown || velocity.LengthSq() > 0.0004))
			UpdateGround(owner, centre);
		if (!m_bGrounded)
			return moved;
		vector along = moved - m_vGroundNormal * vector.Dot(moved, m_vGroundNormal);
		float speed = along.Length();
		if (speed < 0.001)
			return moved;
		float slowing = m_fGroundRolling * m_fShellMass * g * m_vGroundNormal[1] / m_fBodyMass * timeSlice;
		return moved - along * Math.Min(1, slowing / speed);
	}

	protected void UpdateGround(IEntity owner, vector centre)
	{
		float reach = m_fRadius + GROUND_REACH;
		float fraction = TraceSurface(owner, centre, Vector(0, -1, 0), reach);
		m_bGroundKnown = true;
		m_bGrounded = false;
		if (fraction >= 1 || IsMovingBody(m_Trace.TraceEnt))
			return;
		vector normal = m_Trace.TraceNorm;
		if (normal[1] < 0.5)
			return;
		m_bGrounded = fraction * reach <= m_fRadius / normal[1] + GROUND_TOLERANCE;
		m_vGroundNormal = normal;
		m_fGroundRolling = SurfaceValue(SurfaceRestitution(), m_fSoftGroundRolling, m_fGrassRolling, m_fHardGroundRolling);
	}

	// Ground handling excludes dynamic boat and dock decks.
	protected static bool IsMovingBody(IEntity entity)
	{
		if (!entity)
			return false;
		Physics physics = entity.GetPhysics();
		return physics && physics.IsDynamic();
	}

	// Terrain and static scenery; characters and props are not ground.
	protected float TraceSurface(IEntity owner, vector centre, vector direction, float reach)
	{
		m_Trace.Start = centre;
		m_Trace.End = centre + direction * reach;
		m_Trace.Flags = TraceFlags.WORLD | TraceFlags.ENTS;
		m_Trace.LayerMask = EPhysicsLayerPresets.VehicleCast;
		m_Trace.Exclude = owner;
		m_Trace.TraceEnt = null;
		m_Trace.SurfaceProps = null;
		return owner.GetWorld().TraceMove(m_Trace, null);
	}

	// Restitution of the traced surface's physics material, cached per
	// material. -1 when the surface names none.
	protected float SurfaceRestitution()
	{
		SurfaceProperties surface = m_Trace.SurfaceProps;
		if (!surface)
			return -1;
		ResourceName physics;
		if (!surface.Get("Physics material", physics) || physics.IsEmpty())
			return -1;
		string key = physics;
		float restitution;
		if (s_mSurfaceRestitution.Find(key, restitution))
			return restitution;
		restitution = -1;
		Resource resource = BaseContainerTools.LoadContainer(physics);
		if (resource && resource.IsValid())
		{
			BaseContainer container = resource.GetResource().ToBaseContainer();
			restitution = 0;
			if (container)
				container.Get("Restitution", restitution);
		}
		s_mSurfaceRestitution.Insert(key, restitution);
		return restitution;
	}

	// Blend by native restitution; unknown surfaces count as grass.
	protected static float SurfaceValue(float restitution, float soft, float grass, float hard)
	{
		if (restitution < 0)
			return grass;
		if (restitution <= SOFT_SURFACE_RESTITUTION)
			return soft;
		if (restitution <= GRASS_SURFACE_RESTITUTION)
			return Math.Lerp(soft, grass, (restitution - SOFT_SURFACE_RESTITUTION) / (GRASS_SURFACE_RESTITUTION - SOFT_SURFACE_RESTITUTION));
		if (restitution <= HARD_SURFACE_RESTITUTION)
			return Math.Lerp(grass, hard, (restitution - GRASS_SURFACE_RESTITUTION) / (HARD_SURFACE_RESTITUTION - GRASS_SURFACE_RESTITUTION));
		return hard;
	}

	// Native characters stop at the ball without pushing it. Treat contact as
	// an infinitely heavy body: normal speed becomes (1 + bounce) x closing speed.
	protected vector ApplyCharacterPushes(vector centre, vector moved, float timeSlice)
	{
		int phase = m_iStep % CHARACTER_SCAN_STEPS;
		if (phase == 0)
			ScanCharacters(centre);
		if (m_aTouchers.IsEmpty())
			return moved;

		float stillBlend = 1 - Math.Pow(Math.E, -timeSlice / CHARACTER_VELOCITY_SECONDS);
		foreach (NS_BeachBallToucher toucher : m_aTouchers)
		{
			SCR_ChimeraCharacter character = SCR_ChimeraCharacter.Cast(toucher.Character);
			if (!character)
				continue;
			vector position = character.GetOrigin();
			CharacterControllerComponent controller = character.GetCharacterController();
			if (!controller || controller.IsDead() || character.IsInVehicle() || controller.IsSwimming())
			{
				toucher.LastPosition = position;
				toucher.SinceMove = 0;
				toucher.Velocity = vector.Zero;
				continue;
			}
			UpdateToucherVelocity(toucher, position, timeSlice, stillBlend);

			if (controller.GetStance() == ECharacterStance.PRONE || controller.IsFalling())
				continue;
			vector normal;
			float gap = StanceGap(character, position, toucher.Velocity, centre, normal);
			if (gap > m_fRadius + CHARACTER_CONTACT_MARGIN)
				continue;
			float closing = vector.Dot(toucher.Velocity - moved, normal);
			if (closing > CHARACTER_CLOSING_MINIMUM)
				moved = moved + normal * ((1 + m_fCharacterBounce) * closing);
		}
		return moved;
	}

	protected void UpdateToucherVelocity(NS_BeachBallToucher toucher, vector position, float timeSlice, float stillBlend)
	{
		toucher.SinceMove += timeSlice;
		vector step = position - toucher.LastPosition;
		if (step.LengthSq() > 0.000001)
		{
			float elapsed = toucher.SinceMove;
			vector sample = step * (1 / elapsed);
			toucher.LastPosition = position;
			toucher.SinceMove = 0;
			if (sample.LengthSq() > CHARACTER_TELEPORT_SPEED * CHARACTER_TELEPORT_SPEED)
			{
				toucher.Velocity = vector.Zero;
				return;
			}
			float blend = 1 - Math.Pow(Math.E, -elapsed / CHARACTER_VELOCITY_SECONDS);
			toucher.Velocity = toucher.Velocity + (sample - toucher.Velocity) * blend;
		}
		else if (toucher.SinceMove > CHARACTER_STILL_SECONDS)
		{
			toucher.Velocity = toucher.Velocity * (1 - stillBlend);
		}
		float speed = toucher.Velocity.Length();
		if (speed > CHARACTER_TOP_SPEED)
			toucher.Velocity = toucher.Velocity * (CHARACTER_TOP_SPEED / speed);
	}

	// Standing and crouched colliders from Character_Base.et: a 0.75 m
	// capsule 1.8 m or 1.4 m tall, set forward by Offset and led toward
	// the movement direction by DynamicOffset.
	protected static float StanceGap(SCR_ChimeraCharacter character, vector position, vector velocity, vector centre, out vector normal)
	{
		if (character.GetCharacterController().GetStance() == ECharacterStance.CROUCH)
			return CapsuleDistance(character, position, velocity, 1.4, 0.175, 0.175, 0.25, centre, normal);
		return CapsuleDistance(character, position, velocity, 1.8, 0.05, 0.05, 0, centre, normal);
	}

	// Distance from the ball centre to the surface of a character capsule and
	// the outward normal. Offset is right and forward in the character's yaw
	// frame; the lead sweeps the capsule toward the movement direction.
	protected static float CapsuleDistance(SCR_ChimeraCharacter character, vector position, vector velocity, float height, float offsetRight, float offsetForward, float lead, vector centre, out vector normal)
	{
		float radius = 0.375;
		vector right = character.GetTransformAxis(0);
		right[1] = 0;
		right.Normalize();
		vector forward = character.GetTransformAxis(2);
		forward[1] = 0;
		forward.Normalize();
		vector base = position + right * offsetRight + forward * offsetForward;
		vector heading = velocity;
		heading[1] = 0;
		if (heading.LengthSq() < 0.04)
			lead = 0;
		else
			heading.Normalize();
		vector local = centre - base;
		float swept = Math.Clamp(vector.Dot(local, heading), 0, lead);
		float rise = Math.Clamp(local[1], radius, height - radius);
		vector offset = local - heading * swept - Vector(0, rise, 0);
		float distance = offset.Length();
		if (distance < 0.001)
		{
			normal = forward;
			return -radius;
		}
		normal = offset * (1 / distance);
		return distance - radius;
	}

	// The native registry includes AI and players on every machine.
	protected void ScanCharacters(vector centre)
	{
		foreach (NS_BeachBallToucher known : m_aTouchers)
		{
			known.Seen = false;
		}
		float radiusSq = CHARACTER_SCAN_RADIUS * CHARACTER_SCAN_RADIUS;
		array<SCR_ChimeraCharacter> characters = SCR_CharacterRegistrationComponent.GetChimeraCharacters();
		if (characters)
		{
			foreach (SCR_ChimeraCharacter character : characters)
			{
				if (!character || vector.DistanceSq(character.GetOrigin(), centre) > radiusSq)
					continue;
				NS_BeachBallToucher match = null;
				foreach (NS_BeachBallToucher existing : m_aTouchers)
				{
					if (existing.Character == character)
					{
						match = existing;
						break;
					}
				}
				if (!match)
				{
					match = new NS_BeachBallToucher();
					match.Character = character;
					match.LastPosition = character.GetOrigin();
					m_aTouchers.Insert(match);
				}
				match.Seen = true;
			}
		}
		for (int index = m_aTouchers.Count() - 1; index >= 0; index--)
		{
			if (!m_aTouchers[index].Seen || !m_aTouchers[index].Character)
				m_aTouchers.Remove(index);
		}
	}
}
