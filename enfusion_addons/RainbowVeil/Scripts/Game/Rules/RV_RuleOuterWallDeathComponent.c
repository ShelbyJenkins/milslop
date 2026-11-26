// Server death outside the outer wall, for straight and closed zones alike.
// The outer wall is the zone boundary offset by Outer Bounds, the threshold
// every other rule uses. Subjects come from the vanilla editable registry.
[ComponentEditorProps(category: "GameScripted/RainbowVeil/Runtime", description: "Server death for characters and vehicles that leave the outer wall")]
class RV_RuleOuterWallDeathComponentClass : RV_RuntimeRuleComponentClass {}

class RV_RuleOuterWallDeathComponent : RV_RuntimeRuleComponent
{
	// Bound each call even when many arenas share the registry.
	protected static const int RV_OUTER_WALL_DEATH_INTERVAL_MS = 50;
	protected static const int RV_OUTER_WALL_DEATH_SUBJECTS_PER_CALL = 6;

	protected ref RV_EditableSubjectRoster m_Roster = new RV_EditableSubjectRoster();
	// Subjects sampled within the outer wall since the current wall became ready.
	protected ref map<IEntity, bool> m_mWithinWall = new map<IEntity, bool>();
	// The roster snapshot of the sweep in progress and the next entry to sample.
	protected ref array<IEntity> m_aSweep = {};
	protected ref array<bool> m_aSweepVehicles = {};
	protected int m_iSweepCursor;
	// A closed wall is built from mitred offset lines, so near a convex corner
	// it stands beyond the Outer Bounds distance. Leaving that built wall is
	// the lethal test there. Null for straight walls and failed builds.
	protected ref RV_LoopSegmentIndex m_OuterWallLoop;
	protected int m_iOuterWallSerial = -1;
	protected float m_fOuterWallBounds;

	override void OnGameModeStart()
	{
		if (!Replication.IsServer() || !GetGame())
			return;
		GetGame().GetCallqueue().CallLater(Evaluate, RV_OUTER_WALL_DEATH_INTERVAL_MS, true);
	}

	protected bool BindPlayZone()
	{
		if (m_PlayZone)
			return true;
		m_PlayZone = RV_BoundaryRuntime.ResolvePlayZone(GetOwner());
		if (!m_PlayZone)
			return false;
		m_PlayZone.GetOnSnapshotChanged().Insert(OnWallSnapshotChanged);
		return true;
	}

	protected void OnWallSnapshotChanged(RV_PlayZoneComponent provider, RV_ZoneShape snapshot, int snapshotSerial, RV_EPlayZoneStatus status)
	{
		// Motion keeps the same wall, so the subjects it overtakes stay tracked.
		// Any other revision is a different wall that nothing has been within.
		if (provider != m_PlayZone || (status == RV_EPlayZoneStatus.READY
			&& RV_VeilMotionComponent.IsMotionPublication(provider)))
			return;
		m_mWithinWall.Clear();
	}

	protected void Evaluate()
	{
		if (!m_Roster.Bind() || !BindPlayZone())
			return;
		RV_ZoneConfigurationComponent configuration = RV_BoundaryRuntime.ResolveConfiguration(GetOwner(), m_PlayZone);
		RV_ZoneShape snapshot;
		int serial;
		RV_EPlayZoneStatus status;
		m_PlayZone.GetSnapshotState(snapshot, serial, status);
		RV_BoundaryQuery query;
		if (!configuration || !configuration.GetCurtainEnabled() || !configuration.GetOuterCurtainEnabled()
			|| status != RV_EPlayZoneStatus.READY || !snapshot
			|| !RV_BoundaryRuntime.AcquireBoundaryQueryForProvider(GetOwner(), m_PlayZone, query))
		{
			m_mWithinWall.Clear();
			return;
		}
		RefreshOuterWallLoop(query);
		// Behind a path zone's moving wall is beyond the wall too.
		RV_ZoneStraightWall movingWall;
		RV_VeilMotionComponent motion = RV_VeilMotionComponent.Cast(m_PlayZone.GetOwner().FindComponent(RV_VeilMotionComponent));
		if (motion)
			movingWall = motion.GetZoneMovingWall();
		if (m_iSweepCursor >= m_aSweep.Count())
			BeginSweep();
		RV_BoundaryPositionSample sample = new RV_BoundaryPositionSample();
		int last = Math.Min(m_iSweepCursor + RV_OUTER_WALL_DEATH_SUBJECTS_PER_CALL, m_aSweep.Count());
		while (m_iSweepCursor < last)
		{
			IEntity subject = m_aSweep[m_iSweepCursor];
			bool vehicle = m_aSweepVehicles[m_iSweepCursor];
			m_iSweepCursor++;
			if (subject && !subject.IsDeleted())
				EvaluateSubject(subject, vehicle, query, sample, movingWall);
		}
	}

