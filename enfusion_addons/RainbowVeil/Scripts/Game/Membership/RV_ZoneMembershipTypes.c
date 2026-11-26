// Shared, local-only observations produced by RV_ZoneMembershipComponent.
//
// These records deliberately contain values copied from one immutable
// boundary query. Rules can retain a record for the duration of their callback
// without retaining a reusable sample object.

enum RV_EZoneMembershipStatus
{
	RV_MEMBERSHIP_READY,
	RV_MEMBERSHIP_NO_CONTROLLER,
	RV_MEMBERSHIP_NO_CHARACTER,
	RV_MEMBERSHIP_CHARACTER_DEAD,
	RV_MEMBERSHIP_BOUNDARY_UNAVAILABLE,
	RV_MEMBERSHIP_DISCONNECTED
}

class RV_ZoneMembershipObservation
{
	protected int m_iPlayerId = -1;
	protected IEntity m_Character;
	protected IEntity m_EffectiveEntity;
	protected bool m_bHasLifeState;
	protected ECharacterLifeState m_eLifeState;
	protected RV_EZoneMembershipStatus m_eStatus = RV_EZoneMembershipStatus.RV_MEMBERSHIP_BOUNDARY_UNAVAILABLE;
	protected int m_iSnapshotSerial;
	protected float m_fSignedDistance;
	protected float m_fOutsideDistance;
	protected float m_fOutsideProgress01;
	protected float m_fSignedPercentage;
	protected bool m_bInside;

	void ConfigureIdentity(int playerId, IEntity character, IEntity effectiveEntity, ECharacterLifeState lifeState,
		bool hasLifeState)
	{
		m_iPlayerId = playerId;
		m_Character = character;
		m_EffectiveEntity = effectiveEntity;
		m_eLifeState = lifeState;
		m_bHasLifeState = hasLifeState;
	}

	void ConfigureUnavailable(RV_EZoneMembershipStatus status, int snapshotSerial)
	{
		m_eStatus = status;
		m_iSnapshotSerial = snapshotSerial;
		m_bInside = false;
	}

	void ConfigureReady(notnull RV_BoundaryPositionSample sample, int snapshotSerial)
	{
		m_eStatus = RV_EZoneMembershipStatus.RV_MEMBERSHIP_READY;
		m_iSnapshotSerial = snapshotSerial;
		m_fSignedDistance = sample.GetSignedDistance();
		m_fOutsideDistance = sample.GetOutsideDistance();
		m_fOutsideProgress01 = sample.GetOuterBoundsProgress01();
		m_fSignedPercentage = sample.GetSignedOuterBoundsPercentage();
		m_bInside = sample.IsInside();
	}

	int GetPlayerId() { return m_iPlayerId; }
	IEntity GetCharacter() { return m_Character; }
	IEntity GetEffectiveEntity() { return m_EffectiveEntity; }
	bool HasLifeState() { return m_bHasLifeState; }
	ECharacterLifeState GetLifeState() { return m_eLifeState; }
	RV_EZoneMembershipStatus GetStatus() { return m_eStatus; }
	bool IsAvailable() { return m_eStatus == RV_EZoneMembershipStatus.RV_MEMBERSHIP_READY; }
	int GetSnapshotSerial() { return m_iSnapshotSerial; }
	float GetSignedDistance() { return m_fSignedDistance; }
	float GetOutsideDistance() { return m_fOutsideDistance; }
	float GetOutsideProgress01() { return m_fOutsideProgress01; }
	float GetSignedPercentage() { return m_fSignedPercentage; }
	bool IsInside() { return m_bInside; }
	bool IsOutside() { return !m_bInside && IsAvailable(); }
}

class RV_LocalBoundaryObservation : RV_ZoneMembershipObservation
{
}

class RV_PlayerBoundaryObservation : RV_ZoneMembershipObservation
{
}

class RV_VehicleBoundaryObservation : RV_ZoneMembershipObservation
{
	IEntity GetVehicle() { return GetEffectiveEntity(); }
}

class RV_BoundaryPass<Class T>
{
	protected int m_iSnapshotSerial;
	protected RV_EZoneMembershipStatus m_eStatus;
	protected ref array<ref T> m_aObservations = {};

