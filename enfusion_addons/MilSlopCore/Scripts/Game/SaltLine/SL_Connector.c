// SaltLine is the server-side identity authority for a connected player. The
// engine playerId is transient; connectionGeneration prevents delayed work
// from attaching to a later connection that reuses the same playerId.
enum SL_ConnectorIdentityScope
{
	UNRESOLVED = 0,
	LOCAL_SESSION = 1,
	BACKEND_GAME_IDENTITY = 2
}

void SL_ConnectorRegisteredInvokerMethod(int playerId, int connectionGeneration);
typedef func SL_ConnectorRegisteredInvokerMethod;
typedef ScriptInvokerBase<SL_ConnectorRegisteredInvokerMethod> SL_ConnectorRegisteredInvoker;

void SL_ConnectorIdentityChangedInvokerMethod(
	int playerId,
	int connectionGeneration,
	int identityRevision,
	string previousIdentityId,
	string currentIdentityId,
	SL_ConnectorIdentityScope previousScope,
	SL_ConnectorIdentityScope currentScope);
typedef func SL_ConnectorIdentityChangedInvokerMethod;
typedef ScriptInvokerBase<SL_ConnectorIdentityChangedInvokerMethod> SL_ConnectorIdentityChangedInvoker;

void SL_ConnectorUnregisteredInvokerMethod(int playerId, int connectionGeneration);
typedef func SL_ConnectorUnregisteredInvokerMethod;
typedef ScriptInvokerBase<SL_ConnectorUnregisteredInvokerMethod> SL_ConnectorUnregisteredInvoker;

class SL_PositionSample
{
	vector position;
	float timestampMs;

	void SL_PositionSample(vector samplePosition, float sampleTimestampMs)
	{
		position = samplePosition;
		timestampMs = sampleTimestampMs;
	}

	SL_PositionSample CreateRuntimeCopy()
	{
		return new SL_PositionSample(position, timestampMs);
	}
}

class SL_Connector
{
	int playerId;
	int connectionGeneration;
	int identityRevision;
	int acknowledgedDisplayMetadataRevision;
	string playerName;
	string playerIdentityId;
	SL_ConnectorIdentityScope identityScope;
	bool eligible;
	vector lockPosition;
	vector latestPosition;
	ref array<ref SL_PositionSample> sampleHistory = {};

	void SL_Connector(int id)
	{
		playerId = id;
		connectionGeneration = 0;
		identityRevision = 0;
		acknowledgedDisplayMetadataRevision = 0;
		playerName = "";
		playerIdentityId = "";
		identityScope = SL_ConnectorIdentityScope.UNRESOLVED;
		eligible = true;
		lockPosition = vector.Zero;
		latestPosition = vector.Zero;
	}

	void SetPlayerName(string name)
	{
		playerName = name;
	}

	void SetConnectionGeneration(int generation)
	{
		connectionGeneration = generation;
	}

	void CommitPlayerIdentity(
		string identityId,
		SL_ConnectorIdentityScope scope)
	{
		playerIdentityId = identityId;
		identityScope = scope;
		identityRevision++;
	}

	void AddSample(vector samplePosition, float timestampMs, int maximumSamples)
	{
		latestPosition = samplePosition;
		if (maximumSamples <= 0)
			return;

		while (sampleHistory.Count() >= maximumSamples)
			sampleHistory.Remove(0);

		sampleHistory.Insert(new SL_PositionSample(samplePosition, timestampMs));
	}

	bool CaptureLockPosition()
	{
		if (sampleHistory.IsEmpty())
			return false;

		lockPosition = latestPosition;
		return true;
	}

	bool HasPositionSample()
	{
		return !sampleHistory.IsEmpty();
	}

	void ResetForWarmup()
	{
		lockPosition = vector.Zero;
		latestPosition = vector.Zero;
		sampleHistory.Clear();
	}

	SL_Connector CreateRuntimeCopy()
	{
		SL_Connector copy = new SL_Connector(playerId);
		copy.connectionGeneration = connectionGeneration;
		copy.identityRevision = identityRevision;
		copy.acknowledgedDisplayMetadataRevision =
			acknowledgedDisplayMetadataRevision;
		copy.playerName = playerName;
		copy.playerIdentityId = playerIdentityId;
		copy.identityScope = identityScope;
		copy.eligible = eligible;
		copy.lockPosition = lockPosition;
		copy.latestPosition = latestPosition;
		foreach (SL_PositionSample sample : sampleHistory)
		{
			if (sample)
				copy.sampleHistory.Insert(sample.CreateRuntimeCopy());
		}
		return copy;
	}
}