	// The same mitred loop the curtain builds for its outer wall.
	protected void RefreshOuterWallLoop(RV_BoundaryQuery query)
	{
		int serial = query.GetSnapshotSerial();
		float outerBounds = query.GetOuterBounds();
		if (serial == m_iOuterWallSerial && outerBounds == m_fOuterWallBounds)
			return;
		m_iOuterWallSerial = serial;
		m_fOuterWallBounds = outerBounds;
		m_OuterWallLoop = null;
		RV_ZoneShape shape = query.GetShape();
		if (!shape || shape.HasOpenBoundary())
			return;
		shape.BeginQuery();
		array<vector> boundarySegments = {};
		shape.GetStraightBoundarySegments(boundarySegments);
		array<vector> outerLoop = {};
		int fallbackCornerCount;
		if (RV_BoundaryCurtainGeometry.BuildOutwardOffsetLoop(shape, boundarySegments, outerBounds, outerLoop, fallbackCornerCount,
			query.GetOuterWallMinimum()))
			m_OuterWallLoop = RV_LoopSegmentIndex.FromLoop(outerLoop);
	}

	// Snapshot the roster: a kill can unregister entities synchronously.
	// Subjects that left the roster since the last sweep leave the within set.
	protected void BeginSweep()
	{
		m_aSweep.Clear();
		m_aSweepVehicles.Clear();
		m_iSweepCursor = 0;
		map<IEntity, bool> subjects = m_Roster.GetSubjects();
		foreach (IEntity subject, bool vehicle : subjects)
		{
			if (!subject || subject.IsDeleted()) continue;
			m_aSweep.Insert(subject);
			m_aSweepVehicles.Insert(vehicle);
		}
		for (int index = m_mWithinWall.Count() - 1; index >= 0; index--)
		{
			IEntity tracked = m_mWithinWall.GetKey(index);
			if (!tracked || tracked.IsDeleted() || !subjects.Contains(tracked))
				m_mWithinWall.RemoveElement(index);
		}
	}

	protected void EvaluateSubject(IEntity subject, bool vehicle, RV_BoundaryQuery query,
		notnull RV_BoundaryPositionSample sample, RV_ZoneStraightWall movingWall)
	{
		DamageManagerComponent damage = DamageManagerComponent.Cast(subject.FindComponent(DamageManagerComponent));
		if (!damage)
			return;
		if (damage.IsDestroyed())
		{
			m_mWithinWall.Remove(subject);
			return;
		}
		// Invulnerable subjects are not in play: a host's staging protection or
		// Game Master. They neither die nor count as having been within the wall.
		if (!damage.IsDamageHandlingEnabled())
		{
			m_mWithinWall.Remove(subject);
			return;
		}
		// A seated character follows its vehicle, which is evaluated itself.
		if (!vehicle && CompartmentAccessComponent.GetVehicleIn(subject))
			return;
		float beyondWall;
		bool isBeyondWall;
		if (m_OuterWallLoop)
			isBeyondWall = !m_OuterWallLoop.IsPointInside(subject.GetOrigin());
		else
		{
			if (!query.SamplePositionInto(subject.GetOrigin(), sample)) return;
			beyondWall = sample.GetOutsideDistance() - query.GetOuterBounds();
			isBeyondWall = beyondWall > 0;
		}
		bool behindMovingWall = !isBeyondWall && movingWall && movingWall.SignedDistance(subject.GetOrigin()) > 0;
		if (!isBeyondWall && !behindMovingWall)
		{
			m_mWithinWall.Set(subject, true);
			return;
		}
		// Whatever never entered is not in play: staging areas, parked vehicles
		// and spawns outside stay untouched until they come inside.
		if (!m_mWithinWall.Contains(subject))
			return;
		// Closed walls need the full boundary distance only for a lethal exit.
		if (behindMovingWall)
			beyondWall = movingWall.SignedDistance(subject.GetOrigin());
		else if (m_OuterWallLoop)
		{
			if (!query.SamplePositionInto(subject.GetOrigin(), sample)) return;
			beyondWall = sample.GetOutsideDistance() - query.GetOuterBounds();
		}
		m_mWithinWall.Remove(subject);
		KillOutsideSubject(subject, vehicle, beyondWall);
	}

