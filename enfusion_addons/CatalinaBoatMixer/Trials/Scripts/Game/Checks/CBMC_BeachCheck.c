//! Catalina Boat Mixer - Beach Check
//! ===========================
//!
//! Drives the boat onto a shore at speed and proves its keel colliders carry it up the beach: it
//! grounds, loses speed over many physics steps instead of stopping in one, and comes to rest on
//! the shore instead of ploughing on through the land. With -cbmcCaptain a captain sits at the helm
//! for the whole run and must come through it alive and seated.
//!
//! The run is described by -cbmcBeachStart (x,z), -cbmcBeachHeading, -cbmcBeachRunIn, the length
//! of shore it may take, -cbmcBeachSpeedKnots, -cbmcBeachMaxSpeedDrop, the most speed a tenth of
//! a second may take, and the optional -cbmcBeachHandling, the helm's handling setting for the run.

//! One run of a boat onto a shore. The boat is placed at the start of the run-in at its floating
//! depth, moving at the beach speed at full throttle, and is sampled every SAMPLE_INTERVAL until it
//! has lain still for STILL_SECONDS or the run-in time is up. Every contact from anything but the
//! boat's own parts is recorded with the collider shape that took it, naming the keel colliders
//! that carried the boat up the shore. The terrain reports contacts with no impulse a second or
//! more before the keel touches, so the first contact is the first sample whose contacts push.
class CBMC_Beaching
{
	static const float SAMPLE_INTERVAL = 0.1;
	static const float STILL_SPEED = 0.3;
	static const float STILL_SECONDS = 5;
	static const float PROFILE_STEP = 20;
	//! Seconds a run may last beyond the time its run-in takes at the beach speed.
	static const float EXTRA_SECONDS = 60;
	static const float METRES_PER_SECOND_PER_KNOT = 0.514444;

	//! While true the script helm keeps driving under a seated captain.
	static bool s_bDriveUnderCaptain;
	protected static CBMC_Beaching s_Active;

	protected vector m_vStart;
	protected float m_fHeading;
	float m_fRunIn;
	protected float m_fSpeed;
	float m_fMaxDrop;
	protected float m_fHandling = -1;

	protected BaseWorld m_World;
	protected IEntity m_Boat;
	protected VehicleWheeledSimulation m_Simulation;
	protected vector m_vDirection;
	protected vector m_vOrigin;
	protected vector m_vBowLocal;
	protected float m_fNextSample;
	protected float m_fLastSurge;
	protected float m_fStill;
	protected bool m_bFinished;

	protected float m_fFirstContactTime = -1;
	float m_fFirstContactAlong;
	protected float m_fFirstContactSpeed;
	protected float m_fStopTime = -1;
	protected float m_fStopAlong;
	float m_fWorstDrop;
	protected float m_fWorstDropTime;
	bool m_bStopped;
	float m_fFinalAlong;
	protected float m_fFinalPitch;
	protected float m_fFinalHeight;

	// Contacts since the last sample.
	protected int m_iContacts;
	protected vector m_vImpulse;
	protected float m_fMaxImpulse;
	protected vector m_vMaxNormal;
	protected vector m_vMaxLocal;
	protected float m_fMinLocalY;
	protected float m_fMinLocalZ;
	protected float m_fMaxLocalZ;
	protected string m_sShapes;
	protected string m_sOthers;
	protected int m_iOthersLogged;
	protected int m_iOwnPartContacts;

	// Contacts over the run, by the boat's collider shape index.
	protected ref map<int, float> m_mShapeImpulse = new map<int, float>();
	protected ref map<int, int> m_mShapeContacts = new map<int, int>();
	protected float m_fImpulseTotal;

	//------------------------------------------------------------------------------------------------
	bool HasGrounded() { return m_fFirstContactTime >= 0; }

