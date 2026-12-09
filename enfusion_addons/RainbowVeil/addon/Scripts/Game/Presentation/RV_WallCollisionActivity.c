// Wall collision takes part in physics only within a kilometre of a registered
// character or vehicle, on every machine that builds it: straight and closed
// walls, outer blocking bodies and inner particle containment alike.
// Suspension keeps each native body with its geometry, its place in a moving
// wall's hierarchy and its wreck pair exclusions. NONE takes it out of the
// collision world; cleared layers keep entity traces off the retained geometry.
class RV_WallCollisionSection
{
	IEntity Surface;
	// Horizontal world bounds when registered, before any wall translation.
	float MinimumX;
	float MinimumZ;
	float MaximumX;
	float MaximumZ;
	SimulationState LiveState;
	int LiveBodyLayers;
	int LiveGeometryLayers;
	bool Live = true;
}

// Registrations after seeding bring collision live around the new subject at
// once, so something spawned beside a suspended section never waits for the
// next refresh. Suspension still waits for one.
class RV_WallCollisionSubjects : RV_EditableSubjectRoster
{
	protected RV_WallCollisionActivity m_Activity;

	void RV_WallCollisionSubjects(RV_WallCollisionActivity activity)
	{
		m_Activity = activity;
	}

	override protected void OnRegistered(SCR_EditableEntityComponent entity)
	{
		super.OnRegistered(entity);
		if (!IsBound() || !m_Activity || !entity)
			return;
		IEntity subject = entity.GetOwner();
		if (subject && m_mSubjects.Contains(subject))
			m_Activity.ActivateNear(subject.GetOrigin());
	}
}

class RV_WallCollisionActivity
{
	// A section joins physics when a subject's bounds come within the first
	// distance and leaves once none are within the second, so a subject at
	// the edge does not toggle it.
	static const float ENTER_METRES = 1000;
	static const float LEAVE_METRES = 1100;
	static const int REFRESH_MS = 250;
	// Subjects sharing a cell of this size are tested as one bounds box, so a
	// refresh costs sections times occupied cells rather than times subjects.
	static const float CLUSTER_METRES = 500;

	protected static bool s_bRegistryWarned;
	protected ref array<ref RV_WallCollisionSection> m_aSections = {};
	protected ref RV_WallCollisionSubjects m_Subjects;
	protected IEntity m_Root;
	protected vector m_vRootOrigin;
	protected int m_iLiveCount;
	protected ref map<int, int> m_mClusterByCell = new map<int, int>();
	// Four values per cluster: minimum X, minimum Z, maximum X, maximum Z.
	protected ref array<float> m_aClusterBounds = {};

	void RV_WallCollisionActivity()
	{
		m_Subjects = new RV_WallCollisionSubjects(this);
	}

	int GetSectionCount() { return m_aSections.Count(); }
	int GetLiveCount() { return m_iLiveCount; }

	// Registers every wall host that carries physics, all of them live. The
	// root is a straight wall's collision root; closed walls have none.
	void Register(notnull array<ref RV_BoundaryWallChunkResources> chunks, IEntity root)
	{
		m_Root = root;
		if (root)
			m_vRootOrigin = root.GetOrigin();
		foreach (RV_BoundaryWallChunkResources chunk : chunks)
		{
			if (!chunk || !chunk.Surface || chunk.Surface.IsDeleted())
				continue;
			Physics physics = chunk.Surface.GetPhysics();
			if (!physics || physics.GetNumGeoms() < 1)
				continue;
			RV_WallCollisionSection section = new RV_WallCollisionSection();
			section.Surface = chunk.Surface;
			section.LiveState = physics.GetSimulationState();
			section.LiveBodyLayers = physics.GetInteractionLayer();
			section.LiveGeometryLayers = physics.GetGeomInteractionLayer(0);
			vector minimum, maximum;
			physics.GetGeomWorldBounds(0, minimum, maximum);
			section.MinimumX = minimum[0];
			section.MinimumZ = minimum[2];
			section.MaximumX = maximum[0];
			section.MaximumZ = maximum[2];
			m_aSections.Insert(section);
		}
		m_iLiveCount = m_aSections.Count();
	}

	// Without the registry nothing is suspended: every host stays live.
	void Refresh()
	{
		if (!m_Subjects.Bind())
		{
			if (!s_bRegistryWarned)
				Print("RV_CURTAIN event=collision_gate_unavailable reason=no_editable_entity_core", LogLevel.WARNING);
			s_bRegistryWarned = true;
			return;
		}
		Evaluate(m_Subjects.GetSubjects());
	}

