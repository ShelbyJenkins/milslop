// The direct -server/-client diagnostic path has no authenticated game UUID.
// Keep the fallback in TestContent and behind a separate explicit switch.
// This permits spawn/possession timing, not identity or reconnect validation.
modded class SL_TeamSelectionComponent
{
	override protected bool TryResolveEngineConnectorIdentity(
		int playerId,
		out string playerIdentityId,
		out SL_ConnectorIdentityScope identityScope)
	{
		if (super.TryResolveEngineConnectorIdentity(playerId, playerIdentityId, identityScope))
			return true;
		if (!System.IsCLIParam("alSpawnBenchmarkLocalIdentity")
			|| !System.IsCLIParam("alSpawnBenchmark")
			|| !Replication.IsServer() || !GetGame())
			return false;

		PlayerManager playerManager = GetGame().GetPlayerManager();
		if (!playerManager)
			return false;
		array<int> connectedPlayers = {};
		playerManager.GetPlayers(connectedPlayers);
		int generation = GetConnectorConnectionGeneration(playerId);
		if (connectedPlayers.Find(playerId) < 0 || generation <= 0)
			return false;

		// A new connection receives a new identity; no persistence is implied.
		playerIdentityId = "00bbbddd-0000-4000-8001-" + generation.ToString(12, true);
		identityScope = SL_ConnectorIdentityScope.LOCAL_SESSION;
		return true;
	}
}