	void Configure(int snapshotSerial, RV_EZoneMembershipStatus status)
	{
		m_iSnapshotSerial = snapshotSerial;
		m_eStatus = status;
		m_aObservations.Clear();
	}

	void AddObservation(T observation)
	{
		if (observation)
			m_aObservations.Insert(observation);
	}

	int GetSnapshotSerial() { return m_iSnapshotSerial; }
	RV_EZoneMembershipStatus GetStatus() { return m_eStatus; }
	bool IsAvailable() { return m_eStatus == RV_EZoneMembershipStatus.RV_MEMBERSHIP_READY; }
	int GetCount() { return m_aObservations.Count(); }
	T Get(int index)
	{
		if (index < 0 || index >= m_aObservations.Count())
			return null;
		return m_aObservations[index];
	}
}

typedef RV_BoundaryPass<RV_PlayerBoundaryObservation> RV_PlayerBoundaryPass;
typedef RV_BoundaryPass<RV_VehicleBoundaryObservation> RV_VehicleBoundaryPass;

// Process-wide counters are intentionally cheap and write-only from runtime
// paths. Validation and profiling can snapshot them without adding a logging
// dependency to each rule.
class RV_ZoneMembershipMetrics
{
	protected static int s_iBoundaryQueryAcquisitions;
	protected static int s_iLocalSubjectResolutions;
	protected static int s_iPlayerEnumerations;
	protected static int s_iPlayerSamples;
	protected static int s_iVehicleWorldCensuses;
	protected static int s_iVehicleRootsDiscovered;
	protected static int s_iCallbacksDispatched;
	protected static int s_iNativeEffectWrites;

	static void Reset()
	{
		s_iBoundaryQueryAcquisitions = 0;
		s_iLocalSubjectResolutions = 0;
		s_iPlayerEnumerations = 0;
		s_iPlayerSamples = 0;
		s_iVehicleWorldCensuses = 0;
		s_iVehicleRootsDiscovered = 0;
		s_iCallbacksDispatched = 0;
		s_iNativeEffectWrites = 0;
	}

	static void IncrementBoundaryQueryAcquisitions() { s_iBoundaryQueryAcquisitions++; }
	static void IncrementLocalSubjectResolutions() { s_iLocalSubjectResolutions++; }
	static void IncrementPlayerEnumerations() { s_iPlayerEnumerations++; }
	static void IncrementPlayerSamples() { s_iPlayerSamples++; }
	static void IncrementVehicleWorldCensuses() { s_iVehicleWorldCensuses++; }
	static void IncrementVehicleRootsDiscovered() { s_iVehicleRootsDiscovered++; }
	static void IncrementCallbacksDispatched() { s_iCallbacksDispatched++; }
	static void IncrementNativeEffectWrites() { s_iNativeEffectWrites++; }

	static int GetBoundaryQueryAcquisitions() { return s_iBoundaryQueryAcquisitions; }
	static int GetLocalSubjectResolutions() { return s_iLocalSubjectResolutions; }
	static int GetPlayerEnumerations() { return s_iPlayerEnumerations; }
	static int GetPlayerSamples() { return s_iPlayerSamples; }
	static int GetVehicleWorldCensuses() { return s_iVehicleWorldCensuses; }
	static int GetVehicleRootsDiscovered() { return s_iVehicleRootsDiscovered; }
	static int GetCallbacksDispatched() { return s_iCallbacksDispatched; }
	static int GetNativeEffectWrites() { return s_iNativeEffectWrites; }

	static void PrintSummary(string reason = "snapshot")
	{
		PrintFormat(
			"RV_MEMBERSHIP_METRICS event=summary reason=%1 boundaryQueries=%2 localResolutions=%3 playerEnumerations=%4 playerSamples=%5 vehicleCensuses=%6 vehicleRoots=%7 callbacks=%8 nativeEffectWrites=%9",
			reason,
			s_iBoundaryQueryAcquisitions,
			s_iLocalSubjectResolutions,
			s_iPlayerEnumerations,
			s_iPlayerSamples,
			s_iVehicleWorldCensuses,
			s_iVehicleRootsDiscovered,
			s_iCallbacksDispatched,
			s_iNativeEffectWrites,
			level: LogLevel.DEBUG
		);
	}
}