	void Release()
	{
		m_Subjects.Unbind();
	}

	void ActivateNear(vector position)
	{
		position = position - ResolveRootShift();
		foreach (RV_WallCollisionSection section : m_aSections)
		{
			if (section.Live)
				continue;
			float minimumX = section.MinimumX - ENTER_METRES;
			float minimumZ = section.MinimumZ - ENTER_METRES;
			float maximumX = section.MaximumX + ENTER_METRES;
			float maximumZ = section.MaximumZ + ENTER_METRES;
			if (position[0] < minimumX || position[0] > maximumX || position[2] < minimumZ || position[2] > maximumZ)
				continue;
			SetLive(section, true);
			if (section.Live)
				m_iLiveCount++;
		}
	}

	protected vector ResolveRootShift()
	{
		if (!m_Root || m_Root.IsDeleted())
			return vector.Zero;
		return m_Root.GetOrigin() - m_vRootOrigin;
	}

	protected void Evaluate(notnull map<IEntity, bool> subjects)
	{
		m_mClusterByCell.Clear();
		m_aClusterBounds.Clear();
		vector shift = ResolveRootShift();
		foreach (IEntity subject, bool vehicle : subjects)
		{
			if (!subject || subject.IsDeleted()) continue;
			vector minimum;
			vector maximum;
			subject.GetWorldBounds(minimum, maximum);
			minimum = minimum - shift;
			maximum = maximum - shift;
			vector centre = (minimum + maximum) * 0.5;
			int cell = (Math.Floor(centre[0] / CLUSTER_METRES) + 1024) * 4096
				+ Math.Floor(centre[2] / CLUSTER_METRES) + 1024;
			int cluster;
			if (!m_mClusterByCell.Find(cell, cluster))
			{
				m_mClusterByCell.Insert(cell, m_aClusterBounds.Count());
				m_aClusterBounds.Insert(minimum[0]);
				m_aClusterBounds.Insert(minimum[2]);
				m_aClusterBounds.Insert(maximum[0]);
				m_aClusterBounds.Insert(maximum[2]);
				continue;
			}
			m_aClusterBounds[cluster] = Math.Min(m_aClusterBounds[cluster], minimum[0]);
			m_aClusterBounds[cluster + 1] = Math.Min(m_aClusterBounds[cluster + 1], minimum[2]);
			m_aClusterBounds[cluster + 2] = Math.Max(m_aClusterBounds[cluster + 2], maximum[0]);
			m_aClusterBounds[cluster + 3] = Math.Max(m_aClusterBounds[cluster + 3], maximum[2]);
		}
		int clusterValues = m_aClusterBounds.Count();
		m_iLiveCount = 0;
		foreach (RV_WallCollisionSection section : m_aSections)
		{
			float margin = ENTER_METRES;
			if (section.Live)
				margin = LEAVE_METRES;
			float minimumX = section.MinimumX - margin;
			float minimumZ = section.MinimumZ - margin;
			float maximumX = section.MaximumX + margin;
			float maximumZ = section.MaximumZ + margin;
			bool wanted = false;
			for (int value = 0; value < clusterValues; value += 4)
			{
				if (m_aClusterBounds[value] <= maximumX && m_aClusterBounds[value + 2] >= minimumX
					&& m_aClusterBounds[value + 1] <= maximumZ && m_aClusterBounds[value + 3] >= minimumZ)
				{
					wanted = true;
					break;
				}
			}
			if (wanted != section.Live)
				SetLive(section, wanted);
			if (section.Live)
				m_iLiveCount++;
		}
	}

	protected void SetLive(RV_WallCollisionSection section, bool live)
	{
		if (!section.Surface || section.Surface.IsDeleted())
			return;
		Physics physics = section.Surface.GetPhysics();
		if (live)
		{
			// A moving root skips its commit while nothing is live. Apply the
			// current hierarchy transform before the body rejoins the world.
			section.Surface.Update();
			physics.SetInteractionLayer(section.LiveBodyLayers);
			physics.SetGeomInteractionLayer(0, section.LiveGeometryLayers);
			physics.ChangeSimulationState(section.LiveState);
		}
		else
		{
			physics.ChangeSimulationState(SimulationState.NONE);
			physics.SetInteractionLayer(0);
			physics.SetGeomInteractionLayer(0, 0);
		}
		section.Live = live;
	}
}
