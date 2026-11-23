enum VDEP_EPlayerSpawnBuildOutcome
{
	READY = 0,
	RETRY,
	CANCELLED,
	FATAL
}

enum VDEP_EPlayerSpawnDeploymentState
{
	WAITING_PROVIDER = 0,
	QUEUED,
	COMMITTED_SETTLING,
	PRELOADING_DESTINATION,
	READY,
	FINALIZED,
	TERMINAL
}

// Consumers provide placement policy, but never enqueue or finalize the engine
// request themselves. The handler replaces the request subject and callback
// decorators so one object owns identity, cancellation, and possession safety.
class VDEP_PlayerSpawnRequestProvider
{
	VDEP_EPlayerSpawnBuildOutcome BuildRequest(
		SCR_SpawnRequestComponent requestComponent,
		SCR_SpawnData spawnData,
		IEntity entity,
		int generation,
		out VDEP_SpawnRequest request)
	{
		request = null;
		return VDEP_EPlayerSpawnBuildOutcome.FATAL;
	}

	void OnPlayerSpawnFinalized(
		int playerId,
		IEntity entity,
		int generation,
		VDEP_SpawnRequest request,
		VDEP_SpawnResult result)
	{
	}

	void OnPlayerSpawnFailed(
		int playerId,
		IEntity entity,
		int generation,
		VDEP_SpawnRequest request,
		VDEP_SpawnResult result,
		string reason)
	{
	}
}

// Internal mutable state is public to VoroDeploy scripts but deliberately not
// returned to consumers. The component exposes only identity/pending queries.
class VDEP_PlayerSpawnDeploymentRecord
{
	int m_iGeneration;
	int m_iPlayerId;
	IEntity m_Entity;
	SCR_SpawnRequestComponent m_RequestComponent;
	ref SCR_SpawnData m_SpawnData;
	VDEP_EPlayerSpawnDeploymentState m_eState =
		VDEP_EPlayerSpawnDeploymentState.WAITING_PROVIDER;
	ref VDEP_SpawnRequest m_Request;
	ref VDEP_SpawnResult m_Result;
	ref VDEP_SpawnMaterializer m_OriginalMaterializer;
	ref VDEP_SpawnRequestObserver m_OriginalObserver;
	ref VDEP_SpawnMaterializer m_MaterializerDecorator;
	ref VDEP_SpawnRequestObserver m_ObserverDecorator;
	int m_iRequestHandle;
	int m_iCommittedFrame = -1;
	int m_iCreatedAtMs;
	int m_iNextProviderAttemptAtMs;
	vector m_vInitialOrigin;
	vector m_vCommittedOrigin;
	bool m_bDestinationPreloadStarted;
	bool m_bTransformSettledLogged;
	bool m_bFailureHandled;
	bool m_bProviderNotified;
	string m_sTerminalReason;

	bool Matches(int playerId, IEntity entity)
	{
		return playerId == m_iPlayerId && entity && entity == m_Entity;
	}

	bool IsTerminal()
	{
		return m_eState == VDEP_EPlayerSpawnDeploymentState.TERMINAL;
	}
}