	// Called at actual contact, before the push can separate the subject.
	// Authority sees contacts even when a client owns character movement.
	void OnWallContact(IEntity subject, bool vehicle, float fraction, float beyondWall)
	{
		if (!Replication.IsServer()) return;
		DamageManagerComponent damage = DamageManagerComponent.Cast(subject.FindComponent(DamageManagerComponent));
		if (!damage || damage.IsDestroyed() || !damage.IsDamageHandlingEnabled()) return;
		if (beyondWall > 0)
		{
			m_mWithinWall.Remove(subject);
			KillOutsideSubject(subject, vehicle, beyondWall);
			return;
		}
		m_mWithinWall.Set(subject, true);
		if (fraction <= 0) return;
		PlayWallSound(subject, false);
		if (vehicle)
		{
			BaseCompartmentManagerComponent compartments = BaseCompartmentManagerComponent.Cast(subject.FindComponent(BaseCompartmentManagerComponent));
			array<BaseCompartmentSlot> slots = {};
			if (compartments)
			{
				compartments.GetCompartments(slots);
				foreach (BaseCompartmentSlot slot : slots)
					if (slot && slot.GetOccupant()) ApplyContactDamage(slot.GetOccupant(), fraction);
			}
		}
		ApplyContactDamage(subject, fraction);
	}

	protected void ApplyContactDamage(IEntity subject, float fraction)
	{
		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.Cast(subject.FindComponent(SCR_DamageManagerComponent));
		if (!damage || damage.IsDestroyed() || !damage.IsDamageHandlingEnabled()) return;
		HitZone health = damage.GetDefaultHitZone();
		if (!health || health.IsProxy()) return;
		vector hit[3];
		hit[0] = subject.GetOrigin();
		float amount = health.GetMaxHealth() * Math.Clamp(fraction, 0, 1);
		SCR_DamageContext context = new SCR_DamageContext(EDamageType.TRUE, amount, hit,
			subject, health, Instigator.CreateInstigator(null), null, -1, -1);
		damage.HandleDamage(context);
	}

	protected void KillOutsideSubject(IEntity subject, bool vehicle, float beyondWall)
	{
		if (!vehicle)
		{
			Kill(subject, "character", beyondWall);
			return;
		}
		// Kill riders explicitly, before wrecking can detach them.
		BaseCompartmentManagerComponent compartments = BaseCompartmentManagerComponent.Cast(subject.FindComponent(BaseCompartmentManagerComponent));
		array<BaseCompartmentSlot> slots = {};
		if (compartments)
		{
			compartments.GetCompartments(slots);
			foreach (BaseCompartmentSlot slot : slots)
			{
				if (slot && slot.GetOccupant())
					Kill(slot.GetOccupant(), "occupant", beyondWall);
			}
		}
		Kill(subject, "vehicle", beyondWall);
	}

	protected void Kill(IEntity subject, string kind, float beyondWall)
	{
		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.Cast(subject.FindComponent(SCR_DamageManagerComponent));
		if (!damage || damage.IsDestroyed())
			return;
		HitZone hitZone = damage.GetDefaultHitZone();
		if (!hitZone || hitZone.IsProxy())
			return;
		vector position = subject.GetOrigin();
		if (ChimeraCharacter.Cast(subject))
			PlayWallSound(subject, true);
		// Environmental death: neither award a kill to a player nor record a
		// suicide/GM kill. A runtime/game-mode entity is INSTIGATOR_OTHER,
		// which vanilla character death accounting does not support.
		damage.Kill(Instigator.CreateInstigator(null));
		PrintFormat("RV_WALL_DEATH event=outside kind=%1 position=%2 beyondWallMetres=%3", kind, position, beyondWall, level: LogLevel.DEBUG);
	}

	protected void PlayWallSound(IEntity subject, bool lethal)
	{
		RV_ZoneConfigurationComponent configuration = RV_BoundaryRuntime.ResolveConfiguration(GetOwner(), m_PlayZone);
		if (!configuration) return;
		RV_OuterCurtainSettings settings = configuration.GetOuterCurtainSettings();
		ResourceName project = settings.m_rWallContactSoundProject;
		string eventName = settings.m_sWallContactSoundEvent;
		if (lethal)
		{
			project = settings.m_rWallDeathSoundProject;
			eventName = settings.m_sWallDeathSoundEvent;
		}
		RV_RuntimeComponent.PlayWallSound(project, eventName, subject.GetOrigin());
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(Evaluate);
		m_Roster.Unbind();
		if (m_PlayZone)
			m_PlayZone.GetOnSnapshotChanged().Remove(OnWallSnapshotChanged);
		super.OnDelete(owner);
	}
}