	//------------------------------------------------------------------------------------------------
	//! Reads the run from the command line. \return false after failing the check
	bool ReadArguments(CBMC_Check check)
	{
		string startText;
		string headingText;
		string runInText;
		string speedText;
		string maxDropText;
		if (!check.RequireArgument("cbmcBeachStart", startText) || !check.RequireArgument("cbmcBeachHeading", headingText) || !check.RequireArgument("cbmcBeachRunIn", runInText) || !check.RequireArgument("cbmcBeachSpeedKnots", speedText) || !check.RequireArgument("cbmcBeachMaxSpeedDrop", maxDropText))
			return false;

		vector start = CBMC_Check.ParseVector(startText);
		m_vStart = Vector(start[0], 0, start[1]);
		m_fHeading = headingText.ToFloat();
		m_fRunIn = runInText.ToFloat();
		m_fSpeed = speedText.ToFloat() * METRES_PER_SECOND_PER_KNOT;
		m_fMaxDrop = maxDropText.ToFloat();
		string handling;
		if (System.GetCLIParam("cbmcBeachHandling", handling))
			m_fHandling = handling.ToFloat();

		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! Logs the seabed along the run-in, places the boat at its start and gives it full throttle.
	//! \param floatDepth depth of the centre of mass below the water the boat is placed at
	void Start(BaseWorld world, IEntity boat, CBM_HelmComponent helm, float floatDepth)
	{
		m_World = world;
		m_Boat = boat;
		m_Simulation = VehicleWheeledSimulation.Cast(boat.FindComponent(VehicleWheeledSimulation));
		vector rotation[3];
		Math3D.AnglesToMatrix(Vector(m_fHeading, 0, 0), rotation);
		m_vDirection = rotation[2];

		string profile;
		for (float along = 0; along <= m_fRunIn; along += PROFILE_STEP)
		{
			vector point = m_vStart + m_vDirection * along;
			profile += string.Format("%1:%2 ", along, world.GetSurfaceY(point[0], point[2]).ToString(-1, 1));
		}

		CBMC_Check.Log(string.Format("event=profile start=%1 heading=%2 seabed=<%3>", m_vStart, m_fHeading, profile.Trim()));

		Physics physics = boat.GetPhysics();
		vector com = physics.GetCenterOfMass();
		float water;
		if (!CBM_TrialProbeComponent.SampleWaterHeight(world, m_vStart[0], 0, m_vStart[2], water))
			water = world.GetOceanBaseHeight();

		vector center = Vector(m_vStart[0], water - floatDepth, m_vStart[2]);
		vector target[4];
		target[0] = rotation[0];
		target[1] = rotation[1];
		target[2] = rotation[2];
		target[3] = center - (rotation[0] * com[0] + rotation[1] * com[1] + rotation[2] * com[2]);
		physics.SetVelocity(vector.Zero);
		physics.SetAngularVelocity(vector.Zero);
		boat.SetTransform(target);
		physics.SetVelocity(m_vDirection * m_fSpeed);
		physics.SetActive(ActiveState.ACTIVE);
		m_vOrigin = target[3];

		if (m_fHandling > 0)
			helm.SetHandling(m_fHandling);

		bool started = helm.StartEngine();
		helm.SetThrottle(1);

		vector mins;
		vector maxs;
		boat.GetBounds(mins, maxs);
		m_vBowLocal = Vector(0, mins[1], maxs[2]);

		ResetSampleContacts();
		s_Active = this;
		m_fLastSurge = m_fSpeed;
		CBMC_Check.Log(string.Format("event=placed started=%1 speed=%2 handling=%3 float_depth=%4 mass=%5 run_in=%6 max_drop=%7", started, m_fSpeed, helm.GetHandling(), floatDepth, physics.GetMass(), m_fRunIn, m_fMaxDrop));
	}

	//------------------------------------------------------------------------------------------------
	//! Samples the run. \return true once the run has ended
	bool Update(float t)
	{
		if (m_bFinished)
			return true;

		if (t < m_fNextSample)
			return false;

		m_fNextSample = t + SAMPLE_INTERVAL;
		vector transform[4];
		m_Boat.GetTransform(transform);
		Physics physics = m_Boat.GetPhysics();
		vector velocity = physics.GetVelocity();
		float surge = vector.Dot(velocity, transform[2]);
		float loss = m_fLastSurge - surge;
		if (loss > m_fWorstDrop)
		{
			m_fWorstDrop = loss;
			m_fWorstDropTime = t;
		}

		m_fLastSurge = surge;
		float along = vector.Dot(transform[3] - m_vOrigin, m_vDirection);
		vector angles = m_Boat.GetAngles();
		CBMC_Check.Log(string.Format("event=s t=%1 along=%2 y=%3 surge=%4 loss=%5 pitch=%6 roll=%7 vy=%8 contacts=%9", t.ToString(-1, 1), along.ToString(-1, 1), transform[3][1].ToString(-1, 2), surge.ToString(-1, 3), loss.ToString(-1, 3), angles[0].ToString(-1, 2), angles[2].ToString(-1, 2), velocity[1].ToString(-1, 3), m_iContacts.ToString() + " sim_throttle=" + m_Simulation.GetThrottle().ToString(-1, 2)));
		if (m_iContacts > 0)
		{
			if (m_fFirstContactTime < 0 && m_fMaxImpulse > 0)
			{
				m_fFirstContactTime = t;
				m_fFirstContactAlong = along;
				m_fFirstContactSpeed = surge;
			}

			// Contact impulses over mass: the velocity change the contacts made this sample.
			float mass = physics.GetMass();
			vector bow = m_Boat.CoordToParent(m_vBowLocal);
			string extent = string.Format("z=%1..%2 ymin=%3 shapes=%4 bow_ground=%5", m_fMinLocalZ.ToString(-1, 1), m_fMaxLocalZ.ToString(-1, 1), m_fMinLocalY.ToString(-1, 2), m_sShapes, m_World.GetSurfaceY(bow[0], bow[2]).ToString(-1, 2));
			CBMC_Check.Log(string.Format("event=c t=%1 dv_ahead=%2 dv_up=%3 max_dv=%4 max_normal_local=%5 max_at=%6 %7", t.ToString(-1, 1), (vector.Dot(m_vImpulse, transform[2]) / mass).ToString(-1, 4), (m_vImpulse[1] / mass).ToString(-1, 4), (m_fMaxImpulse / mass).ToString(-1, 4), m_vMaxNormal, m_vMaxLocal, extent));
		}

		if (!m_sOthers.IsEmpty() && m_iOthersLogged < 6)
		{
			m_iOthersLogged++;
			CBMC_Check.Log(string.Format("event=others t=%1 own_part_contacts=%2 %3", t.ToString(-1, 1), m_iOwnPartContacts, m_sOthers));
		}

		ResetSampleContacts();
		if (HasGrounded() && Math.AbsFloat(surge) < STILL_SPEED)
		{
			if (m_fStopTime < 0)
			{
				m_fStopTime = t;
				m_fStopAlong = along;
			}

			m_fStill += SAMPLE_INTERVAL;
		}
		else
		{
			m_fStill = 0;
			m_fStopTime = -1;
		}

		m_fFinalAlong = along;
		m_fFinalPitch = angles[0];
		m_fFinalHeight = transform[3][1];
		if (m_fStill >= STILL_SECONDS)
			m_bStopped = true;

		if (m_bStopped || t > m_fRunIn / m_fSpeed + EXTRA_SECONDS)
		{
			m_bFinished = true;
			s_Active = null;
		}

		return m_bFinished;
	}

	//------------------------------------------------------------------------------------------------
	//! Logs the slide from first contact to rest, the worst speed loss in one sample, the final
	//! trim, and the share of the contact impulse each collider shape of the boat took.
	void LogSummary()
	{
		float slide = -1;
		float slideSeconds = -1;
		if (m_bStopped && HasGrounded())
		{
			slide = m_fStopAlong - m_fFirstContactAlong;
			slideSeconds = m_fStopTime - m_fFirstContactTime;
		}

		CBMC_Check.Log(string.Format("event=beach first_contact_t=%1 first_contact_along=%2 contact_speed=%3 slide_m=%4 slide_s=%5 worst_drop=%6 worst_drop_t=%7 final_pitch=%8 final_along=%9", m_fFirstContactTime.ToString(-1, 1), m_fFirstContactAlong.ToString(-1, 1), m_fFirstContactSpeed.ToString(-1, 2), slide.ToString(-1, 1), slideSeconds.ToString(-1, 1), m_fWorstDrop.ToString(-1, 2), m_fWorstDropTime.ToString(-1, 1), m_fFinalPitch.ToString(-1, 2), m_fFinalAlong.ToString(-1, 1) + " final_y=" + m_fFinalHeight.ToString(-1, 2)));
		foreach (int shape, float impulse : m_mShapeImpulse)
		{
			float share;
			if (m_fImpulseTotal > 0)
				share = impulse / m_fImpulseTotal;

			CBMC_Check.Log(string.Format("event=contacts shape=%1 impulse_share=%2 contacts=%3", shape, share.ToString(-1, 3), m_mShapeContacts.Get(shape)));
		}
	}

	//------------------------------------------------------------------------------------------------
	static void RecordContact(IEntity owner, IEntity other, Contact contact)
	{
		if (s_Active && s_Active.m_Boat == owner)
			s_Active.AddContact(other, contact);
	}

	//------------------------------------------------------------------------------------------------
	protected void AddContact(IEntity other, Contact contact)
	{
		if (other && other.GetRootParent() == m_Boat)
		{
			m_iOwnPartContacts++;
			return;
		}

		vector normal = contact.Normal;
		int shape = contact.ShapeIndex1;
		if (contact.Physics2 == m_Boat.GetPhysics())
		{
			normal = -normal;
			shape = contact.ShapeIndex2;
		}

		// Orient the normal to push the boat up out of the ground.
		if (normal[1] < 0)
			normal = -normal;

		vector local = m_Boat.CoordToLocal(contact.Position);
		m_iContacts++;
		m_vImpulse = m_vImpulse + normal * contact.Impulse;
		if (contact.Impulse > m_fMaxImpulse)
		{
			m_fMaxImpulse = contact.Impulse;
			m_vMaxNormal = m_Boat.VectorToLocal(normal);
			m_vMaxLocal = local;
		}

		m_fMinLocalZ = Math.Min(m_fMinLocalZ, local[2]);
		m_fMaxLocalZ = Math.Max(m_fMaxLocalZ, local[2]);
		m_fMinLocalY = Math.Min(m_fMinLocalY, local[1]);
		string tag = shape.ToString() + ";";
		if (!m_sShapes.Contains(tag))
			m_sShapes += tag;

		float shapeImpulse;
		m_mShapeImpulse.Find(shape, shapeImpulse);
		m_mShapeImpulse.Set(shape, shapeImpulse + contact.Impulse);
		int shapeContacts;
		m_mShapeContacts.Find(shape, shapeContacts);
		m_mShapeContacts.Set(shape, shapeContacts + 1);
		m_fImpulseTotal += contact.Impulse;

		string otherName = "null";
		if (other)
		{
			otherName = other.ClassName();
			if (other.GetPrefabData())
				otherName += "@" + other.GetPrefabData().GetPrefabName();
		}

		if (!m_sOthers.Contains(otherName) && m_sOthers.Length() < 600)
			m_sOthers += otherName + " shape" + shape.ToString() + "; ";
	}

	//------------------------------------------------------------------------------------------------
	protected void ResetSampleContacts()
	{
		m_iContacts = 0;
		m_vImpulse = vector.Zero;
		m_fMaxImpulse = 0;
		m_vMaxNormal = vector.Zero;
		m_vMaxLocal = vector.Zero;
		m_fMinLocalY = float.MAX;
		m_fMinLocalZ = float.MAX;
		m_fMaxLocalZ = -float.MAX;
		m_sShapes = string.Empty;
		m_sOthers = string.Empty;
		m_iOwnPartContacts = 0;
	}
}

//! One beaching with the cases grounds, rides_up and stops, and captain with -cbmcCaptain.
class CBMC_BeachCheck : CBMC_Check
{
	static const float CAPTAIN_LOG_INTERVAL = 1;

	protected ref CBMC_Beaching m_Beaching = new CBMC_Beaching();
	protected bool m_bCaptain;
	protected IEntity m_Captain;
	protected float m_fNextCaptainLog;

	//------------------------------------------------------------------------------------------------
	override protected bool ReadCheckArguments()
	{
		if (!m_Beaching.ReadArguments(this))
			return false;

		string captain;
		m_bCaptain = System.GetCLIParam("cbmcCaptain", captain) && captain != "0";
		return true;
	}

	//------------------------------------------------------------------------------------------------
	override protected void Begin()
	{
		if (m_bCaptain && m_iHelmDoor < 0)
		{
			Fail("no_helm_door");
			return;
		}

		m_Beaching.Start(m_World, m_Boat, m_Helm, m_fFloatDepth);
		if (!m_bCaptain)
			return;

		m_Captain = SpawnCharacter(m_vHelmDoorEntry);
		if (!m_Captain)
			return;

		CBMC_Beaching.s_bDriveUnderCaptain = true;
		SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(m_Captain.FindComponent(SCR_CompartmentAccessComponent));
		Log(string.Format("event=captain_move_in requested=%1", access && access.MoveInVehicle(m_Boat, ECompartmentType.PILOT)));
	}

	//------------------------------------------------------------------------------------------------
	override protected void Update(float t, float timeSlice)
	{
		if (m_bCaptain && t >= m_fNextCaptainLog)
		{
			m_fNextCaptainLog = t + CAPTAIN_LOG_INTERVAL;
			Log(string.Format("event=captain t=%1 %2", t.ToString(-1, 1), CBMC_CharacterState.Read(m_Captain, m_Boat).Describe()));
		}

		if (!m_Beaching.Update(t))
			return;

		CBMC_Beaching.s_bDriveUnderCaptain = false;
		m_Beaching.LogSummary();
		bool grounded = m_Beaching.HasGrounded() && m_Beaching.m_fFirstContactAlong < m_Beaching.m_fRunIn;
		Case("grounds", grounded, string.Format("first_contact_along=%1 run_in=%2", m_Beaching.m_fFirstContactAlong.ToString(-1, 1), m_Beaching.m_fRunIn));
		Case("rides_up", grounded && m_Beaching.m_fWorstDrop <= m_Beaching.m_fMaxDrop, string.Format("worst_drop=%1 limit=%2", m_Beaching.m_fWorstDrop.ToString(-1, 2), m_Beaching.m_fMaxDrop));
		Case("stops", m_Beaching.m_bStopped && m_Beaching.m_fFinalAlong < m_Beaching.m_fRunIn, string.Format("stopped=%1 final_along=%2 run_in=%3", m_Beaching.m_bStopped, m_Beaching.m_fFinalAlong.ToString(-1, 1), m_Beaching.m_fRunIn));
		if (m_bCaptain)
		{
			CBMC_CharacterState captain = CBMC_CharacterState.Read(m_Captain, m_Boat);
			Case("captain", captain.IsAlive() && captain.m_bSeated, captain.Describe());
		}

		Finish();
	}
}
